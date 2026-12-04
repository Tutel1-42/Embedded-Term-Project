#include "plant_analyzer.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>

namespace plant {

double round1(double x) {
  // JS Math.round rounds .5 towards +infinity: Math.round(-2.5) == -2.
  // C's round() would give -3, so use floor(x + 0.5) instead.
  return floor(x * 10 + 0.5) / 10;
}

std::vector<HistoryLog> filterLast7Days(const std::vector<HistoryLog>& logs, int64_t nowSec) {
  const int64_t from = nowSec - WINDOW_SECONDS;
  std::vector<HistoryLog> kept;
  kept.reserve(logs.size());
  for (const HistoryLog& l : logs) {
    if (l.timestamp >= from && l.timestamp <= nowSec) kept.push_back(l);
  }
  // stable_sort = same order as JS Array.sort for equal timestamps
  std::stable_sort(kept.begin(), kept.end(),
                   [](const HistoryLog& a, const HistoryLog& b) { return a.timestamp < b.timestamp; });
  return kept;
}

double dryingRatePerDay(const std::vector<HistoryLog>& logs, int64_t fromSec) {
  double totalDrop = 0;
  double totalHours = 0;
  for (size_t i = 1; i < logs.size(); i++) {
    const HistoryLog& a = logs[i - 1];
    const HistoryLog& b = logs[i];
    if (a.timestamp < fromSec) continue;
    const double hours = (double)(b.timestamp - a.timestamp) / 3600;
    if (hours <= 0 || hours > MAX_GAP_HOURS) continue;  // offline gap
    if (b.soil - a.soil > WATERING_JUMP) continue;      // someone watered
    totalDrop += a.soil - b.soil;
    totalHours += hours;
  }
  if (totalHours == 0) return 0;
  return round1((totalDrop / totalHours) * 24);
}

int heatStressHours(const std::vector<HistoryLog>& logs) {
  int count = 0;
  for (const HistoryLog& l : logs)
    if (l.temp > HEAT_STRESS_TEMP) count++;
  return count * LOG_INTERVAL_HOURS;
}

int overwateredStreakHours(const std::vector<HistoryLog>& logs) {
  int streak = 0;
  for (int i = (int)logs.size() - 1; i >= 0; i--) {
    if (logs[i].soil <= SOIL_OVERWATERED) break;
    if (i < (int)logs.size() - 1) {
      const double gapH = (double)(logs[i + 1].timestamp - logs[i].timestamp) / 3600;
      if (gapH > MAX_GAP_HOURS) break;
    }
    streak++;
  }
  return streak * LOG_INTERVAL_HOURS;
}

int pickLed(bool needWater, bool needShade, bool overwatered) {
  if (needWater && needShade) return CRITICAL;
  if (needWater) return WATER;
  if (needShade) return SHADE;
  if (overwatered) return OVERWATERED;
  return NORMAL;
}

static void addReason(std::string& reasons, const char* fmt, double a, double b = 0, double c = 0) {
  char buf[96];
  snprintf(buf, sizeof(buf), fmt, a, b, c);
  if (!reasons.empty()) reasons += "; ";
  reasons += buf;
}

Result analyzePlant(const Current& current, const std::vector<HistoryLog>& historyLogs,
                    int64_t nowSec, int prevLed) {
  const std::vector<HistoryLog> logs = filterLast7Days(historyLogs, nowSec);
  Result r;
  r.logCount = (int)logs.size();
  r.soil_drying_rate_per_day = dryingRatePerDay(logs, nowSec - WINDOW_SECONDS);
  r.recent_drying_rate_per_day = dryingRatePerDay(logs, nowSec - RECENT_WINDOW_HOURS * 3600);
  r.heat_stress_hours_7d = heatStressHours(logs);
  r.overwatered_streak_hours = overwateredStreakHours(logs);

  const double temp = current.temperature;
  const double hum = current.humidity;
  const double soil = current.soil_moisture;
  const double rate7d = r.soil_drying_rate_per_day;
  const double rateRecent = r.recent_drying_rate_per_day;

  const bool fastDrying = rate7d > 0 && rateRecent > FAST_DRY_FACTOR * rate7d;
  // Hysteresis: what was the LED last time? (NO_PREV_LED matches none of these)
  const bool wasWater = prevLed == WATER || prevLed == CRITICAL;
  const bool wasShade = prevLed == SHADE || prevLed == CRITICAL;
  const bool wasOverwatered = prevLed == OVERWATERED;

  // --- Watering ---
  bool needWater = false;
  if (soil < SOIL_DRY) {
    needWater = true;
    addReason(r.reasons, "soil %.1f%% < %.0f%%", soil, SOIL_DRY);
  } else if (soil <= SOIL_FAST_DRY_MAX && fastDrying) {
    needWater = true;
    addReason(r.reasons, "fast drying: %.1f%%/day vs 7-day %.1f%%/day at soil %.1f%%",
              rateRecent, rate7d, soil);
  } else if (wasWater && soil < HYSTERESIS_SOIL_WATER_EXIT) {
    needWater = true;
    addReason(r.reasons, "hysteresis: soil %.1f%% still < %.0f%%", soil, HYSTERESIS_SOIL_WATER_EXIT);
  } else if (wasWater && fastDrying && soil < HYSTERESIS_SOIL_FAST_DRY_EXIT) {
    needWater = true;
    addReason(r.reasons, "hysteresis: fast drying, soil %.1f%% still < %.0f%%", soil,
              HYSTERESIS_SOIL_FAST_DRY_EXIT);
  }

  // --- Overwatered ---
  bool overwatered = false;
  if (soil > SOIL_OVERWATERED && r.overwatered_streak_hours >= OVERWATERED_HOURS) {
    overwatered = true;
    addReason(r.reasons, "soil > %.0f%% for %.0f h", SOIL_OVERWATERED, r.overwatered_streak_hours);
  } else if (wasOverwatered && soil > HYSTERESIS_SOIL_OVERWATERED_EXIT &&
             r.overwatered_streak_hours >= OVERWATERED_HOURS) {
    overwatered = true;
    addReason(r.reasons, "hysteresis: soil %.1f%% still > %.0f%% (%.0f h streak)", soil,
              HYSTERESIS_SOIL_OVERWATERED_EXIT, r.overwatered_streak_hours);
  }

  // --- Shade / heat ---
  bool needShade = false;
  if (temp > TEMP_HOT) {
    needShade = true;
    addReason(r.reasons, "temp %.1fC > %.0fC", temp, TEMP_HOT);
  } else if (temp > TEMP_HOT_DRY_AIR && hum < HUM_DRY_AIR) {
    needShade = true;
    addReason(r.reasons, "temp %.1fC with dry air %.1f%%RH", temp, hum);
  } else if (temp > TEMP_WARM_MIN && r.heat_stress_hours_7d > HEAT_STRESS_LIMIT_HOURS) {
    needShade = true;
    addReason(r.reasons, "warm %.1fC and %.0f h heat stress in 7 days", temp, r.heat_stress_hours_7d);
  } else if (wasShade && temp >= HYSTERESIS_EXIT_TEMP) {
    needShade = true;
    addReason(r.reasons, "hysteresis: still %.1fC (exit below %.0fC)", temp, HYSTERESIS_EXIT_TEMP);
  }

  r.recommend_water = needWater;
  r.recommend_shade = needShade;
  r.overwatered = overwatered;
  r.led_status = pickLed(needWater, needShade, overwatered);
  if (r.led_status == NORMAL) addReason(r.reasons, "all values in range", 0);
  return r;
}

}  // namespace plant
