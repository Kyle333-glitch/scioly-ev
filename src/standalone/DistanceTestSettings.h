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

// Tournament level from `lib/evcore/src/RunConfig.h`. Fixes the official
// Bottle Start Point along the centre line (rule 7.c.ii.(5)):
//   * `ev::TournamentLevel::RegionalInvitational` -> 2.00 m
//   * `ev::TournamentLevel::State`                -> 3.00 m
//   * `ev::TournamentLevel::National`             -> 4.00 m
// Used only when `kEnableBottleProfile` below is true (and
// `kUseCustomBottleStartDistance` is false). Does not enforce level-specific
// grid intervals on `kTargetDistanceM` or `kBottleLineDistanceM`.
constexpr ev::TournamentLevel kTournamentLevel =
    ev::TournamentLevel::RegionalInvitational;

// ---------------------------------------------------------------------------
// Advanced run values - not announced by the event
// ---------------------------------------------------------------------------

// Forward-stop margin beyond the Bottle Line, in metres. The competition image
// requires this from measured bottle-interaction evidence; this diagnostic has
// no calibration gate, so 0.0 stops at the rule landmark. Do not set a nonzero
// value without a physical measurement.
constexpr double kForwardStopMarginM = 0.0;

// Optional signed endpoint compensation, in metres, added to the forward leg
// AND (through the derivation below) to the reverse leg. It is NOT
// `kPusherContactLeadM`: the lead only predicts where the pusher first touches,
// while this constant absorbs everything between the pusher face and the
// bottle's scoring reference after the push (bottle radius, catcher shape,
// rotation, slipping). Measure it, do not derive it from the lead.
//
//   * positive: the vehicle drives further past the Bottle Line, for a bottle
//     that finished SHORT of it in the calibration run;
//   * negative: the vehicle stops short of the Bottle Line, for a bottle that
//     finished PAST it;
//   * 0.00 (shipped default): the exact baseline leg lengths, no compensation.
//
// Bounded to one vehicle length (`+-0.80 m`, rule 3.d); the build fails if the
// resulting legs are not both positive. Calibration: one run at 0.00, then set
// this to the measured distance the bottle's reference finished from the Bottle
// Line, with the sign above. See `docs/standalone-ev-operation.md`.
constexpr double kForwardStopCompensationM = 0.0;

// Motor effort in permille (1000 = full scale).
//
// Deliberate conservative configuration decision: this is the 300-permille
// value the operator used previously, not a validated or electrically proven
// safe setting. It is NOT a claim that 300 is safe - the RA4M1 overheating
// cause is still unresolved - and it is NOT the historical `distance-test`
// baseline, which was 900U. The controller's supported range is unchanged
// (`ev::kDistanceTestMaxEffortPermille = 900U`), and the 900U configuration is
// retained as a synthetic regression case in `test_distance_legacy_golden` and
// `test_distance_bottle_profile`.
//
// Why 300: the production ceiling (`kPlannedMaxEffortPermille` in
// `src/VehicleConfig.h`) is 300, so the first physical run of this diagnostic
// now matches the only effort the vehicle layer is allowed to command. At 300
// the optional profile's 180-permille contact effort and 220-permille push
// ceiling remain internally valid (both <= normal effort).
constexpr uint16_t kEffortPermille = 300U;

// ---------------------------------------------------------------------------
// Bottle-aware forward motion profile (ENABLED by default: Strategy B)
// ---------------------------------------------------------------------------
//
// When `kEnableBottleProfile` is `false`, the forward leg commands flat
// `kEffortPermille` from start to `kForwardTargetTicks` (exact original
// `distance-test` behavior). That is the rollback configuration, not the
// shipped one.
//
// When `kEnableBottleProfile` is `true` (shipped default), the forward leg is:
//   CRUISE (`kEffortPermille`)
//     -> APPROACH (encoder-and-time-slewed deceleration before predicted contact)
//     -> CONTACT_PUSH (gentle `kContactPushEffortPermille` push)
//     -> PUSH_RAMP (only when `kEnablePushRamp`, the shipped default)
//     -> FORWARD_BRAKING -> FORWARD_SETTLING -> reverse leg unchanged.
//
// Every physical dimension and effort below marked UNCALIBRATED is a safe
// structural placeholder, NOT a physical measurement of this vehicle.

