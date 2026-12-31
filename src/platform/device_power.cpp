#include "platform/device_power.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_pm.h>
#include <esp_wifi.h>
#include <sdkconfig.h>

#ifndef ADBLOCK_POWER_CPU_MHZ
#define ADBLOCK_POWER_CPU_MHZ 0
#endif
#ifndef ADBLOCK_POWER_DFS
#define ADBLOCK_POWER_DFS 0
#endif
#ifndef ADBLOCK_POWER_WIFI_MODEM_SLEEP
#define ADBLOCK_POWER_WIFI_MODEM_SLEEP 0
#endif

static_assert(ADBLOCK_POWER_CPU_MHZ == 0 || ADBLOCK_POWER_CPU_MHZ == 160,
              "Power experiment: use the default clock or 160 MHz");
static_assert(ADBLOCK_POWER_DFS == 0 || ADBLOCK_POWER_DFS == 1, "DFS flag must be 0 or 1");
static_assert(ADBLOCK_POWER_WIFI_MODEM_SLEEP == 0 || ADBLOCK_POWER_WIFI_MODEM_SLEEP == 1,
              "Modem sleep flag must be 0 or 1");
static_assert(!ADBLOCK_POWER_DFS || !ADBLOCK_POWER_CPU_MHZ, "Choose DFS or a fixed CPU clock, not both");

namespace platform {

namespace {
bool dfsActive = false;  // written only during setup
const char* sleepName(wifi_ps_type_t mode) {
  switch (mode) {
    case WIFI_PS_NONE: return "off";
    case WIFI_PS_MIN_MODEM: return "minimum";
    case WIFI_PS_MAX_MODEM: return "maximum";
    default: return "unknown";
  }
}
}  // namespace

uint16_t defaultCpuMhz() {
  return ADBLOCK_POWER_CPU_MHZ ? ADBLOCK_POWER_CPU_MHZ : 240;
}

void configureCpuPower(uint16_t mhz) {
#if ADBLOCK_POWER_DFS
#if defined(CONFIG_PM_ENABLE) && CONFIG_PM_ENABLE
  // IDF owns the frequency changes and its driver locks. No automatic light
  // sleep: incoming DNS packets must be serviced without a CPU sleep interval.
  esp_pm_config_t cfg{};
  cfg.max_freq_mhz = 240;
  cfg.min_freq_mhz = 80;
  cfg.light_sleep_enable = false;
  const esp_err_t err = esp_pm_configure(&cfg);
  if (err == ESP_OK) {
    dfsActive = true;
    Serial.println("[power] CPU: DFS 80-240 MHz, light sleep disabled");
    return;
  }
  Serial.printf("[power] DFS unavailable (%s); retaining boot clock\n", esp_err_to_name(err));
#else
  Serial.println("[power] DFS unavailable (SDK CONFIG_PM_ENABLE disabled); retaining boot clock");
#endif
#endif
  // Apply once, before starting Wi-Fi, DNS, TLS or the LCD. Do not manually
  // change clocks in response to traffic or temperature while drivers run.
#if defined(CONFIG_PM_DFS_INIT_AUTO) && CONFIG_PM_DFS_INIT_AUTO
  Serial.println("[power] fixed clock skipped: SDK already manages CPU frequency");
#else
  if (mhz != getCpuFrequencyMhz() && !setCpuFrequencyMhz(mhz))
    Serial.println("[power] fixed clock rejected; retaining boot clock");
#endif
  Serial.printf("[power] CPU: %u MHz (current clock)\n", static_cast<unsigned>(getCpuFrequencyMhz()));
}

void configureStationPower() {
  // Use Arduino's wrapper so its cached policy also survives station restarts.
  // Minimum modem sleep is the only experiment: maximum sleep can miss DTIMs.
  if (!WiFi.setSleep(ADBLOCK_POWER_WIFI_MODEM_SLEEP ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE)) {
    Serial.println("[power] Wi-Fi policy rejected; retrying with modem sleep disabled");
    WiFi.setSleep(WIFI_PS_NONE);
  }
}

void reportStationPower() {
  // Read the driver rather than just the requested Arduino policy. If the
  // policy did not stick, prefer the existing low-latency behaviour.
  const wifi_ps_type_t requested = ADBLOCK_POWER_WIFI_MODEM_SLEEP ? WIFI_PS_MIN_MODEM : WIFI_PS_NONE;
  wifi_ps_type_t actual = WIFI_PS_NONE;
  esp_err_t err = esp_wifi_get_ps(&actual);
  if (err != ESP_OK || actual != requested) {
    Serial.println("[power] Wi-Fi policy not confirmed; disabling modem sleep");
    WiFi.setSleep(WIFI_PS_NONE);
    err = esp_wifi_get_ps(&actual);
  }
  if (err == ESP_OK)
    Serial.printf("[power] Wi-Fi modem sleep: %s\n", sleepName(actual));
  else
    Serial.printf("[power] Wi-Fi modem sleep unknown (%s)\n", esp_err_to_name(err));
}

PowerStatus powerStatus() {
  const unsigned mhz = getCpuFrequencyMhz();
  wifi_ps_type_t mode = WIFI_PS_NONE;
  const bool known = esp_wifi_get_ps(&mode) == ESP_OK;
  const char* profile = "Unknown";
  if (dfsActive)
    profile = "Dynamic frequency scaling";
  else if (known && mode == WIFI_PS_NONE) {
    if (mhz == 240)
      profile = "Performance";
    else if (mhz == 160)
      profile = "Reduced CPU";
  } else if (known && mode == WIFI_PS_MIN_MODEM) {
    if (mhz == 240)
      profile = "Wi-Fi modem sleep";
    else if (mhz == 160)
      profile = "Reduced CPU + Wi-Fi modem sleep";
  }
  return {mhz, known ? sleepName(mode) : "unknown", profile};
}

}  // namespace platform
