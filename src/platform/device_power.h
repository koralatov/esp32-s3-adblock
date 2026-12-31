#pragma once

#include <cstdint>

namespace platform {

// CPU settings apply at boot only. Default builds run at 240 MHz with modem
// sleep disabled. Never sleep the whole device: it is a server.
uint16_t defaultCpuMhz();
void configureCpuPower(uint16_t mhz);
struct PowerStatus {
  unsigned cpuMhz;
  const char* wifiSleep;
  const char* profile;
};
PowerStatus powerStatus();
void configureStationPower();
void reportStationPower();

}  // namespace platform
