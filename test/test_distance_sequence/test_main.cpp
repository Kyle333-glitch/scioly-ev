#include <cstdint>

#include <unity.h>

#include <DistanceTest.h>

// Pure-controller contract tests for the two-leg distance-test image
// (`lib/evcore/src/DistanceTest.h`):
//
//   * a boot-held trigger can never start motion;
//   * one debounced press starts one forward drive and requests one encoder
//     reset;
//   * the forward target commands Brake, settle, and then a reverse drive;
//   * the reverse target commands Brake, settle, and a terminal Disabled state;
//   * missing encoder progress, drive timeout and non-settling each latch a fault;
//   * terminal states never retrigger.
//
// These are logic tests. No motor, encoder or trigger was measured.

void setUp(void) {}
void tearDown(void) {}

namespace {

ev::DistanceTestConfig config(uint16_t effortPermille, int32_t forwardTargetTicks,
                              int32_t reverseTargetTicks, uint32_t brakeDurationMs,
                              uint32_t settleStableMs, uint32_t settleTimeoutMs,
                              uint32_t progressTimeoutMs, uint32_t driveTimeoutMs) {
    return ev::DistanceTestConfig(effortPermille, forwardTargetTicks, reverseTargetTicks,
                                  brakeDurationMs, settleStableMs, settleTimeoutMs,
                                  progressTimeoutMs, driveTimeoutMs,
                                  ev::kDefaultStartTriggerConfig);
}

void qualify(ev::DistanceTestController& controller) {
    controller.update(0U, false, 0);
    controller.update(100U, false, 0);
}

ev::DistanceTestStep press(ev::DistanceTestController& controller, uint32_t pressMs,
                           int32_t encoderTicks) {
    controller.update(pressMs, true, encoderTicks);
    controller.update(pressMs + 20U, true, encoderTicks);
    return controller.update(pressMs + 40U, true, encoderTicks);
}

}  // namespace

void test_default_configuration_is_valid_and_bad_bounds_are_refused(void) {
    TEST_ASSERT_TRUE(ev::distanceTestConfigValid(ev::kDefaultDistanceTestConfig));
    TEST_ASSERT_TRUE(ev::distanceTestConfigValid(
        config(150U, 100, 0, 500U, 500U, 3000U, 1500U, 15000U)));
    TEST_ASSERT_TRUE(ev::distanceTestConfigValid(
        config(ev::kDistanceTestMaxEffortPermille, 100, 40, 500U, 500U, 3000U, 150U,
               1000U)));

    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(0U, 100, 40, 500U, 500U, 3000U, 150U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(ev::kDistanceTestMaxEffortPermille + 1U, 100, 40, 500U, 500U, 3000U, 150U,
               1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 0, 40, 500U, 500U, 3000U, 150U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, ev::kDistanceTestMaxTargetTicks + 1, 40, 500U, 500U, 3000U, 150U,
               1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, -1, 500U, 500U, 3000U, 150U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, ev::kDistanceTestMaxTargetTicks + 1, 500U, 500U, 3000U, 150U,
               1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 0U, 500U, 3000U, 150U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, ev::kDistanceTestMaxBrakeDurationMs + 1U, 500U, 3000U, 150U,
               4000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 0U, 3000U, 150U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, ev::kDistanceTestMaxSettleStableMs + 1U, 5000U, 150U,
               1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 1000U, 999U, 150U, 4000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 500U, ev::kDistanceTestMaxSettleTimeoutMs + 1U, 150U,
               4000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 500U, 3000U, 0U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 500U, 3000U, 1000U, 1000U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 500U, 3000U, 150U, 0U)));
    TEST_ASSERT_FALSE(ev::distanceTestConfigValid(
        config(150U, 100, 40, 500U, 500U, 3000U, 150U,
               ev::kDistanceTestMaxDriveTimeoutMs + 1U)));
}

void test_trigger_held_during_boot_never_drives_or_resets_the_encoder(void) {
    ev::DistanceTestController controller;
    controller.begin(0U);

    for (uint32_t t = 0U; t <= 5000U; t += 20U) {
        const ev::DistanceTestStep step = controller.update(t, true, 0);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::INITIALIZING),
                              static_cast<int>(step.state));
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                              static_cast<int>(step.output.mode()));
        TEST_ASSERT_FALSE(step.forwardStartedThisPass);
        TEST_ASSERT_FALSE(step.resetEncoderThisPass);
    }
}

