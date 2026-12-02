// firebase_rest.h — tiny Firebase Realtime Database client over HTTPS (REST API).
//
// Why REST instead of a Firebase library: one dependency (ArduinoJson), and
// every call is a plain HTTPS request you can also try with curl or Postman:
//   PATCH https://<db>/current_status.json?auth=<idToken>   body: {"temperature":31}
//
// Login: Firebase Auth email/password -> idToken (valid 1 h). The client signs
// in again automatically before the token expires.
#pragma once

#include <Arduino.h>
#include <WiFiClientSecure.h>

class FirebaseRest {
 public:
  void begin(const char* apiKey, const char* dbUrl, const char* email, const char* password);

  // true if we have a valid token (signs in when needed; retries at most every 30 s)
  bool ready();

  // path is relative to the DB root, without ".json", e.g. "current_status"
  bool patch(const String& path, const String& json);   // update some fields
  bool put(const String& path, const String& json);     // replace the node
  bool get(const String& path, String& response);       // read the node

  int lastHttpCode() const { return lastCode_; }

 private:
  bool signIn();
  bool send(const char* method, const String& path, const String* body, String* response);

  String apiKey_, dbUrl_, email_, password_;
  String idToken_;
  uint32_t tokenExpiresAtMs_ = 0;
  uint32_t lastSignInTryMs_ = 0;
  bool triedSignIn_ = false;
  int lastCode_ = 0;
  WiFiClientSecure dbClient_;
};
