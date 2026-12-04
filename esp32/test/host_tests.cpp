// host_tests.cpp — runs on your PC (not the ESP32).
//  1) Unit tests for the UART packet parser.
//  2) Parity test: the C++ analyzer must give exactly the same answers as
//     P3's plantAnalyzer.ts on every case in parity_cases.txt.
//
// Build & run from the repo root (see esp32/README.md):
//   g++ -std=c++17 -Wall -Iesp32/esp32_bridge esp32/test/host_tests.cpp esp32/esp32_bridge/packet_parser.cpp esp32/esp32_bridge/plant_analyzer.cpp -o esp32/test/host_tests
//   ./esp32/test/host_tests esp32/test/parity_cases.txt
#include <stdio.h>
#include <string.h>

#include <fstream>
#include <sstream>
#include <string>

#include "packet_parser.h"
#include "plant_analyzer.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                              \
  do {                                                           \
    checks++;                                                    \
    if (!(cond)) {                                               \
      failures++;                                                \
      printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);     \
    }                                                            \
  } while (0)

// ---------------------------------------------------------------------------
static void testParser() {
  SensorPacket p{};
  CHECK(parseSensorPacket("T31H65S48L0E", p));
  CHECK(p.temperature == 31 && p.humidity == 65 && p.soil_moisture == 48 && p.led_status == 0);

  CHECK(parseSensorPacket("T35H40S25L3E\r\n", p));  // \r\n from README 6.1
  CHECK(p.temperature == 35 && p.led_status == 3);
  CHECK(parseSensorPacket("T35H40S25L3E\n", p));    // \n from README 8
  CHECK(parseSensorPacket("T-5H40S0L1E", p));       // negative temperature
  CHECK(p.temperature == -5 && p.soil_moisture == 0);

  // P1's STM32 sends T0H0 when the DHT11 read fails (soil is still valid)
  CHECK(parseSensorPacket("T0H0S62L0E\r\n", p));
  CHECK(isDhtError(p) && p.soil_moisture == 62);
  CHECK(parseSensorPacket("T25H66S65L0E\r\n", p));
  CHECK(!isDhtError(p));
  CHECK(parseSensorPacket("T0H45S50L0E", p));       // 0 C with real humidity is not an error
  CHECK(!isDhtError(p));
  CHECK(parseSensorPacket("T0H100S100L4E", p));     // limits

  SensorPacket keep{1, 2, 3, 4};
  const char* bad[] = {
      "",                 // empty
      "T31H65S48L0",      // no E
      "T31H65S48E",       // missing L
      "H65T31S48L0E",     // wrong order
      "T31H65S48L5E",     // led out of range
      "T31H101S48L0E",    // humidity > 100
      "T31H65S-1L0E",     // negative soil
      "T99H65S48L0E",     // temp > 80
      "T31H65S48L0EX",    // garbage after E
      "T3xH65S48L0E",     // not a number
      "TH65S48L0E",       // no digits
      "T123456H1S1L0E",   // too many digits
      "Soil_ADC=1234, Temperature=31 C",  // P1's current debug print
  };
  for (const char* line : bad) {
    bool ok = parseSensorPacket(line, keep);
    if (ok) printf("  parser wrongly accepted: \"%s\"\n", line);
    CHECK(!ok);
  }
  CHECK(keep.temperature == 1);  // untouched on failure

  char buf[8];
  CHECK(buildCommand(2, buf, sizeof(buf)) == 3 && strcmp(buf, "C2\n") == 0);
  CHECK(buildCommand(5, buf, sizeof(buf)) == 0);
  CHECK(buildCommand(-1, buf, sizeof(buf)) == 0);

  // LineAssembler: bytes arrive one by one from the UART
  LineAssembler la;
  const char* stream = "T31H65S48L0E\r\nT32H60S47L0E\n\n";
  int lines = 0;
  for (const char* c = stream; *c; c++) {
    if (la.push(*c)) {
      lines++;
      CHECK(parseSensorPacket(la.line(), p));
    }
  }
  CHECK(lines == 2);  // empty line is skipped

  // A line longer than the buffer is dropped, the next one still works
  std::string longLine(200, 'X');
  for (char c : longLine) la.push(c);
  CHECK(!la.push('\n'));
  bool got = false;
  for (const char* c = "T30H60S50L0E\n"; *c; c++) got = la.push(*c) || got;
  CHECK(got && strcmp(la.line(), "T30H60S50L0E") == 0);

  // round1 must match JS Math.round(x*10)/10
  CHECK(plant::round1(2.25) == 2.3);
  CHECK(plant::round1(-0.25) == -0.2);  // JS: Math.round(-2.5) = -2
}

// ---------------------------------------------------------------------------
static void testParity(const char* path) {
  std::ifstream in(path);
  if (!in) {
    printf("FAIL cannot open %s (generate it first, see README)\n", path);
    failures++;
    return;
  }
  std::string word, name;
  int cases = 0, mismatched = 0;
  while (in >> word) {
    if (word != "CASE") continue;
    in >> name;
    plant::Current cur{};
    long long now = 0;
    int prev = -1;
    in >> word >> cur.temperature >> cur.humidity >> cur.soil_moisture >> now >> prev;
    size_t n = 0;
    in >> word >> n;
    std::vector<plant::HistoryLog> logs(n);
    for (auto& l : logs) {
      long long ts;
      in >> l.temp >> l.hum >> l.soil >> ts;
      l.timestamp = ts;
    }
    double rate7d, rateRecent;
    int heat, wet, water, shade, over, led, count;
    in >> word >> rate7d >> rateRecent >> heat >> wet >> water >> shade >> over >> led >> count;

    plant::Result r = plant::analyzePlant(cur, logs, now, prev);
    bool same = r.soil_drying_rate_per_day == rate7d && r.recent_drying_rate_per_day == rateRecent &&
                r.heat_stress_hours_7d == heat && r.overwatered_streak_hours == wet &&
                r.recommend_water == (water != 0) && r.recommend_shade == (shade != 0) &&
                r.overwatered == (over != 0) && r.led_status == led && r.logCount == count;
    cases++;
    checks++;
    if (!same) {
      mismatched++;
      failures++;
      printf("MISMATCH %s\n  TS : rate7d=%g recent=%g heat=%d wet=%d water=%d shade=%d over=%d led=%d n=%d\n"
             "  C++: rate7d=%g recent=%g heat=%d wet=%d water=%d shade=%d over=%d led=%d n=%d\n",
             name.c_str(), rate7d, rateRecent, heat, wet, water, shade, over, led, count,
             r.soil_drying_rate_per_day, r.recent_drying_rate_per_day, r.heat_stress_hours_7d,
             r.overwatered_streak_hours, r.recommend_water, r.recommend_shade, r.overwatered,
             r.led_status, r.logCount);
    }
    if (name == "mock_data")
      printf("mock_data -> led=%d (%s)\n", r.led_status, r.reasons.c_str());
  }
  printf("parity: %d cases, %d mismatched\n", cases, mismatched);
  if (cases == 0) failures++;
}

int main(int argc, char** argv) {
  testParser();
  testParity(argc > 1 ? argv[1] : "esp32/test/parity_cases.txt");
  printf("%s: %d checks, %d failures\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
