# Operating the EV without a laptop

This is the operator guide for the laptop-free images:

| Image | Environment | What it is |
|---|---|---|
| **Immediate standalone** | `env:nano_r4` | Open-loop, pencil-triggered movement sequence (`POWER_OFF → INITIALIZING → WAITING_FOR_TRIGGER → FORWARD → STOPPING → REVERSE → FINISHED`). No laptop, no serial arming, no 1.5 s hold gesture, and no competition calibration gates. |
| **Standalone diagnostic** | `env:standalone-diag` | Supervised, wheels-raised test: one bounded, low-effort motor pulse from the physical pencil trigger. Proves the trigger, the driver enable path and the onboard battery supply work with no computer attached. |
| **Distance test** | `env:distance-test` | Supervised, trigger-started two-leg run that stops each leg on an encoder tick target (default 8.00 m forward to the Bottle Line, then 3.00 m reverse from the forward turnaround) instead of a fixed duration, brakes and settles between legs, then latches disabled. The shipped forward leg is the bottle-aware Strategy B profile (cruise, approach, gentle contact push, bounded push ramp); no laptop, serial arming or production calibration gate is needed. Shipped effort is the conservative 300 permille (unvalidated; see C2). Uses the preliminary rollout scale; it is a diagnostic, not the competition image. |
| **Standalone competition (default)** | `env:nano_r4-competition` | The calibrated competition image. Arms itself from the physical trigger (1.5 s hold), loads the competition preset, and runs the full competition state machine after a start press once calibration in section E is complete. |

Status of each claim in this file:

* **Software implemented and built** — all standalone images compile, and the
  logic is covered by host tests (`test/test_standalone/`,
  `test/test_distance_sequence/`, `test/test_distance_entry/`,
  `test/test_distance_bottle_profile/`, and the golden-trace regression in
  `test/test_distance_legacy_golden/`).
* **Bench testing outstanding** — no motor has been powered and no trigger has
  been pressed by a coding agent. Every physical step below is a step you perform
  and record.
* **Competition performance verified** — not yet, and it cannot be until
  section E is done on the real vehicle.

Two hard rules before anything else:

1. **The motor supply disconnect is the primary stop.** Keep it within reach and
   know how to open it. No firmware behavior in this document replaces it.
2. **Never power the motor driver and assume the Nano is powered** — and never
   feed the pack into the Nano until the supply-path check in section B1 is
   recorded. The repository states the Nano's supply pin as *unknown*
   (`docs/bringup/E0-wiring-and-component-inventory.md`, item **W-04**;
   `docs/bringup/E0-hazard-register.md`, hazard **H-03**). That is not a
   formality: pack voltage on the wrong Nano input destroys the board.

---

## A. Uploading the standalone diagnostic firmware

From PowerShell:

```powershell
Set-Location "$HOME\Projects\scioly-ev"
pio run -e standalone-diag
pio run -e standalone-diag -t upload
```

The upload step runs `scripts/nano_upload_touch.py`, which performs the
1200-bps touch the board's DFU bootloader needs and then flashes. The COM port
disappearing and reappearing during this is normal.

Optional confirmation that the right image is on the board (USB attached, before
you go untethered):

```powershell
pio device monitor
```

Expect a `BOOT,...` line whose identity contains `variant=standalone-diag`. Type
`status` if you want the live state; `Ctrl+C` leaves the monitor. **Close the
monitor before the untethered test** — a monitor holding the port is still a
laptop in the loop.

---

## B. Testing without the computer

### B1. Electrical checks before the first untethered run (once)

Record each answer; these are the facts this whole section depends on.

1. **Which Nano input is fed, and from what.** Trace the wire from the battery /
   switch output to the Nano. Record whether it lands on **VIN**, on the **5V**
   pin, or on USB, and what the measured voltage is there. Compare VIN against
   the Nano R4's documented VIN range, and confirm the 5V pin is only ever fed by
   a *regulated* 5 V source — feeding the pack into 5V destroys the board.
   (Open items W-04 in the wiring inventory and H-03 in the hazard register.)
2. **Ground.** Continuity between battery negative, driver ground and Nano
   ground.
3. **Motor supply disconnect.** A switch, connector or fuse you can open while
   the vehicle is powered, reachable without reaching past the wheels.
4. **Wheels up.** The driven wheel(s) off the floor, vehicle restrained, nothing
   in the drivetrain's path.
5. **Driver output.** Confirm the driver board is the DRV8874 in PH/EN mode as
   documented, and that PH/EN/nSLEEP reach D8/D9/D10
   (`src/PinMap.h`; still an unverified harness statement).
