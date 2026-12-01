#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

#include <unity.h>

#include <DistanceTest.h>
#include <RunConfig.h>

// Host test suite for the optional bottle-aware motion profile in
// `lib/evcore/src/DistanceTest.h`.
//
// All tick counts, scales and trajectories in this file are deterministic
// synthetic test fixtures. They verify pure controller and configuration logic
// on the host and make no claim about physical vehicle speed, traction, bottle
// stability, or electrical safety.

void setUp(void) {}
void tearDown(void) {}

namespace {

constexpr double kTestScaleMPerTick = 0.001;  // 1.0 mm/tick synthetic fixture

ev::BottleProfileGeometryInputs validRegionalInputs(bool enabled, bool enablePushRamp) {
    return ev::BottleProfileGeometryInputs(
        enabled,
        false,  // use official tournament-level bottle placement
        ev::TournamentLevel::RegionalInvitational,
        2.00,   // custom bottle start (unused while flag above is false)
        5.00,   // targetDistanceM
        8.00,   // forwardDistanceM (5.00 target + 3.00 bottle line)
        kTestScaleMPerTick,
        0.20,   // pusherContactLeadM: pusher contacts 0.20 m ahead of MP -> 1.80 m
        0.60,   // approachMarginM -> approach starts at 1.20 m
        0.30,   // minCruiseBeforeApproachM
        0.50,   // minPostContactPushM
        300U,   // normalEffortPermille
        180U,   // contactPushEffortPermille
        300U,   // rampDownPermillePerSec
        enablePushRamp,
        0.50,   // pushRampDelayAfterContactM -> ramp starts at 2.30 m
        1.00,   // pushRampSpanM -> ramp ends at 3.30 m
        240U,   // pushRampEffortCeilingPermille
        120U);  // rampUpPermillePerSec
}

ev::DistanceTestConfig makeConfig(uint16_t normalEffortPermille,
                                  int32_t forwardTargetTicks,
                                  int32_t reverseTargetTicks,
                                  const ev::BottleMotionProfileConfig& profile) {
    return ev::DistanceTestConfig(normalEffortPermille, forwardTargetTicks,
                                  reverseTargetTicks, 500U, 500U, 3000U, 1500U,
                                  30000U, ev::kDefaultStartTriggerConfig, profile);
}

void qualifyAndStart(ev::DistanceTestController& controller, uint32_t bootMs = 0U) {
    controller.begin(bootMs);
    controller.update(bootMs, false, 0);
    controller.update(bootMs + 100U, false, 0);
    controller.update(bootMs + 120U, true, 0);
    controller.update(bootMs + 140U, true, 0);
    const ev::DistanceTestStep started = controller.update(bootMs + 160U, true, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(started.state));
    TEST_ASSERT_TRUE(started.forwardStartedThisPass);
    TEST_ASSERT_TRUE(started.resetEncoderThisPass);
}

struct SimTracePoint {
    uint32_t tMs;
    int32_t ticks;
    ev::DistanceTestForwardPhase phase;
    uint16_t effortPermille;
    int32_t targetTicks;
};

}  // namespace

// 1. Disabled feature produces the exact original command sequence (at both 300 and 900 permille).
void test_disabled_profile_matches_legacy_controller_step_for_step(void) {
    const uint16_t effortsToTest[2] = {300U, 900U};
    for (int eIdx = 0; eIdx < 2; ++eIdx) {
        const uint16_t effort = effortsToTest[eIdx];
        const ev::DistanceTestConfig legacyCfg(effort, 8000, 3000, 500U, 500U,
                                               3000U, 1500U, 30000U,
                                               ev::kDefaultStartTriggerConfig);
        ev::BottleProfileGeometryInputs geomIn = validRegionalInputs(false, false);
        geomIn.normalEffortPermille = effort;
        const ev::BottleMotionProfileBuildResult built =
            ev::buildBottleMotionProfile(geomIn);
        TEST_ASSERT_TRUE(built.ok);
        TEST_ASSERT_FALSE(built.profile.enabled);

        const ev::DistanceTestConfig disabledCfg =
            makeConfig(effort, 8000, 3000, built.profile);
        TEST_ASSERT_TRUE(ev::distanceTestConfigValid(legacyCfg));
        TEST_ASSERT_TRUE(ev::distanceTestConfigValid(disabledCfg));

        ev::DistanceTestController legacy(legacyCfg);
        ev::DistanceTestController withDisabledProfile(disabledCfg);
        legacy.begin(0U);
        withDisabledProfile.begin(0U);

        // Walk boot, trigger qualification, press, full forward leg, forward brake,
        // forward settle, reverse leg, reverse brake, reverse settle, and terminal.
        struct Sample {
            uint32_t tMs;
            bool trigger;
            int32_t ticks;
        };
        const Sample script[] = {
            {0U, false, 0},       {100U, false, 0},     {120U, true, 0},
            {140U, true, 0},      {160U, true, 0},      {200U, false, 500},
            {400U, false, 1200},  {600U, false, 1800},  {800U, false, 2500},
            {1000U, false, 5000}, {1200U, false, 7999}, {1220U, false, 8000},
            {1500U, false, 8040}, {1720U, false, 8050}, {2220U, false, 8050},
            {2400U, false, 7000}, {2600U, false, 5051}, {2620U, false, 5050},
            {3120U, false, 5030}, {3620U, false, 5030}, {4000U, true, 5030},
        };

        for (std::size_t i = 0; i < sizeof(script) / sizeof(script[0]); ++i) {
            const ev::DistanceTestStep a =
                legacy.update(script[i].tMs, script[i].trigger, script[i].ticks);
            const ev::DistanceTestStep b = withDisabledProfile.update(
                script[i].tMs, script[i].trigger, script[i].ticks);
            TEST_ASSERT_EQUAL_INT(static_cast<int>(a.state),
                                  static_cast<int>(b.state));
            TEST_ASSERT_EQUAL_INT(static_cast<int>(a.output.mode()),
                                  static_cast<int>(b.output.mode()));
            TEST_ASSERT_EQUAL_UINT16(a.output.magnitudePermille(),
                                     b.output.magnitudePermille());
            TEST_ASSERT_EQUAL_INT(static_cast<int>(a.fault),
                                  static_cast<int>(b.fault));
            TEST_ASSERT_EQUAL_INT(static_cast<int>(a.indicator),
                                  static_cast<int>(b.indicator));
            TEST_ASSERT_EQUAL(a.resetEncoderThisPass, b.resetEncoderThisPass);
            TEST_ASSERT_EQUAL(a.forwardStartedThisPass,
                              b.forwardStartedThisPass);
            TEST_ASSERT_EQUAL(a.forwardTargetReachedThisPass,
                              b.forwardTargetReachedThisPass);
            TEST_ASSERT_EQUAL(a.reverseStartedThisPass,
                              b.reverseStartedThisPass);
            TEST_ASSERT_EQUAL(a.reverseTargetReachedThisPass,
                              b.reverseTargetReachedThisPass);
            TEST_ASSERT_EQUAL(a.finishedThisPass, b.finishedThisPass);
            if (b.state == ev::DistanceTestState::FORWARD_DRIVING) {
                TEST_ASSERT_EQUAL_INT(
                    static_cast<int>(ev::DistanceTestForwardPhase::CONSTANT),
                    static_cast<int>(b.forwardPhase));
            } else {
                TEST_ASSERT_EQUAL_INT(
                    static_cast<int>(ev::DistanceTestForwardPhase::NONE),
                    static_cast<int>(b.forwardPhase));
            }
        }
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                              static_cast<int>(withDisabledProfile.state()));
    }
}

