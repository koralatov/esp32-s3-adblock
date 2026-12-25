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
         (s.timeoutS == 0 || s.timeoutS == 30 || s.timeoutS == 60 || s.timeoutS == 300 || s.timeoutS == 900);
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
  if (!number(enabled, 1, e) || !number(fault, 1, f) || !number(brightness, 100, b) || !number(panel, 4, p) ||
      !number(timeout, 900, t))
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

inline constexpr bool shouldLight(const Settings& s, uint64_t elapsedMs, bool fault) {
  return (s.faultWake && fault) ||
         (s.enabled && (s.timeoutS == 0 || elapsedMs < static_cast<uint32_t>(s.timeoutS) * 1000u));
}

inline constexpr Panel activePanel(const Settings& s, uint64_t elapsedMs, bool fault) {
  if (s.faultWake && fault) return Panel::kHealth;
  if (s.panel == Panel::kRotate) return static_cast<Panel>((elapsedMs / 10000u) % 4u);
  return s.panel;
}

// Full snapshots and SPI writes are unnecessary after the normal timeout unless
// fault wake is enabled. The same settings snapshot is used throughout a tick.
struct Cycle {
  Settings settings;
  uint64_t elapsedMs = 0;
  bool changed = false;
  bool normalLit() const { return shouldLight(settings, elapsedMs, false); }
  bool monitorFault() const {
    return settings.faultWake || (normalLit() && activePanel(settings, elapsedMs, false) == Panel::kHealth);
  }
  bool visible(bool fault) const { return shouldLight(settings, elapsedMs, fault); }
  Panel panel(bool fault) const { return activePanel(settings, elapsedMs, fault); }
};

// Blocklist data rarely changes; other screens refresh at the established rate.
// Panel and fault transitions always bypass the periodic refresh interval.
inline constexpr bool redrawDue(Panel panel, uint64_t sinceDraw, bool changed) {
  return changed || sinceDraw >= (panel == Panel::kBlocklist ? 15000u : 5000u);
}

// ST7735 sleep-out is asynchronous; never send display commands until the
// 120 ms wake interval has elapsed. The driver applies the returned action.
enum class PowerAction : uint8_t { kNone, kSleep, kBeginWake, kFinishWake };
class PanelPower {
 public:
  PowerAction update(uint64_t now, bool visible) {
    if (!visible) {
      if (state_ == State::kAwake || (state_ == State::kWaking && now >= ready_)) {
        state_ = State::kAsleep;
        return PowerAction::kSleep;
      }
    } else if (state_ == State::kAsleep) {
      ready_ = now + 120u;
      state_ = State::kWaking;
      return PowerAction::kBeginWake;
    } else if (state_ == State::kWaking && now >= ready_) {
      state_ = State::kAwake;
      return PowerAction::kFinishWake;
    }
    return PowerAction::kNone;
  }
  bool awake() const { return state_ == State::kAwake; }

 private:
  enum class State : uint8_t { kAwake, kAsleep, kWaking };
  State state_ = State::kAwake;
  uint64_t ready_ = 0;
};

// A sustained hot reading raises a fault; a lower clear threshold avoids flicker.
class TemperatureAlarm {
 public:
  bool update(float celsius) {
    if ((!active_ && celsius > 80.0f) || (active_ && celsius <= 75.0f)) {
      if (++samples_ >= 3) {
        active_ = !active_;
        samples_ = 0;
      }
    } else {
      samples_ = 0;
    }
    return active_;
  }
  void reset() { *this = {}; }

 private:
  uint8_t samples_ = 0;
  bool active_ = false;
};

}  // namespace display