6. **Trigger.** With the Nano powered and the trigger released, D12 reads HIGH
   (internal pull-up). Pressing the pencil pulls it LOW. If it reads LOW with
   nothing touching it, fix that before continuing — see F4.

### B2. The untethered diagnostic sequence

1. Motor supply **connected** but the disconnect within reach; wheels raised.
2. **Unplug USB.**
3. Turn on the vehicle power switch.
4. Watch the onboard LED (D13 / `LED_BUILTIN`):
   * **Slow heartbeat** (100 ms on every second): booting, or waiting for the
     trigger to be seen released. If the pencil is resting on the trigger, take
     it off — a trigger held during boot is deliberately ignored.
   * **Steady on**: ready. The next press applies the pulse.
   * **Fast blink**: fault latched (see F3/F4). Turn the power off and
     investigate; nothing will retrigger until the board is power-cycled.
5. **Press the pencil trigger briefly and release.**
6. Expect **one** short motor pulse — 50/1000 effort for at most 250 ms — then
   the LED switches to the **double-blink "finished"** pattern. The motor is
   disabled and stays disabled.
7. Pressing the trigger again does nothing. This is one activation per power
   cycle by design.
8. **Turn the power off.**

If the pulse happened: the trigger, the driver enable path and the onboard
supply work. That is all it proves — no distance, braking or repeatability claim
comes from it. Record what you saw (pulse yes/no, direction, LED pattern,
approximate duration) in your test notes.

---

## C. Uploading the autonomous firmware

### C1. Immediate standalone movement sequence (`env:nano_r4`)

```powershell
Set-Location "$HOME\Projects\scioly-ev"
pio run -e nano_r4
pio run -e nano_r4 -t upload
```

`pio run -e nano_r4 -t upload` installs the immediate open-loop standalone
sequence (`src/main.cpp` + `lib/evcore/src/ImmediateSequence.h`):

1. Power on with the pencil trigger released. The orange LED blinks a slow
   heartbeat for 100 ms while `INITIALIZING`, then turns **steady ON** in
   `WAITING_FOR_TRIGGER`.
2. Activate the pencil trigger **once** (≥ 40 ms debounced press; no 1.5 s hold
   required).
3. The vehicle executes `FORWARD` (150/1000 effort for 1,000 ms) → `STOPPING`
   (motor disabled for 500 ms) → `REVERSE` (150/1000 effort for 800 ms) →
   `FINISHED` (motor disabled, double-blink LED, retrigger locked out until
   reset/power cycle, 4,000 ms overall run timeout).

Adjust effort and durations in the `IMMEDIATE MOVEMENT SEQUENCE CONFIGURATION`
block in `src/main.cpp`. Note the 500 ms `STOPPING` interval is a bounded
motor-off pause for this wheels-raised test mode, not a measured standstill;
see the stop-interval note in `src/main.cpp` before running on the ground.

Optional USB check (before going untethered, or to tell images apart):

```powershell
Set-Location "$HOME\Projects\scioly-ev"
pio device monitor
```

Expect one `EV BOOT ... variant=immediate-standalone ...` line (within about
0.5 s of the monitor attaching), then one `EV state=... trig_raw=... mode=...
permille=... ph=... en=... nsleep=...` status line every 500 ms. The status
line names the live phase, the raw D12 reading, the debounced trigger state,
the commanded motor mode/effort and the requested D8/D9/D10 levels, so
`state=WAITING_FOR_TRIGGER` with `trig_raw=1` means the right firmware is
running but the trigger has not been pressed, while a missing `EV BOOT` line
or a different `variant=` value means a different image is on the board.
The diagnostic is output-only (no motor-drive command exists in this image)
and is never required: with no USB host attached nothing is sent and the
sequence runs identically. **Close the monitor before the untethered test.**

### C2. Encoder distance test (`env:distance-test`)

> **MANDATORY ELECTRICAL DEPLOYMENT BLOCK:** Two Nano R4 boards have overheated
> at the RA4M1 microcontroller and failed after vehicle runs; the electrical
> root cause is unresolved. **Do not connect power, upload to, or run the
> physical EV** until a qualified electrical inspection and repair have cleared
> the supply rail, ground return, DRV8874 wiring, and encoder I/O levels.

```powershell
Set-Location "$HOME\Projects\scioly-ev"
pio run -e distance-test
# Upload ONLY after the electrical deployment block above is cleared:
pio run -e distance-test -t upload
```

