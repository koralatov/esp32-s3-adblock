#include "platform/pocket_display.h"

#ifdef ADBLOCK_POCKET_DISPLAY
#include <Adafruit_ST7735.h>
#include <Arduino.h>
#include <SPI.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace platform {
namespace {
// Start with the screen off when upgrading from the experimental TFT_eSPI driver.
constexpr const char* kSettingsKey = "lcd_cfg3";
constexpr int8_t kSclk = 10;
constexpr int8_t kMosi = 11;
constexpr int8_t kCs = 12;
constexpr int8_t kDc = 13;
constexpr int8_t kReset = 14;
constexpr uint32_t kSpiHz = 10000000u;
constexpr uint8_t kBacklight = ADBLOCK_LCD_BACKLIGHT_PIN;
Adafruit_ST7735& lcd() {
  static Adafruit_ST7735 screen(&SPI, kCs, kDc, kReset);
  return screen;
}
}  // namespace

void PocketDisplay::load(hal::IKeyValueStore& kv, bool crash) {
  uint32_t word = 0;
  kv.getU32(kSettingsKey, word);
  display::Settings s = display::unpack(word);
  if (crash && (s.enabled || s.faultWake)) {
    // The display is optional: do not retry after a panic or watchdog reset.
    s.enabled = false;
    s.faultWake = false;
    kv.setU32(kSettingsKey, display::pack(s));
    Serial.println("[lcd] disabled after a crash; enable manually to retry");
  }
  word_.store(display::pack(s));
  generation_.fetch_add(1);
}

bool PocketDisplay::save(hal::IKeyValueStore& kv, const display::Settings& settings) {
  if (!display::valid(settings)) return false;
  const uint32_t word = display::pack(settings);
  if (word != word_.load() && !kv.setU32(kSettingsKey, word)) return false;
  word_.store(word);
  generation_.fetch_add(1);  // saving the same values wakes a timed-out display
  return true;
}

void PocketDisplay::light(uint8_t brightness) {
  if (brightness == brightness_) return;
  if (!pwm_ && brightness) pwm_ = ledcAttach(kBacklight, 5000, 8);
  if (pwm_)
    ledcWrite(kBacklight, static_cast<uint32_t>(brightness) * 255u / 100u);
  else
    digitalWrite(kBacklight, brightness ? HIGH : LOW);
  brightness_ = brightness;
}

void PocketDisplay::tick(uint32_t now, const DisplaySnapshot& snapshot) {
  const uint32_t generation = generation_.load();
  const bool changed = !started_ || generation != generationSeen_;
  if (changed) {
    started_ = true;
    generationSeen_ = generation;
    startMs_ = now;
  }
  const display::Settings s = settings();
  const uint32_t elapsed = now - startMs_;
  const bool fault = snapshot.fault != nullptr;
  if (!display::shouldLight(s, elapsed, fault)) {
    light(0);
    lit_ = false;
    return;
  }
  if (initFailed_) return;
  if (!initialised_) {
    // The backlight stays dark while the panel is initialised.
    Serial.println("[lcd] initialising panel");
    if (!SPI.begin(kSclk, -1, kMosi, kCs)) {
      Serial.println("[lcd] SPI start failed; screen disabled until restart");
      initFailed_ = true;
      return;
    }
    lcd().initR(INITR_MINI160x80_PLUGIN);  // 26-column offset, inverted panel
    Serial.println("[lcd] ST7735 initialised");
    lcd().setSPISpeed(kSpiHz);
    lcd().setRotation(1);
    lcd().fillScreen(ST77XX_BLACK);
    lcd().setTextWrap(false);
    lcd().setTextSize(1);
    initialised_ = true;
    Serial.println("[lcd] panel initialised");
  }
  if (!lit_ || changed || now - lastDraw_ >= 5000u) {
    render(snapshot, display::activePanel(s, elapsed, fault));
    lastDraw_ = now;
  }
  light(s.brightness);
  if (!lit_) Serial.printf("[lcd] backlight requested at %u%%\n", static_cast<unsigned>(s.brightness));
  lit_ = true;
}

