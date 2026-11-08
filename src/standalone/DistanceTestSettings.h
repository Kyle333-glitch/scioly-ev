#pragma once

#include <cstdint>

#include <DistanceTest.h>
#include <RunConfig.h>

#include "VehicleConfig.h"

// ---------------------------------------------------------------------------
// Distance-test settings - the one place to edit this image's run values
// ---------------------------------------------------------------------------
//
// `src/standalone/DistanceTestMain.cpp` includes this file and uses `kConfig`.
// Edit the event inputs at the top, rebuild `env:distance-test`, and upload.
// Every variable in this file has a comment explaining its role.
//
// The encoder scale is the one value not duplicated here: it is
// `evhw::vehicleConfig::kPlannedDistancePerEncoderTickM` in
// `src/VehicleConfig.h`, shared by every image. The diagnostic effort ceiling
// and generic safety limits live in `lib/evcore/src/DistanceTest.h`.
//
// There is deliberately no runtime command interface for this diagnostic.

namespace distance_test_settings {

// ---------------------------------------------------------------------------
// Event inputs - copy the values the event supervisor announces
// ---------------------------------------------------------------------------
//
// The event does not announce a forward or backward leg distance. It announces
// a Target Point and a Bottle Line; the competition image derives its legs from
// those landmarks. This diagnostic does the same for its two legs.

// Whole-run Target Time from the event, in seconds. The event range is
// 10.0-20.0 s. This diagnostic has no total-run timer or speed controller, so
// this value is the base of the per-leg hard drive bound (Target Time plus a
// margin below). It does not command speed and does not guarantee the vehicle
// finishes within this time.
constexpr double kTargetTimeS = 20.0;

// Target Distance from the Start Point to the Target Point, in metres. The
// event range is 5.00-9.00 m. This is not the forward leg's length: the vehicle
// first travels to the Bottle Line, which sits beyond the Target Point.
constexpr double kTargetDistanceM = 5.00;

// Bottle Line Distance beyond the Target Point, in metres. The event range is
// 1.00-3.00 m. The forward leg ends at the Bottle Line plus the forward-stop
// margin below; the reverse leg is commanded back by that same distance plus
// the margin.
constexpr double kBottleLineDistanceM = 3.00;

// Tournament level is not an input here. It fixes the Bottle Start Point and
// the announced-grid spacing, but neither affects the two leg endpoints this
// image tests. The static checks below therefore enforce the rule ranges, not
// the level-specific grid.

// ---------------------------------------------------------------------------
// Advanced run values - not announced by the event
// ---------------------------------------------------------------------------

// Forward-stop margin beyond the Bottle Line, in metres. The competition image
// requires this from measured bottle-interaction evidence; this diagnostic has
// no calibration gate, so 0.0 stops at the rule landmark. Do not set a nonzero
// value without a physical measurement.
constexpr double kForwardStopMarginM = 0.0;

// Motor effort in permille (1000 = full scale). 900 is a nominal 3x increase
// over the prior 300 command; actual speed is not linear in effort and must be
// measured. Diagnostic-only: the production ceiling remains 300. Stopping
// distance at 900 is unmeasured; lower this immediately if the vehicle is not
// tracking straight or the stop is not controlled.
constexpr uint16_t kEffortPermille = 900U;

// Bounded Brake command after each leg; controller maximum is 2,000 ms.
constexpr uint32_t kBrakeDurationMs = 500U;

// Encoder must remain unchanged for this long before a direction change.
constexpr uint32_t kSettleStableMs = 500U;

// Maximum wait for that stable interval; exceeding it latches DidNotSettle.
constexpr uint32_t kSettleTimeoutMs = 3000U;

// Maximum time without a new encoder edge while driving; the fast stall guard.
constexpr uint32_t kProgressTimeoutMs = 1500U;

// Trigger debounce in milliseconds: the input must first remain inactive this
// long after boot, then remain active this long to count as one press.
constexpr uint32_t kTriggerInactiveQualificationMs = 100U;
constexpr uint32_t kTriggerActiveQualificationMs = 40U;

// Assembled trigger configuration; both values above feed this object.
constexpr ev::StartTriggerConfig kTriggerConfig(kTriggerInactiveQualificationMs,
                                                kTriggerActiveQualificationMs);

// USB telemetry baud rate; this image has no serial command input path.
constexpr unsigned long kDiagSerialBaud = 115200;

// How often the live status line is printed while the image is running.
constexpr uint32_t kDiagStatusPeriodMs = 500U;

// ---------------------------------------------------------------------------
// Derived values - do not edit; they follow from the inputs above
// ---------------------------------------------------------------------------

// Event Target Time converted to milliseconds for the controller timeout.
constexpr uint32_t kTargetTimeMs =
    static_cast<uint32_t>(kTargetTimeS * 1000.0 + 0.5);

// Rule-derived leg distances, in metres. The forward leg runs from the Start
// Point to the forward stop (Target Point + Bottle Line + margin); the reverse
// leg is commanded back from the settled forward turnaround (Bottle Line +
// margin). Forward travel during braking and settling is not subtracted, so the
// final position is a measurement, not an absolute return-to-Target-Point
// controller.
constexpr double kForwardDistanceM =
    kTargetDistanceM + kBottleLineDistanceM + kForwardStopMarginM;
constexpr double kBackwardDistanceM =
    kBottleLineDistanceM + kForwardStopMarginM;

// Event landmarks and derived leg distances converted to signed millimetres.
// A positive value is required; the controller itself treats a zero reverse
// target as "skip the reverse leg", but this image requires both legs.
constexpr int32_t kTargetDistanceMm =
    static_cast<int32_t>(kTargetDistanceM * 1000.0 + 0.5);
constexpr int32_t kBottleLineDistanceMm =
    static_cast<int32_t>(kBottleLineDistanceM * 1000.0 + 0.5);
constexpr int32_t kForwardDistanceMm =
    static_cast<int32_t>(kForwardDistanceM * 1000.0 + 0.5);
constexpr int32_t kBackwardDistanceMm =
    static_cast<int32_t>(kBackwardDistanceM * 1000.0 + 0.5);

// Preliminary rollout scale from `VehicleConfig.h`; edit it there, not here.
constexpr double kDistancePerEncoderTickM =
    evhw::vehicleConfig::kPlannedDistancePerEncoderTickM;

// Encoder tick targets converted from the derived leg distances and the
// rollout scale, so the targets and the reported millimetres cannot disagree.
constexpr int32_t kForwardTargetTicks =
    static_cast<int32_t>(kForwardDistanceM / kDistancePerEncoderTickM + 0.5);
constexpr int32_t kReverseTargetTicks =
    static_cast<int32_t>(kBackwardDistanceM / kDistancePerEncoderTickM + 0.5);

// Extra time allowed beyond the event Target Time before a leg faults. It
// covers a run slower than the announced Target Time without making that
// target a hard motion requirement.
constexpr uint32_t kDriveTimeoutMarginMs = 10000U;

// Hard per-leg drive bound: event Target Time plus the margin. At the current
// 20.0 s Target Time this is 30,000 ms, the previous bound. This is a safety
// limit, not a speed target.
constexpr uint32_t kDriveTimeoutMs = kTargetTimeMs + kDriveTimeoutMarginMs;

// Micrometres-per-tick value used only by the boot report.
constexpr unsigned long kScaleMicrometresPerTick =
    static_cast<unsigned long>(kDistancePerEncoderTickM * 1000000.0 + 0.5);

// Refuse an event input outside the announced range, a negative margin, or a
// combination that cannot produce a usable tick target or legal timeout.
static_assert(kTargetTimeS >= ev::rules2027::kTargetTimeMinS &&
                  kTargetTimeS <= ev::rules2027::kTargetTimeMaxS,
              "target time must be inside the event's 10.0-20.0 s range");
static_assert(kTargetDistanceM >= ev::rules2027::kTargetDistanceMinM &&
                  kTargetDistanceM <= ev::rules2027::kTargetDistanceMaxM,
              "target distance must be inside the event's 5.00-9.00 m range");
static_assert(kBottleLineDistanceM >= ev::rules2027::kBottleLineDistanceMinM &&
                  kBottleLineDistanceM <= ev::rules2027::kBottleLineDistanceMaxM,
              "bottle line distance must be inside the event's 1.00-3.00 m range");
static_assert(kForwardStopMarginM >= 0.0, "forward-stop margin cannot be negative");
static_assert(kForwardDistanceM > 0.0, "forward distance must be positive");
static_assert(kBackwardDistanceM > 0.0, "backward distance must be positive");
static_assert(kForwardDistanceMm > 0, "forward distance must be at least 1 mm");
static_assert(kBackwardDistanceMm > 0, "backward distance must be at least 1 mm");
static_assert(kTargetTimeMs > kProgressTimeoutMs,
              "target time must be longer than the encoder-progress timeout");
static_assert(kTargetTimeMs <= ev::kDistanceTestMaxDriveTimeoutMs,
              "target time exceeds the controller's maximum drive timeout");
static_assert(kDriveTimeoutMs > kTargetTimeMs,
              "drive timeout margin must be positive");
static_assert(kDriveTimeoutMs <= ev::kDistanceTestMaxDriveTimeoutMs,
              "target time plus margin exceeds the controller's maximum drive timeout");
static_assert(kDistancePerEncoderTickM > 0.0, "distance scale must be positive");
static_assert(kForwardTargetTicks > 0,
              "forward target must convert to at least one encoder tick");
static_assert(kReverseTargetTicks > 0,
              "reverse target must convert to at least one encoder tick");

// Complete compile-time configuration handed to the pure controller.
constexpr ev::DistanceTestConfig kConfig(
    kEffortPermille, kForwardTargetTicks, kReverseTargetTicks, kBrakeDurationMs,
    kSettleStableMs, kSettleTimeoutMs, kProgressTimeoutMs, kDriveTimeoutMs,
    kTriggerConfig);

static_assert(ev::distanceTestConfigValid(kConfig),
              "distance-test configuration violates safety bounds");

}  // namespace distance_test_settings
