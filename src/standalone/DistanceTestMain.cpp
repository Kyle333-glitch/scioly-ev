#include <Arduino.h>

#include <cstdio>

#include <DistanceTest.h>
#include <FirmwareIdentity.h>
#include <MotorDriverPlan.h>
#include <StandaloneIndicator.h>

#include "DistanceTestSettings.h"
#include "EncoderInput.h"
#include "MotorDriver.h"
#include "PinMap.h"
#include "SerialTransport.h"
#include "VehicleConfig.h"

// ---------------------------------------------------------------------------
// The distance-test image - `env:distance-test`
// ---------------------------------------------------------------------------
//
// What this image is for
//
//   One supervised, trigger-started two-leg run that stops each leg on encoder
//   distance rather than time: forward to the forward stop derived from the
//   event Target Distance and Bottle Line, brake and settle, then reverse by
//   the derived return distance from the settled turnaround, brake and settle.
//   The event inputs and derived leg distances live in
//   `DistanceTestSettings.h`. It exists so distances can be requested and
//   observed before the competition calibration gates are complete.
//
// What it is not
//
//   It is not the competition image. It loads no competition preset, announces
//   no run and consults no calibration provenance. The targets are converted
//   with the project's preliminary rollout scale in `src/VehicleConfig.h`; every
//   result is a diagnostic measurement of that scale, not evidence that the
//   competition image is calibrated.
//
// Arming
//
//   There is no arm command, no serial/host authorization and no production
//   calibration gate on this path. The complete sequence is: `setup()`
//   de-energizes the driver and calls `begin()` (INITIALIZING); the trigger must
//   be observed stably released; one fresh debounced press starts the forward
//   leg. `VehicleRuntime`, the competition state machine, calibration provenance
//   and the run execution plan are not called by this image, so none of their
//   readiness gates can hold it. The only precondition left is
//   `ev::distanceTestConfigValid(kConfig)`, a compile-time-checked configuration
//   validity test - not a calibration or hardware-verification record.
//
// Safety
//
//   The motor driver is de-energized first at boot, remains disabled until a
//   fresh debounced trigger press after a stable release, is bounded on each leg
//   by both a no-encoder-progress timeout and a hard drive timeout, brakes for a
//   bounded interval at each target, waits for the encoder to stop changing
//   before changing direction, and latches disabled in every terminal state. One
//   press starts at most one run per power cycle.
//
//   The encoder boundary is reset when the forward run starts. The vehicle must
//   already be stationary for that reference to be meaningful; the firmware
//   cannot prove standstill.

static_assert(EV_FIRMWARE_VARIANT == 5,
              "src/standalone/DistanceTestMain.cpp is the distance-test image only; "
              "build env:distance-test");

#if defined(EV_BENCH_H1A_DIAGNOSTIC)
#error "EV_BENCH_H1A_DIAGNOSTIC is bench-only and must never be defined for the distance-test image"
#endif