// 2. Official tournament-level bottle placements reuse RunConfig.h definitions.
void test_tournament_level_bottle_positions_and_custom_override(void) {
    const ev::TournamentLevel levels[3] = {
        ev::TournamentLevel::RegionalInvitational,
        ev::TournamentLevel::State,
        ev::TournamentLevel::National,
    };
    const int32_t expectedContactTicksWithZeroOffset[3] = {2000, 3000, 4000};

    for (int i = 0; i < 3; ++i) {
        ev::BottleProfileGeometryInputs in = validRegionalInputs(true, false);
        in.tournamentLevel = levels[i];
        in.pusherContactLeadM = 0.0;
        in.approachMarginM = 0.50;
        const ev::BottleMotionProfileBuildResult res =
            ev::buildBottleMotionProfile(in);
        TEST_ASSERT_TRUE(res.ok);
        TEST_ASSERT_TRUE(std::fabs(res.bottleStartDistanceM -
                                   ev::bottleStartDistanceM(levels[i])) <= 1e-9);
        TEST_ASSERT_EQUAL_INT32(expectedContactTicksWithZeroOffset[i],
                                res.profile.predictedContactTicks);
        TEST_ASSERT_EQUAL_INT32(expectedContactTicksWithZeroOffset[i] - 500,
                                res.profile.approachStartTicks);
    }

    // Custom bottle placement override for short practice courses.
    ev::BottleProfileGeometryInputs custom = validRegionalInputs(true, false);
    custom.useCustomBottleStartDistance = true;
    custom.customBottleStartDistanceM = 1.50;
    custom.pusherContactLeadM = 0.10;
    custom.approachMarginM = 0.40;
    const ev::BottleMotionProfileBuildResult customRes =
        ev::buildBottleMotionProfile(custom);
    TEST_ASSERT_TRUE(customRes.ok);
    TEST_ASSERT_TRUE(std::fabs(customRes.bottleStartDistanceM - 1.50) <= 1e-9);
    TEST_ASSERT_EQUAL_INT32(1400, customRes.profile.predictedContactTicks);
    TEST_ASSERT_EQUAL_INT32(1000, customRes.profile.approachStartTicks);
}

// 3. Contact prediction correctly applies zero, positive, and negative pusher offsets.
void test_contact_prediction_uses_vehicle_pusher_offset(void) {
    // Positive lead: pusher face contacts bottle 0.25 m ahead of Measurement Point.
    ev::BottleProfileGeometryInputs ahead = validRegionalInputs(true, false);
    ahead.pusherContactLeadM = 0.25;  // 2.00 m - 0.25 m = 1.75 m -> 1750 ticks
    ahead.approachMarginM = 0.50;     // 1.75 m - 0.50 m = 1.25 m -> 1250 ticks
    const ev::BottleMotionProfileBuildResult aheadRes =
        ev::buildBottleMotionProfile(ahead);
    TEST_ASSERT_TRUE(aheadRes.ok);
    TEST_ASSERT_EQUAL_INT32(1750, aheadRes.profile.predictedContactTicks);
    TEST_ASSERT_EQUAL_INT32(1250, aheadRes.profile.approachStartTicks);

    // Zero lead (uncalibrated default): predicted contact at Bottle Start Point.
    ev::BottleProfileGeometryInputs zero = ahead;
    zero.pusherContactLeadM = 0.0;
    const ev::BottleMotionProfileBuildResult zeroRes =
        ev::buildBottleMotionProfile(zero);
    TEST_ASSERT_TRUE(zeroRes.ok);
    TEST_ASSERT_EQUAL_INT32(2000, zeroRes.profile.predictedContactTicks);
    TEST_ASSERT_EQUAL_INT32(1500, zeroRes.profile.approachStartTicks);

    // Negative lead: recessed V-catcher contacts 0.12 m behind front-tip MP.
    ev::BottleProfileGeometryInputs recessed = ahead;
    recessed.pusherContactLeadM = -0.12;  // 2.00 m - (-0.12 m) = 2.12 m -> 2120 ticks
    const ev::BottleMotionProfileBuildResult recessedRes =
        ev::buildBottleMotionProfile(recessed);
    TEST_ASSERT_TRUE(recessedRes.ok);
    TEST_ASSERT_EQUAL_INT32(2120, recessedRes.profile.predictedContactTicks);
    TEST_ASSERT_EQUAL_INT32(1620, recessedRes.profile.approachStartTicks);
}

// 4. Phase transitions occur on exact configured tick boundaries and never regress on backlash.
void test_phase_boundaries_and_backlash_monotonicity(void) {
    const ev::BottleMotionProfileConfig profile =
        ev::BottleMotionProfileConfig::conservativePush(1200, 1800, 180U, 1000U);
    ev::DistanceTestController controller(makeConfig(300U, 8000, 3000, profile));
    qualifyAndStart(controller, 0U);

    // Pre-approach boundary: 1199 stays CRUISE at full 300 permille.
    const ev::DistanceTestStep beforeApproach = controller.update(200U, false, 1199);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::CRUISE),
                          static_cast<int>(beforeApproach.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(300U, beforeApproach.output.magnitudePermille());

    // Exact approach threshold: 1200 enters APPROACH smoothly without step jump.
    const ev::DistanceTestStep atApproach = controller.update(220U, false, 1200);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::APPROACH),
                          static_cast<int>(atApproach.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(300U, atApproach.output.magnitudePermille());

    // Mid-approach (1500 = halfway between 1200 and 1800 -> spatial target 240).
    // Give 200 ms so 1000 permille/s slew easily reaches 240.
    const ev::DistanceTestStep midApproach = controller.update(420U, false, 1500);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::APPROACH),
                          static_cast<int>(midApproach.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(240U, midApproach.output.magnitudePermille());

    // Simulate 5-tick encoder backlash drop (1500 -> 1495): phase stays APPROACH
    // and effort must NOT tick back upward.
    const ev::DistanceTestStep backlashApproach = controller.update(440U, false, 1495);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::APPROACH),
                          static_cast<int>(backlashApproach.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(240U, backlashApproach.output.magnitudePermille());

    // One tick before predicted contact: still APPROACH.
    const ev::DistanceTestStep preContact = controller.update(640U, false, 1799);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::APPROACH),
                          static_cast<int>(preContact.forwardPhase));
    TEST_ASSERT_TRUE(preContact.output.magnitudePermille() >= 180U);
    TEST_ASSERT_TRUE(preContact.output.magnitudePermille() <= 240U);

    // Exact predicted contact tick: enters CONTACT_PUSH at 180 permille.
    const ev::DistanceTestStep atContact = controller.update(660U, false, 1800);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(atContact.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, atContact.output.magnitudePermille());

    // Simulate impact recoil (1800 -> 1790): never regresses to APPROACH or raises effort.
    const ev::DistanceTestStep recoil = controller.update(680U, false, 1790);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(recoil.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, recoil.output.magnitudePermille());

    // Exact PUSH_RAMP & FORWARD_BRAKING 1-tick boundaries (with Strategy B enabled):
    const ev::BottleMotionProfileConfig rampProf =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1200, 1800, 180U, 1000U, 2300, 1000, 240U, 1000U);
    ev::DistanceTestController rampCtrl(makeConfig(300U, 8000, 3000, rampProf));
    qualifyAndStart(rampCtrl, 0U);
    rampCtrl.update(200U, false, 1200);
    rampCtrl.update(500U, false, 1800);  // settled at 180 in CONTACT_PUSH
    const ev::DistanceTestStep preRamp = rampCtrl.update(600U, false, 2299);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(preRamp.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, preRamp.output.magnitudePermille());
    const ev::DistanceTestStep onRamp = rampCtrl.update(620U, false, 2300);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
        static_cast<int>(onRamp.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, onRamp.output.magnitudePermille());
    const ev::DistanceTestStep preStop = rampCtrl.update(1000U, false, 7999);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                          static_cast<int>(preStop.state));
    TEST_ASSERT_EQUAL_UINT16(240U, preStop.output.magnitudePermille());
    const ev::DistanceTestStep atStop = rampCtrl.update(1020U, false, 8000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(atStop.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::NONE),
                          static_cast<int>(atStop.forwardPhase));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Brake),
                          static_cast<int>(atStop.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, atStop.output.magnitudePermille());
}