This diagnostic image loads no competition preset and bypasses no calibration
gate. It also has no arming command, no serial/USB authorization input and no
laptop dependency: power-on de-energizes the driver, the trigger must be
observed stably released, and one debounced pencil press starts the run. The
production readiness gates (calibration provenance, execution plan, hardware
verification records) are not called by this image; the only precondition left
is the compile-time configuration-validity check. All of its per-image run
values live in
`src/standalone/DistanceTestSettings.h`; the shared scale stays in
`src/VehicleConfig.h`. The top of that file holds the event inputs: **Target
Time** (currently 20.0 s), **Target Distance** (currently 5.00 m), **Bottle
Line Distance** (currently 3.00 m), and **Tournament Level**
(`RegionalInvitational` -> 2.00 m, `State` -> 3.00 m, `National` -> 4.00 m
Bottle Start Point from `lib/evcore/src/RunConfig.h`). The event does not
announce a backward distance; the two legs are derived from the same rule
geometry the competition image uses. The forward leg runs from the Start Point
to the forward stop, currently the Target Point plus the Bottle Line (8.00 m),
because `kForwardStopMarginM` and `kForwardStopCompensationM` both default to
`0.00 m`. The reverse leg is the forward leg minus the Target Distance (3.00 m)
measured from that settled forward turnaround; forward travel during braking and
settling is not subtracted, so the final resting position is a measurement, not
an absolute return-to-Target-Point controller.

**Fault indication without a laptop:** when this image latches a fault, the
onboard LED blinks the fault's numeric code, then pauses, repeating every 2 s:
1 blink = `invalid_config`, 2 = `drive_timeout`, 3 = `no_encoder_progress`,
4 = `did_not_settle`. An unknown fault keeps the generic fast blink. The motor is
already disabled when the pattern begins; attaching USB afterwards (before a
power cycle) still prints the fault name.

With `kEnableBottleProfile = true` and `kEnablePushRamp = true` (**shipped
default**, Strategy B), one debounced trigger press runs the bottle-aware forward
leg described below: cruise at `kEffortPermille`, slew down across the approach
margin, hold the gentle contact effort past predicted contact, then ramp pushing
effort up to the bounded ceiling. It commands `Brake` for 500 ms at the forward
target, waits until the encoder has been stable for 500 ms (3,000 ms timeout),
then drives reverse at `kEffortPermille` to the reverse tick target measured from
that settled turnaround. It brakes and settles again, then latches `Disabled`.
It faults and de-energizes after 1,500 ms without encoder progress on either leg
or one event Target Time plus a 10,000 ms margin of drive time per leg (currently
30,000 ms). One run per power cycle. Setting `kEnableBottleProfile = false`
restores the baseline flat-effort forward leg, with every stop, settle, reversal,
stall and timeout behavior unchanged.

**Shipped effort is `kEffortPermille = 300U`.** That is a deliberate conservative
configuration decision matching the 300-permille production ceiling
(`kPlannedMaxEffortPermille`), and it is **not** a claim that 300 is electrically
proven safe: the RA4M1 overheating root cause is unresolved and no effort has
been physically validated on this vehicle. The controller's supported range is
unchanged (900 permille maximum), and the historical 900-permille configuration
remains covered as a synthetic regression case in the host tests. The
non-bottle command sequence at 300 is identical to the `9bdec87` baseline at the
same effort; `test/test_distance_legacy_golden/` proves that against traces
generated from the original controller, at both 300 and 900. Stopping distance
and speed at any effort are unmeasured.

#### Optional bottle-aware forward motion profile (`kEnableBottleProfile`)

The profile is enabled in `src/standalone/DistanceTestSettings.h` by default.
It is a bounded forward-leg effort profile while keeping all stopping,
settling, reversal, stall, and timeout behavior unchanged:

