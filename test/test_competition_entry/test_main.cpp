#include <cstdint>
#include <string>

#include <unity.h>

#ifndef EV_FIRMWARE_VARIANT
#define EV_FIRMWARE_VARIANT 0
#endif

#include <Arduino.h>

#include "../../src/VehicleRuntime.h"
#include "../../src/VehicleRuntime.cpp"
#include "../../src/EncoderInput.cpp"
#include "../../src/competition/CompetitionMain.cpp"

evmock::MockSerial Serial;
WDTimer WDT;

namespace {

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

void setTriggerPressed(bool pressed) {
    evmock::pinLevels()[evhw::kStartTrigger] = pressed ? LOW : HIGH;
}

void resetEntry(uint32_t bootMs, bool triggerPressed) {
    Serial.reset();
    Serial.connected = true;
    evmock::resetPins();
    evmock::resetIsr();
    evmock::mockMillis() = bootMs;
    WDT = WDTimer();
    setTriggerPressed(triggerPressed);
    setup();
}

void stepLoopAt(uint32_t nowMs) {
    evmock::mockMillis() = nowMs;
    loop();
}

}

void setUp(void) {}
void tearDown(void) {}

void test_boot_and_uncalibrated_arm_gesture_never_drive(void) {
    resetEntry(0U, true);

    stepLoopAt(0U);
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    for (uint32_t t = 20U; t <= 5000U; t += 20U) {
        stepLoopAt(t);
        TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
        TEST_ASSERT_EQUAL_UINT16(0U, evhw::motorDriver::pinLevels().dutyPermilleWritten);
    }

    const std::string boot = Serial.takeTx();
    TEST_ASSERT_TRUE(contains(boot, "BOOT"));
    TEST_ASSERT_TRUE(contains(boot, "variant=production"));
    TEST_ASSERT_TRUE(contains(boot, "checks_all=0"));
    TEST_ASSERT_TRUE(contains(boot, "armed=0"));

    setTriggerPressed(false);
    for (uint32_t t = 5020U; t <= 5140U; t += 20U) {
        stepLoopAt(t);
        TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
    }

    setTriggerPressed(true);
    for (uint32_t t = 5160U; t <= 7000U; t += 20U) {
        stepLoopAt(t);
        TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
        TEST_ASSERT_EQUAL_UINT16(0U, evhw::motorDriver::pinLevels().dutyPermilleWritten);
    }

    const std::string armTx = Serial.takeTx();
    TEST_ASSERT_TRUE(contains(armTx, "cmd=announce"));
    TEST_ASSERT_FALSE(contains(armTx, "OK,cmd=arm"));

    Serial.injectRx("status\r\n");
    for (uint32_t t = 7020U; t <= 7120U; t += 20U) {
        stepLoopAt(t);
    }
    const std::string status = Serial.takeTx();
    TEST_ASSERT_TRUE(contains(status, "STATUS"));
    TEST_ASSERT_TRUE(contains(status, "armed=0"));
    TEST_ASSERT_FALSE(contains(status, "armed=1"));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_boot_and_uncalibrated_arm_gesture_never_drive);
    return UNITY_END();
}
