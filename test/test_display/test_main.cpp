#include <unity.h>

#include "display/settings.h"

void setUp() {}
void tearDown() {}

static void test_default_off_and_pack_roundtrip() {
  display::Settings s;
  TEST_ASSERT_FALSE(s.enabled);
  TEST_ASSERT_FALSE(s.faultWake);
  TEST_ASSERT_FALSE(display::shouldLight(s, 0, false));
  TEST_ASSERT_FALSE(display::shouldLight(s, 0, true));
  TEST_ASSERT_TRUE(display::valid(s));
  TEST_ASSERT_FALSE(display::unpack(0xffffffffu).enabled);
  TEST_ASSERT_TRUE(display::parse("1", "1", "75", "4", "300", s));
  const auto round = display::unpack(display::pack(s));
  TEST_ASSERT_TRUE(round.enabled);
  TEST_ASSERT_TRUE(round.faultWake);
  TEST_ASSERT_EQUAL_UINT8(75, round.brightness);
  TEST_ASSERT_EQUAL_UINT8(4, static_cast<uint8_t>(round.panel));
  TEST_ASSERT_EQUAL_UINT16(300, round.timeoutS);
}

static void test_rejects_invalid_settings_without_mutating() {
  display::Settings s;
  TEST_ASSERT_FALSE(display::parse("2", "0", "30", "0", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "0", "1", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "101", "1", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "30", "5", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "30", "0", "31", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "-5", "0", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "1x", "0", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", "42949672960", "0", "60", s));
  TEST_ASSERT_FALSE(display::parse("1", "1", nullptr, "0", "60", s));
  TEST_ASSERT_FALSE(s.enabled);
  TEST_ASSERT_EQUAL_UINT8(30, s.brightness);
}

static void test_timeout_rotation_and_fault_wake() {
  display::Settings s;
  TEST_ASSERT_TRUE(display::parse("1", "0", "30", "4", "30", s));
  TEST_ASSERT_TRUE(display::shouldLight(s, 29999, false));
  TEST_ASSERT_FALSE(display::shouldLight(s, 30000, false));
  TEST_ASSERT_FALSE(display::shouldLight(s, 30000, true));
  TEST_ASSERT_FALSE(display::shouldLight(s, 0x100000001ull, false));
  TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(display::activePanel(s, 0, false)));
  TEST_ASSERT_EQUAL_UINT8(1, static_cast<uint8_t>(display::activePanel(s, 10000, false)));
  TEST_ASSERT_EQUAL_UINT8(3, static_cast<uint8_t>(display::activePanel(s, 30000, false)));
  TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(display::activePanel(s, 40000, false)));
  s.faultWake = true;
  TEST_ASSERT_TRUE(display::shouldLight(s, 30000, true));
  TEST_ASSERT_EQUAL_UINT8(2, static_cast<uint8_t>(display::activePanel(s, 30000, true)));
  s.enabled = false;
  TEST_ASSERT_TRUE(display::shouldLight(s, 30000, true));
  TEST_ASSERT_FALSE(display::shouldLight(s, 30000, false));
  s.enabled = true;
  s.timeoutS = 0;
  TEST_ASSERT_TRUE(display::shouldLight(s, 0xffffffffu, false));
}

static void test_sleep_wake_and_cancel() {
  using A = display::PowerAction;
  display::PanelPower power;
  TEST_ASSERT_TRUE(power.awake());
  TEST_ASSERT_TRUE(power.update(1000, false) == A::kSleep);
  TEST_ASSERT_FALSE(power.awake());
  TEST_ASSERT_TRUE(power.update(2000, false) == A::kNone);
  TEST_ASSERT_TRUE(power.update(3000, true) == A::kBeginWake);
  TEST_ASSERT_TRUE(power.update(3119, true) == A::kNone);
  TEST_ASSERT_FALSE(power.awake());
  TEST_ASSERT_TRUE(power.update(3120, true) == A::kFinishWake);
  TEST_ASSERT_TRUE(power.awake());
  TEST_ASSERT_TRUE(power.update(4000, false) == A::kSleep);
  TEST_ASSERT_TRUE(power.update(5000, true) == A::kBeginWake);
  // A transient fault can clear while the controller is waking.
  TEST_ASSERT_TRUE(power.update(5010, false) == A::kNone);
  TEST_ASSERT_TRUE(power.update(5120, false) == A::kSleep);
  TEST_ASSERT_TRUE(power.update(6000, false) == A::kNone);
}

static void test_fault_recovery_and_sampling() {
  display::Cycle cycle;
  cycle.settings.enabled = true;
  cycle.settings.faultWake = true;
  cycle.settings.panel = display::Panel::kBlocklist;
  TEST_ASSERT_TRUE(cycle.visible(false));
  TEST_ASSERT_TRUE(cycle.monitorFault());
  TEST_ASSERT_TRUE(cycle.panel(true) == display::Panel::kHealth);
  TEST_ASSERT_TRUE(cycle.panel(false) == display::Panel::kBlocklist);
  TEST_ASSERT_TRUE(display::redrawDue(cycle.panel(false), 0, true));
  TEST_ASSERT_FALSE(display::redrawDue(cycle.panel(false), 14999, false));
  TEST_ASSERT_TRUE(display::redrawDue(cycle.panel(false), 15000, false));
  cycle.elapsedMs = 60000;
  TEST_ASSERT_FALSE(cycle.normalLit());
  TEST_ASSERT_TRUE(cycle.monitorFault());
  TEST_ASSERT_TRUE(cycle.visible(true));
  TEST_ASSERT_FALSE(cycle.visible(false));  // fault clear restores the original timeout
  cycle.settings.faultWake = false;
  TEST_ASSERT_FALSE(cycle.monitorFault());
  TEST_ASSERT_FALSE(cycle.visible(true));
  cycle.settings.panel = display::Panel::kHealth;
  TEST_ASSERT_FALSE(cycle.monitorFault());
  cycle.elapsedMs = 0;
  TEST_ASSERT_TRUE(cycle.monitorFault());
}

static void test_temperature_hysteresis() {
  display::TemperatureAlarm heat;
  TEST_ASSERT_FALSE(heat.update(81));
  TEST_ASSERT_FALSE(heat.update(79));  // isolated spike
  TEST_ASSERT_FALSE(heat.update(81));
  TEST_ASSERT_FALSE(heat.update(82));
  TEST_ASSERT_TRUE(heat.update(83));
  TEST_ASSERT_TRUE(heat.update(79));
  TEST_ASSERT_TRUE(heat.update(75));
  TEST_ASSERT_TRUE(heat.update(75));
  TEST_ASSERT_FALSE(heat.update(75));
  heat.update(81);
  heat.reset();
  TEST_ASSERT_FALSE(heat.update(81));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_default_off_and_pack_roundtrip);
  RUN_TEST(test_rejects_invalid_settings_without_mutating);
  RUN_TEST(test_timeout_rotation_and_fault_wake);
  RUN_TEST(test_sleep_wake_and_cancel);
  RUN_TEST(test_fault_recovery_and_sampling);
  RUN_TEST(test_temperature_hysteresis);
  return UNITY_END();
}