void test_fresh_debounced_press_starts_one_forward_drive_and_encoder_reset(void) {
    ev::DistanceTestController controller;
    controller.begin(0U);
    qualify(controller);

    const ev::DistanceTestStep ready = controller.update(150U, false, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::WAITING_FOR_TRIGGER),
                          static_cast<int>(ready.state));

    const ev::DistanceTestStep started = press(controller, 200U, 0);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(started.state));
    TEST_ASSERT_TRUE(started.forwardStartedThisPass);
    TEST_ASSERT_TRUE(started.resetEncoderThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveForward),
                          static_cast<int>(started.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(ev::kDefaultDistanceTestEffortPermille,
                             started.output.magnitudePermille());
}

void test_forward_and_reverse_legs_brake_settle_and_finish(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 100, 40, 500U, 500U, 3000U, 1000U, 5000U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    const ev::DistanceTestStep shortOfForwardTarget = controller.update(160U, false, 99);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(shortOfForwardTarget.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveForward),
                          static_cast<int>(shortOfForwardTarget.output.mode()));

    const ev::DistanceTestStep atForwardTarget = controller.update(180U, false, 100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(atForwardTarget.state));
    TEST_ASSERT_TRUE(atForwardTarget.forwardTargetReachedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Brake),
                          static_cast<int>(atForwardTarget.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, atForwardTarget.output.magnitudePermille());

    const ev::DistanceTestStep stillBraking = controller.update(679U, false, 120);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(stillBraking.state));

    const ev::DistanceTestStep forwardSettling = controller.update(680U, false, 120);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(forwardSettling.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(forwardSettling.output.mode()));

    const ev::DistanceTestStep stillSettling = controller.update(1179U, false, 120);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(stillSettling.state));

    const ev::DistanceTestStep reverseStarted = controller.update(1180U, false, 120);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(reverseStarted.state));
    TEST_ASSERT_TRUE(reverseStarted.reverseStartedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveReverse),
                          static_cast<int>(reverseStarted.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(150U, reverseStarted.output.magnitudePermille());
    TEST_ASSERT_EQUAL_INT32(120, controller.reverseStartTicks());

    const ev::DistanceTestStep reverseDriving = controller.update(1200U, false, 110);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(reverseDriving.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveReverse),
                          static_cast<int>(reverseDriving.output.mode()));

    const ev::DistanceTestStep atReverseTarget = controller.update(1220U, false, 80);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_BRAKING),
                          static_cast<int>(atReverseTarget.state));
    TEST_ASSERT_TRUE(atReverseTarget.reverseTargetReachedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Brake),
                          static_cast<int>(atReverseTarget.output.mode()));

    const ev::DistanceTestStep reverseSettling = controller.update(1720U, false, 70);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_SETTLING),
                          static_cast<int>(reverseSettling.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(reverseSettling.output.mode()));

    const ev::DistanceTestStep finished = controller.update(2220U, false, 70);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(finished.state));
    TEST_ASSERT_TRUE(finished.finishedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(finished.output.mode()));

    const ev::DistanceTestStep retriggered = controller.update(2400U, true, 60);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(retriggered.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(retriggered.output.mode()));
}

void test_zero_reverse_target_finishes_after_the_forward_settle(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 100, 0, 500U, 500U, 3000U, 1000U, 5000U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    controller.update(160U, false, 100);
    const ev::DistanceTestStep settling = controller.update(660U, false, 110);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(settling.state));

    const ev::DistanceTestStep finished = controller.update(1160U, false, 110);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(finished.state));
    TEST_ASSERT_TRUE(finished.finishedThisPass);
    TEST_ASSERT_FALSE(finished.reverseStartedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(finished.output.mode()));
}

void test_no_encoder_progress_on_the_forward_leg_latches_a_fault(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 1000, 400, 500U, 500U, 3000U, 500U, 5000U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    controller.update(160U, false, 0);
    const ev::DistanceTestStep faulted = controller.update(640U, false, 0);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(faulted.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(faulted.fault));
    TEST_ASSERT_TRUE(faulted.faultedThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(faulted.output.mode()));

    const ev::DistanceTestStep retriggered = controller.update(700U, true, 200);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(retriggered.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(retriggered.output.mode()));
}