// 5. Effort changes respect both temporal slew limits, spatial limits, 20 ms cadence, and wraparound.
void test_effort_respects_time_and_distance_slew_limits_and_millis_wrap(void) {
    // Configure 100 permille/s ramp-down, 50 permille/s ramp-up.
    const ev::BottleMotionProfileConfig profile =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1000, 1600, 180U, 100U, 2200, 600, 240U, 50U);
    ev::DistanceTestController controller(makeConfig(300U, 8000, 3000, profile));

    // Start near 32-bit millis() wraparound (0xFFFFFF00U) to verify modular safety.
    const uint32_t bootMs = 0xFFFFFF00U;
    qualifyAndStart(controller, bootMs);
    uint32_t nowMs = bootMs + 160U;  // wraps cleanly across 0xFFFFFFFF -> 0x00000060

    // Enter contact zone at `nowMs`: entry pass itself must NOT jump effort using
    // prior CRUISE time; effort starts at 300 and slews strictly from entry onward.
    const ev::DistanceTestStep entryStep = controller.update(nowMs, false, 1600);
    TEST_ASSERT_EQUAL_UINT16(300U, entryStep.output.magnitudePermille());

    // Step 1 ms at a time for 1000 ms to test both 20 ms coalescing and 100 permille/s rate.
    uint16_t prevEffort = 300U;
    uint32_t changeCount = 0U;
    for (uint32_t ms = 1U; ms <= 1000U; ++ms) {
        const ev::DistanceTestStep step =
            controller.update(nowMs + ms, false, 1600 + static_cast<int32_t>(ms / 10U));
        TEST_ASSERT_TRUE(step.output.magnitudePermille() <= prevEffort);
        if (step.output.magnitudePermille() != prevEffort) {
            // At 100 permille/s and 20 ms period, each step drops by exactly 2 permille.
            TEST_ASSERT_EQUAL_UINT16(2U, prevEffort - step.output.magnitudePermille());
            prevEffort = step.output.magnitudePermille();
            ++changeCount;
        }
    }
    // Over 1000 ms at 20 ms cadence: 50 updates * 2 permille = 100 permille drop (300 -> 200).
    TEST_ASSERT_EQUAL_UINT32(50U, changeCount);
    TEST_ASSERT_EQUAL_UINT16(200U, prevEffort);

    // Next 250 ms finishes the remaining 20 permille drop to 180 and clamps at 180.
    nowMs += 1000U;
    const ev::DistanceTestStep settledContact =
        controller.update(nowMs + 250U, false, 2000);
    TEST_ASSERT_EQUAL_UINT16(180U, settledContact.output.magnitudePermille());

    // Now test sub-permille-per-step remainder accumulation at 25 permille/s (0.5 permille per 20 ms).
    const ev::BottleMotionProfileConfig slowUpProfile =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1000, 1200, 180U, 500U, 1500, 100, 220U, 25U);
    ev::DistanceTestController slowUp(makeConfig(300U, 8000, 3000, slowUpProfile));
    qualifyAndStart(slowUp, 0U);
    slowUp.update(300U, false, 1250);  // enters CONTACT_PUSH at 300 ms (still 300 permille)
    TEST_ASSERT_EQUAL_UINT16(
        180U, slowUp.update(600U, false, 1400).output.magnitudePermille());

    // Enter PUSH_RAMP at 620 ms with ticks past full spatial span (1600 -> spatial target 220):
    // Entry pass holds 180; +20 ms (640) accumulates 0.5 permille (holds 180); +40 ms (660) reaches 181!
    const ev::DistanceTestStep rampEnter = slowUp.update(620U, false, 1600);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
                          static_cast<int>(rampEnter.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, rampEnter.output.magnitudePermille());
    const ev::DistanceTestStep step1 = slowUp.update(640U, false, 1610);
    TEST_ASSERT_EQUAL_UINT16(180U, step1.output.magnitudePermille());
    const ev::DistanceTestStep step2 = slowUp.update(660U, false, 1620);
    TEST_ASSERT_EQUAL_UINT16(181U, step2.output.magnitudePermille());
}

