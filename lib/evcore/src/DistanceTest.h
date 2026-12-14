#pragma once

#include <cstdint>

#include "Motion.h"
#include "RunConfig.h"
#include "StandaloneIndicator.h"
#include "StartTrigger.h"

namespace ev {

// ---------------------------------------------------------------------------
// DistanceTestController - trigger-started, encoder-bounded two-leg movement
// ---------------------------------------------------------------------------
//
// What this module is
//
// * The diagnostic controller for the standalone distance-test image
//   (`src/standalone/DistanceTestMain.cpp`, `env:distance-test`): one physical
//   trigger press drives forward to a configured tick target, brakes, waits for
//   the encoder to stop changing, then drives reverse to a second target,
//   brakes, waits for standstill again, and latches the motor disabled.
// * Pure, host-testable logic. It takes the encoder tick count as an argument;
//   it reads no pin, owns no time source and produces no Arduino dependency.
//
// What it is not
//
// * It is not a competition run. It uses no calibration gate, no execution plan
//   and no bottle geometry. The target tick counts are computed by the entry
//   point from the project's preliminary rollout scale, so a completed run is a
//   diagnostic measurement of that scale, never a claim that the competition
//   image is calibrated.
// * It does not measure standstill with a velocity estimate. The settle states
//   require the encoder count to stop changing for a bounded interval, which is
//   a software observation, not a proof that the vehicle is stationary.
//
// Safety invariants
//
//   1. The motor is `Disabled` before `begin()`, during initialization, while
//      waiting for a trigger, in every settle state, and in every terminal or
//      fault state.
//   2. A trigger held during boot can never start motion: the detector must
//      first observe the trigger stably released.
//   3. A single debounced press starts one run. Completion and fault are
//      terminal for this power cycle.
//   4. Drive time and encoder progress are separately bounded on each leg. A
//      stalled motor, a disconnected encoder, or a count moving the wrong way
//      reaches a latched fault rather than driving indefinitely.
//   5. Each target commands a bounded `Brake` interval. The reverse leg is only
//      entered after the forward brake and an encoder-stable settle interval;
//      the same sequence follows the reverse leg. The controller never changes
//      direction without that stop.
//   6. A settle that never becomes stable faults; it does not reverse anyway.

// High-speed diagnostic ceiling only. The production vehicle ceiling remains
// `kPlannedMaxEffortPermille = 300` in `src/VehicleConfig.h`; 900 is 90% duty
// and is not a calibrated competition speed. It exists for short, supervised
// distance-test runs and still needs physical stopping-distance validation.
constexpr uint16_t kDistanceTestMaxEffortPermille = 900U;
constexpr uint16_t kDistanceTestMinBottleEffortPermille = 50U;
constexpr uint16_t kDistanceTestMinRampRatePermillePerSec = 10U;
constexpr uint16_t kDistanceTestMaxRampRatePermillePerSec = 5000U;
constexpr uint32_t kDistanceTestEffortSlewPeriodMs = 20U;
constexpr double kDistanceTestMaxVehicleLengthM = 0.80;  // rule 3.d: max 80.0 cm
// Largest magnitude accepted for the optional forward-stop endpoint
// compensation. A pusher/bottle offset cannot exceed the vehicle's own length,
// so anything larger is a configuration error rather than a calibration.
constexpr double kDistanceTestMaxEndpointCompensationM = kDistanceTestMaxVehicleLengthM;
constexpr uint32_t kDistanceTestMaxBrakeDurationMs = 2000U;
constexpr uint32_t kDistanceTestMaxSettleStableMs = 2000U;
constexpr uint32_t kDistanceTestMaxSettleTimeoutMs = 5000U;
constexpr uint32_t kDistanceTestMaxDriveTimeoutMs = 180000U;
constexpr int32_t kDistanceTestMaxTargetTicks = 1000000;

// Logical sub-phases inside `DistanceTestState::FORWARD_DRIVING`.
//
// Outer leg states (`FORWARD_DRIVING`, `FORWARD_BRAKING`, `FORWARD_SETTLING`,
// `REVERSE_DRIVING`, ...) are unchanged. When the optional bottle profile is
// disabled, the entire forward drive reports `CONSTANT`. When enabled, forward
// motion progresses monotonically through `CRUISE -> APPROACH -> CONTACT_PUSH`
// and (only when `enablePushRamp` is explicitly true) `-> PUSH_RAMP`.
//
// Important physical limitation: with only a motor-shaft encoder, these phases
// reflect encoder progression, never an observation of bottle contact, upright
// stability, or release. In particular `PUSH_RAMP` is still pushing the bottle,
// not driving after bottle disengagement.
enum class DistanceTestForwardPhase : uint8_t {
    NONE = 0,
    CONSTANT = 1,
    CRUISE = 2,
    APPROACH = 3,
    CONTACT_PUSH = 4,
    PUSH_RAMP = 5,
};

inline const char* distanceTestForwardPhaseName(DistanceTestForwardPhase phase) {
    switch (phase) {
        case DistanceTestForwardPhase::NONE:
            return "none";
        case DistanceTestForwardPhase::CONSTANT:
            return "constant";
        case DistanceTestForwardPhase::CRUISE:
            return "cruise";
        case DistanceTestForwardPhase::APPROACH:
            return "approach";
        case DistanceTestForwardPhase::CONTACT_PUSH:
            return "contact_push";
        case DistanceTestForwardPhase::PUSH_RAMP:
            return "push_ramp";
    }
    return "?";
}

// Compact retained summary of one optional-profile forward leg.
//
// It exists because `APPROACH` is bounded by BOTH spatial interpolation and a
// temporal slew limit: the vehicle can reach the predicted contact tick before
// the commanded effort has finished dropping to `contactPushEffortPermille`,
// and the ordinary status line cannot show that. It is a few dozen bytes, not a
// trace buffer, and it is populated only while the bottle profile is enabled.
//
// What these values are, exactly:
//
//   * `predictedContactTicks` / `predictedContactAtMs` /
//     `predictedContactEncoderTicks` - the configured PREDICTED contact
//     threshold and the first pass whose encoder count reached it. This is a
//     position derived from pusher geometry and the rule Bottle Start Point; it
//     is never an observation that the bottle was touched.
//   * `commandedEffortAtPredictedContactPermille` - the effort commanded on that
//     pass. Commanded effort is not speed and not torque.
//   * `contactEffortReachedAtOrBeforePredictedContact` - true when that commanded
//     effort was already at or below the configured gentle effort.
//   * `contactEffortReachedAtMs` / `contactEffortReachedTicks` - when the gentle
//     effort was first commanded, if it was not reached by predicted contact.
//   * `approachAverageTicksPerSec` - average encoder rate over the traversed
//     part of the approach, from ticks and elapsed time. It is an average, not
//     the approach-entry speed, and not a velocity estimate.
//   * `approachFeasibilityAvailable`, `requiredRampTimeMs`,
//     `availableApproachTimeMs` - an illustrative EX-POST arithmetic check: the
//     time the intended effort drop needs at the configured ramp-down rate,
//     against the time the approach actually took at the observed average rate.
//     It explains a late arrival; it neither predicts one nor models motor or
//     drivetrain dynamics.
struct DistanceTestApproachDiagnostics {
    int32_t predictedContactTicks = 0;
    bool predictedContactCrossed = false;
    uint32_t predictedContactAtMs = 0;
    int32_t predictedContactEncoderTicks = 0;
    uint16_t commandedEffortAtPredictedContactPermille = 0;
    bool contactEffortReachedAtOrBeforePredictedContact = false;
    bool contactEffortReached = false;
    uint32_t contactEffortReachedAtMs = 0;
    int32_t contactEffortReachedTicks = 0;
    bool approachEntered = false;
    uint32_t approachEnteredAtMs = 0;
    int32_t approachStartTicks = 0;
    uint16_t effortAtApproachEntryPermille = 0;
    bool approachAverageRateValid = false;
    int32_t approachAverageTicksPerSec = 0;
    bool approachFeasibilityAvailable = false;
    int32_t requiredRampTimeMs = 0;
    int32_t availableApproachTimeMs = 0;
};

// Optional encoder-and-time-bounded forward effort profile for bottle approach
// and controlled pushing. Disabled by default (`enabled = false`).
struct BottleMotionProfileConfig {
    constexpr BottleMotionProfileConfig()
        : enabled(false),
          approachStartTicks(0),
          predictedContactTicks(0),
          contactPushEffortPermille(0U),
          rampDownPermillePerSec(0U),
          enablePushRamp(false),
          pushRampStartTicks(0),
          pushRampSpanTicks(0),
          pushRampEffortCeilingPermille(0U),
          rampUpPermillePerSec(0U),
          minCruiseTicks(1),
          minApproachSpanTicks(1),
          minPostContactPushTicks(1),
          minCaptureHoldTicks(1) {}

