#pragma once

#ifdef ADBLOCK_POCKET_DISPLAY
#include <atomic>

#include "display/settings.h"
#include "hal/kv_store.h"

namespace platform {

struct DisplaySnapshot {
  char hostname[32] = "";
  char ip[16] = "";
  const char* fault = nullptr;  // static text, no client data
  uint32_t uptimeS = 0;
  uint32_t queries = 0;
  uint32_t blocked = 0;
  uint32_t entries = 0;
  uint32_t lastSuccessDate = 0;
  int32_t rssi = 0;
  float temperature = 0;
  bool wifi = false;
  bool blocking = false;
  bool plainFallback = false;
  bool listOk = false;
};

class PocketDisplay {
 public:
  void load(hal::IKeyValueStore& kv, bool crash);
  display::Settings settings() const { return display::unpack(word_.load()); }
  bool save(hal::IKeyValueStore& kv, const display::Settings& settings);
  // Only the maintenance task calls tick; the web task publishes settings atomically.
  // Capture a coherent settings revision before sampling. A concurrent save
  // simply waits until the next maintenance tick.
  bool prepare(uint64_t now, display::Cycle& cycle);
  bool needsSnapshot(uint64_t now, const display::Cycle& cycle, const char* fault) const;
  void tick(uint64_t now, const display::Cycle& cycle, const DisplaySnapshot& snapshot);

 private:
  std::atomic<uint32_t> word_{display::pack(display::Settings{})};
  std::atomic<uint32_t> generation_{0};  // even = stable, odd = publishing
  uint32_t generationSeen_ = 0;
  uint64_t startMs_ = 0;
  uint64_t lastDraw_ = 0;
  display::PanelPower power_;
  display::Panel lastPanel_ = display::Panel::kStatus;
  const char* lastFault_ = nullptr;
  bool started_ = false;
  bool initialised_ = false;
  bool initFailed_ = false;
  bool lit_ = false;
  bool pwm_ = false;
  uint8_t brightness_ = 0;
  char lines_[4][32] = {};
  uint16_t colours_[4] = {};
  void light(uint8_t brightness);
  void publish(uint32_t word);
  void render(const DisplaySnapshot& snapshot, display::Panel panel, bool force);
};

}  // namespace platform
#endif
