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

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_default_off_and_pack_roundtrip);
  RUN_TEST(test_rejects_invalid_settings_without_mutating);
  RUN_TEST(test_timeout_rotation_and_fault_wake);
  return UNITY_END();
}
