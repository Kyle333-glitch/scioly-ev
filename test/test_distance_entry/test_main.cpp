#include <cstdint>
#include <string>

#include <unity.h>

#ifndef EV_FIRMWARE_VARIANT
#define EV_FIRMWARE_VARIANT 5
#endif

#include <Arduino.h>

#include "../../src/standalone/DistanceTestMain.cpp"
#include "../../src/EncoderInput.cpp"

using namespace distance_test_settings;

evmock::MockSerial Serial;

namespace {

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

int lastAnalogWriteOnPin(int pin) {
    int lastValue = 0;
    for (const evmock::PinWrite& w : evmock::pinWriteLog()) {
        if (w.pin == pin && w.isAnalog) {
            lastValue = w.value;
        }
    }
    return lastValue;
}

void setTriggerPressed(bool pressed) {
    evmock::pinLevels()[evhw::kStartTrigger] = pressed ? LOW : HIGH;
}

void resetEntry(uint32_t bootMs, bool triggerPressed) {
    Serial.reset();
    Serial.connected = false;
    evmock::resetPins();
    evmock::resetIsr();
    evmock::mockMillis() = bootMs;
    evhw::motorDriver::setMotorPinsOwned(false);
    evhw::motorDriver::detail::lastPhaseHighWritten() = false;
    setTriggerPressed(triggerPressed);
    controllerRef().reset();
    setup();
}

void stepLoopAt(uint32_t nowMs) {
    evmock::mockMillis() = nowMs;
    loop();
}

int encoderQuadrant() {
    const bool a = evmock::pinLevels()[evhw::kEncoderA] == HIGH;
    const bool b = evmock::pinLevels()[evhw::kEncoderB] == HIGH;
    if (!a && !b) {
        return 0;
    }
    if (a && !b) {
        return 1;
    }
    if (a && b) {
        return 2;
    }
    return 3;
}

// Walks the positive or negative quadrature cycle one A edge at a time and
// fires the attached encoder ISR for each A transition. This exercises the real
// `EncoderInput` adapter and decoder, not a copied counter.
void advanceEncoderTicks(int32_t ticks) {
    static const bool kQuadrantA[4] = {false, true, true, false};
    static const bool kQuadrantB[4] = {false, false, true, true};
    int quadrant = encoderQuadrant();
    int32_t remaining = ticks;
    while (remaining != 0) {
        const int direction = remaining > 0 ? 1 : -1;
        const int next = (quadrant + (direction > 0 ? 1 : 3)) % 4;
        const bool aChanged = kQuadrantA[next] != kQuadrantA[quadrant];
        evmock::pinLevels()[evhw::kEncoderA] = kQuadrantA[next] ? HIGH : LOW;
        evmock::pinLevels()[evhw::kEncoderB] = kQuadrantB[next] ? HIGH : LOW;
        if (aChanged) {
            evmock_fireStoredIsr();
            remaining -= direction;
        }
        quadrant = next;
    }
}

void qualifyAndPress() {
    stepLoopAt(0U);
    stepLoopAt(100U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::WAITING_FOR_TRIGGER),
                          static_cast<int>(controllerRef().state()));

    setTriggerPressed(true);
    stepLoopAt(100U);
    stepLoopAt(120U);
    stepLoopAt(140U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(controllerRef().state()));
}

}  // namespace

void setUp(void) {}
void tearDown(void) {}

void test_boot_holds_motor_disabled_and_ignores_a_held_trigger(void) {
    resetEntry(0U, true);

    for (uint32_t t = 0U; t <= 5000U; t += 20U) {
        stepLoopAt(t);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::INITIALIZING),
                              static_cast<int>(controllerRef().state()));
        TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
        TEST_ASSERT_EQUAL_INT(0, lastAnalogWriteOnPin(evhw::kMotorEnable));
    }
}

