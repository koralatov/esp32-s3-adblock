#pragma once

namespace platform {

// Boot-only, opt-in experiments. Production keeps the Arduino CPU configuration
// and disables station modem sleep. Never sleep the whole device: it is a server.
void configureCpuPower();
void configureStationPower();
void reportStationPower();

}  // namespace platform