// 6 & 7. Strategy A never enters PUSH_RAMP and keeps effort bounded through forward stop.
void test_strategy_a_never_activates_push_ramp_and_preserves_reversal(void) {
    ev::BottleProfileGeometryInputs in = validRegionalInputs(true, false);
    const ev::BottleMotionProfileBuildResult built =
        ev::buildBottleMotionProfile(in);
    TEST_ASSERT_TRUE(built.ok);
    TEST_ASSERT_TRUE(built.profile.enabled);
    TEST_ASSERT_FALSE(built.profile.enablePushRamp);

    ev::DistanceTestController controller(
        makeConfig(300U, 8000, 3000, built.profile));
    qualifyAndStart(controller, 0U);

    // Advance from predicted contact (1800) all the way to 7999 over 12 seconds:
    // phase must stay CONTACT_PUSH and effort must stay strictly at 180 permille.
    uint32_t tMs = 200U;
    for (int32_t ticks = 200; ticks < 8000; ticks += 200) {
        tMs += 200U;
        const ev::DistanceTestStep step = controller.update(tMs, false, ticks);
        TEST_ASSERT_TRUE(step.output.magnitudePermille() >= 180U);
        TEST_ASSERT_TRUE(step.output.magnitudePermille() <= 300U);
        TEST_ASSERT_TRUE(step.forwardPhase !=
                         ev::DistanceTestForwardPhase::PUSH_RAMP);
        if (ticks >= 1800) {
            TEST_ASSERT_EQUAL_INT(
                static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
                static_cast<int>(step.forwardPhase));
            TEST_ASSERT_EQUAL_UINT16(180U, step.output.magnitudePermille());
        }
    }

    // Forward stop -> Brake -> Settle -> Reverse -> Brake -> Settle -> Finished.
    tMs += 20U;
    const ev::DistanceTestStep fwdBrake = controller.update(tMs, false, 8000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(fwdBrake.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Brake),
                          static_cast<int>(fwdBrake.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, fwdBrake.output.magnitudePermille());

    const ev::DistanceTestStep fwdSettle =
        controller.update(tMs + 500U, false, 8030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_SETTLING),
                          static_cast<int>(fwdSettle.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(fwdSettle.output.mode()));

    const ev::DistanceTestStep revDrive =
        controller.update(tMs + 1000U, false, 8030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(revDrive.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveReverse),
                          static_cast<int>(revDrive.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(300U, revDrive.output.magnitudePermille());
    TEST_ASSERT_EQUAL_INT32(8030, controller.reverseStartTicks());

    const ev::DistanceTestStep revBrake =
        controller.update(tMs + 1500U, false, 5030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_BRAKING),
                          static_cast<int>(revBrake.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Brake),
                          static_cast<int>(revBrake.output.mode()));

    const ev::DistanceTestStep revSettle =
        controller.update(tMs + 2000U, false, 5010);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_SETTLING),
                          static_cast<int>(revSettle.state));

    const ev::DistanceTestStep done =
        controller.update(tMs + 2500U, false, 5010);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(done.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(done.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, done.output.magnitudePermille());

    // Also verify Strategy A at the 900-permille distance-test ceiling (`900 -> 180`).
    ev::BottleProfileGeometryInputs in900 = validRegionalInputs(true, false);
    in900.normalEffortPermille = 900U;
    in900.rampDownPermillePerSec = 1200U;
    const ev::BottleMotionProfileBuildResult built900 =
        ev::buildBottleMotionProfile(in900);
    TEST_ASSERT_TRUE(built900.ok);
    ev::DistanceTestController ctrl900(
        makeConfig(900U, 8000, 3000, built900.profile));
    qualifyAndStart(ctrl900, 0U);
    TEST_ASSERT_EQUAL_UINT16(
        900U, ctrl900.update(200U, false, 1000).output.magnitudePermille());
    ctrl900.update(220U, false, 1200);  // enters APPROACH
    const ev::DistanceTestStep mid900 = ctrl900.update(520U, false, 1500);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::APPROACH),
                          static_cast<int>(mid900.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(540U, mid900.output.magnitudePermille());
    const ev::DistanceTestStep contact900 = ctrl900.update(840U, false, 1800);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(contact900.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, contact900.output.magnitudePermille());
}

// 8. Passing bottle position never allows unrestricted acceleration or stall surge.
void test_no_unrestricted_acceleration_after_contact_and_no_surge_on_stall(void) {
    // Reject any attempt to set push ceiling above normal effort, even if push ramp is off.
    ev::BottleProfileGeometryInputs overCeilingOff = validRegionalInputs(true, false);
    overCeilingOff.pushRampEffortCeilingPermille = 301U;
    TEST_ASSERT_FALSE(ev::buildBottleMotionProfile(overCeilingOff).ok);

    ev::BottleProfileGeometryInputs overCeilingOn = validRegionalInputs(true, true);
    overCeilingOn.pushRampEffortCeilingPermille = 450U;
    const ev::BottleMotionProfileBuildResult badRes =
        ev::buildBottleMotionProfile(overCeilingOn);
    TEST_ASSERT_FALSE(badRes.ok);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::EffortBoundsInvalid),
        static_cast<int>(badRes.error));
    // Fail-closed sentinel also makes DistanceTestConfig invalid.
    TEST_ASSERT_FALSE(
        ev::distanceTestConfigValid(makeConfig(300U, 8000, 3000, badRes.profile)));

    // Reject immediate ramp right at contact (`pushRampStartTicks <= predictedContactTicks`).
    const ev::BottleMotionProfileConfig immediateAtContact =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1200, 1800, 180U, 300U, 1800, 1000, 240U, 120U);
    TEST_ASSERT_FALSE(
        ev::distanceTestConfigValid(makeConfig(300U, 8000, 3000, immediateAtContact)));

    // With valid Strategy B enabled, verify that stalling right at `pushRampStartTicks`
    // NEVER increases effort and cleanly trips NoEncoderProgress to Disabled.
    const ev::BottleMotionProfileBuildResult validB =
        ev::buildBottleMotionProfile(validRegionalInputs(true, true));
    TEST_ASSERT_TRUE(validB.ok);
    ev::DistanceTestController controller(
        makeConfig(300U, 8000, 3000, validB.profile));
    qualifyAndStart(controller, 0U);

    // Enter APPROACH at 500 ms (1200 ticks), reach contact at 700 ms (240 permille),
    // and finish slewing to 180 permille by 900 ms (400 ms * 300 permille/s = 120 drop).
    controller.update(500U, false, 1200);
    const ev::DistanceTestStep midDrop = controller.update(700U, false, 1800);
    TEST_ASSERT_EQUAL_UINT16(240U, midDrop.output.magnitudePermille());
    const ev::DistanceTestStep atContact = controller.update(900U, false, 2000);
    TEST_ASSERT_EQUAL_UINT16(180U, atContact.output.magnitudePermille());

    // Reach `pushRampStartTicks` (2300) and then stall completely against the bottle.
    const ev::DistanceTestStep stallStart = controller.update(1100U, false, 2300);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
                          static_cast<int>(stallStart.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, stallStart.output.magnitudePermille());

    // While stalled for 1480 ms (< 1500 ms timeout), effort stays strictly at 180 (zero surge!).
    for (uint32_t dt = 100U; dt <= 1400U; dt += 100U) {
        const ev::DistanceTestStep stalled =
            controller.update(1100U + dt, false, 2300);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                              static_cast<int>(stalled.state));
        TEST_ASSERT_EQUAL_UINT16(180U, stalled.output.magnitudePermille());
    }

    // At +1500 ms without progress, controller latches NoEncoderProgress and disables motor.
    const ev::DistanceTestStep faulted = controller.update(2600U, false, 2300);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(faulted.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(faulted.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(faulted.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, faulted.output.magnitudePermille());

    // Late-settle case: if approach ramp-down has NOT yet reached contactPushEffortPermille
    // when ticks pass pushRampStartTicks (2300), controller must finish slewing down to 180
    // first and anchor PUSH_RAMP spatial progress at the tick where 180 was actually reached
    // (no spatial step-jump).
    const ev::BottleMotionProfileConfig slowDownProf =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1200, 1800, 180U, 100U, 2300, 1000, 240U, 500U);
    ev::DistanceTestController lateCtrl(
        makeConfig(300U, 8000, 3000, slowDownProf));
    qualifyAndStart(lateCtrl, 0U);
    lateCtrl.update(200U, false, 1200);  // enters APPROACH at 300 permille
    // At +600 ms (800 ms), ticks=2400 (> pushRampStartTicks=2300), effort is 240 (> 180):
    // must remain in CONTACT_PUSH slewing DOWN, not enter PUSH_RAMP!
    const ev::DistanceTestStep stillDown = lateCtrl.update(800U, false, 2400);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(stillDown.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(240U, stillDown.output.magnitudePermille());
    // At +600 ms more (1400 ms), ticks=2600, effort reaches 180 in CONTACT_PUSH.
    const ev::DistanceTestStep settledLate = lateCtrl.update(1400U, false, 2600);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(settledLate.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, settledLate.output.magnitudePermille());
    // Next pass (1420 ms, ticks=2610) enters PUSH_RAMP anchored at 2600 (spatial target =
    // 180 + (60 * 10)/1000 = 180, NOT 180 + (60 * 310)/1000 = 198!).
    const ev::DistanceTestStep lateRampEnter = lateCtrl.update(1420U, false, 2610);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
                          static_cast<int>(lateRampEnter.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, lateRampEnter.output.magnitudePermille());
    const ev::DistanceTestStep lateRampNext = lateCtrl.update(1440U, false, 2610);
    TEST_ASSERT_EQUAL_UINT16(180U, lateRampNext.output.magnitudePermille());
}

// 9 & 12. Faults in every bottle phase and boot/terminal states always disable motor.
void test_encoder_failures_timeouts_and_safe_motor_disable_across_all_states(void) {
    const ev::BottleMotionProfileBuildResult validA =
        ev::buildBottleMotionProfile(validRegionalInputs(true, false));
    TEST_ASSERT_TRUE(validA.ok);
    const ev::DistanceTestConfig cfg =
        ev::DistanceTestConfig(300U, 8000, 3000, 500U, 500U, 3000U, 1500U, 5000U,
                               ev::kDefaultStartTriggerConfig, validA.profile);

    // Before begin(): POWER_OFF -> Disabled.
    ev::DistanceTestController controller(cfg);
    const ev::DistanceTestStep powerOff = controller.update(0U, true, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::POWER_OFF),
                          static_cast<int>(powerOff.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(powerOff.output.mode()));

    // Boot-held trigger: stays INITIALIZING and Disabled.
    controller.begin(0U);
    for (uint32_t t = 0U; t <= 1000U; t += 100U) {
        const ev::DistanceTestStep held = controller.update(t, true, 500);
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::INITIALIZING),
                              static_cast<int>(held.state));
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                              static_cast<int>(held.output.mode()));
    }

    // Pre-run wheel bump before trigger press must NOT skip CRUISE once reset occurs.
    controller.update(1100U, false, 3000);
    const ev::DistanceTestStep ready = controller.update(1200U, false, 3000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::WAITING_FOR_TRIGGER),
                          static_cast<int>(ready.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(ready.output.mode()));

    controller.update(1220U, true, 3000);
    controller.update(1240U, true, 3000);
    const ev::DistanceTestStep started = controller.update(1260U, true, 3000);
    TEST_ASSERT_TRUE(started.resetEncoderThisPass);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestForwardPhase::CRUISE),
                          static_cast<int>(started.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(300U, started.output.magnitudePermille());

    // Wrong-way (negative) encoder counts in CONTACT_PUSH still latch NoEncoderProgress.
    controller.update(1500U, false, 1800);
    controller.update(2000U, false, 1790);
    controller.update(2500U, false, 1750);
    const ev::DistanceTestStep wrongWayFault = controller.update(3000U, false, 1700);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(wrongWayFault.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(wrongWayFault.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(wrongWayFault.output.mode()));

    // Creeping forward too slowly in CONTACT_PUSH still hits hard DriveTimeout (5000 ms).
    ev::DistanceTestController slowController(cfg);
    qualifyAndStart(slowController, 0U);
    for (uint32_t t = 500U; t < 5160U; t += 500U) {
        const ev::DistanceTestStep s =
            slowController.update(t, false, static_cast<int32_t>(t / 2U));
        TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                              static_cast<int>(s.state));
    }
    const ev::DistanceTestStep timedOut = slowController.update(5160U, false, 2600);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(timedOut.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DriveTimeout),
                          static_cast<int>(timedOut.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(timedOut.output.mode()));

    // Terminal FAULT never retriggers even after fresh release and press.
    slowController.update(5300U, false, 2600);
    slowController.update(5450U, true, 2600);
    const ev::DistanceTestStep afterFaultPress =
        slowController.update(5550U, true, 2600);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(afterFaultPress.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(afterFaultPress.output.mode()));

    // Equal normal and contact effort (`300 == 300`) works cleanly without div-by-zero,
    // and non-settling turnaround still latches `DidNotSettle` with motor Disabled.
    const ev::BottleMotionProfileConfig flatBottle =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(
            1200, 1800, 300U, 300U, 2300, 1000, 300U, 120U);
    ev::DistanceTestController unsettleCtrl(
        makeConfig(300U, 8000, 3000, flatBottle));
    qualifyAndStart(unsettleCtrl, 0U);
    TEST_ASSERT_EQUAL_UINT16(
        300U, unsettleCtrl.update(300U, false, 1500).output.magnitudePermille());
    TEST_ASSERT_EQUAL_UINT16(
        300U, unsettleCtrl.update(600U, false, 2600).output.magnitudePermille());
    unsettleCtrl.update(900U, false, 8000);   // enters FORWARD_BRAKING
    unsettleCtrl.update(1400U, false, 8010);  // enters FORWARD_SETTLING at 1400 ms
    for (uint32_t dt = 200U; dt < 3000U; dt += 200U) {
        unsettleCtrl.update(1400U + dt, false,
                            8010 + static_cast<int32_t>(dt / 200U));
    }
    const ev::DistanceTestStep didNotSettle =
        unsettleCtrl.update(4400U, false, 8030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(didNotSettle.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DidNotSettle),
                          static_cast<int>(didNotSettle.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(didNotSettle.output.mode()));
}

// 11. Invalid geometry, effort, slew, NaN/Inf, and integer-extreme configurations are rejected.
void test_invalid_configurations_and_overlapping_boundaries_are_rejected(void) {
    const double nanVal = std::numeric_limits<double>::quiet_NaN();
    const double infVal = std::numeric_limits<double>::infinity();

    // NaN / Inf inputs.
    ev::BottleProfileGeometryInputs nanIn = validRegionalInputs(true, false);
    nanIn.pusherContactLeadM = nanVal;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::NonFiniteValue),
        static_cast<int>(ev::buildBottleMotionProfile(nanIn).error));

    ev::BottleProfileGeometryInputs infIn = validRegionalInputs(true, false);
    infIn.approachMarginM = infVal;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::NonFiniteValue),
        static_cast<int>(ev::buildBottleMotionProfile(infIn).error));

    // Invalid tournament level enum value.
    ev::BottleProfileGeometryInputs badLevel = validRegionalInputs(true, false);
    badLevel.tournamentLevel = static_cast<ev::TournamentLevel>(99);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::InvalidTournamentLevel),
        static_cast<int>(ev::buildBottleMotionProfile(badLevel).error));

    // Zero or negative rollout scale.
    ev::BottleProfileGeometryInputs zeroScale = validRegionalInputs(true, false);
    zeroScale.distancePerEncoderTickM = 0.0;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::InvalidRolloutScale),
        static_cast<int>(ev::buildBottleMotionProfile(zeroScale).error));

    // Custom bottle start at/beyond Target Point or <= 0.
    ev::BottleProfileGeometryInputs pastTarget = validRegionalInputs(true, false);
    pastTarget.useCustomBottleStartDistance = true;
    pastTarget.customBottleStartDistanceM = 5.00;  // == targetDistanceM
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::BottleStartOutOfRange),
        static_cast<int>(ev::buildBottleMotionProfile(pastTarget).error));

    // Pusher offset exceeding 0.80 m Division C vehicle length limit.
    ev::BottleProfileGeometryInputs hugeOffset = validRegionalInputs(true, false);
    hugeOffset.pusherContactLeadM = 0.85;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::PusherOffsetOutOfRange),
        static_cast<int>(ev::buildBottleMotionProfile(hugeOffset).error));

    // Approach starting before minimum initial cruise boundary.
    ev::BottleProfileGeometryInputs earlyApproach = validRegionalInputs(true, false);
    earlyApproach.approachMarginM = 1.60;  // 1.80 - 1.60 = 0.20 < 0.30 minCruise
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::ApproachStartsBeforeMinCruise),
        static_cast<int>(ev::buildBottleMotionProfile(earlyApproach).error));

    // Predicted contact too close to forward stop.
    ev::BottleProfileGeometryInputs closeToStop = validRegionalInputs(true, false);
    closeToStop.useCustomBottleStartDistance = true;
    closeToStop.customBottleStartDistanceM = 4.90;
    closeToStop.forwardDistanceM = 5.20;  // 5.20 - 4.70 = 0.50 ok; make lead -0.10 -> 5.20 - 5.00 = 0.20 < 0.50
    closeToStop.pusherContactLeadM = -0.10;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::ContactTooCloseToForwardStop),
        static_cast<int>(ev::buildBottleMotionProfile(closeToStop).error));

    // Push ramp extending past forward stop.
    ev::BottleProfileGeometryInputs rampPastStop = validRegionalInputs(true, true);
    rampPastStop.pushRampSpanM = 6.00;  // 1.80 + 0.50 + 6.00 = 8.30 > 8.00
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::PushRampWindowInvalid),
        static_cast<int>(ev::buildBottleMotionProfile(rampPastStop).error));

    // Contact effort below minimum safe floor (50 permille) or above normal effort.
    ev::BottleProfileGeometryInputs tooLowEffort = validRegionalInputs(true, false);
    tooLowEffort.contactPushEffortPermille = 49U;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::EffortBoundsInvalid),
        static_cast<int>(ev::buildBottleMotionProfile(tooLowEffort).error));

    ev::BottleProfileGeometryInputs invertedEffort = validRegionalInputs(true, false);
    invertedEffort.contactPushEffortPermille = 310U;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::EffortBoundsInvalid),
        static_cast<int>(ev::buildBottleMotionProfile(invertedEffort).error));

    // Slew rates out of range.
    ev::BottleProfileGeometryInputs badRate = validRegionalInputs(true, true);
    badRate.rampUpPermillePerSec = 0U;
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::RampRateInvalid),
        static_cast<int>(ev::buildBottleMotionProfile(badRate).error));

    // Sub-tick approach margin that collapses onto predictedContactTicks after rounding.
    ev::BottleProfileGeometryInputs subTick = validRegionalInputs(true, false);
    subTick.distancePerEncoderTickM = 0.01;  // 10 mm/tick
    subTick.approachMarginM = 0.001;         // 1 mm -> rounds to same tick!
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::BottleProfileBuildError::TickBoundaryInvalid),
        static_cast<int>(ev::buildBottleMotionProfile(subTick).error));

    // Signed 32-bit integer extremes in tick validation must reject without UB.
    const ev::BottleMotionProfileConfig extremeTicks(
        true, std::numeric_limits<int32_t>::min(),
        std::numeric_limits<int32_t>::max(), 180U, 300U, true,
        std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::max(),
        240U, 120U);
    ev::DistanceTestController badCtrl(makeConfig(300U, 8000, 3000, extremeTicks));
    badCtrl.begin(0U);
    const ev::DistanceTestStep badStep = badCtrl.update(0U, false, 0);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(badStep.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::InvalidConfig),
                          static_cast<int>(badStep.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(badStep.output.mode()));
}

