// plant_analyzer.h — C++ port of analyzer/plantAnalyzer.ts (P3's reference).
//
// Decision D1: the ESP32 computes the 7-day trend and the final LED status.
// Every function here mirrors the TypeScript function with the same name, so
// you can read both files side by side. If a threshold changes, update
// docs/integration-decisions.md (D5), plantAnalyzer.ts and this file together,
// then run the parity test in esp32/test/.
//
// Pure C++ (no Arduino.h) so it compiles on the ESP32 and on a PC.
// Only the fields the ESP32 needs are ported; min/max/avg and the Thai
// message belong to the web (decision D3).
#pragma once

#include <stdint.h>

#include <string>
#include <vector>

namespace plant {

// --- Thresholds (= THRESHOLDS in plantAnalyzer.ts = table D5) ---------------
constexpr double SOIL_DRY = 35;
constexpr double SOIL_FAST_DRY_MIN = 35;
constexpr double SOIL_FAST_DRY_MAX = 42;
constexpr double FAST_DRY_FACTOR = 1.5;
constexpr int64_t RECENT_WINDOW_HOURS = 48;
constexpr double SOIL_OVERWATERED = 80;
constexpr int OVERWATERED_HOURS = 0;  // 48 h rule turned off for now (was 48); keep equal to plantAnalyzer.ts
constexpr double WATERING_JUMP = 10;
constexpr double MAX_GAP_HOURS = 3;
constexpr double TEMP_HOT = 34;
constexpr double TEMP_HOT_DRY_AIR = 32;
constexpr double HUM_DRY_AIR = 40;
constexpr double TEMP_WARM_MIN = 32;
constexpr double HEAT_STRESS_TEMP = 33;
constexpr int HEAT_STRESS_LIMIT_HOURS = 12;
constexpr double HYSTERESIS_EXIT_TEMP = 32;              // stay shading until temp < 32 C
constexpr double HYSTERESIS_SOIL_WATER_EXIT = 38;        // stay watering (dry) until soil >= 38 %
constexpr double HYSTERESIS_SOIL_FAST_DRY_EXIT = 45;     // stay watering (fast drying) until soil >= 45 %
constexpr double HYSTERESIS_SOIL_OVERWATERED_EXIT = 77;  // stay overwatered until soil <= 77 %
constexpr int LOG_INTERVAL_HOURS = 1;
constexpr int64_t WINDOW_SECONDS = 7LL * 24 * 3600;

// --- LED codes (decision D2) -----------------------------------------------
enum Led : int { NORMAL = 0, WATER = 1, SHADE = 2, CRITICAL = 3, OVERWATERED = 4 };
constexpr int NO_PREV_LED = -1;  // = "prevLed is undefined" in TS

struct HistoryLog {
  double temp;
  double hum;
  double soil;
  int64_t timestamp;  // UNIX seconds
};

struct Current {
  double temperature;
  double humidity;
  double soil_moisture;
};

struct Result {
  int logCount = 0;
  double soil_drying_rate_per_day = 0;    // -> /weekly_summary
  double recent_drying_rate_per_day = 0;
  int heat_stress_hours_7d = 0;           // -> /weekly_summary
  int overwatered_streak_hours = 0;
  bool recommend_water = false;           // -> /current_status
  bool recommend_shade = false;           // -> /current_status
  bool overwatered = false;
  int led_status = NORMAL;                // -> /current_status and "C<n>\n"
  std::string reasons;                    // English, for the Serial Monitor
};

// Step 1: keep logs with now-7d <= timestamp <= now, sorted by time.
std::vector<HistoryLog> filterLast7Days(const std::vector<HistoryLog>& logs, int64_t nowSec);
// Step 3: % per day, ignoring waterings and offline gaps. `logs` must be sorted.
double dryingRatePerDay(const std::vector<HistoryLog>& logs, int64_t fromSec);
// Step 4: number of logs above 33 C (x 1 h).
int heatStressHours(const std::vector<HistoryLog>& logs);
// Step 5: hours the soil has been > 80 % in a row, counting back from the newest log.
int overwateredStreakHours(const std::vector<HistoryLog>& logs);
// Step 6: priority from D2.
int pickLed(bool needWater, bool needShade, bool overwatered);

// Main entry point. `logs` may be unsorted and may contain old entries.
// prevLed: last LED code, or NO_PREV_LED. Enables heat and soil hysteresis.
Result analyzePlant(const Current& current, const std::vector<HistoryLog>& logs,
                    int64_t nowSec, int prevLed = NO_PREV_LED);

// Same rounding as JS Math.round(x * 10) / 10 (halves go up, also for negatives).
double round1(double x);

}  // namespace plant
