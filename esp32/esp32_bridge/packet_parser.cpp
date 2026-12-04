#include "packet_parser.h"

#include <stdio.h>

// Reads one field: the letter `tag`, then an integer. Moves `p` past it.
static bool readField(const char*& p, char tag, bool allowNegative, int& value) {
  if (*p != tag) return false;
  p++;
  bool negative = false;
  if (allowNegative && *p == '-') {
    negative = true;
    p++;
  }
  if (*p < '0' || *p > '9') return false;  // at least one digit
  int v = 0;
  int digits = 0;
  while (*p >= '0' && *p <= '9') {
    v = v * 10 + (*p - '0');
    p++;
    if (++digits > 4) return false;  // no sane value has 5+ digits
  }
  value = negative ? -v : v;
  return true;
}

bool parseSensorPacket(const char* line, SensorPacket& out) {
  if (line == nullptr) return false;
  const char* p = line;
  while (*p == ' ') p++;  // tolerate leading spaces

  SensorPacket pkt;
  if (!readField(p, 'T', true, pkt.temperature)) return false;
  if (!readField(p, 'H', false, pkt.humidity)) return false;
  if (!readField(p, 'S', false, pkt.soil_moisture)) return false;
  if (!readField(p, 'L', false, pkt.led_status)) return false;
  if (*p != 'E') return false;
  p++;
  while (*p == '\r' || *p == '\n' || *p == ' ') p++;
  if (*p != '\0') return false;  // garbage after 'E'

  if (pkt.temperature < -40 || pkt.temperature > 80) return false;
  if (pkt.humidity < 0 || pkt.humidity > 100) return false;
  if (pkt.soil_moisture < 0 || pkt.soil_moisture > 100) return false;
  if (pkt.led_status < 0 || pkt.led_status > 4) return false;

  out = pkt;
  return true;
}

bool isDhtError(const SensorPacket& p) { return p.temperature == 0 && p.humidity == 0; }

size_t buildCommand(int status, char* buf, size_t bufSize) {
  if (status < 0 || status > 4 || buf == nullptr || bufSize < 4) return 0;
  int n = snprintf(buf, bufSize, "C%d\n", status);
  return (n > 0 && (size_t)n < bufSize) ? (size_t)n : 0;
}

bool LineAssembler::push(char c) {
  if (c == '\r') return false;
  if (c == '\n') {
    bool ok = !overflow_ && len_ > 0;
    buf_[len_] = '\0';
    len_ = 0;
    overflow_ = false;
    return ok;
  }
  if (len_ >= kMax - 1) {
    overflow_ = true;  // keep dropping until the next '\n'
    return false;
  }
  buf_[len_++] = c;
  return false;
}