// Synthetic forward-leg simulations across Disabled, Strategy A, and Strategy B.
void test_synthetic_forward_leg_simulations_and_representative_traces(void) {
    // Simple deterministic kinematic plant for host simulation:
    //   ticks_advance_per_100ms = commanded_permille / 6  (e.g. 300 -> 50 ticks/100ms = 0.50 m/s,
    //                                                           180 -> 30 ticks/100ms = 0.30 m/s,
    //                                                           240 -> 40 ticks/100ms = 0.40 m/s)
    const ev::BottleMotionProfileConfig disabledProf =
        ev::buildBottleMotionProfile(validRegionalInputs(false, false)).profile;
    const ev::BottleMotionProfileConfig strategyAProf =
        ev::buildBottleMotionProfile(validRegionalInputs(true, false)).profile;
    const ev::BottleMotionProfileConfig strategyBProf =
        ev::buildBottleMotionProfile(validRegionalInputs(true, true)).profile;

    const ev::BottleMotionProfileConfig profiles[3] = {
        disabledProf, strategyAProf, strategyBProf};
    const char* names[3] = {"DISABLED_BASELINE", "STRATEGY_A_CONSERVATIVE_PUSH",
                            "STRATEGY_B_BOUNDED_PUSH_RAMP"};

    for (int modeIdx = 0; modeIdx < 3; ++modeIdx) {
        ev::DistanceTestController ctrl(
            makeConfig(300U, 8000, 3000, profiles[modeIdx]));
        qualifyAndStart(ctrl, 0U);

        uint32_t tMs = 160U;
        int32_t ticks = 0;
        uint16_t effort = 300U;
        bool sawCruise = false;
        bool sawApproach = false;
        bool sawContactPush = false;
        bool sawPushRamp = false;
        bool reachedForwardBrake = false;

        std::printf("\n--- Synthetic Forward Leg: %s ---\n", names[modeIdx]);
        std::printf("t_ms,ticks,phase,permille,target_ticks\n");

        ev::DistanceTestForwardPhase lastLoggedPhase =
            ev::DistanceTestForwardPhase::NONE;

        for (int stepIdx = 0; stepIdx < 400; ++stepIdx) {
            const ev::DistanceTestStep step = ctrl.update(tMs, false, ticks);
            if (step.state == ev::DistanceTestState::FORWARD_BRAKING) {
                std::printf("%lu,%ld,FORWARD_BRAKING,%u,8000\n",
                            static_cast<unsigned long>(tMs),
                            static_cast<long>(ticks),
                            static_cast<unsigned>(step.output.magnitudePermille()));
                reachedForwardBrake = true;
                break;
            }
            TEST_ASSERT_EQUAL_INT(
                static_cast<int>(ev::DistanceTestState::FORWARD_DRIVING),
                static_cast<int>(step.state));

            effort = step.output.magnitudePermille();
            TEST_ASSERT_TRUE(effort <= 300U);
            if (modeIdx > 0) {
                TEST_ASSERT_TRUE(effort >= 180U);
            }

            if (step.forwardPhase == ev::DistanceTestForwardPhase::CRUISE) {
                sawCruise = true;
            } else if (step.forwardPhase == ev::DistanceTestForwardPhase::APPROACH) {
                sawApproach = true;
            } else if (step.forwardPhase ==
                       ev::DistanceTestForwardPhase::CONTACT_PUSH) {
                sawContactPush = true;
            } else if (step.forwardPhase == ev::DistanceTestForwardPhase::PUSH_RAMP) {
                sawPushRamp = true;
                TEST_ASSERT_TRUE(effort <= 240U);
            }

            if (step.forwardPhase != lastLoggedPhase || (stepIdx % 25 == 0)) {
                std::printf("%lu,%ld,%s,%u,8000\n",
                            static_cast<unsigned long>(tMs),
                            static_cast<long>(ticks),
                            ev::distanceTestForwardPhaseName(step.forwardPhase),
                            static_cast<unsigned>(effort));
                lastLoggedPhase = step.forwardPhase;
            }

            // Advance 100 ms in five 20 ms controller updates.
            for (int sub = 0; sub < 5; ++sub) {
                tMs += 20U;
                ticks += static_cast<int32_t>(effort / 30U);
                if (sub < 4 && ticks < 8000) {
                    const ev::DistanceTestStep subStep =
                        ctrl.update(tMs, false, ticks);
                    effort = subStep.output.magnitudePermille();
                }
            }
        }

        TEST_ASSERT_TRUE(reachedForwardBrake);
        if (modeIdx == 0) {
            TEST_ASSERT_FALSE(sawCruise);
            TEST_ASSERT_FALSE(sawApproach);
            TEST_ASSERT_FALSE(sawContactPush);
            TEST_ASSERT_FALSE(sawPushRamp);
        } else if (modeIdx == 1) {
            TEST_ASSERT_TRUE(sawCruise);
            TEST_ASSERT_TRUE(sawApproach);
            TEST_ASSERT_TRUE(sawContactPush);
            TEST_ASSERT_FALSE(sawPushRamp);
        } else {
            TEST_ASSERT_TRUE(sawCruise);
            TEST_ASSERT_TRUE(sawApproach);
            TEST_ASSERT_TRUE(sawContactPush);
            TEST_ASSERT_TRUE(sawPushRamp);
        }
    }
}

