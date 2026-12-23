#pragma once
// Device-local LCD settings. A single versioned NVS word avoids partial writes.
#include <cstdint>

namespace display {

enum class Panel : uint8_t { kStatus, kStats, kHealth, kBlocklist, kRotate };

struct Settings {
  bool enabled = false;
  bool faultWake = false;
  uint8_t brightness = 30;
  Panel panel = Panel::kStatus;
  uint16_t timeoutS = 60;  // zero = stay lit
};

inline constexpr uint32_t kMagic = 0xa5000000u;
inline constexpr bool valid(const Settings& s) {
  return s.brightness >= 1 && s.brightness <= 100 && static_cast<uint8_t>(s.panel) <= 4 &&
         (s.timeoutS == 0 || s.timeoutS == 30 || s.timeoutS == 60 || s.timeoutS == 300 ||
          s.timeoutS == 900);
}

inline constexpr uint32_t pack(const Settings& s) {
  return kMagic | static_cast<uint32_t>(s.enabled) | (static_cast<uint32_t>(s.faultWake) << 1) |
         (static_cast<uint32_t>(s.brightness) << 2) | (static_cast<uint32_t>(s.panel) << 9) |
         (static_cast<uint32_t>(s.timeoutS) << 12);
}

inline Settings unpack(uint32_t word) {
  if ((word & 0xffc00000u) != kMagic) return {};
  Settings s;
  s.enabled = (word & 1u) != 0;
  s.faultWake = (word & 2u) != 0;
  s.brightness = static_cast<uint8_t>((word >> 2) & 127u);
  s.panel = static_cast<Panel>((word >> 9) & 7u);
  s.timeoutS = static_cast<uint16_t>((word >> 12) & 1023u);
  return valid(s) ? s : Settings{};
}

// Strict decimal parsing, with a small bound before multiplication.
inline bool number(const char* text, uint32_t limit, uint32_t& out) {
  if (!text || !*text) return false;
  uint32_t n = 0;
  for (; *text; ++text) {
    if (*text < '0' || *text > '9') return false;
    const uint32_t digit = static_cast<uint32_t>(*text - '0');
    if (digit > limit || n > (limit - digit) / 10u) return false;
    n = n * 10u + digit;
  }
  out = n;
  return true;
}

inline bool parse(const char* enabled, const char* fault, const char* brightness, const char* panel,
                  const char* timeout, Settings& out) {
  uint32_t e = 0, f = 0, b = 0, p = 0, t = 0;
  if (!number(enabled, 1, e) || !number(fault, 1, f) || !number(brightness, 100, b) ||
      !number(panel, 4, p) || !number(timeout, 900, t))
    return false;
  Settings s;
  s.enabled = e != 0;
  s.faultWake = f != 0;
  s.brightness = static_cast<uint8_t>(b);
  s.panel = static_cast<Panel>(p);
  s.timeoutS = static_cast<uint16_t>(t);
  if (!valid(s)) return false;
  out = s;
  return true;
}

inline constexpr bool shouldLight(const Settings& s, uint32_t elapsedMs, bool fault) {
  return (s.faultWake && fault) ||
         (s.enabled && (s.timeoutS == 0 || elapsedMs < static_cast<uint32_t>(s.timeoutS) * 1000u));
}

inline constexpr Panel activePanel(const Settings& s, uint32_t elapsedMs, bool fault) {
  if (s.faultWake && fault) return Panel::kHealth;
  if (s.panel == Panel::kRotate) return static_cast<Panel>((elapsedMs / 10000u) % 4u);
  return s.panel;
}

}  // namespace display