void test_trigger_press_drives_forward_then_reverse_on_real_encoder_path(void) {
    resetEntry(0U, false);
    qualifyAndPress();

    const evhw::motorDriver::PinLevels driving = evhw::motorDriver::pinLevels();
    TEST_ASSERT_FALSE(driving.deEnergized);
    TEST_ASSERT_TRUE(driving.nSleepHigh);
    TEST_ASSERT_TRUE(driving.phaseHigh);
    TEST_ASSERT_EQUAL_UINT16(kEffortPermille, driving.dutyPermilleWritten);
    TEST_ASSERT_EQUAL_INT32(0, evhw::encoderInput::snapshotTicks().ticks);

    advanceEncoderTicks(kForwardTargetTicks - 1);
    stepLoopAt(160U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_FALSE(evhw::motorDriver::pinLevels().deEnergized);

    advanceEncoderTicks(1);
    stepLoopAt(180U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(controllerRef().state()));
    const evhw::motorDriver::PinLevels forwardBraking = evhw::motorDriver::pinLevels();
    TEST_ASSERT_TRUE(forwardBraking.nSleepHigh);
    TEST_ASSERT_FALSE(forwardBraking.phaseHigh);
    TEST_ASSERT_EQUAL_UINT16(0U, forwardBraking.dutyPermilleWritten);

    advanceEncoderTicks(20);
    stepLoopAt(679U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(controllerRef().state()));
    stepLoopAt(680U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    stepLoopAt(1179U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(controllerRef().state()));
    stepLoopAt(1180U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(controllerRef().state()));
    const evhw::motorDriver::PinLevels reverseDriving = evhw::motorDriver::pinLevels();
    TEST_ASSERT_FALSE(reverseDriving.deEnergized);
    TEST_ASSERT_TRUE(reverseDriving.nSleepHigh);
    TEST_ASSERT_FALSE(reverseDriving.phaseHigh);
    TEST_ASSERT_EQUAL_UINT16(kEffortPermille, reverseDriving.dutyPermilleWritten);

    advanceEncoderTicks(-(kReverseTargetTicks - 1));
    stepLoopAt(1200U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(controllerRef().state()));

    advanceEncoderTicks(-1);
    stepLoopAt(1220U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_BRAKING),
                          static_cast<int>(controllerRef().state()));
    const evhw::motorDriver::PinLevels reverseBraking = evhw::motorDriver::pinLevels();
    TEST_ASSERT_TRUE(reverseBraking.nSleepHigh);
    TEST_ASSERT_FALSE(reverseBraking.phaseHigh);
    TEST_ASSERT_EQUAL_UINT16(0U, reverseBraking.dutyPermilleWritten);

    advanceEncoderTicks(-20);
    stepLoopAt(1719U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_BRAKING),
                          static_cast<int>(controllerRef().state()));
    stepLoopAt(1720U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_SETTLING),
                          static_cast<int>(controllerRef().state()));
    stepLoopAt(2219U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_SETTLING),
                          static_cast<int>(controllerRef().state()));
    stepLoopAt(2220U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
    TEST_ASSERT_EQUAL_INT(0, lastAnalogWriteOnPin(evhw::kMotorEnable));

    setTriggerPressed(true);
    stepLoopAt(2400U);
    stepLoopAt(2420U);
    stepLoopAt(2440U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
}

void test_missing_encoder_edges_latch_a_fault_and_de_energize(void) {
    resetEntry(0U, false);
    qualifyAndPress();

    stepLoopAt(2000U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(controllerRef().fault()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
    TEST_ASSERT_EQUAL_INT(0, lastAnalogWriteOnPin(evhw::kMotorEnable));
}

void test_usb_diagnostics_identify_distance_image_and_report_both_targets(void) {
    resetEntry(0U, false);
    Serial.connected = true;

    // Strategy B is the shipped default; the flat-effort baseline remains
    // reachable by setting both switches back to `false`.
    TEST_ASSERT_TRUE(kEnableBottleProfile);
    TEST_ASSERT_TRUE(kEnablePushRamp);
    // Shipped effort is a deliberate conservative configuration decision (the
    // 300-permille production ceiling), not an electrical validation. The 900
    // configuration stays covered by the host regression tests.
    TEST_ASSERT_EQUAL_UINT16(300U, kEffortPermille);
    TEST_ASSERT_TRUE(kEffortPermille <= ev::kDistanceTestMaxEffortPermille);
    // Endpoint compensation is optional and shipped off: legacy leg lengths.
    TEST_ASSERT_TRUE(kForwardStopCompensationM == 0.0);
    TEST_ASSERT_TRUE((kForwardDistanceM - (kTargetDistanceM + kBottleLineDistanceM)) < 1e-9 &&
                     ((kTargetDistanceM + kBottleLineDistanceM) - kForwardDistanceM) < 1e-9);
    TEST_ASSERT_TRUE((kBackwardDistanceM - kBottleLineDistanceM) < 1e-9 &&
                     (kBottleLineDistanceM - kBackwardDistanceM) < 1e-9);

    stepLoopAt(0U);
    stepLoopAt(100U);
    stepLoopAt(500U);
    stepLoopAt(520U);
    const std::string boot = Serial.takeTx();
    TEST_ASSERT_TRUE(contains(boot, "EV BOOT"));
    TEST_ASSERT_TRUE(contains(boot, "variant=distance-test"));
    TEST_ASSERT_TRUE(contains(boot, "target_mm=" + std::to_string(kTargetDistanceMm)));
    TEST_ASSERT_TRUE(
        contains(boot, "bottle_line_mm=" + std::to_string(kBottleLineDistanceMm)));
    TEST_ASSERT_TRUE(contains(boot, "forward_mm=" + std::to_string(kForwardDistanceMm)));
    TEST_ASSERT_TRUE(contains(boot, "forward_ticks=" + std::to_string(kForwardTargetTicks)));
    TEST_ASSERT_TRUE(contains(boot, "backward_mm=" + std::to_string(kBackwardDistanceMm)));
    TEST_ASSERT_TRUE(contains(boot, "backward_ticks=" + std::to_string(kReverseTargetTicks)));
    TEST_ASSERT_TRUE(contains(boot, "scale_um_tick=" + std::to_string(kScaleMicrometresPerTick)));
    TEST_ASSERT_TRUE(contains(boot, "effort_permille=" + std::to_string(kEffortPermille)));
    TEST_ASSERT_TRUE(
        contains(boot, "stop_comp_mm=" + std::to_string(kForwardStopCompensationMm)));
    TEST_ASSERT_TRUE(contains(boot, "target_time_ms=" + std::to_string(kTargetTimeMs)));
    TEST_ASSERT_TRUE(contains(boot, "brake_ms=" + std::to_string(kBrakeDurationMs)));
    TEST_ASSERT_TRUE(contains(boot, "settle_ms=" + std::to_string(kSettleStableMs)));
    TEST_ASSERT_TRUE(contains(boot, "settle_timeout_ms=" + std::to_string(kSettleTimeoutMs)));
    TEST_ASSERT_TRUE(contains(boot, "bottle_prof=1"));
    TEST_ASSERT_TRUE(
        contains(boot, "bottle_mm=" + std::to_string(kBottleStartDistanceMm)));
    TEST_ASSERT_TRUE(
        contains(boot, "approach_mm=" + std::to_string(kApproachStartDistanceMm)));
    TEST_ASSERT_TRUE(
        contains(boot, "approach_ticks=" + std::to_string(kBottleProfile.approachStartTicks)));
    TEST_ASSERT_TRUE(
        contains(boot, "contact_mm=" + std::to_string(kPredictedContactDistanceMm)));
    TEST_ASSERT_TRUE(
        contains(boot, "contact_ticks=" + std::to_string(kBottleProfile.predictedContactTicks)));
    TEST_ASSERT_TRUE(contains(
        boot, "contact_permille=" + std::to_string(kBottleProfile.contactPushEffortPermille)));
    TEST_ASSERT_TRUE(contains(boot, "push_ramp=1"));
    TEST_ASSERT_TRUE(boot.size() <= ev::kSerialLineCapacity + 2U);

    stepLoopAt(1000U);
    stepLoopAt(1020U);
    const std::string status = Serial.takeTx();
    TEST_ASSERT_TRUE(contains(status, "state=WAITING_FOR_TRIGGER"));
    TEST_ASSERT_TRUE(contains(status, "leg=none"));
    TEST_ASSERT_TRUE(contains(status, "fwd_phase=none"));
    TEST_ASSERT_TRUE(contains(status, "ticks=0"));
    TEST_ASSERT_TRUE(contains(status, "target_ticks=0"));
    TEST_ASSERT_TRUE(contains(status, "remaining_ticks=0"));
    TEST_ASSERT_TRUE(contains(status, "mode=Disabled"));
    TEST_ASSERT_TRUE(contains(status, "fault=none"));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
}

// ---------------------------------------------------------------------------
// End-to-end: the shipped default completes Strategy B on one pencil press
// ---------------------------------------------------------------------------
//
// This drives the same entry point the board runs (`setup()`/`loop()` from
// `DistanceTestMain.cpp`) with the shipped `DistanceTestSettings.h` values.
// The USB host is disconnected for the whole run and no calibration record,
// arming command, execution plan or serial input is consulted: the only
// precondition on this path is `ev::distanceTestConfigValid(kConfig)`, a
// compile-time configuration-validity test. A completed run here is host-side
// simulation of the state machine, not physical validation of the vehicle.

// Simulated forward travel per 20 ms control pass: 16 ticks is about 15.9 mm at
// the preliminary rollout scale, i.e. roughly 0.8 m/s. The value only paces the
// simulated encoder; it is not a measured speed.
constexpr int32_t kSimulatedTicksPerPass = 16;

void test_shipped_default_runs_strategy_b_without_host_or_production_authorization(
    void) {
    TEST_ASSERT_TRUE(kEnableBottleProfile);
    TEST_ASSERT_TRUE(kEnablePushRamp);
    TEST_ASSERT_TRUE(kBottleProfile.enabled);
    TEST_ASSERT_TRUE(kBottleProfile.enablePushRamp);
    TEST_ASSERT_TRUE(ev::distanceTestConfigValid(kConfig));

    resetEntry(0U, false);
    Serial.connected = false;  // no laptop attached for the whole run

    stepLoopAt(0U);
    stepLoopAt(100U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::WAITING_FOR_TRIGGER),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    // One valid pencil press: stably inactive (qualification above), then active
    // for the debounce interval.
    setTriggerPressed(true);
    stepLoopAt(100U);
    stepLoopAt(120U);
    stepLoopAt(140U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::CRUISE),
                          static_cast<int>(controllerRef().forwardPhase()));
    TEST_ASSERT_EQUAL_UINT16(kEffortPermille,
                             evhw::motorDriver::pinLevels().dutyPermilleWritten);
    // The pencil is released after the press; the run does not need it held.
    setTriggerPressed(false);

    bool sawApproach = false;
    bool sawContactPush = false;
    bool sawPushRamp = false;
    int32_t firstCruiseTick = -1;
    int32_t firstApproachTick = -1;
    int32_t firstContactTick = -1;
    int32_t firstPushRampTick = -1;
    uint16_t minContactPermille = 0xFFFFU;
    uint16_t peakPushRampPermille = 0U;
    int32_t forwardTicks = 0;
    uint32_t nowMs = 140U;

    while (controllerRef().state() == ev::DistanceTestState::FORWARD_DRIVING &&
           nowMs < 40000U) {
        nowMs += 20U;
        advanceEncoderTicks(kSimulatedTicksPerPass);
        forwardTicks += kSimulatedTicksPerPass;
        stepLoopAt(nowMs);
        if (controllerRef().state() != ev::DistanceTestState::FORWARD_DRIVING) {
            break;
        }

        const ev::DistanceTestForwardPhase phase = controllerRef().forwardPhase();
        const uint16_t commandedPermille =
            evhw::motorDriver::pinLevels().dutyPermilleWritten;
        TEST_ASSERT_TRUE(commandedPermille <= kEffortPermille);
        TEST_ASSERT_TRUE(commandedPermille >=
                         kBottleProfile.contactPushEffortPermille);

        switch (phase) {
            case ev::DistanceTestForwardPhase::CRUISE:
                if (firstCruiseTick < 0) {
                    firstCruiseTick = forwardTicks;
                }
                break;
            case ev::DistanceTestForwardPhase::APPROACH:
                sawApproach = true;
                if (firstApproachTick < 0) {
                    firstApproachTick = forwardTicks;
                }
                break;
            case ev::DistanceTestForwardPhase::CONTACT_PUSH:
                sawContactPush = true;
                if (firstContactTick < 0) {
                    firstContactTick = forwardTicks;
                }
                if (commandedPermille < minContactPermille) {
                    minContactPermille = commandedPermille;
                }
                break;
            case ev::DistanceTestForwardPhase::PUSH_RAMP:
                sawPushRamp = true;
                if (firstPushRampTick < 0) {
                    firstPushRampTick = forwardTicks;
                }
                if (commandedPermille > peakPushRampPermille) {
                    peakPushRampPermille = commandedPermille;
                }
                TEST_ASSERT_TRUE(commandedPermille <=
                                 kBottleProfile.pushRampEffortCeilingPermille);
                break;
            default:
                TEST_FAIL_MESSAGE("unexpected forward phase");
                break;
        }
    }

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::None),
                          static_cast<int>(controllerRef().fault()));
    TEST_ASSERT_TRUE(forwardTicks >= kForwardTargetTicks);
    TEST_ASSERT_TRUE(forwardTicks - kForwardTargetTicks < kSimulatedTicksPerPass);

    // The whole Strategy B forward leg ran in order and stayed bounded.
    TEST_ASSERT_TRUE(firstCruiseTick >= 0);
    TEST_ASSERT_TRUE(sawApproach);
    TEST_ASSERT_TRUE(sawContactPush);
    TEST_ASSERT_TRUE(sawPushRamp);
    TEST_ASSERT_TRUE(firstCruiseTick < firstApproachTick);
    TEST_ASSERT_TRUE(firstApproachTick < firstContactTick);
    TEST_ASSERT_TRUE(firstContactTick < firstPushRampTick);
    TEST_ASSERT_TRUE(firstPushRampTick >= kBottleProfile.pushRampStartTicks);
    TEST_ASSERT_EQUAL_UINT16(kBottleProfile.contactPushEffortPermille,
                             minContactPermille);
    TEST_ASSERT_EQUAL_UINT16(kBottleProfile.pushRampEffortCeilingPermille,
                             peakPushRampPermille);

    // Forward brake, then a disabled settle that waits for the encoder to stop.
    while (controllerRef().state() == ev::DistanceTestState::FORWARD_BRAKING &&
           nowMs < 40000U) {
        nowMs += 20U;
        stepLoopAt(nowMs);
    }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    while (controllerRef().state() == ev::DistanceTestState::FORWARD_SETTLING &&
           nowMs < 40000U) {
        nowMs += 20U;
        stepLoopAt(nowMs);
    }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_EQUAL_UINT16(kEffortPermille,
                             evhw::motorDriver::pinLevels().dutyPermilleWritten);

    int32_t reverseTicks = 0;
    while (controllerRef().state() == ev::DistanceTestState::REVERSE_DRIVING &&
           nowMs < 60000U) {
        nowMs += 20U;
        advanceEncoderTicks(-kSimulatedTicksPerPass);
        reverseTicks += kSimulatedTicksPerPass;
        stepLoopAt(nowMs);
        if (controllerRef().state() != ev::DistanceTestState::REVERSE_DRIVING) {
            break;
        }
        TEST_ASSERT_EQUAL_UINT16(kEffortPermille,
                                 evhw::motorDriver::pinLevels().dutyPermilleWritten);
    }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_BRAKING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(reverseTicks >= kReverseTargetTicks);
    TEST_ASSERT_TRUE(reverseTicks - kReverseTargetTicks < kSimulatedTicksPerPass);

    while (controllerRef().state() == ev::DistanceTestState::REVERSE_BRAKING &&
           nowMs < 60000U) {
        nowMs += 20U;
        stepLoopAt(nowMs);
    }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_SETTLING),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    while (controllerRef().state() == ev::DistanceTestState::REVERSE_SETTLING &&
           nowMs < 60000U) {
        nowMs += 20U;
        stepLoopAt(nowMs);
    }
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::None),
                          static_cast<int>(controllerRef().fault()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);
    TEST_ASSERT_EQUAL_INT(0, lastAnalogWriteOnPin(evhw::kMotorEnable));

    // Completion is terminal for the power cycle: a fresh press cannot restart.
    setTriggerPressed(true);
    stepLoopAt(nowMs + 20U);
    stepLoopAt(nowMs + 40U);
    stepLoopAt(nowMs + 60U);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(controllerRef().state()));
    TEST_ASSERT_TRUE(evhw::motorDriver::pinLevels().deEnergized);

    // No host was attached and the image never needed one: it staged nothing.
    TEST_ASSERT_FALSE(Serial.connected);
    TEST_ASSERT_TRUE(Serial.takeTx().empty());
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_boot_holds_motor_disabled_and_ignores_a_held_trigger);
    RUN_TEST(test_trigger_press_drives_forward_then_reverse_on_real_encoder_path);
    RUN_TEST(test_missing_encoder_edges_latch_a_fault_and_de_energize);
    RUN_TEST(test_usb_diagnostics_identify_distance_image_and_report_both_targets);
    RUN_TEST(
        test_shipped_default_runs_strategy_b_without_host_or_production_authorization);
    return UNITY_END();
}
