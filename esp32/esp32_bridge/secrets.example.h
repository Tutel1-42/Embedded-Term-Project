// secrets.example.h — TEMPLATE. Copy this file to "secrets.h" (same folder)
// and fill in your values. secrets.h is in .gitignore, so it never goes to GitHub.
#pragma once

// Use a phone hotspot (gap A3): ChulaWiFi needs a login page the ESP32 can't use.
// The ESP32-S3 only supports 2.4 GHz WiFi.
#define WIFI_SSID "your-hotspot-name"
#define WIFI_PASSWORD "your-hotspot-password"

// From P3: Firebase console -> Project settings -> General -> Web API Key
#define FIREBASE_API_KEY "AIza..."
// From P3: Realtime Database page, the URL at the top (no trailing slash)
#define FIREBASE_DB_URL "https://your-project-default-rtdb.asia-southeast1.firebasedatabase.app"
// A device account created in Firebase console -> Authentication -> Users.
// Needed because the rules say ".write": "auth != null".
#define FIREBASE_USER_EMAIL "esp32@your-project.com"
#define FIREBASE_USER_PASSWORD "a-long-random-password"
