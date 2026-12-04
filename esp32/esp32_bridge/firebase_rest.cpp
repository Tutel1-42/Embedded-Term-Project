#include "firebase_rest.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>

static const uint32_t kSignInRetryMs = 30000;
static const uint16_t kHttpTimeoutMs = 8000;

void FirebaseRest::begin(const char* apiKey, const char* dbUrl, const char* email,
                         const char* password) {
  apiKey_ = apiKey;
  dbUrl_ = dbUrl;
  while (dbUrl_.endsWith("/")) dbUrl_.remove(dbUrl_.length() - 1);
  email_ = email;
  password_ = password;
  // setInsecure(): encrypt the traffic but skip checking Google's certificate.
  // Fine for a class project; a product would pin the root CA instead.
  dbClient_.setInsecure();
}

bool FirebaseRest::ready() {
  bool expired = idToken_.length() == 0 || (int32_t)(millis() - tokenExpiresAtMs_) >= 0;
  if (!expired) return true;
  if (triedSignIn_ && millis() - lastSignInTryMs_ < kSignInRetryMs) return false;
  triedSignIn_ = true;
  lastSignInTryMs_ = millis();
  return signIn();
}

bool FirebaseRest::signIn() {
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  String url = "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=" + apiKey_;
  if (!http.begin(client, url)) return false;
  http.addHeader("Content-Type", "application/json");

  JsonDocument req;
  req["email"] = email_;
  req["password"] = password_;
  req["returnSecureToken"] = true;
  String body;
  serializeJson(req, body);

  lastCode_ = http.POST(body);
  String resp = http.getString();
  http.end();

  JsonDocument doc;
  if (lastCode_ != 200 || deserializeJson(doc, resp)) {
    // The error text (e.g. INVALID_LOGIN_CREDENTIALS, API_KEY_INVALID) tells you what to fix.
    const char* msg = doc["error"]["message"] | "";
    Serial.printf("[auth] sign-in FAILED: HTTP %d %s\n", lastCode_, msg);
    idToken_ = "";
    return false;
  }
  idToken_ = doc["idToken"].as<String>();
  long expiresIn = String(doc["expiresIn"] | "3600").toInt();  // Firebase sends it as a string
  // Refresh 5 minutes early so a request never uses an expired token.
  tokenExpiresAtMs_ = millis() + (uint32_t)(expiresIn > 600 ? expiresIn - 300 : expiresIn) * 1000UL;
  Serial.printf("[auth] signed in as %s (token valid %ld s)\n", email_.c_str(), expiresIn);
  return true;
}

bool FirebaseRest::send(const char* method, const String& path, const String* body,
                        String* response) {
  if (!ready()) return false;
  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(true);  // keep the TLS connection open between calls (faster)
  String url = dbUrl_ + "/" + path + ".json?auth=" + idToken_;
  if (!http.begin(dbClient_, url)) {
    lastCode_ = -1;
    return false;
  }
  if (body) http.addHeader("Content-Type", "application/json");

  if (strcmp(method, "GET") == 0) {
    lastCode_ = http.GET();
  } else {
    lastCode_ = http.sendRequest(method, *body);
  }
  String resp = http.getString();  // always read the body so the connection can be reused
  http.end();

  if (lastCode_ == 401) idToken_ = "";  // token rejected -> sign in again next time
  if (lastCode_ != 200) {
    Serial.printf("[fb] %s /%s FAILED: HTTP %d %s\n", method, path.c_str(), lastCode_,
                  lastCode_ < 0 ? http.errorToString(lastCode_).c_str() : resp.substring(0, 120).c_str());
    return false;
  }
  if (response) *response = resp;
  return true;
}

bool FirebaseRest::patch(const String& path, const String& json) { return send("PATCH", path, &json, nullptr); }
bool FirebaseRest::put(const String& path, const String& json) { return send("PUT", path, &json, nullptr); }
bool FirebaseRest::get(const String& path, String& response) { return send("GET", path, nullptr, &response); }