    constexpr BottleMotionProfileConfig(
        bool enabled_, int32_t approachStartTicks_, int32_t predictedContactTicks_,
        uint16_t contactPushEffortPermille_, uint16_t rampDownPermillePerSec_,
        bool enablePushRamp_, int32_t pushRampStartTicks_, int32_t pushRampSpanTicks_,
        uint16_t pushRampEffortCeilingPermille_, uint16_t rampUpPermillePerSec_,
        int32_t minCruiseTicks_ = 1, int32_t minApproachSpanTicks_ = 1,
        int32_t minPostContactPushTicks_ = 1, int32_t minCaptureHoldTicks_ = 1)
        : enabled(enabled_),
          approachStartTicks(approachStartTicks_),
          predictedContactTicks(predictedContactTicks_),
          contactPushEffortPermille(contactPushEffortPermille_),
          rampDownPermillePerSec(rampDownPermillePerSec_),
          enablePushRamp(enablePushRamp_),
          pushRampStartTicks(pushRampStartTicks_),
          pushRampSpanTicks(pushRampSpanTicks_),
          pushRampEffortCeilingPermille(pushRampEffortCeilingPermille_),
          rampUpPermillePerSec(rampUpPermillePerSec_),
          minCruiseTicks(minCruiseTicks_),
          minApproachSpanTicks(minApproachSpanTicks_),
          minPostContactPushTicks(minPostContactPushTicks_),
          minCaptureHoldTicks(minCaptureHoldTicks_) {}

    static constexpr BottleMotionProfileConfig disabled() {
        return BottleMotionProfileConfig();
    }

    // Strategy A: normal cruise -> approach deceleration -> sustained gentle
    // contact/push effort through the forward stop target.
    static constexpr BottleMotionProfileConfig conservativePush(
        int32_t approachStartTicks_, int32_t predictedContactTicks_,
        uint16_t contactPushEffortPermille_, uint16_t rampDownPermillePerSec_,
        int32_t minCruiseTicks_ = 1, int32_t minApproachSpanTicks_ = 1,
        int32_t minPostContactPushTicks_ = 1) {
        return BottleMotionProfileConfig(
            true, approachStartTicks_, predictedContactTicks_, contactPushEffortPermille_,
            rampDownPermillePerSec_, false, 0, 0, contactPushEffortPermille_, 0U,
            minCruiseTicks_, minApproachSpanTicks_, minPostContactPushTicks_, 1);
    }

    // Strategy B (opt-in only): conservative push followed by a gradual,
    // separately capped increase in pushing effort after `pushRampStartTicks_`.
    static constexpr BottleMotionProfileConfig pushWithBoundedRamp(
        int32_t approachStartTicks_, int32_t predictedContactTicks_,
        uint16_t contactPushEffortPermille_, uint16_t rampDownPermillePerSec_,
        int32_t pushRampStartTicks_, int32_t pushRampSpanTicks_,
        uint16_t pushRampEffortCeilingPermille_, uint16_t rampUpPermillePerSec_,
        int32_t minCruiseTicks_ = 1, int32_t minApproachSpanTicks_ = 1,
        int32_t minPostContactPushTicks_ = 1, int32_t minCaptureHoldTicks_ = 1) {
        return BottleMotionProfileConfig(
            true, approachStartTicks_, predictedContactTicks_, contactPushEffortPermille_,
            rampDownPermillePerSec_, true, pushRampStartTicks_, pushRampSpanTicks_,
            pushRampEffortCeilingPermille_, rampUpPermillePerSec_, minCruiseTicks_,
            minApproachSpanTicks_, minPostContactPushTicks_, minCaptureHoldTicks_);
    }

    bool enabled;
    int32_t approachStartTicks;
    int32_t predictedContactTicks;
    uint16_t contactPushEffortPermille;
    uint16_t rampDownPermillePerSec;
    bool enablePushRamp;
    int32_t pushRampStartTicks;
    int32_t pushRampSpanTicks;
    uint16_t pushRampEffortCeilingPermille;
    uint16_t rampUpPermillePerSec;
    int32_t minCruiseTicks;
    int32_t minApproachSpanTicks;
    int32_t minPostContactPushTicks;
    int32_t minCaptureHoldTicks;
};

constexpr bool bottleMotionProfileValid(const BottleMotionProfileConfig& bp,
                                        uint16_t normalEffortPermille,
                                        int32_t forwardTargetTicks) {
    return !bp.enabled ||
           (normalEffortPermille > 0U &&
            normalEffortPermille <= kDistanceTestMaxEffortPermille &&
            forwardTargetTicks > 0 &&
            forwardTargetTicks <= kDistanceTestMaxTargetTicks &&
            bp.minCruiseTicks >= 1 &&
            bp.minApproachSpanTicks >= 1 &&
            bp.minPostContactPushTicks >= 1 &&
            bp.approachStartTicks >= bp.minCruiseTicks &&
            bp.predictedContactTicks > bp.approachStartTicks &&
            (static_cast<int64_t>(bp.predictedContactTicks) -
             static_cast<int64_t>(bp.approachStartTicks)) >=
                static_cast<int64_t>(bp.minApproachSpanTicks) &&
            bp.predictedContactTicks < forwardTargetTicks &&
            (static_cast<int64_t>(forwardTargetTicks) -
             static_cast<int64_t>(bp.predictedContactTicks)) >=
                static_cast<int64_t>(bp.minPostContactPushTicks) &&
            bp.contactPushEffortPermille >= kDistanceTestMinBottleEffortPermille &&
            bp.contactPushEffortPermille <= normalEffortPermille &&
            bp.rampDownPermillePerSec >= kDistanceTestMinRampRatePermillePerSec &&
            bp.rampDownPermillePerSec <= kDistanceTestMaxRampRatePermillePerSec &&
            bp.pushRampEffortCeilingPermille <= normalEffortPermille &&
            (!bp.enablePushRamp ||
             (bp.minCaptureHoldTicks >= 1 &&
              bp.pushRampStartTicks > bp.predictedContactTicks &&
              (static_cast<int64_t>(bp.pushRampStartTicks) -
               static_cast<int64_t>(bp.predictedContactTicks)) >=
                  static_cast<int64_t>(bp.minCaptureHoldTicks) &&
              bp.pushRampSpanTicks >= 1 &&
              bp.pushRampSpanTicks <= kDistanceTestMaxTargetTicks &&
              bp.pushRampStartTicks < forwardTargetTicks &&
              (static_cast<int64_t>(bp.pushRampStartTicks) +
               static_cast<int64_t>(bp.pushRampSpanTicks)) <=
                  static_cast<int64_t>(forwardTargetTicks) &&
              bp.pushRampEffortCeilingPermille >= bp.contactPushEffortPermille &&
              bp.rampUpPermillePerSec >= kDistanceTestMinRampRatePermillePerSec &&
              bp.rampUpPermillePerSec <= kDistanceTestMaxRampRatePermillePerSec)));
}

struct DistanceTestConfig {
    constexpr DistanceTestConfig(uint16_t effortPermille_, int32_t forwardTargetTicks_,
                                 int32_t reverseTargetTicks_, uint32_t brakeDurationMs_,
                                 uint32_t settleStableMs_, uint32_t settleTimeoutMs_,
                                 uint32_t progressTimeoutMs_, uint32_t driveTimeoutMs_,
                                 StartTriggerConfig triggerConfig_)
        : effortPermille(effortPermille_),
          forwardTargetTicks(forwardTargetTicks_),
          reverseTargetTicks(reverseTargetTicks_),
          brakeDurationMs(brakeDurationMs_),
          settleStableMs(settleStableMs_),
          settleTimeoutMs(settleTimeoutMs_),
          progressTimeoutMs(progressTimeoutMs_),
          driveTimeoutMs(driveTimeoutMs_),
          triggerConfig(triggerConfig_),
          bottleProfile() {}

    constexpr DistanceTestConfig(uint16_t effortPermille_, int32_t forwardTargetTicks_,
                                 int32_t reverseTargetTicks_, uint32_t brakeDurationMs_,
                                 uint32_t settleStableMs_, uint32_t settleTimeoutMs_,
                                 uint32_t progressTimeoutMs_, uint32_t driveTimeoutMs_,
                                 StartTriggerConfig triggerConfig_,
                                 BottleMotionProfileConfig bottleProfile_)
        : effortPermille(effortPermille_),
          forwardTargetTicks(forwardTargetTicks_),
          reverseTargetTicks(reverseTargetTicks_),
          brakeDurationMs(brakeDurationMs_),
          settleStableMs(settleStableMs_),
          settleTimeoutMs(settleTimeoutMs_),
          progressTimeoutMs(progressTimeoutMs_),
          driveTimeoutMs(driveTimeoutMs_),
          triggerConfig(triggerConfig_),
          bottleProfile(bottleProfile_) {}