void test_exact_decimal_and_tick_rounding_boundaries_behave_cleanly(void) {
    // IEEE-754: 1.40 - 1.10 is 0.2999999999999998 < 0.30; must still satisfy
    // exact 0.30 m minimum initial cruise boundary.
    ev::BottleProfileGeometryInputs exactDec = validRegionalInputs(true, false);
    exactDec.useCustomBottleStartDistance = true;
    exactDec.customBottleStartDistanceM = 1.40;
    exactDec.pusherContactLeadM = 0.0;
    exactDec.approachMarginM = 1.10;
    exactDec.minCruiseBeforeApproachM = 0.30;
    TEST_ASSERT_TRUE(ev::buildBottleMotionProfile(exactDec).ok);

    // Fractional-tick sum reaching exact forwardDistanceM (1.5006 + 0.5006 + 5.9988 = 8.0000):
    // must not fail due to independent rounding of start + span exceeding 8000 ticks.
    ev::BottleProfileGeometryInputs exactRamp = validRegionalInputs(true, true);
    exactRamp.useCustomBottleStartDistance = true;
    exactRamp.customBottleStartDistanceM = 1.5006;
    exactRamp.pusherContactLeadM = 0.0;
    exactRamp.pushRampDelayAfterContactM = 0.5006;
    exactRamp.pushRampSpanM = 5.9988;
    const ev::BottleMotionProfileBuildResult rampBuilt =
        ev::buildBottleMotionProfile(exactRamp);
    TEST_ASSERT_TRUE(rampBuilt.ok);
    TEST_ASSERT_EQUAL_INT32(
        8000,
        rampBuilt.profile.pushRampStartTicks + rampBuilt.profile.pushRampSpanTicks);

    // Standalone `bottleMotionProfileValid` rejects out-of-range outer parameters.
    const ev::BottleMotionProfileConfig validProf =
        ev::BottleMotionProfileConfig::conservativePush(1200, 1800, 180U, 300U);
    TEST_ASSERT_FALSE(ev::bottleMotionProfileValid(
        validProf, ev::kDistanceTestMaxEffortPermille + 1U, 8000));
    TEST_ASSERT_FALSE(ev::bottleMotionProfileValid(
        validProf, 300U, ev::kDistanceTestMaxTargetTicks + 1));
}