void test_no_encoder_progress_on_the_reverse_leg_latches_a_fault(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 100, 40, 500U, 500U, 3000U, 500U, 5000U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    controller.update(160U, false, 100);
    controller.update(660U, false, 100);
    const ev::DistanceTestStep reverseStarted = controller.update(1160U, false, 100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(reverseStarted.state));

    const ev::DistanceTestStep faulted = controller.update(1660U, false, 100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(faulted.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(faulted.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(faulted.output.mode()));
}

void test_hard_drive_timeout_latches_even_while_the_encoder_advances(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 1000, 400, 500U, 500U, 3000U, 400U, 500U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    controller.update(240U, false, 10);
    controller.update(340U, false, 20);
    controller.update(440U, false, 30);
    const ev::DistanceTestStep faulted = controller.update(640U, false, 40);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(faulted.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DriveTimeout),
                          static_cast<int>(faulted.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(faulted.output.mode()));
}

void test_a_forward_settle_that_never_stops_changing_latches_a_fault(void) {
    const ev::DistanceTestConfig testConfig =
        config(150U, 100, 40, 100U, 500U, 600U, 1000U, 5000U);
    ev::DistanceTestController controller(testConfig);
    controller.begin(0U);
    qualify(controller);
    press(controller, 100U, 0);

    controller.update(160U, false, 100);
    const ev::DistanceTestStep settling = controller.update(260U, false, 100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(settling.state));

    controller.update(360U, false, 101);
    controller.update(460U, false, 102);
    controller.update(560U, false, 103);
    controller.update(660U, false, 104);
    controller.update(760U, false, 105);
    const ev::DistanceTestStep faulted = controller.update(860U, false, 106);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(faulted.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DidNotSettle),
                          static_cast<int>(faulted.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(faulted.output.mode()));
}

void test_invalid_configuration_latches_invalid_config_with_the_motor_disabled(void) {
    ev::DistanceTestController controller(
        config(150U, 0, 40, 500U, 500U, 3000U, 150U, 1000U));
    controller.begin(0U);

    const ev::DistanceTestStep step = controller.update(0U, false, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(step.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::InvalidConfig),
                          static_cast<int>(step.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(step.output.mode()));
}

void test_fault_indicator_blinks_the_fault_code_then_pauses(void) {
    // Code 1 (invalid_config): one blink at the start of the 2000 ms cycle.
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 0U));
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 119U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 120U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 300U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 1999U));
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::InvalidConfig, 2000U));

    // Code 2 (drive_timeout): two blinks, none in the third slot.
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::DriveTimeout, 300U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::DriveTimeout, 600U));

    // Code 3 (no_encoder_progress): three blinks, none in the fourth slot.
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::NoEncoderProgress, 600U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::NoEncoderProgress, 900U));

    // Code 4 (did_not_settle): four blinks, then the pause.
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::DidNotSettle, 900U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::DidNotSettle, 1020U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        ev::DistanceTestFault::DidNotSettle, 1200U));

    // Unknown or absent codes keep the generic 50 ms / 50 ms fast fault blink.
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(ev::DistanceTestFault::None, 0U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(ev::DistanceTestFault::None, 50U));
    TEST_ASSERT_TRUE(ev::distanceTestFaultIndicatorLedOn(ev::DistanceTestFault::None, 100U));
    TEST_ASSERT_FALSE(ev::distanceTestFaultIndicatorLedOn(
        static_cast<ev::DistanceTestFault>(99), 50U));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_default_configuration_is_valid_and_bad_bounds_are_refused);
    RUN_TEST(test_trigger_held_during_boot_never_drives_or_resets_the_encoder);
    RUN_TEST(test_fresh_debounced_press_starts_one_forward_drive_and_encoder_reset);
    RUN_TEST(test_forward_and_reverse_legs_brake_settle_and_finish);
    RUN_TEST(test_zero_reverse_target_finishes_after_the_forward_settle);
    RUN_TEST(test_no_encoder_progress_on_the_forward_leg_latches_a_fault);
    RUN_TEST(test_no_encoder_progress_on_the_reverse_leg_latches_a_fault);
    RUN_TEST(test_hard_drive_timeout_latches_even_while_the_encoder_advances);
    RUN_TEST(test_a_forward_settle_that_never_stops_changing_latches_a_fault);
    RUN_TEST(test_invalid_configuration_latches_invalid_config_with_the_motor_disabled);
    RUN_TEST(test_fault_indicator_blinks_the_fault_code_then_pauses);
    return UNITY_END();
}