    uint16_t effortPermille;
    int32_t forwardTargetTicks;
    // Zero means "no reverse leg": the run finishes after the forward settle.
    int32_t reverseTargetTicks;
    uint32_t brakeDurationMs;
    uint32_t settleStableMs;
    uint32_t settleTimeoutMs;
    uint32_t progressTimeoutMs;
    uint32_t driveTimeoutMs;  // per leg
    StartTriggerConfig triggerConfig;
    BottleMotionProfileConfig bottleProfile;
};

constexpr bool distanceTestConfigValid(const DistanceTestConfig& config) {
    return config.effortPermille > 0U &&
           config.effortPermille <= kDistanceTestMaxEffortPermille &&
           config.forwardTargetTicks > 0 &&
           config.forwardTargetTicks <= kDistanceTestMaxTargetTicks &&
           config.reverseTargetTicks >= 0 &&
           config.reverseTargetTicks <= kDistanceTestMaxTargetTicks &&
           config.brakeDurationMs > 0U &&
           config.brakeDurationMs <= kDistanceTestMaxBrakeDurationMs &&
           config.settleStableMs > 0U &&
           config.settleStableMs <= kDistanceTestMaxSettleStableMs &&
           config.settleTimeoutMs >= config.settleStableMs &&
           config.settleTimeoutMs <= kDistanceTestMaxSettleTimeoutMs &&
           config.progressTimeoutMs > 0U &&
           config.progressTimeoutMs < config.driveTimeoutMs &&
           config.driveTimeoutMs > 0U &&
           config.driveTimeoutMs <= kDistanceTestMaxDriveTimeoutMs &&
           bottleMotionProfileValid(config.bottleProfile, config.effortPermille,
                                    config.forwardTargetTicks);
}

// ---------------------------------------------------------------------------
// Rule-and-geometry derivation for the optional bottle motion profile
// ---------------------------------------------------------------------------
//
// Converts physical course landmarks (metres) and `ev::TournamentLevel` (reused
// from `RunConfig.h`) into encoder tick thresholds for `BottleMotionProfileConfig`,
// with strict compile-time (`constexpr`) and host-testable validation.

namespace detail {

constexpr bool isFiniteDouble(double value) {
    return value == value && (value - value) == 0.0;
}

constexpr double absDouble(double value) {
    return value < 0.0 ? -value : value;
}

constexpr bool knownLevelConstexpr(TournamentLevel level) {
    return level == TournamentLevel::RegionalInvitational ||
           level == TournamentLevel::State ||
           level == TournamentLevel::National;
}

constexpr double bottleStartForLevelConstexpr(TournamentLevel level) {
    return level == TournamentLevel::RegionalInvitational
               ? rules2027::kBottleStartRegionalM
               : (level == TournamentLevel::State
                      ? rules2027::kBottleStartStateM
                      : (level == TournamentLevel::National
                             ? rules2027::kBottleStartNationalM
                             : 0.0));
}

constexpr bool tickRatioInBounds(double distanceM, double scaleM) {
    return scaleM > 0.0 && isFiniteDouble(distanceM) && isFiniteDouble(scaleM) &&
           isFiniteDouble(distanceM / scaleM) &&
           absDouble(distanceM / scaleM) <= static_cast<double>(kDistanceTestMaxTargetTicks);
}

constexpr int32_t metresToTicksConstexpr(double distanceM, double scaleM) {
    return !tickRatioInBounds(distanceM, scaleM)
               ? 0
               : (distanceM >= 0.0
                      ? static_cast<int32_t>(distanceM / scaleM + 0.5)
                      : -static_cast<int32_t>((-distanceM) / scaleM + 0.5));
}

constexpr double kGeometryFpEpsilonM = 1e-9;

constexpr int32_t floorTicksAtLeastOne(double distanceM, double scaleM) {
    return (!tickRatioInBounds(distanceM, scaleM) || distanceM <= 0.0)
               ? 1
               : (static_cast<int32_t>((distanceM + kGeometryFpEpsilonM) / scaleM) >= 1
                      ? static_cast<int32_t>((distanceM + kGeometryFpEpsilonM) / scaleM)
                      : 1);
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Forward stop and reverse leg from the rule landmarks
// ---------------------------------------------------------------------------
//
// The forward stop is a Measurement Point (MP) position. The bottle's scoring
// reference is neither the MP nor necessarily the pusher face: it sits on the
// bottle, offset from the pusher face by the initial-contact geometry, and that
// offset can change while the bottle is pushed (bottle radius, catcher shape,
// rotation, slipping). So the MP travel that places the bottle's scoring
// reference on the Bottle Line is a single measured constant - it is NOT
// `kPusherContactLeadM`, which only predicts where the pusher first touches:
//
//   forwardDistanceM = TargetDistance + BottleLineDistance
//                      + forwardStopMarginM + endpointCompensationM
//   reverseDistanceM = forwardDistanceM - TargetDistance
//
// `endpointCompensationM` is signed and independently configurable:
// positive drives the MP further past the Bottle Line (the bottle finished
// short in the calibration run); negative stops short of it (the bottle
// finished past the line). Zero is the shipped default and reproduces the
// original forward/reverse leg lengths exactly.
//
// The reverse leg is derived from the forward leg minus the Target Distance, so
// the settled turnaround returns the MP to the Target Point whatever the
// compensation is. It is never derived independently, which is what keeps the
// two legs consistent when the forward stop moves.
//
// This function validates the arithmetic relationship, not the physics: a legal
// value can still be the wrong calibration.
struct DistanceTestLegTargets {
    constexpr DistanceTestLegTargets(bool ok_, double forwardDistanceM_,
                                     double reverseDistanceM_)
        : ok(ok_), forwardDistanceM(forwardDistanceM_), reverseDistanceM(reverseDistanceM_) {}

    bool ok;
    double forwardDistanceM;
    double reverseDistanceM;
};

namespace detail {

constexpr double forwardLegDistanceM(double targetDistanceM, double bottleLineDistanceM,
                                     double forwardStopMarginM,
                                     double endpointCompensationM) {
    return targetDistanceM + bottleLineDistanceM + forwardStopMarginM +
           endpointCompensationM;
}

constexpr bool legTargetsAcceptable(double targetDistanceM, double bottleLineDistanceM,
                                    double forwardStopMarginM,
                                    double endpointCompensationM) {
    return isFiniteDouble(targetDistanceM) && isFiniteDouble(bottleLineDistanceM) &&
           isFiniteDouble(forwardStopMarginM) && isFiniteDouble(endpointCompensationM) &&
           targetDistanceM > 0.0 && bottleLineDistanceM > 0.0 &&
           forwardStopMarginM >= 0.0 &&
           absDouble(endpointCompensationM) <= kDistanceTestMaxEndpointCompensationM &&
           forwardLegDistanceM(targetDistanceM, bottleLineDistanceM, forwardStopMarginM,
                               endpointCompensationM) > 0.0 &&
           forwardLegDistanceM(targetDistanceM, bottleLineDistanceM, forwardStopMarginM,
                               endpointCompensationM) -
                   targetDistanceM >
               0.0;
}

}  // namespace detail

constexpr DistanceTestLegTargets deriveDistanceTestLegTargets(
    double targetDistanceM, double bottleLineDistanceM, double forwardStopMarginM,
    double endpointCompensationM) {
    return detail::legTargetsAcceptable(targetDistanceM, bottleLineDistanceM,
                                        forwardStopMarginM, endpointCompensationM)
               ? DistanceTestLegTargets(
                     true,
                     detail::forwardLegDistanceM(targetDistanceM, bottleLineDistanceM,
                                                 forwardStopMarginM,
                                                 endpointCompensationM),
                     detail::forwardLegDistanceM(targetDistanceM, bottleLineDistanceM,
                                                 forwardStopMarginM,
                                                 endpointCompensationM) -
                         targetDistanceM)
               : DistanceTestLegTargets(false, 0.0, 0.0);
}

struct BottleProfileGeometryInputs {
    constexpr BottleProfileGeometryInputs(
        bool enabled_, bool useCustomBottleStartDistance_,
        TournamentLevel tournamentLevel_, double customBottleStartDistanceM_,
        double targetDistanceM_, double forwardDistanceM_,
        double distancePerEncoderTickM_, double pusherContactLeadM_,
        double approachMarginM_, double minCruiseBeforeApproachM_,
        double minPostContactPushM_, uint16_t normalEffortPermille_,
        uint16_t contactPushEffortPermille_, uint16_t rampDownPermillePerSec_,
        bool enablePushRamp_, double pushRampDelayAfterContactM_,
        double pushRampSpanM_, uint16_t pushRampEffortCeilingPermille_,
        uint16_t rampUpPermillePerSec_)
        : enabled(enabled_),
          useCustomBottleStartDistance(useCustomBottleStartDistance_),
          tournamentLevel(tournamentLevel_),
          customBottleStartDistanceM(customBottleStartDistanceM_),
          targetDistanceM(targetDistanceM_),
          forwardDistanceM(forwardDistanceM_),
          distancePerEncoderTickM(distancePerEncoderTickM_),
          pusherContactLeadM(pusherContactLeadM_),
          approachMarginM(approachMarginM_),
          minCruiseBeforeApproachM(minCruiseBeforeApproachM_),
          minPostContactPushM(minPostContactPushM_),
          normalEffortPermille(normalEffortPermille_),
          contactPushEffortPermille(contactPushEffortPermille_),
          rampDownPermillePerSec(rampDownPermillePerSec_),
          enablePushRamp(enablePushRamp_),
          pushRampDelayAfterContactM(pushRampDelayAfterContactM_),
          pushRampSpanM(pushRampSpanM_),
          pushRampEffortCeilingPermille(pushRampEffortCeilingPermille_),
          rampUpPermillePerSec(rampUpPermillePerSec_) {}

    bool enabled;
    bool useCustomBottleStartDistance;
    TournamentLevel tournamentLevel;
    double customBottleStartDistanceM;
    double targetDistanceM;
    double forwardDistanceM;
    double distancePerEncoderTickM;
    // Signed longitudinal offset from vehicle Measurement Point (MP) forward to
    // initial bottle contact, in metres. Positive when the pusher contacts the
    // bottle ahead of the MP (`predictedContactM = bottleStartM - pusherContactLeadM`).
    double pusherContactLeadM;
    double approachMarginM;
    double minCruiseBeforeApproachM;
    double minPostContactPushM;
    uint16_t normalEffortPermille;
    uint16_t contactPushEffortPermille;
    uint16_t rampDownPermillePerSec;
    bool enablePushRamp;
    double pushRampDelayAfterContactM;
    double pushRampSpanM;
    uint16_t pushRampEffortCeilingPermille;
    uint16_t rampUpPermillePerSec;
};

enum class BottleProfileBuildError : uint8_t {
    None = 0,
    NonFiniteValue = 1,
    InvalidTournamentLevel = 2,
    InvalidRolloutScale = 3,
    BottleStartOutOfRange = 4,
    PusherOffsetOutOfRange = 5,
    NonPositiveMarginOrSpan = 6,
    ApproachStartsBeforeMinCruise = 7,
    ContactTooCloseToForwardStop = 8,
    PushRampWindowInvalid = 9,
    EffortBoundsInvalid = 10,
    RampRateInvalid = 11,
    TickBoundaryInvalid = 12,
};

struct BottleMotionProfileBuildResult {
    constexpr BottleMotionProfileBuildResult(
        bool ok_, BottleProfileBuildError error_, double bottleStartDistanceM_,
        double predictedContactDistanceM_, double approachStartDistanceM_,
        BottleMotionProfileConfig profile_)
        : ok(ok_),
          error(error_),
          bottleStartDistanceM(bottleStartDistanceM_),
          predictedContactDistanceM(predictedContactDistanceM_),
          approachStartDistanceM(approachStartDistanceM_),
          profile(profile_) {}

    bool ok;
    BottleProfileBuildError error;
    double bottleStartDistanceM;
    double predictedContactDistanceM;
    double approachStartDistanceM;
    BottleMotionProfileConfig profile;
};

constexpr double resolvedBottleStartDistanceM(const BottleProfileGeometryInputs& in) {
    return in.useCustomBottleStartDistance
               ? in.customBottleStartDistanceM
               : detail::bottleStartForLevelConstexpr(in.tournamentLevel);
}

namespace detail {

constexpr int32_t derivedPredictedContactTicks(const BottleProfileGeometryInputs& in) {
    return metresToTicksConstexpr(resolvedBottleStartDistanceM(in) - in.pusherContactLeadM,
                                  in.distancePerEncoderTickM);
}

constexpr int32_t derivedPushRampStartTicks(const BottleProfileGeometryInputs& in) {
    return derivedPredictedContactTicks(in) +
           metresToTicksConstexpr(in.pushRampDelayAfterContactM,
                                  in.distancePerEncoderTickM);
}

constexpr int32_t derivedPushRampEndTicks(const BottleProfileGeometryInputs& in) {
    return metresToTicksConstexpr(
        (resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) +
            in.pushRampDelayAfterContactM + in.pushRampSpanM,
        in.distancePerEncoderTickM);
}

constexpr BottleMotionProfileConfig rawProfileFromGeometry(
    const BottleProfileGeometryInputs& in, bool forceEnabledFlag) {
    return BottleMotionProfileConfig(
        forceEnabledFlag,
        metresToTicksConstexpr((resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) -
                                   in.approachMarginM,
                               in.distancePerEncoderTickM),
        derivedPredictedContactTicks(in),
        in.contactPushEffortPermille, in.rampDownPermillePerSec, in.enablePushRamp,
        in.enablePushRamp ? derivedPushRampStartTicks(in) : 0,
        in.enablePushRamp
            ? (derivedPushRampEndTicks(in) - derivedPushRampStartTicks(in))
            : 0,
        in.pushRampEffortCeilingPermille, in.rampUpPermillePerSec,
        floorTicksAtLeastOne(in.minCruiseBeforeApproachM, in.distancePerEncoderTickM),
        1,
        floorTicksAtLeastOne(in.minPostContactPushM, in.distancePerEncoderTickM),
        in.enablePushRamp
            ? floorTicksAtLeastOne(in.pushRampDelayAfterContactM,
                                   in.distancePerEncoderTickM)
            : 1);
}

constexpr BottleProfileBuildError checkBottleGeometryParameters(
    const BottleProfileGeometryInputs& in) {
    return (!isFiniteDouble(in.customBottleStartDistanceM) ||
            !isFiniteDouble(in.targetDistanceM) ||
            !isFiniteDouble(in.forwardDistanceM) ||
            !isFiniteDouble(in.distancePerEncoderTickM) ||
            !isFiniteDouble(in.pusherContactLeadM) ||
            !isFiniteDouble(in.approachMarginM) ||
            !isFiniteDouble(in.minCruiseBeforeApproachM) ||
            !isFiniteDouble(in.minPostContactPushM) ||
            !isFiniteDouble(in.pushRampDelayAfterContactM) ||
            !isFiniteDouble(in.pushRampSpanM))
               ? BottleProfileBuildError::NonFiniteValue
           : (!in.useCustomBottleStartDistance && !knownLevelConstexpr(in.tournamentLevel))
               ? BottleProfileBuildError::InvalidTournamentLevel
           : (in.distancePerEncoderTickM <= 0.0 ||
              !tickRatioInBounds(in.forwardDistanceM, in.distancePerEncoderTickM) ||
              metresToTicksConstexpr(in.forwardDistanceM, in.distancePerEncoderTickM) <= 0)
               ? BottleProfileBuildError::InvalidRolloutScale
           : (resolvedBottleStartDistanceM(in) <= 0.0 ||
              resolvedBottleStartDistanceM(in) >= in.targetDistanceM ||
              in.targetDistanceM > in.forwardDistanceM)
               ? BottleProfileBuildError::BottleStartOutOfRange
           : (absDouble(in.pusherContactLeadM) >
              kDistanceTestMaxVehicleLengthM + kGeometryFpEpsilonM)
               ? BottleProfileBuildError::PusherOffsetOutOfRange
           : (in.approachMarginM <= 0.0 || in.minCruiseBeforeApproachM <= 0.0 ||
              in.minPostContactPushM <= 0.0)
               ? BottleProfileBuildError::NonPositiveMarginOrSpan
           : ((((resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) -
                in.approachMarginM) +
               kGeometryFpEpsilonM) < in.minCruiseBeforeApproachM)
               ? BottleProfileBuildError::ApproachStartsBeforeMinCruise
           : (((in.forwardDistanceM -
                (resolvedBottleStartDistanceM(in) - in.pusherContactLeadM)) +
               kGeometryFpEpsilonM) < in.minPostContactPushM)
               ? BottleProfileBuildError::ContactTooCloseToForwardStop
           : (in.enablePushRamp &&
              (in.pushRampDelayAfterContactM <= 0.0 || in.pushRampSpanM <= 0.0 ||
               !tickRatioInBounds(
                   (resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) +
                       in.pushRampDelayAfterContactM + in.pushRampSpanM,
                   in.distancePerEncoderTickM) ||
               ((resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) +
                in.pushRampDelayAfterContactM + in.pushRampSpanM) >
                   in.forwardDistanceM + kGeometryFpEpsilonM))
               ? BottleProfileBuildError::PushRampWindowInvalid
           : (in.normalEffortPermille == 0U ||
              in.normalEffortPermille > kDistanceTestMaxEffortPermille ||
              in.contactPushEffortPermille < kDistanceTestMinBottleEffortPermille ||
              in.contactPushEffortPermille > in.normalEffortPermille ||
              in.pushRampEffortCeilingPermille > in.normalEffortPermille ||
              (in.enablePushRamp &&
               in.pushRampEffortCeilingPermille < in.contactPushEffortPermille))
               ? BottleProfileBuildError::EffortBoundsInvalid
           : (in.rampDownPermillePerSec < kDistanceTestMinRampRatePermillePerSec ||
              in.rampDownPermillePerSec > kDistanceTestMaxRampRatePermillePerSec ||
              (in.enablePushRamp &&
               (in.rampUpPermillePerSec < kDistanceTestMinRampRatePermillePerSec ||
                in.rampUpPermillePerSec > kDistanceTestMaxRampRatePermillePerSec)))
               ? BottleProfileBuildError::RampRateInvalid
           : (!bottleMotionProfileValid(
                 rawProfileFromGeometry(in, true), in.normalEffortPermille,
                 metresToTicksConstexpr(in.forwardDistanceM, in.distancePerEncoderTickM)))
               ? BottleProfileBuildError::TickBoundaryInvalid
               : BottleProfileBuildError::None;
}

}  // namespace detail

// Builds and validates a `BottleMotionProfileConfig` from physical geometry and
// rule landmarks. Parameter validity is checked whether `in.enabled` is true or
// false so invalid shipped settings cannot hide behind the disable flag; when
// `!ok` and `in.enabled` is true, `profile` carries an invalid sentinel so
// `distanceTestConfigValid()` also refuses it fail-closed.
constexpr BottleMotionProfileBuildResult buildBottleMotionProfile(
    const BottleProfileGeometryInputs& in) {
    return detail::checkBottleGeometryParameters(in) == BottleProfileBuildError::None
               ? BottleMotionProfileBuildResult(
                     true, BottleProfileBuildError::None,
                     resolvedBottleStartDistanceM(in),
                     resolvedBottleStartDistanceM(in) - in.pusherContactLeadM,
                     (resolvedBottleStartDistanceM(in) - in.pusherContactLeadM) -
                         in.approachMarginM,
                     detail::rawProfileFromGeometry(in, in.enabled))
               : BottleMotionProfileBuildResult(
                     false, detail::checkBottleGeometryParameters(in), 0.0, 0.0, 0.0,
                     in.enabled ? BottleMotionProfileConfig(true, 0, 0, 0U, 0U, false, 0, 0,
                                                            0U, 0U)
                                : BottleMotionProfileConfig::disabled());
}

// Conservative supervised starting point: 150/1000 effort, a 1,000-tick
// forward target, a 400-tick reverse target, a 500 ms brake after each target,
// 500 ms of encoder stability before a direction change, a 1.5 s no-edge
// progress bound, and a 15 s hard bound per leg.
//
// These are library defaults, not the user-editable interface. The actual
// `env:distance-test` image supplies its values from
// `src/standalone/DistanceTestSettings.h`; these defaults remain for tests and
// for any other caller that does not supply its own configuration.
constexpr uint16_t kDefaultDistanceTestEffortPermille = 150U;
constexpr int32_t kDefaultDistanceTestForwardTargetTicks = 1000;
constexpr int32_t kDefaultDistanceTestReverseTargetTicks = 400;
constexpr uint32_t kDefaultDistanceTestBrakeDurationMs = 500U;
constexpr uint32_t kDefaultDistanceTestSettleStableMs = 500U;
constexpr uint32_t kDefaultDistanceTestSettleTimeoutMs = 3000U;
constexpr uint32_t kDefaultDistanceTestProgressTimeoutMs = 1500U;
constexpr uint32_t kDefaultDistanceTestDriveTimeoutMs = 15000U;

constexpr DistanceTestConfig kDefaultDistanceTestConfig(
    kDefaultDistanceTestEffortPermille, kDefaultDistanceTestForwardTargetTicks,
    kDefaultDistanceTestReverseTargetTicks, kDefaultDistanceTestBrakeDurationMs,
    kDefaultDistanceTestSettleStableMs, kDefaultDistanceTestSettleTimeoutMs,
    kDefaultDistanceTestProgressTimeoutMs, kDefaultDistanceTestDriveTimeoutMs,
    kDefaultStartTriggerConfig);

static_assert(distanceTestConfigValid(kDefaultDistanceTestConfig),
              "default distance-test configuration must satisfy safety bounds");

enum class DistanceTestState : uint8_t {
    POWER_OFF = 0,
    INITIALIZING = 1,
    WAITING_FOR_TRIGGER = 2,
    FORWARD_DRIVING = 3,
    FORWARD_BRAKING = 4,
    FORWARD_SETTLING = 5,
    REVERSE_DRIVING = 6,
    REVERSE_BRAKING = 7,
    REVERSE_SETTLING = 8,
    FINISHED = 9,
    FAULT = 10,
};

inline const char* distanceTestStateName(DistanceTestState state) {
    switch (state) {
        case DistanceTestState::POWER_OFF:
            return "POWER_OFF";
        case DistanceTestState::INITIALIZING:
            return "INITIALIZING";
        case DistanceTestState::WAITING_FOR_TRIGGER:
            return "WAITING_FOR_TRIGGER";
        case DistanceTestState::FORWARD_DRIVING:
            return "FORWARD_DRIVING";
        case DistanceTestState::FORWARD_BRAKING:
            return "FORWARD_BRAKING";
        case DistanceTestState::FORWARD_SETTLING:
            return "FORWARD_SETTLING";
        case DistanceTestState::REVERSE_DRIVING:
            return "REVERSE_DRIVING";
        case DistanceTestState::REVERSE_BRAKING:
            return "REVERSE_BRAKING";
        case DistanceTestState::REVERSE_SETTLING:
            return "REVERSE_SETTLING";
        case DistanceTestState::FINISHED:
            return "FINISHED";
        case DistanceTestState::FAULT:
            return "FAULT";
    }
    return "?";
}

enum class DistanceTestFault : uint8_t {
    None = 0,
    InvalidConfig = 1,
    DriveTimeout = 2,
    NoEncoderProgress = 3,
    DidNotSettle = 4,
};

inline const char* distanceTestFaultName(DistanceTestFault fault) {
    switch (fault) {
        case DistanceTestFault::None:
            return "none";
        case DistanceTestFault::InvalidConfig:
            return "invalid_config";
        case DistanceTestFault::DriveTimeout:
            return "drive_timeout";
        case DistanceTestFault::NoEncoderProgress:
            return "no_encoder_progress";
        case DistanceTestFault::DidNotSettle:
            return "did_not_settle";
    }
    return "?";
}

// Laptop-free fault identity for the distance-test image.
//
// The generic `Faulted` pattern (fast blink) says "a fault latched" but not
// which one. This diagnostic-only pattern blinks the fault's numeric code:
// N short blinks (120 ms on, 180 ms off), then an off pause, repeating every
// 2000 ms, so 1/2/3/4 blinks name invalid_config/drive_timeout/
// no_encoder_progress/did_not_settle. `None` and any code above the known range
// fall back to the generic fast blink so an unnamed fault is never displayed as
// a valid code. The LED is an indicator, not a safety mechanism: the fault path
// has already disabled the motor before this decides what to show.
inline bool distanceTestFaultIndicatorLedOn(DistanceTestFault fault, uint32_t nowMs) {
    constexpr uint32_t kHighestCode =
        static_cast<uint32_t>(DistanceTestFault::DidNotSettle);
    constexpr uint32_t kSlotMs = 300U;
    constexpr uint32_t kOnMs = 120U;
    constexpr uint32_t kCycleMs = 2000U;

    const uint32_t code = static_cast<uint32_t>(fault);
    if (code == 0U || code > kHighestCode) {
        return standaloneIndicatorLedOn(StandaloneIndicatorState::Faulted, nowMs);
    }
    const uint32_t phaseMs = nowMs % kCycleMs;
    if (phaseMs >= kHighestCode * kSlotMs) {
        return false;
    }
    const uint32_t slot = phaseMs / kSlotMs;
    return slot < code && (phaseMs % kSlotMs) < kOnMs;
}

// Output command for the distance test. Constructible only by
// `DistanceTestController`, so the motor adapter accepts no other caller's
// diagnostic drive.
class DistanceTestOutput {
public:
    constexpr DistanceTestOutput() : mode_(MotorMode::Disabled), magnitudePermille_(0U) {}

    MotorMode mode() const { return mode_; }
    uint16_t magnitudePermille() const { return magnitudePermille_; }
    bool isDriving() const { return isDrivingMode(mode_); }

private:
    friend class DistanceTestController;

    constexpr DistanceTestOutput(MotorMode mode, uint16_t magnitudePermille)
        : mode_(mode), magnitudePermille_(magnitudePermille) {}

    MotorMode mode_;
    uint16_t magnitudePermille_;
};

struct DistanceTestStep {
    DistanceTestState state = DistanceTestState::POWER_OFF;
    DistanceTestForwardPhase forwardPhase = DistanceTestForwardPhase::NONE;
    DistanceTestOutput output{};
    StandaloneIndicatorState indicator = StandaloneIndicatorState::Waiting;
    DistanceTestFault fault = DistanceTestFault::None;
    bool resetEncoderThisPass = false;
    bool forwardStartedThisPass = false;
    bool forwardTargetReachedThisPass = false;
    bool reverseStartedThisPass = false;
    bool reverseTargetReachedThisPass = false;
    bool finishedThisPass = false;
    bool faultedThisPass = false;
    // One-pass edge: the encoder first reached the configured predicted-contact
    // threshold. Print the retained summary once, not every pass.
    bool predictedContactCrossedThisPass = false;
    // One-pass edge: the forward leg ended (target reached or faulted). The
    // retained approach summary is complete and worth printing once.
    bool approachSummaryThisPass = false;
};

class DistanceTestController {
public:
    explicit DistanceTestController(
        const DistanceTestConfig& config = kDefaultDistanceTestConfig)
        : config_(config), trigger_(config.triggerConfig) {}

    const DistanceTestConfig& config() const { return config_; }
    DistanceTestState state() const { return state_; }
    DistanceTestForwardPhase forwardPhase() const { return forwardPhase_; }
    DistanceTestFault fault() const { return fault_; }
    const StartTriggerDetector& trigger() const { return trigger_; }
    // Retained summary of the most recent forward leg. Meaningful only while
    // the bottle profile is enabled; zero-initialized otherwise.
    const DistanceTestApproachDiagnostics& approachDiagnostics() const {
        return approachDiagnostics_;
    }
    // Tick count captured when the reverse leg began. Meaningful only once the
    // controller has entered REVERSE_DRIVING; zero before that.
    int32_t reverseStartTicks() const { return reverseStartTicks_; }

    void begin(uint32_t nowMs) {
        trigger_.reset();
        fault_ = DistanceTestFault::None;
        forwardStartedAtMs_ = nowMs;
        reverseStartedAtMs_ = nowMs;
        phaseEnteredAtMs_ = nowMs;
        lastProgressAtMs_ = nowMs;
        lastProgressTicks_ = 0;
        settleEnteredAtMs_ = nowMs;
        lastSettleChangeAtMs_ = nowMs;
        settleTicks_ = 0;
        reverseStartTicks_ = 0;
        approachDiagnostics_ = DistanceTestApproachDiagnostics();
        predictedContactCrossedThisPass_ = false;
        approachSummaryThisPass_ = false;
        resetForwardProfile(nowMs);
        if (!distanceTestConfigValid(config_)) {
            state_ = DistanceTestState::FAULT;
            fault_ = DistanceTestFault::InvalidConfig;
            return;
        }
        state_ = DistanceTestState::INITIALIZING;
    }

    void reset() {
        trigger_.reset();
        state_ = DistanceTestState::POWER_OFF;
        fault_ = DistanceTestFault::None;
        forwardStartedAtMs_ = 0U;
        reverseStartedAtMs_ = 0U;
        phaseEnteredAtMs_ = 0U;
        lastProgressAtMs_ = 0U;
        lastProgressTicks_ = 0;
        settleEnteredAtMs_ = 0U;
        lastSettleChangeAtMs_ = 0U;
        settleTicks_ = 0;
        reverseStartTicks_ = 0;
        approachDiagnostics_ = DistanceTestApproachDiagnostics();
        predictedContactCrossedThisPass_ = false;
        approachSummaryThisPass_ = false;
        resetForwardProfile(0U);
    }

    DistanceTestStep update(uint32_t nowMs, bool rawTriggerActive, int32_t encoderTicks) {
        DistanceTestStep step;
        predictedContactCrossedThisPass_ = false;
        approachSummaryThisPass_ = false;

        if (!distanceTestConfigValid(config_)) {
            if (state_ != DistanceTestState::FAULT) {
                state_ = DistanceTestState::FAULT;
                fault_ = DistanceTestFault::InvalidConfig;
                step.faultedThisPass = true;
            }
            resetForwardProfile(nowMs);
            step.state = state_;
            step.forwardPhase = forwardPhase_;
            step.fault = fault_;
            step.output = DistanceTestOutput(MotorMode::Disabled, 0U);
            step.indicator = indicatorState();
            return step;
        }

        if (state_ == DistanceTestState::POWER_OFF) {
            step.state = state_;
            step.forwardPhase = forwardPhase_;
            step.output = DistanceTestOutput(MotorMode::Disabled, 0U);
            step.indicator = indicatorState();
            return step;
        }

        const StartTriggerVerdict triggerVerdict = trigger_.update(nowMs, rawTriggerActive);

        switch (state_) {
            case DistanceTestState::POWER_OFF:
                break;

            case DistanceTestState::INITIALIZING:
                if (triggerVerdict.inactiveQualified) {
                    state_ = DistanceTestState::WAITING_FOR_TRIGGER;
                    phaseEnteredAtMs_ = nowMs;
                }
                break;

            case DistanceTestState::WAITING_FOR_TRIGGER:
                if (triggerVerdict.activated) {
                    state_ = DistanceTestState::FORWARD_DRIVING;
                    forwardStartedAtMs_ = nowMs;
                    phaseEnteredAtMs_ = nowMs;
                    lastProgressAtMs_ = nowMs;
                    lastProgressTicks_ = 0;
                    startForwardProfile(nowMs);
                    step.forwardStartedThisPass = true;
                    step.resetEncoderThisPass = true;
                }
                break;

            case DistanceTestState::FORWARD_DRIVING:
                if (encoderTicks >= config_.forwardTargetTicks) {
                    state_ = DistanceTestState::FORWARD_BRAKING;
                    resetForwardProfile(nowMs);
                    phaseEnteredAtMs_ = nowMs;
                    step.forwardTargetReachedThisPass = true;
                    approachSummaryThisPass_ = true;
                } else {
                    if (encoderTicks > lastProgressTicks_) {
                        lastProgressTicks_ = encoderTicks;
                        lastProgressAtMs_ = nowMs;
                    }
                    if (static_cast<uint32_t>(nowMs - forwardStartedAtMs_) >=
                        config_.driveTimeoutMs) {
                        latchFault(DistanceTestFault::DriveTimeout, step);
                    } else if (static_cast<uint32_t>(nowMs - lastProgressAtMs_) >=
                               config_.progressTimeoutMs) {
                        latchFault(DistanceTestFault::NoEncoderProgress, step);
                    } else {
                        updateForwardProfile(nowMs, encoderTicks);
                    }
                }
                break;

            case DistanceTestState::FORWARD_BRAKING:
                if (static_cast<uint32_t>(nowMs - phaseEnteredAtMs_) >=
                    config_.brakeDurationMs) {
                    enterSettling(DistanceTestState::FORWARD_SETTLING, nowMs, encoderTicks);
                }
                break;

            case DistanceTestState::FORWARD_SETTLING:
                if (settleComplete(nowMs, encoderTicks)) {
                    if (config_.reverseTargetTicks > 0) {
                        state_ = DistanceTestState::REVERSE_DRIVING;
                        reverseStartedAtMs_ = nowMs;
                        reverseStartTicks_ = encoderTicks;
                        phaseEnteredAtMs_ = nowMs;
                        lastProgressAtMs_ = nowMs;
                        lastProgressTicks_ = encoderTicks;
                        step.reverseStartedThisPass = true;
                    } else {
                        state_ = DistanceTestState::FINISHED;
                        phaseEnteredAtMs_ = nowMs;
                        step.finishedThisPass = true;
                    }
                } else if (static_cast<uint32_t>(nowMs - settleEnteredAtMs_) >=
                           config_.settleTimeoutMs) {
                    latchFault(DistanceTestFault::DidNotSettle, step);
                }
                break;

            case DistanceTestState::REVERSE_DRIVING: {
                const int64_t reverseTarget =
                    static_cast<int64_t>(reverseStartTicks_) - config_.reverseTargetTicks;
                if (static_cast<int64_t>(encoderTicks) <= reverseTarget) {
                    state_ = DistanceTestState::REVERSE_BRAKING;
                    phaseEnteredAtMs_ = nowMs;
                    step.reverseTargetReachedThisPass = true;
                } else {
                    if (encoderTicks < lastProgressTicks_) {
                        lastProgressTicks_ = encoderTicks;
                        lastProgressAtMs_ = nowMs;
                    }
                    if (static_cast<uint32_t>(nowMs - reverseStartedAtMs_) >=
                        config_.driveTimeoutMs) {
                        latchFault(DistanceTestFault::DriveTimeout, step);
                    } else if (static_cast<uint32_t>(nowMs - lastProgressAtMs_) >=
                               config_.progressTimeoutMs) {
                        latchFault(DistanceTestFault::NoEncoderProgress, step);
                    }
                }
                break;
            }

            case DistanceTestState::REVERSE_BRAKING:
                if (static_cast<uint32_t>(nowMs - phaseEnteredAtMs_) >=
                    config_.brakeDurationMs) {
                    enterSettling(DistanceTestState::REVERSE_SETTLING, nowMs, encoderTicks);
                }
                break;

            case DistanceTestState::REVERSE_SETTLING:
                if (settleComplete(nowMs, encoderTicks)) {
                    state_ = DistanceTestState::FINISHED;
                    phaseEnteredAtMs_ = nowMs;
                    step.finishedThisPass = true;
                } else if (static_cast<uint32_t>(nowMs - settleEnteredAtMs_) >=
                           config_.settleTimeoutMs) {
                    latchFault(DistanceTestFault::DidNotSettle, step);
                }
                break;

            case DistanceTestState::FINISHED:
            case DistanceTestState::FAULT:
                break;
        }

        step.state = state_;
        step.forwardPhase = forwardPhase_;
        step.fault = fault_;
        step.output = currentOutput();
        step.indicator = indicatorState();
        step.predictedContactCrossedThisPass = predictedContactCrossedThisPass_;
        step.approachSummaryThisPass = approachSummaryThisPass_;
        return step;
    }

    DistanceTestOutput currentOutput() const {
        switch (state_) {
            case DistanceTestState::FORWARD_DRIVING:
                return DistanceTestOutput(
                    MotorMode::DriveForward,
                    config_.bottleProfile.enabled ? currentForwardEffortPermille_
                                                  : config_.effortPermille);
            case DistanceTestState::FORWARD_BRAKING:
                return DistanceTestOutput(MotorMode::Brake, 0U);
            case DistanceTestState::REVERSE_DRIVING:
                return DistanceTestOutput(MotorMode::DriveReverse, config_.effortPermille);
            case DistanceTestState::REVERSE_BRAKING:
                return DistanceTestOutput(MotorMode::Brake, 0U);
            case DistanceTestState::POWER_OFF:
            case DistanceTestState::INITIALIZING:
            case DistanceTestState::WAITING_FOR_TRIGGER:
            case DistanceTestState::FORWARD_SETTLING:
            case DistanceTestState::REVERSE_SETTLING:
            case DistanceTestState::FINISHED:
            case DistanceTestState::FAULT:
                return DistanceTestOutput(MotorMode::Disabled, 0U);
        }
        return DistanceTestOutput(MotorMode::Disabled, 0U);
    }

    StandaloneIndicatorState indicatorState() const {
        switch (state_) {
            case DistanceTestState::POWER_OFF:
            case DistanceTestState::INITIALIZING:
                return StandaloneIndicatorState::Waiting;
            case DistanceTestState::WAITING_FOR_TRIGGER:
                return StandaloneIndicatorState::Ready;
            case DistanceTestState::FORWARD_DRIVING:
            case DistanceTestState::FORWARD_BRAKING:
            case DistanceTestState::FORWARD_SETTLING:
            case DistanceTestState::REVERSE_DRIVING:
            case DistanceTestState::REVERSE_BRAKING:
            case DistanceTestState::REVERSE_SETTLING:
                return StandaloneIndicatorState::Running;
            case DistanceTestState::FINISHED:
                return StandaloneIndicatorState::Finished;
            case DistanceTestState::FAULT:
                return StandaloneIndicatorState::Faulted;
        }
        return StandaloneIndicatorState::Faulted;
    }

private:
    void latchFault(DistanceTestFault fault, DistanceTestStep& step) {
        if (state_ == DistanceTestState::FORWARD_DRIVING) {
            approachSummaryThisPass_ = true;
        }
        state_ = DistanceTestState::FAULT;
        fault_ = fault;
        resetForwardProfile(0U);
        step.faultedThisPass = true;
    }

    void resetForwardProfile(uint32_t nowMs) {
        forwardPhase_ = DistanceTestForwardPhase::NONE;
        currentForwardEffortPermille_ = 0U;
        peakForwardTicks_ = 0;
        contactEffortReachedTicks_ = 0;
        pushRampEntryTicks_ = 0;
        lastEffortUpdateAtMs_ = nowMs;
        effortSlewRemainderPermilleMs_ = 0U;
        contactEffortReached_ = false;
    }

    void startForwardProfile(uint32_t nowMs) {
        peakForwardTicks_ = 0;
        contactEffortReachedTicks_ = 0;
        contactEffortReachedAtMs_ = 0U;
        lastEffortUpdateAtMs_ = nowMs;
        effortSlewRemainderPermilleMs_ = 0U;
        approachDiagnostics_ = DistanceTestApproachDiagnostics();
        currentForwardEffortPermille_ = config_.effortPermille;
        if (!config_.bottleProfile.enabled) {
            forwardPhase_ = DistanceTestForwardPhase::CONSTANT;
            pushRampEntryTicks_ = 0;
            contactEffortReached_ = false;
            return;
        }
        forwardPhase_ = DistanceTestForwardPhase::CRUISE;
        pushRampEntryTicks_ = config_.bottleProfile.pushRampStartTicks;
        approachDiagnostics_.predictedContactTicks =
            config_.bottleProfile.predictedContactTicks;
        contactEffortReached_ =
            (config_.effortPermille <= config_.bottleProfile.contactPushEffortPermille);
        if (contactEffortReached_) {
            approachDiagnostics_.contactEffortReached = true;
            approachDiagnostics_.contactEffortReachedAtMs = nowMs;
            approachDiagnostics_.contactEffortReachedTicks = 0;
        }
    }

    void updateForwardProfile(uint32_t nowMs, int32_t encoderTicks) {
        if (!config_.bottleProfile.enabled) {
            forwardPhase_ = DistanceTestForwardPhase::CONSTANT;
            currentForwardEffortPermille_ = config_.effortPermille;
            return;
        }

        const BottleMotionProfileConfig& bp = config_.bottleProfile;
        if (encoderTicks > peakForwardTicks_) {
            peakForwardTicks_ = encoderTicks;
        }

        if (forwardPhase_ == DistanceTestForwardPhase::CRUISE &&
            peakForwardTicks_ >= bp.approachStartTicks) {
            forwardPhase_ = DistanceTestForwardPhase::APPROACH;
            lastEffortUpdateAtMs_ = nowMs;
            effortSlewRemainderPermilleMs_ = 0U;
            approachDiagnostics_.approachEntered = true;
            approachDiagnostics_.approachEnteredAtMs = nowMs;
            approachDiagnostics_.approachStartTicks = peakForwardTicks_;
            approachDiagnostics_.effortAtApproachEntryPermille =
                currentForwardEffortPermille_;
        }
        if (forwardPhase_ == DistanceTestForwardPhase::APPROACH &&
            peakForwardTicks_ >= bp.predictedContactTicks) {
            forwardPhase_ = DistanceTestForwardPhase::CONTACT_PUSH;
        }
        if (forwardPhase_ == DistanceTestForwardPhase::CONTACT_PUSH && bp.enablePushRamp &&
            contactEffortReached_ && peakForwardTicks_ >= bp.pushRampStartTicks) {
            forwardPhase_ = DistanceTestForwardPhase::PUSH_RAMP;
            pushRampEntryTicks_ =
                (contactEffortReachedTicks_ <= bp.pushRampStartTicks)
                    ? bp.pushRampStartTicks
                    : contactEffortReachedTicks_;
            lastEffortUpdateAtMs_ = nowMs;
            effortSlewRemainderPermilleMs_ = 0U;
        }

        uint16_t desiredEffort = config_.effortPermille;
        switch (forwardPhase_) {
            case DistanceTestForwardPhase::NONE:
            case DistanceTestForwardPhase::CONSTANT:
            case DistanceTestForwardPhase::CRUISE:
                desiredEffort = config_.effortPermille;
                break;

            case DistanceTestForwardPhase::APPROACH: {
                const int64_t spanTicks =
                    static_cast<int64_t>(bp.predictedContactTicks) -
                    static_cast<int64_t>(bp.approachStartTicks);
                int64_t progressed =
                    static_cast<int64_t>(peakForwardTicks_) -
                    static_cast<int64_t>(bp.approachStartTicks);
                if (progressed < 0) {
                    progressed = 0;
                } else if (progressed > spanTicks) {
                    progressed = spanTicks;
                }
                const int64_t totalDrop =
                    static_cast<int64_t>(config_.effortPermille) -
                    static_cast<int64_t>(bp.contactPushEffortPermille);
                const uint16_t dropPermille =
                    static_cast<uint16_t>((totalDrop * progressed) / spanTicks);
                desiredEffort = static_cast<uint16_t>(config_.effortPermille - dropPermille);
                if (desiredEffort > currentForwardEffortPermille_) {
                    desiredEffort = currentForwardEffortPermille_;
                }
                break;
            }

            case DistanceTestForwardPhase::CONTACT_PUSH:
                desiredEffort = bp.contactPushEffortPermille;
                if (desiredEffort > currentForwardEffortPermille_) {
                    desiredEffort = currentForwardEffortPermille_;
                }
                break;

            case DistanceTestForwardPhase::PUSH_RAMP: {
                const int64_t spanTicks = static_cast<int64_t>(bp.pushRampSpanTicks);
                int64_t progressed =
                    static_cast<int64_t>(peakForwardTicks_) -
                    static_cast<int64_t>(pushRampEntryTicks_);
                if (progressed < 0) {
                    progressed = 0;
                } else if (progressed > spanTicks) {
                    progressed = spanTicks;
                }
                const int64_t totalRise =
                    static_cast<int64_t>(bp.pushRampEffortCeilingPermille) -
                    static_cast<int64_t>(bp.contactPushEffortPermille);
                const uint16_t risePermille =
                    static_cast<uint16_t>((totalRise * progressed) / spanTicks);
                desiredEffort =
                    static_cast<uint16_t>(bp.contactPushEffortPermille + risePermille);
                if (desiredEffort < currentForwardEffortPermille_) {
                    desiredEffort = currentForwardEffortPermille_;
                }
                break;
            }
        }

        if (currentForwardEffortPermille_ == desiredEffort) {
            lastEffortUpdateAtMs_ = nowMs;
            effortSlewRemainderPermilleMs_ = 0U;
        } else {
            const uint32_t elapsedMs =
                static_cast<uint32_t>(nowMs - lastEffortUpdateAtMs_);
            if (elapsedMs >= kDistanceTestEffortSlewPeriodMs) {
                const uint16_t ratePermillePerSec =
                    desiredEffort < currentForwardEffortPermille_
                        ? bp.rampDownPermillePerSec
                        : bp.rampUpPermillePerSec;
                const uint64_t budgetPermilleMs =
                    static_cast<uint64_t>(ratePermillePerSec) *
                        static_cast<uint64_t>(elapsedMs) +
                    static_cast<uint64_t>(effortSlewRemainderPermilleMs_);
                const uint64_t maxStepPermille = budgetPermilleMs / 1000ULL;
                lastEffortUpdateAtMs_ = nowMs;

                if (desiredEffort < currentForwardEffortPermille_) {
                    const uint16_t neededDrop = static_cast<uint16_t>(
                        currentForwardEffortPermille_ - desiredEffort);
                    if (maxStepPermille >= neededDrop) {
                        currentForwardEffortPermille_ = desiredEffort;
                        effortSlewRemainderPermilleMs_ = 0U;
                    } else {
                        currentForwardEffortPermille_ = static_cast<uint16_t>(
                            currentForwardEffortPermille_ -
                            static_cast<uint16_t>(maxStepPermille));
                        effortSlewRemainderPermilleMs_ =
                            static_cast<uint32_t>(budgetPermilleMs % 1000ULL);
                    }
                } else {
                    const uint16_t neededRise = static_cast<uint16_t>(
                        desiredEffort - currentForwardEffortPermille_);
                    if (maxStepPermille >= neededRise) {
                        currentForwardEffortPermille_ = desiredEffort;
                        effortSlewRemainderPermilleMs_ = 0U;
                    } else {
                        currentForwardEffortPermille_ = static_cast<uint16_t>(
                            currentForwardEffortPermille_ +
                            static_cast<uint16_t>(maxStepPermille));
                        effortSlewRemainderPermilleMs_ =
                            static_cast<uint32_t>(budgetPermilleMs % 1000ULL);
                    }
                }
            }
        }

        // Hard safety bounds: never exceed normal effort or drop below contact floor.
        if (currentForwardEffortPermille_ > config_.effortPermille) {
            currentForwardEffortPermille_ = config_.effortPermille;
        }
        if (currentForwardEffortPermille_ < bp.contactPushEffortPermille) {
            currentForwardEffortPermille_ = bp.contactPushEffortPermille;
        }
        if (forwardPhase_ == DistanceTestForwardPhase::PUSH_RAMP &&
            currentForwardEffortPermille_ > bp.pushRampEffortCeilingPermille) {
            currentForwardEffortPermille_ = bp.pushRampEffortCeilingPermille;
        }
        if (!contactEffortReached_ &&
            (forwardPhase_ == DistanceTestForwardPhase::APPROACH ||
             forwardPhase_ == DistanceTestForwardPhase::CONTACT_PUSH) &&
            currentForwardEffortPermille_ <= bp.contactPushEffortPermille) {
            contactEffortReached_ = true;
            contactEffortReachedTicks_ = peakForwardTicks_;
            contactEffortReachedAtMs_ = nowMs;
            approachDiagnostics_.contactEffortReached = true;
            approachDiagnostics_.contactEffortReachedAtMs = nowMs;
            approachDiagnostics_.contactEffortReachedTicks = peakForwardTicks_;
        }

        // Recorded after the slew and clamp above, so the captured effort is the
        // value this pass actually commands. Evaluated once per forward leg.
        if (!approachDiagnostics_.predictedContactCrossed &&
            peakForwardTicks_ >= bp.predictedContactTicks) {
            recordPredictedContactCrossing(nowMs);
            predictedContactCrossedThisPass_ = true;
        }
    }

    void recordPredictedContactCrossing(uint32_t nowMs) {
        DistanceTestApproachDiagnostics& diag = approachDiagnostics_;
        diag.predictedContactCrossed = true;
        diag.predictedContactAtMs = nowMs;
        diag.predictedContactEncoderTicks = peakForwardTicks_;
        diag.commandedEffortAtPredictedContactPermille = currentForwardEffortPermille_;
        diag.contactEffortReachedAtOrBeforePredictedContact = contactEffortReached_;

        const uint32_t approachMs =
            static_cast<uint32_t>(nowMs - diag.approachEnteredAtMs);
        const int32_t traversedTicks = peakForwardTicks_ - diag.approachStartTicks;
        if (diag.approachEntered && approachMs > 0U && traversedTicks > 0) {
            diag.approachAverageRateValid = true;
            diag.approachAverageTicksPerSec = static_cast<int32_t>(
                (static_cast<int64_t>(traversedTicks) * 1000) / approachMs);
        }

        const uint16_t entryEffortPermille = diag.effortAtApproachEntryPermille;
        const uint16_t contactEffortPermille =
            config_.bottleProfile.contactPushEffortPermille;
        if (diag.approachEntered && entryEffortPermille > contactEffortPermille &&
            config_.bottleProfile.rampDownPermillePerSec > 0U) {
            diag.approachFeasibilityAvailable = true;
            diag.requiredRampTimeMs = static_cast<int32_t>(
                (static_cast<int64_t>(entryEffortPermille - contactEffortPermille) * 1000) /
                config_.bottleProfile.rampDownPermillePerSec);
            diag.availableApproachTimeMs = static_cast<int32_t>(approachMs);
        }
    }

    void enterSettling(DistanceTestState settleState, uint32_t nowMs, int32_t encoderTicks) {
        state_ = settleState;
        phaseEnteredAtMs_ = nowMs;
        settleEnteredAtMs_ = nowMs;
        lastSettleChangeAtMs_ = nowMs;
        settleTicks_ = encoderTicks;
    }

    bool settleComplete(uint32_t nowMs, int32_t encoderTicks) {
        if (encoderTicks != settleTicks_) {
            settleTicks_ = encoderTicks;
            lastSettleChangeAtMs_ = nowMs;
        }
        return static_cast<uint32_t>(nowMs - lastSettleChangeAtMs_) >=
               config_.settleStableMs;
    }

    DistanceTestConfig config_;
    StartTriggerDetector trigger_;
    DistanceTestState state_ = DistanceTestState::POWER_OFF;
    DistanceTestForwardPhase forwardPhase_ = DistanceTestForwardPhase::NONE;
    DistanceTestFault fault_ = DistanceTestFault::None;
    uint16_t currentForwardEffortPermille_ = 0U;
    int32_t peakForwardTicks_ = 0;
    int32_t contactEffortReachedTicks_ = 0;
    int32_t pushRampEntryTicks_ = 0;
    uint32_t lastEffortUpdateAtMs_ = 0U;
    uint32_t effortSlewRemainderPermilleMs_ = 0U;
    bool contactEffortReached_ = false;
    uint32_t contactEffortReachedAtMs_ = 0U;
    bool predictedContactCrossedThisPass_ = false;
    bool approachSummaryThisPass_ = false;
    DistanceTestApproachDiagnostics approachDiagnostics_{};
    uint32_t forwardStartedAtMs_ = 0U;
    uint32_t reverseStartedAtMs_ = 0U;
    uint32_t phaseEnteredAtMs_ = 0U;
    uint32_t lastProgressAtMs_ = 0U;
    int32_t lastProgressTicks_ = 0;
    uint32_t settleEnteredAtMs_ = 0U;
    uint32_t lastSettleChangeAtMs_ = 0U;
    int32_t settleTicks_ = 0;
    int32_t reverseStartTicks_ = 0;
};

}  // namespace ev