// 13. Approach diagnostics explain a contact effort that arrives late: the
// temporal slew limit, not the spatial ramp, is what delayed it.
void test_approach_diagnostics_report_late_contact_effort(void) {
    const ev::BottleMotionProfileConfig profile =
        ev::BottleMotionProfileConfig::conservativePush(1200, 1800, 180U, 300U);
    ev::DistanceTestController controller(makeConfig(300U, 8000, 3000, profile));
    qualifyAndStart(controller, 0U);

    controller.update(200U, false, 1200);  // APPROACH entered at 300 permille
    controller.update(300U, false, 1500);  // 270
    controller.update(400U, false, 1799);  // 240
    const ev::DistanceTestStep atContact = controller.update(500U, false, 1800);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(atContact.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(210U, atContact.output.magnitudePermille());
    TEST_ASSERT_TRUE(atContact.predictedContactCrossedThisPass);

    const ev::DistanceTestApproachDiagnostics& late = controller.approachDiagnostics();
    TEST_ASSERT_TRUE(late.predictedContactCrossed);
    TEST_ASSERT_EQUAL_INT32(1800, late.predictedContactTicks);
    TEST_ASSERT_EQUAL_INT32(1800, late.predictedContactEncoderTicks);
    TEST_ASSERT_EQUAL_UINT32(500U, late.predictedContactAtMs);
    TEST_ASSERT_EQUAL_UINT16(210U, late.commandedEffortAtPredictedContactPermille);
    TEST_ASSERT_FALSE(late.contactEffortReachedAtOrBeforePredictedContact);
    TEST_ASSERT_FALSE(late.contactEffortReached);
    TEST_ASSERT_TRUE(late.approachEntered);
    TEST_ASSERT_EQUAL_INT32(1200, late.approachStartTicks);
    TEST_ASSERT_EQUAL_UINT16(300U, late.effortAtApproachEntryPermille);
    // 600 ticks over 300 ms is 2000 ticks/s. The intended 120-permille drop at
    // 300 permille/s needs 400 ms but only 300 ms of approach travel existed.
    TEST_ASSERT_TRUE(late.approachAverageRateValid);
    TEST_ASSERT_EQUAL_INT32(2000, late.approachAverageTicksPerSec);
    TEST_ASSERT_TRUE(late.approachFeasibilityAvailable);
    TEST_ASSERT_EQUAL_INT32(400, late.requiredRampTimeMs);
    TEST_ASSERT_EQUAL_INT32(300, late.availableApproachTimeMs);
    TEST_ASSERT_TRUE(late.requiredRampTimeMs > late.availableApproachTimeMs);

    // Contact effort arrives 100 ms after predicted contact, at the same
    // encoder position (the vehicle was still short of any further progress).
    const ev::DistanceTestStep lateEffort = controller.update(600U, false, 1800);
    TEST_ASSERT_EQUAL_UINT16(180U, lateEffort.output.magnitudePermille());
    TEST_ASSERT_FALSE(lateEffort.predictedContactCrossedThisPass);
    TEST_ASSERT_TRUE(controller.approachDiagnostics().contactEffortReached);
    TEST_ASSERT_EQUAL_UINT32(600U, controller.approachDiagnostics().contactEffortReachedAtMs);
    TEST_ASSERT_EQUAL_INT32(1800, controller.approachDiagnostics().contactEffortReachedTicks);

    // The summary survives the forward-stop transition (it is retained for the
    // one-shot telemetry line) and is flagged exactly once, on that pass.
    const ev::DistanceTestStep stopped = controller.update(620U, false, 8000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FORWARD_BRAKING),
                          static_cast<int>(stopped.state));
    TEST_ASSERT_TRUE(stopped.approachSummaryThisPass);
    TEST_ASSERT_TRUE(controller.approachDiagnostics().predictedContactCrossed);
    TEST_ASSERT_EQUAL_UINT32(600U, controller.approachDiagnostics().contactEffortReachedAtMs);
}

// 14. When the slew keeps up, the diagnostics say so: contact effort is
// commanded exactly on the predicted-contact pass and feasibility is true.
void test_approach_diagnostics_report_effort_reached_at_contact(void) {
    const ev::BottleMotionProfileConfig profile =
        ev::BottleMotionProfileConfig::conservativePush(1200, 1800, 180U, 1200U);
    ev::DistanceTestController controller(makeConfig(300U, 8000, 3000, profile));
    qualifyAndStart(controller, 0U);

    controller.update(200U, false, 1200);  // 300
    controller.update(300U, false, 1500);  // 240
    controller.update(400U, false, 1799);  // 181
    const ev::DistanceTestStep contact = controller.update(500U, false, 1800);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(contact.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, contact.output.magnitudePermille());
    TEST_ASSERT_TRUE(contact.predictedContactCrossedThisPass);

    const ev::DistanceTestApproachDiagnostics& diag = controller.approachDiagnostics();
    TEST_ASSERT_TRUE(diag.contactEffortReachedAtOrBeforePredictedContact);
    TEST_ASSERT_TRUE(diag.contactEffortReached);
    TEST_ASSERT_EQUAL_UINT32(500U, diag.contactEffortReachedAtMs);
    TEST_ASSERT_EQUAL_UINT16(180U, diag.commandedEffortAtPredictedContactPermille);
    TEST_ASSERT_TRUE(diag.approachFeasibilityAvailable);
    TEST_ASSERT_EQUAL_INT32(100, diag.requiredRampTimeMs);  // 120 permille at 1200/s
    TEST_ASSERT_EQUAL_INT32(300, diag.availableApproachTimeMs);
    TEST_ASSERT_TRUE(diag.approachAverageRateValid);
    TEST_ASSERT_EQUAL_INT32(2000, diag.approachAverageTicksPerSec);
}

// 15. The optional forward-stop endpoint compensation is independently
// configurable, signed, validated, and derives the reverse leg from the forward
// leg so the settled turnaround returns the Measurement Point to the Target
// Point.
void test_forward_stop_endpoint_compensation_derives_both_legs(void) {
    const ev::DistanceTestLegTargets none =
        ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.0, 0.0);
    TEST_ASSERT_TRUE(none.ok);
    TEST_ASSERT_TRUE(std::fabs(none.forwardDistanceM - 8.0) < 1e-12);
    TEST_ASSERT_TRUE(std::fabs(none.reverseDistanceM - 3.0) < 1e-12);

    const ev::DistanceTestLegTargets positive =
        ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.0, 0.15);
    TEST_ASSERT_TRUE(positive.ok);
    TEST_ASSERT_TRUE(std::fabs(positive.forwardDistanceM - 8.15) < 1e-12);
    TEST_ASSERT_TRUE(std::fabs(positive.reverseDistanceM - 3.15) < 1e-12);

    const ev::DistanceTestLegTargets negative =
        ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.0, -0.25);
    TEST_ASSERT_TRUE(negative.ok);
    TEST_ASSERT_TRUE(std::fabs(negative.forwardDistanceM - 7.75) < 1e-12);
    TEST_ASSERT_TRUE(std::fabs(negative.reverseDistanceM - 2.75) < 1e-12);

    // A margin and a compensation can be nonzero together; the reverse leg stays
    // forward minus the Target Distance in every case.
    const ev::DistanceTestLegTargets mixed =
        ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.10, -0.05);
    TEST_ASSERT_TRUE(mixed.ok);
    TEST_ASSERT_TRUE(std::fabs(mixed.forwardDistanceM - 8.05) < 1e-12);
    TEST_ASSERT_TRUE(std::fabs(mixed.reverseDistanceM - 3.05) < 1e-12);

    // Range, sign and degenerate-geometry validation.
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.0, 0.8000001).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(5.0, 3.0, 0.0, -0.8000001).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(5.0, 3.0, -0.01, 0.0).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(1.0, 0.1, 0.0, -0.8).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(0.0, 3.0, 0.0, 0.0).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(5.0, 0.0, 0.0, 0.0).ok);
    TEST_ASSERT_FALSE(ev::deriveDistanceTestLegTargets(std::nan(""), 3.0, 0.0, 0.0).ok);

    // Millimetre tick conversion (1.0 mm/tick fixture) of the compensated legs.
    TEST_ASSERT_EQUAL_INT32(8150, ev::detail::metresToTicksConstexpr(positive.forwardDistanceM, 0.001));
    TEST_ASSERT_EQUAL_INT32(3150, ev::detail::metresToTicksConstexpr(positive.reverseDistanceM, 0.001));
    TEST_ASSERT_EQUAL_INT32(7750, ev::detail::metresToTicksConstexpr(negative.forwardDistanceM, 0.001));
    TEST_ASSERT_EQUAL_INT32(2750, ev::detail::metresToTicksConstexpr(negative.reverseDistanceM, 0.001));
    TEST_ASSERT_EQUAL_INT32(8001, ev::detail::metresToTicksConstexpr(8.0005, 0.001));

    // A compensated forward distance still builds a valid bottle profile.
    ev::BottleProfileGeometryInputs longer = validRegionalInputs(true, false);
    longer.forwardDistanceM = positive.forwardDistanceM;
    TEST_ASSERT_TRUE(ev::buildBottleMotionProfile(longer).ok);
    ev::BottleProfileGeometryInputs shorter = validRegionalInputs(true, false);
    shorter.forwardDistanceM = negative.forwardDistanceM;
    TEST_ASSERT_TRUE(ev::buildBottleMotionProfile(shorter).ok);
}