namespace {

// All distance-test values, derived targets, trigger debounce and telemetry
// cadence live in `DistanceTestSettings.h`.
using namespace distance_test_settings;

ev::DistanceTestController& controllerRef() {
    static ev::DistanceTestController instance(kConfig);
    return instance;
}

const char* diagMotorModeName(ev::MotorMode mode) {
    switch (mode) {
        case ev::MotorMode::Disabled:
            return "Disabled";
        case ev::MotorMode::Coast:
            return "Coast";
        case ev::MotorMode::Brake:
            return "Brake";
        case ev::MotorMode::DriveForward:
            return "DriveForward";
        case ev::MotorMode::DriveReverse:
            return "DriveReverse";
    }
    return "?";
}

bool isForwardLeg(ev::DistanceTestState state) {
    switch (state) {
        case ev::DistanceTestState::FORWARD_DRIVING:
        case ev::DistanceTestState::FORWARD_BRAKING:
        case ev::DistanceTestState::FORWARD_SETTLING:
            return true;
        default:
            return false;
    }
}

bool isReverseLeg(ev::DistanceTestState state) {
    switch (state) {
        case ev::DistanceTestState::REVERSE_DRIVING:
        case ev::DistanceTestState::REVERSE_BRAKING:
        case ev::DistanceTestState::REVERSE_SETTLING:
            return true;
        default:
            return false;
    }
}

bool diagBootReported = false;
uint32_t diagLastReportMs = 0U;
bool diagHaveLastState = false;
ev::DistanceTestState diagLastState = ev::DistanceTestState::POWER_OFF;
uint32_t diagStateEnteredMs = 0U;
uint32_t diagRunStartMs = 0U;
bool diagRunStarted = false;

void diagStageLine(int written) {
    if (written <= 0 || static_cast<uint16_t>(written) > ev::kSerialLineCapacity) {
        return;
    }
    (void)evhw::serialTransport::port().stage(static_cast<uint16_t>(written), false);
}

void diagStageBootLine() {
    char* working = evhw::serialTransport::port().workingBuffer();
    const int written = std::snprintf(
        working, ev::kSerialLineBufferBytes,
        "EV BOOT fw=%s rev=%s dirty=%d variant=%s target_mm=%lu "
        "bottle_line_mm=%lu forward_mm=%lu forward_ticks=%ld "
        "backward_mm=%lu backward_ticks=%ld stop_comp_mm=%ld scale_um_tick=%lu "
        "effort_permille=%u "
        "target_time_ms=%lu brake_ms=%lu settle_ms=%lu settle_timeout_ms=%lu "
        "progress_ms=%lu timeout_ms=%lu bottle_prof=%d bottle_mm=%ld "
        "approach_mm=%ld approach_ticks=%ld contact_mm=%ld contact_ticks=%ld "
        "contact_permille=%u push_ramp=%d push_ceil_permille=%u",
        ev::kFirmwareFamily, evhw::vehicleConfig::buildRevision(),
        evhw::vehicleConfig::buildIsDirty() ? 1 : 0,
        ev::firmwareVariantName(ev::FirmwareVariant::DistanceTest),
        static_cast<unsigned long>(kTargetDistanceMm),
        static_cast<unsigned long>(kBottleLineDistanceMm),
        static_cast<unsigned long>(kForwardDistanceMm),
        static_cast<long>(kForwardTargetTicks),
        static_cast<unsigned long>(kBackwardDistanceMm),
        static_cast<long>(kReverseTargetTicks),
        static_cast<long>(kForwardStopCompensationMm), kScaleMicrometresPerTick,
        static_cast<unsigned>(kEffortPermille),
        static_cast<unsigned long>(kTargetTimeMs),
        static_cast<unsigned long>(kBrakeDurationMs),
        static_cast<unsigned long>(kSettleStableMs),
        static_cast<unsigned long>(kSettleTimeoutMs),
        static_cast<unsigned long>(kProgressTimeoutMs),
        static_cast<unsigned long>(kDriveTimeoutMs),
        kBottleProfile.enabled ? 1 : 0,
        static_cast<long>(kBottleStartDistanceMm),
        static_cast<long>(kApproachStartDistanceMm),
        static_cast<long>(kBottleProfile.approachStartTicks),
        static_cast<long>(kPredictedContactDistanceMm),
        static_cast<long>(kBottleProfile.predictedContactTicks),
        static_cast<unsigned>(kBottleProfile.contactPushEffortPermille),
        kBottleProfile.enablePushRamp ? 1 : 0,
        static_cast<unsigned>(kBottleProfile.pushRampEffortCeilingPermille));
    diagStageLine(written);
}

// One-shot line when the encoder first reaches the configured PREDICTED contact
// threshold. "Predicted" is deliberate: this is a geometry threshold, not an
// observation that the bottle was touched, and commanded effort is not speed.
void diagStageApproachCrossLine(void) {
    const ev::DistanceTestApproachDiagnostics& diag =
        controllerRef().approachDiagnostics();
    char* working = evhw::serialTransport::port().workingBuffer();
    const int written = std::snprintf(
        working, ev::kSerialLineBufferBytes,
        "EV approach_crossed predicted_ticks=%ld predicted_mm=%ld at_ms=%lu ticks=%ld "
        "commanded_permille=%u contact_at_or_before=%d contact_permille=%u "
        "approach_entry_ms=%lu entry_ticks=%ld entry_permille=%u avg_ticks_s=%ld "
        "avg_valid=%d feasible=%d required_ms=%ld available_ms=%ld",
        static_cast<long>(diag.predictedContactTicks),
        static_cast<long>(kPredictedContactDistanceMm),
        static_cast<unsigned long>(diag.predictedContactAtMs),
        static_cast<long>(diag.predictedContactEncoderTicks),
        static_cast<unsigned>(diag.commandedEffortAtPredictedContactPermille),
        diag.contactEffortReachedAtOrBeforePredictedContact ? 1 : 0,
        static_cast<unsigned>(kBottleProfile.contactPushEffortPermille),
        static_cast<unsigned long>(diag.approachEnteredAtMs),
        static_cast<long>(diag.approachStartTicks),
        static_cast<unsigned>(diag.effortAtApproachEntryPermille),
        static_cast<long>(diag.approachAverageTicksPerSec),
        diag.approachAverageRateValid ? 1 : 0,
        diag.approachFeasibilityAvailable ? 1 : 0,
        static_cast<long>(diag.requiredRampTimeMs),
        static_cast<long>(diag.availableApproachTimeMs));
    diagStageLine(written);
}

// One-shot line when the forward leg ends. This is the retained summary: it is
// printed once, not every control pass, and it is the one line to record when
// tuning approach distance, ramp-down rate, or contact effort.
void diagStageApproachSummaryLine(const ev::DistanceTestStep& step) {
    const ev::DistanceTestApproachDiagnostics& diag =
        controllerRef().approachDiagnostics();
    char* working = evhw::serialTransport::port().workingBuffer();
    const int written = std::snprintf(
        working, ev::kSerialLineBufferBytes,
        "EV approach_summary end=%s crossed=%d predicted_ticks=%ld predicted_mm=%ld "
        "crossed_ms=%lu crossed_ticks=%ld commanded_permille=%u contact_at_or_before=%d "
        "contact_permille=%u contact_reached=%d contact_ms=%lu contact_ticks=%ld "
        "avg_ticks_s=%ld avg_valid=%d feasible=%d required_ms=%ld available_ms=%ld",
        ev::distanceTestStateName(step.state), diag.predictedContactCrossed ? 1 : 0,
        static_cast<long>(diag.predictedContactTicks),
        static_cast<long>(kPredictedContactDistanceMm),
        static_cast<unsigned long>(diag.predictedContactAtMs),
        static_cast<long>(diag.predictedContactEncoderTicks),
        static_cast<unsigned>(diag.commandedEffortAtPredictedContactPermille),
        diag.contactEffortReachedAtOrBeforePredictedContact ? 1 : 0,
        static_cast<unsigned>(kBottleProfile.contactPushEffortPermille),
        diag.contactEffortReached ? 1 : 0,
        static_cast<unsigned long>(diag.contactEffortReachedAtMs),
        static_cast<long>(diag.contactEffortReachedTicks),
        static_cast<long>(diag.approachAverageTicksPerSec),
        diag.approachAverageRateValid ? 1 : 0,
        diag.approachFeasibilityAvailable ? 1 : 0,
        static_cast<long>(diag.requiredRampTimeMs),
        static_cast<long>(diag.availableApproachTimeMs));
    diagStageLine(written);
}

void diagStageStatusLine(uint32_t nowMs, int32_t encoderTicks,
                         const ev::DistanceTestStep& step) {
    const ev::Drv8874Inputs requested =
        ev::drv8874InputsForRequest(step.output.mode(), step.output.magnitudePermille());
    const uint16_t enCount =
        ev::pwmCountFromPermille(requested.dutyPermille, ev::kPlannedPwmResolutionBits);
    const long distanceMm =
        static_cast<long>(static_cast<double>(encoderTicks) * kDistancePerEncoderTickM * 1000.0);
    const uint32_t sinceDriveMs = diagRunStarted ? (nowMs - diagRunStartMs) : 0U;
    const uint32_t phaseMs = nowMs - diagStateEnteredMs;

    const char* legName = "none";
    int32_t targetTicks = 0;
    int32_t remainingTicks = 0;
    if (isForwardLeg(step.state)) {
        legName = "forward";
        targetTicks = kForwardTargetTicks;
        remainingTicks = targetTicks - encoderTicks;
    } else if (isReverseLeg(step.state)) {
        legName = "reverse";
        targetTicks = controllerRef().reverseStartTicks() - kReverseTargetTicks;
        remainingTicks = encoderTicks - targetTicks;
    }

    char* working = evhw::serialTransport::port().workingBuffer();
    const int written = std::snprintf(
        working, ev::kSerialLineBufferBytes,
        "EV state=%s leg=%s fwd_phase=%s ticks=%ld distance_mm=%ld target_ticks=%ld "
        "remaining_ticks=%ld mode=%s permille=%u ph=%d en=%u nsleep=%d "
        "since_drive_ms=%lu phase_ms=%lu fault=%s",
        ev::distanceTestStateName(step.state), legName,
        ev::distanceTestForwardPhaseName(step.forwardPhase),
        static_cast<long>(encoderTicks), distanceMm, static_cast<long>(targetTicks),
        static_cast<long>(remainingTicks), diagMotorModeName(step.output.mode()),
        static_cast<unsigned>(step.output.magnitudePermille()), requested.phaseHigh ? 1 : 0,
        static_cast<unsigned>(enCount), requested.nSleepHigh ? 1 : 0,
        static_cast<unsigned long>(sinceDriveMs), static_cast<unsigned long>(phaseMs),
        ev::distanceTestFaultName(step.fault));
    diagStageLine(written);
}

}  // namespace