* **`CRUISE`** (`0 .. approachStartTicks - 1`): normal effort `kEffortPermille`.
* **`APPROACH`** (`approachStartTicks .. predictedContactTicks - 1`): deterministic
  effort ramp-down bounded by both spatial progress across `kApproachMarginM`
  and temporal slew `kRampDownPermillePerSec` (at most one effort update per
  20 ms; the control loop's actual period can be longer).
* **`CONTACT_PUSH`** (`>= predictedContactTicks`): gentle controlled push at
  `kContactPushEffortPermille` all the way to `kForwardTargetTicks` (**Strategy A**,
  the rollback when `kEnablePushRamp = false`).
* **`PUSH_RAMP`** (**Strategy B**, the **shipped default** with
  `kEnablePushRamp = true`): after holding `CONTACT_PUSH` for
  `kPushRampDelayAfterContactM` past predicted contact, gradually increases
  pushing effort across `kPushRampSpanM` at most `kRampUpPermillePerSec` up to
  `kPushRampEffortCeilingPermille` (`<= kEffortPermille`).
  **Passing the Bottle Start Point does not mean the bottle is released:** the
  pusher remains against the bottle throughout the forward leg, and the motor
  encoder cannot detect whether the bottle tipped or disengaged. Set
  `kEnablePushRamp = false` (Strategy A) if physical runs show the ramp is unsafe
  or the push is not stable.

All geometric and effort constants (`kPusherContactLeadM`, `kApproachMarginM`,
`kContactPushEffortPermille`, `kRampDownPermillePerSec`, `kPushRamp*`) are
marked **UNCALIBRATED** in `DistanceTestSettings.h` until measured on the floor.

**Contact geometry and physical limitations:**

* **Predicted contact formula:** At start, the vehicle's **Measurement Point**
  (MP, rule 8.f.ii) sits at the Start Point (`0.00 m`). For the level-derived
  (or custom) Bottle Start Point `bottleStartM` (rule 7.c.ii.(5)), roll the
  stationary vehicle forward until the pusher first touches a placed bottle at
  MP position `mpAtInitialTouchM`:
  * `kPusherContactLeadM = bottleStartM - mpAtInitialTouchM` (positive when
    contact occurs before the MP reaches `bottleStartM`; `0.00 m` uncalibrated
    placeholder; negative only if a recessed catcher touches after a
    front-mounted MP passes `bottleStartM`).
  * `predictedContactM = bottleStartM - kPusherContactLeadM`,
    `approachStartM = predictedContactM - kApproachMarginM`.
* **Forward-stop reference and endpoint compensation:** the forward stop is an MP
  position, `Target Point + Bottle Line + kForwardStopMarginM +
  kForwardStopCompensationM`. Neither `kPusherContactLeadM` nor the pusher face
  is the bottle's scoring reference, so the lead is deliberately **not**
  subtracted from the forward target. `kForwardStopCompensationM` (signed,
  default `0.00 m`, bounded to one vehicle length) is the single measured
  constant that absorbs everything between the pusher face and the scoring
  reference after the push - bottle radius, catcher shape, rotation, and
  slipping. Positive drives the MP further past the Bottle Line (the bottle
  finished short); negative stops short of it (the bottle finished past). The
  reverse leg is derived as `forward distance - kTargetDistanceM`, so the
  settled turnaround returns the MP to the Target Point whatever the
  compensation is. Calibrate it from the observed bottle position, after the
  approach itself behaves.
* **What software cannot do:** PWM permille is not motor speed (actual floor
  contact speed depends on friction, load, and coasting and must be observed
  physically); software cannot prevent bottle tipping if the mechanical pusher
  contacts too high or fails to capture laterally; and a motor-shaft encoder
  cannot detect whether the bottle was touched, remained upright, slipped, or
  disengaged.

**Approach diagnostics (`EV approach_crossed`, `EV approach_summary`):**

The optional profile combines spatial interpolation with a temporal slew limit,
so the vehicle can reach the *predicted* contact tick before the commanded
effort has finished dropping to `kContactPushEffortPermille`. Two one-shot USB
lines make that visible without high-frequency logging:

* `EV approach_crossed` - printed on the pass when the encoder first reaches
  `predictedContactTicks`: the tick and millimetre threshold, the crossing
  timestamp and encoder position, the effort commanded on that pass, whether
  contact effort was already reached, and the illustrative feasibility
  arithmetic (`required_ms` at `kRampDownPermillePerSec` versus `available_ms`
  actually spent in the approach at the observed average rate).
* `EV approach_summary` - printed once when the forward leg ends (target reached
  or faulted): the same retained summary plus when contact effort was ultimately
  reached, if it was late.

What they mean, and do not mean: `predicted` contact is geometry, never an
observation that the bottle was touched; commanded permille is not speed or
torque; `avg_ticks_s` is an average encoder rate over the approach (not
approach-entry speed, not a velocity estimate). `contact_at_or_before=0` with
`feasible=0` means the configured ramp-down rate needed more travel time than
the approach had: increase `kApproachMarginM` first, then
`kRampDownPermillePerSec`. The older `EV BOOT` fields (`bottle_mm`, `approach_mm`,
`approach_ticks`, `contact_mm`, `contact_ticks`, `contact_permille`,
`push_ramp`, `push_ceil_permille`, `stop_comp_mm`) and the live
`fwd_phase=cruise|approach|contact_push|push_ramp` field remain unchanged.

#### Bottle-approach calibration guide (AFTER electrical clearance only)

One change at a time, one recorded run per question. Do not sweep parameters.

1. **Measure the pusher contact geometry** (`kPusherContactLeadM`). With the
   vehicle stationary and the official bottle on the rule mark, roll the MP
   forward until the pusher first touches the bottle and record
   `kPusherContactLeadM = bottleStartM - mpAtInitialTouchM`. Then make one run
   with the shipped default profile enabled, `kApproachMarginM = 0.60 m`,
   contact effort 180, and compare `EV approach_crossed ticks` with the
   independently observed touch position (witness mark or video). This lead
   changes only the *predicted* contact point.
2. **Adjust approach distance and contact effort** (`kApproachMarginM`,
   `kContactPushEffortPermille`, `kRampDownPermillePerSec`). Read
   `EV approach_summary`:
   * `contact_at_or_before=0` / `feasible=0` - effort was still high at
     predicted contact: raise `kApproachMarginM` first, then the ramp rate.
   * Contact effort reached but the bottle is struck too hard - lower
     `kContactPushEffortPermille` (never below 50) or lengthen the margin.
   * No movement after contact - raise contact effort in 20-permille steps and
     stop if the run faults (`fault=no_encoder_progress`); a stall must never
     become a surge.
3. **Tune gradual pushing acceleration** (Strategy B, shipped default:
   `kEnablePushRamp = true`, `kPushRampDelayAfterContactM`, `kPushRampSpanM`,
   `kPushRampEffortCeilingPermille`, `kRampUpPermillePerSec`). Only after step 2
   shows a stable, upright push at constant effort. Keep the ceiling at or below
   `kEffortPermille`, keep the ramp rate low, and confirm in
   `fwd_phase=push_ramp` telemetry that effort rises monotonically and stops at
   the ceiling. An encoder threshold is never evidence that the bottle was
   released or is upright.
4. **Check the endpoint** (`kForwardStopCompensationM`). Run once with
   compensation `0.00`, measure where the bottle's scoring reference finished
   relative to the Bottle Line, set the compensation to that distance with the
   sign above, and re-run once. Then check stopping accuracy (final MP relative
   to the Target Point) and total run time; the reverse leg follows the
   compensation automatically.
5. **Competition-readiness gate and rollback.** Use the bottle profile only if
   electrical safety is cleared, baseline `distance-test` behavior is verified,
   physical runs consistently move the bottle past the Bottle Line upright with
   no unsafe heating/resets/faults, and stopping accuracy is preserved. If any
   gate is unmet before competition, retain the original flat-effort behavior:
   * *Config rollback:* set `kEnableBottleProfile = false` (and
     `kEnablePushRamp = false`), and set `kForwardStopCompensationM = 0.0` in
     `src/standalone/DistanceTestSettings.h`, then rebuild
     `pio run -e distance-test`.
   * *Full source rollback (`9bdec87`):* use a separate worktree rather than
     checking out files in place; the current tree's test suite references
     symbols that do not exist at `9bdec87`, so a partial checkout leaves a
     tree that does not build its tests:
     `git worktree add ../scioly-ev-9bdec87 9bdec87`
     That tree builds independently; remove it with
     `git worktree remove ../scioly-ev-9bdec87` when done.

**Small run budget.** One electrical/wheels-up gate, one baseline flat-effort
run, one contact-geometry run, one approach/effort run, one Strategy B run, one
endpoint run and one confirmation run answer every question in this section.

#### Legacy golden-trace regression

`test/test_distance_legacy_golden/` contains trace tables generated from the
actual `9bdec87` controller (the revision before the bottle profile). It covers
the normal run at 300 and 900 permille, trigger qualification (boot-held, bounce,
fresh press), forward and reverse no-progress faults, the hard drive timeout,
a never-stable settle, an invalid configuration, terminal shutdown, and a run
whose timers cross the `millis()` rollover. Each row carries its own inputs
(offset, raw trigger, ticks) and the original outputs, so the table can be
regenerated by replaying the input columns through the pinned revision and
re-emitting the output columns; do that only when the baseline is deliberately
re-pinned, and never edit a row to make a failure pass.

### C3. Calibrated competition firmware (`env:nano_r4-competition`, default)

```powershell
Set-Location "$HOME\Projects\scioly-ev"
pio run -e nano_r4-competition
pio run -e nano_r4-competition -t upload
```

Optional identity check over USB: `pio device monitor`, expect
`variant=production` in the `BOOT,...` line.

> Do **not** run the `nano_r4-competition` image on the ground until section E is
> complete and the 1.5 s arm gesture produces a steady LED. Until then the arm is
> refused by design and the vehicle cannot move.

---

## D. Running the EV autonomously (competition image only)

This section is the calibrated competition image (`env:nano_r4-competition`).
It does **not** apply to the immediate image in C1 or the distance-test image in
C2, which need only the single press described there and have no arm gesture.

### D1. What the controls do

* **Power switch** — powers the Nano (and, per your harness, the motor driver).
  It does not arm anything: a power-on or reset always leaves the motor
  de-energized.
* **Pencil trigger on D12** — two different gestures, deliberately:
  * **Hold 1.5 s → arm.** This loads the competition preset
    (`lib/evcore/src/StandalonePreset.h`), announces it, and arms it, through the
    same rule validation, configuration-build checks and safety authority a typed
    `announce`/`arm` uses.
  * **Short press → start.** Only meaningful once the LED is steady.

### D2. The sequence

1. Place the vehicle on the Start Point, wheels down, trigger released.
2. Turn the power on. LED: **slow heartbeat** (waiting).
3. **Hold the pencil on the trigger for about 1.5 seconds**, then release.
   * **Steady on** = armed and ready. The run is announced and the safety
     authority is armed.
   * **Heartbeat continues** = the arm was refused. Nothing can move. Connect USB
     and type `checks` (or `status`) to see which configuration check failed; the
     first failing check is the thing to fix (section E).
   * If the announcement itself was refused (the usual case before section E is
     complete) the run is still in `Idle`, and a new gesture is accepted after
     the trigger has been released and requalified.
   * If the announcement succeeded but the *arm* was refused, the run stays
     announced and un-armed; power-cycle the vehicle (or type `reset` over USB)
     and repeat the gesture.
4. **Press the trigger briefly.** The run starts: LED blinks while the run is
   underway.
5. The competition state machine executes: forward acceleration, approach, bottle
   contact/push, deceleration, stop before reversal, reverse, final approach,
   final stop. LED: **double blink** once the run reaches `Done` — the motor is
   disabled and held.
6. **Fast blink** means a fault latched. The motor is disabled; note the LED and,
   if a laptop is available, read `status` before power-cycling.

### D3. Starting another run

One prepared run per power cycle, on purpose. To run again:

* **Power-cycle the vehicle** (switch off, wait, switch on) and repeat D2; or
* with USB attached, type `reset` (which is the firmware's new-run boundary) and
  then repeat the arm gesture.

A reset or power-cycle never resumes an interrupted run, and it never moves the
motor: the fresh run needs a fresh 1.5 s hold and then a fresh press.

### D4. What to expect before calibration is complete

The preset is event geometry (Regional/Invitational, 5.00 m, 20.0 s, bottle line
3.00 m beyond the target) and **not** calibration. While any value in
`src/VehicleConfig.h` is `Provisional`, the arm is refused and the LED keeps the
heartbeat. That is the correct behavior: the firmware will not drive on an
unmeasured tick scale, brake offset or gain, and it will not pretend to.

---

## E. Remaining hardware calibration

Everything here lives in **`src/VehicleConfig.h`**. A value becomes usable only
when it is (a) replaced with the measured number and (b) wrapped as
`Measured` with a citation to the evidence file, for example:

```cpp
// before
constexpr double kPlannedDistancePerEncoderTickM = 0.0001;

// after (the number and the citation are both required)
constexpr double kPlannedDistancePerEncoderTickM = <measured>;
...
inline ev::VehicleCalibration calibration() {
    return ev::VehicleCalibration{
        ev::Sourced<double>(kPlannedDistancePerEncoderTickM, ev::ValueSource::Measured,
                            "data/evidence/<run>/<file>.txt"),
        ...
```

The `MeasuredValuesCiteEvidence` check fails a `Measured` value with no
citation, and `kFirmwareConfigSchema` bumps if the fingerprinted set changes.
`Sourced` construction examples already in the file: `completeStopDwellS()` and
`measuredGapMs()`.

Ordered by what blocks the most:

| # | Measurement | Constant / builder | How to measure |
|---|---|---|---|
| 1 | Tick-to-distance scale | `kPlannedDistancePerEncoderTickM` (~line 174) → `calibration()` | Slow rollout over a measured ≥ 3 m; `ticks / distance`. Repeat three times, use the mean, record every run. |
| 2 | Tick direction and command polarity | `kPlannedPositiveTicksDirection`, `kPlannedPositiveCommandDirection`, `kPlannedPositiveEffortMode` (~line 340) → `positiveTicksDirection()`, `profileLimits()` | Slow powered forward pulse with wheels up: encoder count increases when the vehicle is pushed forward, and `DriveForward` moves it forward. Sets all three encodings at once. |
| 3 | Effort ceiling | `kPlannedMaxEffortPermille` (~line 181) → `safetyLimits()`, `controllerConfig()` | Highest effort you are willing to command; the regulator ceiling and the safety ceiling read this one value. |
| 4 | Forward / reverse brake offset | `kPlannedForwardBrakeOffsetM`, `kPlannedReverseBrakeOffsetM` (~line 178) → `calibration()` | Braking-distance characterization: coast distance after the command reaches zero, per direction, at the cruise you intend to use. |
| 5 | Velocity ceilings and run-duration bound | `kPlannedMaxForwardVelocityMps`, `kPlannedMaxReverseVelocityMps`, `kPlannedMaxRunDurationS` (~line 190) → `safetyLimits()` | Highest speed observed in a controlled run plus margin; duration longer than any legal run. |
| 6 | Controller gains | `kPlannedFeedForwardPermillePerMps`, `kPlannedProportionalPermillePerMps`, `kPlannedIntegralPermillePerMpsSecond`, `kPlannedMaxIntegralPermille` (~line 210) → `controllerConfig()` | Step-response / constant-speed trace at the intended cruise; this is tuning, so it comes after 1-4. |
| 7 | Cruise, accel, decel | `kPlannedCruiseMps`, `kPlannedAccelMps2`, `kPlannedDecelMps2` (~line 197) → `profileLimits()` | Slowest cruise that reliably moves the loaded vehicle; the acceleration/deceleration the drivetrain follows without slip. |
| 8 | Stop definition | `kPlannedReversalStopThresholdMps`, `kPlannedReversalStopDwellS` → `reversalStopVerification()`, `finalStopVerification()` | Slowest speed the encoder can resolve near zero; dwell from the rule's Complete Stop (3 s) is already `RuleDerived`. |
| 9 | Bottle interaction | `kPlannedBottleContactLeadM`, `kPlannedBottleCaptureAdvanceM`, `kPlannedBottlePushMarginM` (~line 315) → `bottleEvidenceConfig()`; `kPlannedContactWindowToleranceM`, `kPlannedForwardStopMarginBeyondBottleLineM` (~line 335) → `runExecutionDependencies()` | Where the pusher actually touches, where the bottle is captured and released, and how far the forward stop sits beyond the Bottle Line. The forward-stop margin is what gives the run a forward execution target. |
| 10 | Phase bounds | `kPlannedApproachTimeoutS`, `kPlannedCaptureTimeoutS`, `kPlannedPushTimeoutS`, `kPlannedReverseTimeoutS`, `kPlannedFinalApproachTimeoutS`, `kPlannedFinalStopTimeoutS`, `kPlannedTravelStallTimeoutS`, `kPlannedEncoderProgressTimeoutS`, `kPlannedFinalApproachDistanceM`, `kPlannedMinimumCruiseMps` (~line 340+) → `runPhaseConfig()` | Each is a bound the run waits under; measure the time the corresponding evidence takes, then add margin. |
| 11 | Bottle-phase speed ceilings | `kPlannedApproachCeilingMps`, `kPlannedCaptureCeilingMps`, `kPlannedPushCeilingMps` → `runPhaseConfig()` | Per-phase speeds from the bottle integration test. |
| 12 | Reversal timeout | `kPlannedReversalTimeoutS` → `reversalConfig()` | How long the vehicle needs to verify a standstill before reversing, plus margin. |

Verify with `checks` (USB attached) after each group: `checks_all=1` and a steady
LED after the hold gesture mean the configuration is armable. **Do not** mark a
value `Measured` without recorded evidence; the firmware refuses to arm on a
placeholder, and that refusal is the feature.

Two values are *not* calibration and must stay as they are until their own
protocols say otherwise: `kRunTimingModelValidated` (the 20.0 s preset is a
rule-legal announced value, not a validated duration) and the battery-voltage /
nFAULT capabilities (those circuits are not installed).

---

## F. Troubleshooting

Distinguish three failure classes before changing code:

* **Firmware / configuration** — the image is wrong, or a check refuses.
* **Electrical / wiring** — power, ground, a pin or the driver.
* **Calibration** — the vehicle moves, but not the way the run expects.

| # | Symptom | Most likely class | What to do |
|---|---|---|---|
| F1 | Arduino does not power on after USB is unplugged | Electrical | The Nano is still being powered from USB only. Trace the supply to VIN/5V (W-04). If the supply is the pack into VIN, check the VIN range for the Nano R4 before connecting. If it is into 5V, it must be a regulated 5 V source. Never connect the pack to 5V. Measure the rail with a meter; do not guess from the LED. |
| F2 | Firmware flashes, then the USB COM port disappears | Expected / electrical | The `renesas-ra` uploader enters the DFU bootloader for the flash; the application's USB CDC port can take a moment to re-enumerate, and it vanishes again on reset during an untethered run. Only treat it as a fault if the board also fails to run (no LED heartbeat) — then re-upload over USB and check the supply. |
| F3 | LED never leaves the fast-blink fault pattern | Firmware | A fault is latched. Power-cycle, then (USB attached) read `status` for the fault name. Common causes: control-tick order violation (a firmware defect — report it), or a diagnostic stall fault caused by a disconnected encoder. |
| F4 | Trigger is always active (pulse fires immediately, or the LED never becomes ready) | Electrical | D12 is being held LOW. Check for a short to ground, a mis-wired switch, or a trigger mechanism resting on the contact. With the pencil off the trigger, D12 must read HIGH. Firmware deliberately refuses a boot-held trigger rather than treating it as a press. |
| F5 | Motor does not move when triggered (diagnostic image) | Electrical or firmware | In order: (1) is the LED steady before the press? (2) is the motor supply connected and the disconnect closed? (3) is nSLEEP actually going high and EN receiving PWM — measure at the driver pins. (4) did you already use this power cycle's one activation? Power-cycle to reset it. The host test suite cannot tell you any of this: it is a measurement. |
| F5a | LED sequence runs but the motor does not move (immediate image) | Electrical | The firmware did its part if the LED went running → double-blink. In order: (1) over USB, confirm `EV BOOT variant=immediate-standalone` and that the status line shows `mode=DriveForward permille=150 nsleep=1` during the run — otherwise the wrong image is flashed. (2) motor supply connected and disconnect closed? (3) measure nSLEEP/PH/EN at the driver pins during FORWARD. (4) 15% PWM may not break static friction: raise effort in small steps in `src/main.cpp` (never above 500) with wheels raised; do not assume a nonzero command means rotation. |
| F6 | Motor does not move when triggered (competition image) | Configuration | The arm was refused. The LED stays in the heartbeat. Attach USB, `checks`, and fix the first failing check (section E). Note that arming also requires a usable execution plan, so an unmeasured forward-stop margin refuses the arm even with all checks otherwise green. |
| F7 | Encoder readings never change | Electrical | With wheels raised, push the vehicle by hand and read `status` (`enc=` / tick count). No change means the A/B channels are not reaching D2/D4, the pull-ups are wrong for the encoder's output type, or the encoder is unpowered. Do not tune the tick scale against a dead encoder. |
| F8 | Run fails readiness checks | Configuration | Expected until section E is complete; `checks` names the first failing check. Do not relabel a value `Measured` to get past it. |
| F9 | Motor starts in the wrong direction | Calibration / wiring | Stop immediately (open the motor disconnect). The tick/command polarity encodings (item 2 in section E) must be established together; a `DriveForward` that moves the vehicle backwards is a measurement to record, not a value to guess. |
| F10 | Motor does not stop at the target | Calibration | The brake offset and the tick scale are unmeasured or wrong, or the vehicle is slipping. Record requested vs actual distance from several runs; a consistent offset is calibratable, a scattered one is mechanical (traction, backlash, bottle contact) and must not be papered over with constants. |
| F11 | Nano resets while the motor is powered | Electrical | Supply sag or EMI from the motor. Check the 5 V rail with a meter during a pulse, check grounds are shared and solid, and check the driver's supply decoupling. A reset leaves the motor de-energized and disarmed by design — but find the cause; a brown-out during a competition run is a lost run. |
| F12 | The hold gesture never produces a steady LED, and `checks_all=1` | Firmware / wiring | Confirm the trigger actually reaches D12 (F4), and that the trigger is *released* for at least 100 ms before the hold (the gesture is not accepted while the contact is still qualifying after boot). |

---

## Related documents

* `VERIFIED_STATE.md` — what has and has not been physically verified.
* `docs/bringup/P-H14-calibration-checklist.md` — the calibration protocol.
* `docs/limitations.md` — what this hardware/firmware combination cannot do.
* `lib/evcore/src/StartTrigger.h`, `StandaloneArming.h`, `StandalonePreset.h`,
  `StandaloneDiagnostic.h` — the logic this guide operates, each with its own
  safety argument.
