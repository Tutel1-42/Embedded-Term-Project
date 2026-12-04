// config.h — settings you may want to change. Secrets (WiFi password,
// Firebase account) go in secrets.h, which is NOT committed to git.
#pragma once

// ---- UART link to the STM32 (Interface Contract, gap B2: 115200 only) -------
// ESP32-S3 UART1. Wire: ESP TX (17) -> STM32 RX, ESP RX (18) <- STM32 TX, GND <-> GND.
// Both boards use 3.3 V logic, so no level shifter is needed.
#define STM32_UART_BAUD 115200
#define STM32_UART_RX_PIN 18
#define STM32_UART_TX_PIN 17

// ---- USB Serial Monitor (for debug + typing fake packets) ------------------
#define CONSOLE_BAUD 115200

// ---- Timing ----------------------------------------------------------------
// Upload /current_status at most this often (STM32 sends every 5 s).
#define CURRENT_UPLOAD_INTERVAL_MS 10000UL
// Resend "C<n>\n" every 5 min even if nothing changed (gap C1). The STM32 (P1)
// falls back to its own L after REMOTE_TIMEOUT_MS = 10 min without a C, so this
// must stay below 10 min to keep the LED on the ESP32's 7-day decision.
#define COMMAND_RESEND_MS (5UL * 60UL * 1000UL)
// One history log per hour (gap B3). Set to 60 only for a quick test,
// then delete the extra logs from Firebase — heat-stress hours assume 1 log = 1 h.
#define LOG_INTERVAL_SEC 3600
// Re-download /history_logs this often (it also happens after every log write).
#define HISTORY_REFRESH_MS (60UL * 60UL * 1000UL)
// Simulation mode: generate a fake packet this often ("sim on" in Serial Monitor).
#define SIM_PACKET_INTERVAL_MS 5000UL

// ---- Firebase --------------------------------------------------------------
// Prefix for every path. "" = the real paths (/current_status, /history_logs, ...).
// Use e.g. "dev_p2/" while testing so you don't overwrite the team's data.
#define FB_ROOT ""
// Rolling 7-day window (README 4.4): delete /history_logs entries older than
// 7 days each time the history is downloaded (max 200 per run; if more are
// left, it runs again 15 s later). false = dry run, only print what WOULD go.
#define DELETE_OLD_LOGS true

// ---- Time (decision D4: timestamps are UNIX seconds, keys in Bangkok time) --
#define TZ_BANGKOK "ICT-7"   // POSIX TZ string for UTC+7
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.google.com"
