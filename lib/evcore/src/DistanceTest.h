#pragma once

#include <cstdint>

#include "Motion.h"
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
constexpr uint32_t kDistanceTestMaxBrakeDurationMs = 2000U;
constexpr uint32_t kDistanceTestMaxSettleStableMs = 2000U;
constexpr uint32_t kDistanceTestMaxSettleTimeoutMs = 5000U;
constexpr uint32_t kDistanceTestMaxDriveTimeoutMs = 180000U;
constexpr int32_t kDistanceTestMaxTargetTicks = 1000000;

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
          triggerConfig(triggerConfig_) {}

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
           config.driveTimeoutMs <= kDistanceTestMaxDriveTimeoutMs;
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
};

class DistanceTestController {
public:
    explicit DistanceTestController(
        const DistanceTestConfig& config = kDefaultDistanceTestConfig)
        : config_(config), trigger_(config.triggerConfig) {}

    const DistanceTestConfig& config() const { return config_; }
    DistanceTestState state() const { return state_; }
    DistanceTestFault fault() const { return fault_; }
    const StartTriggerDetector& trigger() const { return trigger_; }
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
    }

    DistanceTestStep update(uint32_t nowMs, bool rawTriggerActive, int32_t encoderTicks) {
        DistanceTestStep step;

        if (!distanceTestConfigValid(config_)) {
            if (state_ != DistanceTestState::FAULT) {
                state_ = DistanceTestState::FAULT;
                fault_ = DistanceTestFault::InvalidConfig;
                step.faultedThisPass = true;
            }
            step.state = state_;
            step.fault = fault_;
            step.output = DistanceTestOutput(MotorMode::Disabled, 0U);
            step.indicator = indicatorState();
            return step;
        }

        if (state_ == DistanceTestState::POWER_OFF) {
            step.state = state_;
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
                    step.forwardStartedThisPass = true;
                    step.resetEncoderThisPass = true;
                }
                break;

            case DistanceTestState::FORWARD_DRIVING:
                if (encoderTicks >= config_.forwardTargetTicks) {
                    state_ = DistanceTestState::FORWARD_BRAKING;
                    phaseEnteredAtMs_ = nowMs;
                    step.forwardTargetReachedThisPass = true;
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
        step.fault = fault_;
        step.output = currentOutput();
        step.indicator = indicatorState();
        return step;
    }

    DistanceTestOutput currentOutput() const {
        switch (state_) {
            case DistanceTestState::FORWARD_DRIVING:
                return DistanceTestOutput(MotorMode::DriveForward, config_.effortPermille);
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
        state_ = DistanceTestState::FAULT;
        fault_ = fault;
        step.faultedThisPass = true;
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
    DistanceTestFault fault_ = DistanceTestFault::None;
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