void setup() {
    // 1. De-energize and configure the driver before anything else can request
    //    motion.
    evhw::motorDriver::beginDisabled();

    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, LOW);

    pinMode(evhw::kStartTrigger, INPUT_PULLUP);

    evhw::serialTransport::begin(kDiagSerialBaud);
    diagBootReported = false;
    diagLastReportMs = 0U;
    diagHaveLastState = false;
    diagRunStarted = false;

    // 2. Establish the encoder reference while the drivetrain should be
    //    stationary. The run start performs a fresh reset and reference.
    evhw::encoderInput::begin();

    // 3. The controller remains disabled through initialization.
    const uint32_t nowMs = millis();
    controllerRef().begin(nowMs);
}

void loop() {
    const uint32_t nowMs = millis();
    const bool rawTriggerActive = (digitalRead(evhw::kStartTrigger) == LOW);

    // One coherent encoder instant for this pass. The controller only reads this
    // value; the ISR remains the only counter writer.
    const evhw::encoderInput::TickSnapshot snapshot = evhw::encoderInput::snapshotTicks();
    const ev::DistanceTestStep step = controllerRef().update(
        nowMs, rawTriggerActive, snapshot.ticks);

    // The start boundary is a fresh reference. The drivetrain must already be
    // stationary for this to be physically meaningful; firmware cannot prove it.
    if (step.resetEncoderThisPass) {
        evhw::encoderInput::resetAndReestablishReference();
    }

    if (step.forwardStartedThisPass) {
        diagRunStartMs = nowMs;
        diagRunStarted = true;
    }
    if (!diagHaveLastState || step.state != diagLastState) {
        diagHaveLastState = true;
        diagLastState = step.state;
        diagStateEnteredMs = nowMs;
    }

    // `Disabled` for every non-drive state, `Brake` for the bounded stops, and
    // `DriveForward`/`DriveReverse` only while the controller is driving.
    evhw::motorDriver::applyDistanceTest(step.output);

    // The fault pattern blinks the fault's numeric code so a latched fault can
    // be read without a laptop; every other state keeps the shared patterns.
    const bool statusLedOn =
        (step.state == ev::DistanceTestState::FAULT)
            ? ev::distanceTestFaultIndicatorLedOn(step.fault, nowMs)
            : ev::standaloneIndicatorLedOn(step.indicator, nowMs);
    digitalWrite(LED_BUILTIN, statusLedOn ? HIGH : LOW);

    // One-shot calibration lines for the optional profile. They are staged to the
    // transport and pumped on the next pass, so they never block the control loop
    // or repeat every cycle.
    if (static_cast<bool>(Serial) && kBottleProfile.enabled) {
        if (step.predictedContactCrossedThisPass) {
            diagStageApproachCrossLine();
        }
        if (step.approachSummaryThisPass) {
            diagStageApproachSummaryLine(step);
        }
    }

    evhw::serialTransport::port().pump();
    if (static_cast<uint32_t>(nowMs - diagLastReportMs) >= kDiagStatusPeriodMs) {
        diagLastReportMs = nowMs;
        if (static_cast<bool>(Serial)) {
            if (!diagBootReported) {
                diagStageBootLine();
                diagBootReported = true;
            } else {
                const int32_t reportedTicks =
                    step.resetEncoderThisPass ? 0 : snapshot.ticks;
                diagStageStatusLine(nowMs, reportedTicks, step);
            }
        }
    }
}