// 16. Strategy B: the push-effort ramp begins only after gentle contact effort
// is held, rises gradually, respects the configured ceiling, and never starts
// merely because the predicted-contact or bottle-start position was passed.
void test_strategy_b_ramp_is_gradual_bounded_and_after_contact(void) {
    const ev::BottleMotionProfileConfig profile =
        ev::BottleMotionProfileConfig::pushWithBoundedRamp(1200, 1800, 180U, 1000U,
                                                           2300, 1000, 240U, 120U);
    ev::DistanceTestController controller(makeConfig(300U, 8000, 3000, profile));
    qualifyAndStart(controller, 0U);

    controller.update(200U, false, 1200);  // APPROACH
    controller.update(300U, false, 1500);  // 240
    controller.update(400U, false, 1799);  // 181
    const ev::DistanceTestStep contact = controller.update(500U, false, 1800);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(contact.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, contact.output.magnitudePermille());

    // Past the Bottle Start Point (1800 ticks) but before the configured hold
    // distance: still gentle contact effort, no ramp.
    const ev::DistanceTestStep held = controller.update(520U, false, 2100);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::CONTACT_PUSH),
        static_cast<int>(held.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, held.output.magnitudePermille());

    const ev::DistanceTestStep rampStart = controller.update(540U, false, 2300);
    TEST_ASSERT_EQUAL_INT(
        static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
        static_cast<int>(rampStart.forwardPhase));
    TEST_ASSERT_EQUAL_UINT16(180U, rampStart.output.magnitudePermille());

    uint16_t previous = rampStart.output.magnitudePermille();
    uint32_t tMs = 540U;
    int32_t ticks = 2300;
    for (int i = 0; i < 85; ++i) {
        tMs += 20U;
        ticks += 20;
        const ev::DistanceTestStep step = controller.update(tMs, false, ticks);
        TEST_ASSERT_EQUAL_INT(
            static_cast<int>(ev::DistanceTestForwardPhase::PUSH_RAMP),
            static_cast<int>(step.forwardPhase));
        const uint16_t effort = step.output.magnitudePermille();
        TEST_ASSERT_TRUE(effort >= previous);                 // gradual, never surging
        TEST_ASSERT_TRUE(static_cast<uint32_t>(effort - previous) <= 3U);  // <= 120/s at 20 ms
        TEST_ASSERT_TRUE(effort <= 240U);                     // configured ceiling
        TEST_ASSERT_TRUE(effort <= 300U);                     // normal effort cap
        previous = effort;
    }
    TEST_ASSERT_EQUAL_UINT16(240U, previous);
}

// 17. The shipped conservative effort configuration (300 normal, 180 contact,
// 220 push ceiling) is internally valid, and the historical 900 configuration
// still builds as a synthetic case.
void test_shipped_conservative_efforts_and_900_case_are_valid(void) {
    ev::BottleProfileGeometryInputs shipped = validRegionalInputs(true, true);
    shipped.normalEffortPermille = 300U;             // kEffortPermille
    shipped.contactPushEffortPermille = 180U;        // kContactPushEffortPermille
    shipped.pushRampEffortCeilingPermille = 220U;    // kPushRampEffortCeilingPermille
    shipped.rampDownPermillePerSec = 1200U;
    shipped.forwardDistanceM = 8.0;
    shipped.pusherContactLeadM = 0.0;
    shipped.approachMarginM = 0.6;
    shipped.pushRampDelayAfterContactM = 0.5;
    shipped.pushRampSpanM = 1.0;
    const ev::BottleMotionProfileBuildResult shippedBuilt =
        ev::buildBottleMotionProfile(shipped);
    TEST_ASSERT_TRUE(shippedBuilt.ok);
    TEST_ASSERT_TRUE(shippedBuilt.profile.enabled);
    TEST_ASSERT_TRUE(shippedBuilt.profile.contactPushEffortPermille <= 300U);
    TEST_ASSERT_TRUE(shippedBuilt.profile.pushRampEffortCeilingPermille <= 300U);
    TEST_ASSERT_TRUE(shippedBuilt.profile.pushRampEffortCeilingPermille >=
                     shippedBuilt.profile.contactPushEffortPermille);
    // The 300 -> 180 drop needs only 100 ms at 1200 permille/s.
    TEST_ASSERT_TRUE((300U - shippedBuilt.profile.contactPushEffortPermille) * 1000U /
                         shippedBuilt.profile.rampDownPermillePerSec <=
                     600U);

    ev::BottleProfileGeometryInputs historical = shipped;
    historical.normalEffortPermille = 900U;  // the retained synthetic regression case
    historical.rampDownPermillePerSec = 1200U;
    const ev::BottleMotionProfileBuildResult historicalBuilt =
        ev::buildBottleMotionProfile(historical);
    TEST_ASSERT_TRUE(historicalBuilt.ok);
    TEST_ASSERT_TRUE(historicalBuilt.profile.pushRampEffortCeilingPermille <= 900U);
    TEST_ASSERT_TRUE(ev::distanceTestConfigValid(
        makeConfig(900U, 8000, 3000, historicalBuilt.profile)));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_approach_diagnostics_report_late_contact_effort);
    RUN_TEST(test_approach_diagnostics_report_effort_reached_at_contact);
    RUN_TEST(test_forward_stop_endpoint_compensation_derives_both_legs);
    RUN_TEST(test_strategy_b_ramp_is_gradual_bounded_and_after_contact);
    RUN_TEST(test_shipped_conservative_efforts_and_900_case_are_valid);
    RUN_TEST(test_disabled_profile_matches_legacy_controller_step_for_step);
    RUN_TEST(test_tournament_level_bottle_positions_and_custom_override);
    RUN_TEST(test_contact_prediction_uses_vehicle_pusher_offset);
    RUN_TEST(test_phase_boundaries_and_backlash_monotonicity);
    RUN_TEST(test_effort_respects_time_and_distance_slew_limits_and_millis_wrap);
    RUN_TEST(test_strategy_a_never_activates_push_ramp_and_preserves_reversal);
    RUN_TEST(test_no_unrestricted_acceleration_after_contact_and_no_surge_on_stall);
    RUN_TEST(test_encoder_failures_timeouts_and_safe_motor_disable_across_all_states);
    RUN_TEST(test_invalid_configurations_and_overlapping_boundaries_are_rejected);
    RUN_TEST(test_synthetic_forward_leg_simulations_and_representative_traces);
    RUN_TEST(test_exact_decimal_and_tick_rounding_boundaries_behave_cleanly);
    return UNITY_END();
}