// Master feature switch. Shipped `true` so one trigger press on the electrically
// cleared vehicle executes the complete bottle-aware profile with no laptop,
// serial command, or calibration authorization. Set `false` to restore the
// baseline flat-effort `distance-test` behavior.
constexpr bool kEnableBottleProfile = true;

// Set `true` only for a non-standard practice-course bottle placement; keep
// `false` for official tournament-level placement from `kTournamentLevel`.
constexpr bool kUseCustomBottleStartDistance = false;

// Custom Bottle Start Point from the Start Point, in metres. Used only when
// `kUseCustomBottleStartDistance` is `true`; must remain inside `(0, kTargetDistanceM)`.
constexpr double kCustomBottleStartDistanceM = 2.00;

// UNCALIBRATED: signed longitudinal lead ahead of the vehicle's Measurement
// Point (MP, rule 8.f.ii) at which the pusher first touches a bottle placed at
// `bottleStartM` (rule 7.c.ii.(5)), in metres:
//   `kPusherContactLeadM = bottleStartM - mpAtInitialTouchM`
//   `predictedContactM   = bottleStartM - kPusherContactLeadM`
// Positive when the pusher touches the bottle before the MP reaches
// `bottleStartM`; `0.00` uncalibrated placeholder; negative only if a recessed
// catcher touches after a front-mounted MP passes `bottleStartM`. Bounded to
// `[-0.80, +0.80] m` (rule 3.d max vehicle length). Measure physically before use.
constexpr double kPusherContactLeadM = 0.00;

// UNCALIBRATED: distance before predicted bottle contact at which `CRUISE`
// begins ramping down into `APPROACH`, in metres. Actual speed reduction
// depends on drivetrain coasting/friction, not PWM duty alone, and must be
// calibrated on the floor.
constexpr double kApproachMarginM = 0.60;

// UNCALIBRATED: gentle contact and sustained bottle-pushing effort, in permille
// (`50 .. kEffortPermille`). Must stay high enough to keep the loaded vehicle
// moving without stalling; if the motor stalls, the existing `kProgressTimeoutMs`
// guard disables the motor rather than surging power.
constexpr uint16_t kContactPushEffortPermille = 180U;

// UNCALIBRATED: maximum rate of effort decrease during `APPROACH`, in
// permille per second (`10 .. 5000`). Combined with the spatial ramp across
// `kApproachMarginM` (spatial interpolation paces the drop over distance, while
// this caps `|d(effort)/dt|`; at the shipped `kEffortPermille = 300` a
// `300 -> 180` drop needs `0.10 s`, and the old `900 -> 180` configuration would
// need `0.60 s`). The approach diagnostics report whether the drop actually
// completed before predicted contact.
constexpr uint16_t kRampDownPermillePerSec = 1200U;

// Conditional pushing ramp (Strategy B) - ENABLED by default.
//
// WARNING: Passing the Bottle Start Point does NOT mean the bottle has been
// released. Throughout the forward leg the pusher remains against the bottle,
// and a motor encoder cannot detect whether the bottle is upright, leaning, or
// lost. `true` is the requested shipped default for the pencil-triggered image;
// it is not evidence that the mechanism safely captures and pushes the bottle at
// the higher ceiling. Set `false` (Strategy A) as the rollback if physical runs
// show the ramp is unsafe.
constexpr bool kEnablePushRamp = true;

// UNCALIBRATED: minimum travel past predicted contact held at
// `kContactPushEffortPermille` before `PUSH_RAMP` may begin, in metres.
constexpr double kPushRampDelayAfterContactM = 0.50;

// UNCALIBRATED: forward travel span over which `PUSH_RAMP` interpolates from
// `kContactPushEffortPermille` up to `kPushRampEffortCeilingPermille`, in metres.
constexpr double kPushRampSpanM = 1.00;

// UNCALIBRATED: separately bounded pushing effort ceiling during `PUSH_RAMP`,
// in permille (`kContactPushEffortPermille .. kEffortPermille`). Can never
// exceed `kEffortPermille`.
constexpr uint16_t kPushRampEffortCeilingPermille = 220U;

// UNCALIBRATED: maximum rate of effort increase during `PUSH_RAMP`, in
// permille per second (`10 .. 5000`). Kept gentler than ramp-down to limit
// overturning acceleration on the bottle.
constexpr uint16_t kRampUpPermillePerSec = 120U;