void PocketDisplay::render(const DisplaySnapshot& s, display::Panel panel) {
  char row[4][32] = {};
  uint16_t colour[4] = {ST77XX_CYAN, ST77XX_WHITE, ST77XX_WHITE, ST77XX_WHITE};
  switch (panel) {
    case display::Panel::kStatus:
      snprintf(row[0], sizeof(row[0]), "%.26s", s.hostname);
      snprintf(row[1], sizeof(row[1]), "%s", s.wifi ? s.ip : "Wi-Fi disconnected");
      snprintf(row[2], sizeof(row[2]), "%s", s.blocking ? "BLOCKING" : "PAUSED");
      colour[2] = s.blocking ? ST77XX_GREEN : ST77XX_YELLOW;
      if (s.wifi)
        snprintf(row[3], sizeof(row[3]), "%ld dBm | %s", static_cast<long>(s.rssi),
                 s.plainFallback ? "plain DNS" : "encrypted mode");
      break;
    case display::Panel::kStats: {
      snprintf(row[0], sizeof(row[0]), "DNS STATISTICS");
      const double pct = s.queries ? 100.0 * s.blocked / s.queries : 0;
      snprintf(row[1], sizeof(row[1]), "%.1f%% blocked", pct);
      colour[1] = ST77XX_GREEN;
      snprintf(row[2], sizeof(row[2]), "%lu queries", static_cast<unsigned long>(s.queries));
      snprintf(row[3], sizeof(row[3]), "%lu blocked", static_cast<unsigned long>(s.blocked));
      break;
    }
    case display::Panel::kHealth:
      snprintf(row[0], sizeof(row[0]), "DEVICE STATUS");
      snprintf(row[1], sizeof(row[1]), "%s", s.fault ? s.fault : "Running");
      colour[1] = s.fault ? ST77XX_RED : ST77XX_GREEN;
      if (std::isfinite(s.temperature))
        snprintf(row[2], sizeof(row[2]), "Temp: %.1f C", s.temperature);
      else
        snprintf(row[2], sizeof(row[2]), "Temp: unavailable");
      snprintf(row[3], sizeof(row[3]), "Up %lud %luh %lum", static_cast<unsigned long>(s.uptimeS / 86400u),
               static_cast<unsigned long>((s.uptimeS / 3600u) % 24u),
               static_cast<unsigned long>((s.uptimeS / 60u) % 60u));
      break;
    case display::Panel::kBlocklist:
      snprintf(row[0], sizeof(row[0]), "BLOCKLIST");
      snprintf(row[1], sizeof(row[1]), "%lu domains", static_cast<unsigned long>(s.entries));
      colour[1] = s.entries ? ST77XX_GREEN : ST77XX_YELLOW;
      snprintf(row[2], sizeof(row[2]), "%s", s.listOk ? "Update OK" : "Update not ready");
      if (s.lastSuccessDate)
        snprintf(row[3], sizeof(row[3]), "Last: %04lu-%02lu-%02lu",
                 static_cast<unsigned long>(s.lastSuccessDate / 10000u),
                 static_cast<unsigned long>((s.lastSuccessDate / 100u) % 100u),
                 static_cast<unsigned long>(s.lastSuccessDate % 100u));
      else
        snprintf(row[3], sizeof(row[3]), "No successful update");
      break;
    case display::Panel::kRotate: return;  // resolved by activePanel()
  }
  for (int i = 0; i < 4; ++i) {
    row[i][26] = '\0';
    if (!strcmp(lines_[i], row[i]) && colours_[i] == colour[i]) continue;
    lcd().fillRect(0, i * 20, 160, 20, ST77XX_BLACK);
    lcd().setTextColor(colour[i], ST77XX_BLACK);
    lcd().setCursor(2, i * 20 + 5);
    lcd().print(row[i]);
    snprintf(lines_[i], sizeof(lines_[i]), "%s", row[i]);
    colours_[i] = colour[i];
  }
}

}  // namespace platform
#endif
