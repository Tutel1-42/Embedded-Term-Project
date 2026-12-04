// packet_parser.h — UART protocol between STM32 (P1) and ESP32-S3 (P2)
//
// STM32 -> ESP32 : "T<temp>H<hum>S<soil>L<led>E\n"   e.g. "T31H65S48L0E\n"
// ESP32 -> STM32 : "C<status>\n"                       e.g. "C2\n"
//
// Pure C++ (no Arduino.h) so the same file compiles on the ESP32 and in the
// host unit tests (esp32/test/).
#pragma once

#include <stddef.h>

struct SensorPacket {
  int temperature;    // C
  int humidity;       // % RH
  int soil_moisture;  // %
  int led_status;     // 0..4, the STM32's own local decision
};

// Parses one line (without or with the trailing "\r\n").
// Returns true and fills `out` only if the whole line is valid:
//   - fields in the exact order T, H, S, L, then E
//   - every field is an integer (T may be negative)
//   - values are in range: T -40..80, H 0..100, S 0..100, L 0..4
//   - nothing except \r, \n or spaces after the 'E'
// On failure `out` is left untouched.
bool parseSensorPacket(const char* line, SensorPacket& out);

// The STM32 (P1) sends T0 and H0 when its DHT11 read fails (checksum or
// timeout). A real DHT11 never reports 0 % RH (its range is 20-90 %), so
// T == 0 && H == 0 means "no temperature/humidity this time". Soil is still valid.
bool isDhtError(const SensorPacket& p);

// Builds "C<status>\n" into buf. Returns the number of chars written (0 on error).
size_t buildCommand(int status, char* buf, size_t bufSize);

// Collects bytes from a serial port into complete lines.
// Call push() for every byte read; when it returns true, line() holds one
// complete line ('\r' is dropped, '\n' ends the line). Lines longer than the
// buffer are thrown away (protects against noise on the wire).
class LineAssembler {
 public:
  bool push(char c);
  const char* line() const { return buf_; }

 private:
  static const size_t kMax = 64;
  char buf_[kMax];
  size_t len_ = 0;
  bool overflow_ = false;
};