// Required safe geometry boundaries, in metres:
//   * at least `kMinCruiseBeforeApproachM` of initial travel before `APPROACH`;
//   * at least `kMinPostContactPushM` between predicted contact and forward stop.
constexpr double kMinCruiseBeforeApproachM = 0.30;
constexpr double kMinPostContactPushM = 0.50;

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
// Point to the forward stop (Target Point + Bottle Line + margin + optional
// endpoint compensation); the reverse leg is the forward leg minus the Target
// Distance, so the settled turnaround returns the Measurement Point to the
// Target Point whatever the compensation is. Forward travel during braking and
// settling is not subtracted, so the final position is a measurement, not an
// absolute return-to-Target-Point controller.
constexpr ev::DistanceTestLegTargets kLegTargets = ev::deriveDistanceTestLegTargets(
    kTargetDistanceM, kBottleLineDistanceM, kForwardStopMarginM,
    kForwardStopCompensationM);
constexpr double kForwardDistanceM = kLegTargets.forwardDistanceM;
constexpr double kBackwardDistanceM = kLegTargets.reverseDistanceM;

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
constexpr int32_t kForwardStopCompensationMm = static_cast<int32_t>(
    kForwardStopCompensationM * 1000.0 +
    (kForwardStopCompensationM < 0.0 ? -0.5 : 0.5));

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

// Derived bottle-profile geometry and validated controller sub-configuration.
// Validated at compile time even while `kEnableBottleProfile` is false so
// invalid geometry or effort bounds cannot compile silently.
constexpr ev::BottleProfileGeometryInputs kBottleGeometryInputs(
    kEnableBottleProfile, kUseCustomBottleStartDistance, kTournamentLevel,
    kCustomBottleStartDistanceM, kTargetDistanceM, kForwardDistanceM,
    kDistancePerEncoderTickM, kPusherContactLeadM, kApproachMarginM,
    kMinCruiseBeforeApproachM, kMinPostContactPushM, kEffortPermille,
    kContactPushEffortPermille, kRampDownPermillePerSec, kEnablePushRamp,
    kPushRampDelayAfterContactM, kPushRampSpanM, kPushRampEffortCeilingPermille,
    kRampUpPermillePerSec);

constexpr ev::BottleMotionProfileBuildResult kBottleProfileBuild =
    ev::buildBottleMotionProfile(kBottleGeometryInputs);
constexpr ev::BottleMotionProfileConfig kBottleProfile = kBottleProfileBuild.profile;
constexpr int32_t kBottleStartDistanceMm =
    static_cast<int32_t>(kBottleProfileBuild.bottleStartDistanceM * 1000.0 + 0.5);
constexpr int32_t kPredictedContactDistanceMm =
    static_cast<int32_t>(kBottleProfileBuild.predictedContactDistanceM * 1000.0 + 0.5);
constexpr int32_t kApproachStartDistanceMm =
    static_cast<int32_t>(kBottleProfileBuild.approachStartDistanceM * 1000.0 + 0.5);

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
static_assert(kForwardStopCompensationM >= -ev::kDistanceTestMaxEndpointCompensationM &&
                  kForwardStopCompensationM <= ev::kDistanceTestMaxEndpointCompensationM,
              "forward-stop compensation must stay within one vehicle length");
static_assert(kLegTargets.ok,
              "rule landmarks plus the forward-stop compensation do not produce two "
              "positive legs");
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
static_assert(kEffortPermille <= ev::kDistanceTestMaxEffortPermille,
              "distance-test normal effort must not exceed the 900-permille controller ceiling");
static_assert(kBottleProfileBuild.ok,
              "bottle-aware motion profile parameters or geometry boundaries are invalid");

// Complete compile-time configuration handed to the pure controller.
constexpr ev::DistanceTestConfig kConfig(
    kEffortPermille, kForwardTargetTicks, kReverseTargetTicks, kBrakeDurationMs,
    kSettleStableMs, kSettleTimeoutMs, kProgressTimeoutMs, kDriveTimeoutMs,
    kTriggerConfig, kBottleProfile);

static_assert(ev::distanceTestConfigValid(kConfig),
              "distance-test configuration violates safety bounds");

}  // namespace distance_test_settings
