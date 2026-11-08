# General EV codebase audit — 2026-10-08

**Completed software audit. 28 actionable findings: 4 High, 18 Medium, 6 Low.**

## Scope, acceptance criteria, and preservation

- Audited HEAD: `af674fc7abcdaa75edf527aa27e3178c0c1085d2` (`main`). This is the post-S14/S15/S17/S16 tree, not the October 6 audit revision.
- Request: general audit of the entire EV codebase, looking for as many issues as practical. Review firmware, pure logic, bench interfaces, host analysis, build scripts, tests, and current safety/calibration documentation.
- Deliverable: this new report with locations, severity, reachability, evidence, repair recommendations, verification results, and coverage limits. No fixes, hardware operations, calibration promotions, commits, or pushes.
- Existing `DEVELOPMENT_LOG.md` modifications and untracked `docs/audits/2026-10-06-software-audit.md` were preserved byte-for-byte. Their entry SHA-256 values are respectively `d14cecb65c2b93d89365b148da7a790ec534e3f81446a0d521338aaae696b9a7` and `ab74892db77e8718d099f7a90ba044a191ee978a06d43e38291eca35c99b0788`.
- Raw checks and audit-only reproductions: `.agent-work/reviews/general-2026-10-08/` (ignored local artifacts). Synthetic fixtures and mock Arduino I/O are **not physical evidence**.
- Severity: High = substantive powered-motion safety or core run-correctness defect; Medium = configuration/liveness, evidence, analysis/data-integrity, or test-fidelity defect; Low = narrower robustness, diagnostic, or documentation issue. A report entry is not a claim that physical failure happened.

## Executive assessment

**The current production configuration remains correctly motion-locked. Do not promote calibration and treat green tests as run readiness.** The remaining high-priority problems are in the composed run path: stale reversal permission, reset forgetting powered-direction history, taper/transition liveness, and loss of encoder feedback without a production fault. They are configuration-gated today, not demonstrated bypasses of the shipped production lockout.

The earlier bench repairs substantially improved first-power software behavior: ordinary disarm revokes bench output, non-tick expiry writes OFF, malformed arm is refused, repeated arm cannot erase the budget, the same arm cannot switch direction, and the maximum-duration stall test now latches. Do not repeat October 6's closed findings as current defects. However, actual physical stop/reversal behavior remains unqualified, and the ordinary powered bench environment still has its watchdog disabled.

The telemetry tooling needs another integrity pass before its output is used for calibration. Fresh supported-CLI cases reproduce a 49.7-day duration from a 1 ms reorder, mixed-run/session plot and event contamination, an overconfident endpoint after dropped samples, hidden synthetic provenance, stale root reports, and deletion of unrelated SVGs.

### Finding index

| ID | Severity | Finding | Reachability / gate |
|---|---|---|---|
| H1 | High | Historical stop permission admits reversal after new moving evidence and a long gap | Production after calibration; earlier H4 remains open |
| H2 | High | Software reset erases powered-direction barrier without standstill | Production after calibration; earlier H5 remains open |
| H3 | High | Taper commands zero short of the landmark required to exit travel | Production after calibration; earlier H6 remains open |
| H4 | High | Frozen encoder counts leave production feed-forward drive requests active | Production after calibration; earlier H7 remains open |
| M1 | Medium | Encoder reset still has an interrupt-unprotected first reset | Current adapter; incomplete earlier M4 repair |
| M2 | Medium | Watchdog qualification timestamps are pass-entry times, not refresh times | Bench qualification instrumentation |
| M3 | Medium | Stop-evidence/estimator/dwell/timeout validation admits impossible combinations | Latent accepted configuration |
| M4 | Medium | Reverse profile polarity is omitted from global cross-checks | Latent accepted configuration; earlier M5 component |
| M5 | Medium | Unknown fault-polarity and direction enums pass validation | Latent malformed configuration |
| M6 | Medium | Bootstrap procedure instructs relabelling computed gains as Measured | Current calibration documentation |
| M7 | Medium | Timing estimate models one rule-distance trip, not two execution legs | Diagnostic today; earlier M16 remains open |
| M8 | Medium | Benign timestamp reorder is still reconstructed as a uint32 epoch | Supported analyzer CLI |
| M9 | Medium | Charts include samples that the metrics explicitly excluded | Supported analyzer CLI |
| M10 | Medium | Earlier-run events contaminate the selected run | Supported analyzer CLI |
| M11 | Medium | Latched Done timeline is mistaken for the actual stop-position sample | Supported analyzer CLI with sample gaps |
| M12 | Medium | Endpoint comparison ignores damaged/ambiguous capture conditions | Supported analyzer CLI |
| M13 | Medium | First arbitrary comment can hide an explicit SYNTHETIC declaration | Supported analyzer CLI |
| M14 | Medium | Report reconciliation deletes unrelated SVGs | Supported analyzer CLI; data-loss risk |
| M15 | Medium | Root comparison/endpoint outputs survive reruns that no longer produce them | Supported analyzer CLI |
| M16 | Medium | Waiting replies can be lost without visible response-loss accounting | All images under backpressure |
| M17 | Medium | Registered tests still endorse unsafe lifecycle behavior and scripted liveness | Automated verification; earlier M13 partly open |
| M18 | Medium | Finite validated control gains can overflow intermediate arithmetic | Latent extreme configuration |
| L1 | Low | Bench outcome counters omit ordinary accepted/refused commands | Current bench readout |
| L2 | Low | Operator event timestamp/fault use the last tick rather than live command state | Current runtime telemetry |
| L3 | Low | Constant firmware ID cannot identify the flashed revision | Current operator/boot interface |
| L4 | Low | Scheduler negates INT32_MIN in its wait calculation | Extreme clock boundary |
| L5 | Low | Signed encoder count eventually overflows without a defined policy | Long continuous uptime, not a normal run |
| L6 | Low | Current documentation retains contradictory safety/evidence claims | Current authority/readiness documents |

## Verification ledger

| Check | Result |
|---|---|
| `pio test -e native` | **664/664 passed**, 36 suites; `native.log`, exit 0 |
| `pio run -e nano_r4 -e bench -e bench-watchdog` | **All 3 passed**, exit 0 |
| Clean target rebuild | `pio run -e nano_r4 -e bench -e bench-watchdog -t clean`, then all three rebuilt: **all passed**, 50.730 s; no compiler warning/error lines in `build-clean.log` |
| Target resource use | nano_r4 RAM 7364 B / Flash 76120 B; bench RAM 7564 B / Flash 83628 B; bench-watchdog RAM 7556 B / Flash 82968 B |
| `python -m unittest discover -s tools/telemetry/tests -t tools/telemetry` | **142/142 passed**, exit 0 |
| Python syntax compilation | `python -m py_compile tools/telemetry/analyze.py tools/telemetry/evtelemetry/*.py scripts/*.py`: passed |
| Built image separation | ARM `nm -C`: vehicle 0 bench-console / 0 H1A symbols; bench 34 / 5; bench-watchdog 29 / 0. Symbol checks show source partition, not physical safety |
| Adversarial core/config probes | Freshly compiled against current source; assertions reproduce H1–H4, M3–M5/M7/M18 and supporting observations; `core-probe.log`, `config-probe.log` |
| Actual runtime/bench source with mock I/O | Fresh `runtime_probe.cpp` linked with real `VehicleRuntime.cpp` and `EncoderInput.cpp`; tests repaired bench dispatch/expiry/stall and reproduces requested-effort/observability issues; `runtime-probe.log` |
| Watchdog instrument probe | Fresh `watchdog_probe.cpp` with mock I/O, qualification define only in this host binary; `watchdog-probe.log` |
| Supported tooling interface | `tooling_probe.py` invokes `python tools/telemetry/analyze.py ...`, checks JSON/text/SVG artifacts and error output; per-case commands and outputs under `tooling/` |
| Diff and preservation | `git diff --check` clean; no firmware/tooling/test source edits; original two file hashes unchanged |
| Physical validation | **Not run.** No upload, port open, motor command, physical timing measurement, or evidence promotion |

An assertion reproducing a defect is evidence of that defect, not a safety pass. Initial audit-probe development had environment/fixture errors (MinGW runtime not on PATH; an early stall probe stopped before the configured 400 ms window; a CLI fixture initially used six decimal places instead of four). Those were corrected in the audit-only probes and their final versions rerun. No project tests were skipped or weakened.

## High-priority findings

### H1 — Reversal permission remains usable after fresh evidence shows motion

**Locations:** `lib/evcore/src/ReversalSequencer.h:289–301`; `lib/evcore/src/CompetitionStateMachine.h:1088–1137`; `lib/evcore/src/SafetyAuthority.h:284–289,362–365`; `src/VehicleRuntime.cpp:416`.

`DirectionChangeReady` stops stepping the verifier and bypasses the reversal timeout. The subsequent handoff consumes the latched fact, not current evidence. The preceding verified non-powered command already cleared the authority's direction memory, so its independent flip check cannot reject the stale permission.

**Fresh evidence:** `core-probe.log`: verified stop followed by **+1 m/s**, no zero-speed claim, and a **2000 ms gap** still enters Reverse and authorizes reverse effort. Synthetic core composition, not physical torque. Today's provisional configuration prevents an actual production run.

**Repair:** distinguish historical stop completion from current powered-reversal permission; recheck fresh standstill and bounded handoff age, retaining a direction barrier until valid consumption. Add a composition regression, not just sequencer-latch tests.

### H2 — Software reset/re-arm forgets the direction barrier without proving standstill

**Locations:** `lib/evcore/src/SafetyAuthority.h:193–197`; `lib/evcore/src/MotionChainReset.h:114–136`; `lib/evcore/src/OperatorPolicy.h:275–304`; `src/VehicleRuntime.cpp:1092–1148`.

Reset clears powered-direction history, fault and stop evidence. The command gate permits reset outside underway phases, including a faulted run, without verifying standstill. A new deliberate arm is not mechanical stop evidence. Resetting a faulted reverse run therefore allows a new forward run while the old drivetrain motion may persist.

**Fresh evidence:** `core-probe.log`: reverse → disarm/reset/re-arm → forward authorized with `atZeroSpeed=false`. Source tracing confirms the same reset owner in the runtime. No claim that the current production placeholders can be armed.

**Repair:** preserve physical-history/stop-required state across software resets, or require verified current stationary evidence before new powered travel. Do not conflate a software reset with a safe power-on boundary.

### H3 — Profile taper and travel-exit landmarks still disagree

**Locations:** `lib/evcore/src/MotionProfile.h:1094–1099,1146–1148`; `lib/evcore/src/RunExecutionPlan.h:530–556`; `lib/evcore/src/CompetitionStateMachine.h:1008–1012,1027–1030`; `src/VehicleRuntime.cpp:193–206,346–355`.

A positive brake offset makes the travel target zero **before** the forward stop or reverse Target Point. Push and FinalApproach nevertheless require reaching/passing those positions. A vehicle that tracks the target and stops short is commanded zero indefinitely until a phase timeout; unverified coasting is implicitly expected to bridge the gap.

**Fresh evidence:** real plan/shape arithmetic with a target-following ideal plant: forward stop **6.100000 m**, position **6.059898 m**, target zero and no push completion after 40 s. Reverse **0.04 m** remaining inside a **0.05 m** offset produces zero target but remains FinalApproach. This proves a software liveness counterexample, not how the actual vehicle coasts.

**Repair:** explicitly define brake-entry, stop-position acceptance, and bounded safe short-stop outcomes; test the composed path with plant-coupled inputs. Physical braking measurements must choose the calibration, not intuition.

### H4 — Fresh-but-frozen encoder counts do not fault production travel

**Locations:** `src/VehicleRuntime.cpp:168–186,260–297,376–416`; `lib/evcore/src/VelocityEstimator.h:288–300`; `lib/evcore/src/VelocityController.h:309–328`; `docs/bringup/P-H9-fault-injection.md`.

Continuously sampling an unchanged counter marks position fresh. The no-edge timeout produces an invalid speed/zero-speed claim, and the regulator then uses feed-forward rather than a fault response. There is no production encoder-progress watch; phase/global timeouts eventually bound the run but do not detect this specific condition promptly.

**Fresh evidence:** pure composition produces powered forward output **50/50 cycles** during a 1000 ms frozen count, no fault. A second probe links the actual runtime and supplies synthetic host-only controller/run dependencies: `runControlTick()` makes powered forward **requests 50/50**, no run fault. The unchanged real production configuration checks still deny authorization in that probe; no gate bypass on the deployed firmware is claimed.

**Repair:** introduce the smallest justified startup/progress timeout and a named fault, preserving a bounded startup allowance. Measure low-speed edge spacing before choosing physical limits. Bench protection is not a production substitute.

## Medium findings

### M1 — The encoder-reset race was narrowed, not removed

**Locations:** `src/VehicleRuntime.cpp:1097–1110`; `lib/evcore/src/MotionChainReset.h:122`; `src/EncoderInput.cpp:18–20,57–70`.

The shared decoder is first reset by `resetMotionChainForNewRun()` **with interrupts enabled**, then reset again coherently by the adapter. The second reset establishes a coherent final state but does not stop the ISR from accessing a partially mutated decoder during the first six-field reset. Saying no reader exists between the two ignores the ISR. The stationary precondition is also not enforced by the reset command (H2).

**Evidence:** source-confirmed unsynchronized mutation, not an observed physical race. `g_decoder` and its fields are ordinary, non-volatile data; counter snapshots alone do not make every main-loop mutation synchronized.

**Repair:** let the encoder adapter own the sole shared-decoder reset inside a PRIMASK-preserving critical section; keep the pure reset orchestration testable without resetting ISR state unprotected. Document that interrupt masking does not freeze changing electrical inputs or make sequential pin reads simultaneous.

### M2 — Watchdog qualification measures pass-start spacing, not refresh spacing

**Locations:** `src/main.cpp:143–149`; `src/bench/BenchMain.cpp:163–176`; `src/WatchdogCheckpoint.h:245–296`.

The clock is read before the control pass. `endOfPass()` physically refreshes after it but records the old reading. If control-pass cost varies, differences between entry times are not differences between refresh times; boot-to-first-refresh similarly omits first-pass work. The qualifying margin is therefore based on a mislabeled instrument.

**Fresh evidence:** mock actual refresh instants **14,14,38 ms** have worst gap **24 ms**; instrumentation reports **14 ms** and first-refresh **0 ms**, though first refresh occurred at 14 ms. This demonstrates arithmetic bias, not a revised on-target bound or a failed historical soak.

**Repair:** take the refresh measurement at the refresh/checkpoint itself and keep pass-entry timing separate; repeat H0W measurements before relying on the corrected instrumentation for loaded-run enablement.

### M3 — Cross-configuration checks accept unverifiable or always-timeout stops

**Locations:** `lib/evcore/src/VelocityEstimator.h:97–110,288–300`; `lib/evcore/src/NearZeroVerifier.h:228–234,254–274`; `lib/evcore/src/ReversalSequencer.h:93–108`; `lib/evcore/src/CompetitionStateMachine.h:438–490`; `src/VehicleConfig.h:773–779`.

Only positive estimator window/timeout are required; window ≥ no-edge timeout can leave no valid stationary speed to retain. Speed-age validation spans dwell only, omitting age already consumed before the claim and cadence/history constraints. Final/reversal timeouts can also be shorter than their mandatory verification dwell; timeout is evaluated before verification, so equality can be impossible too.

**Fresh evidence:** `(100,100)` ms estimator configuration validates but never supplies a valid resting speed. **200 ms** speed age passes a **200 ms** dwell check, yet an actual estimator/verifier pairing cannot finish because the retained speed is already 20 ms old when the claim arrives. A **100 ms** final-stop timeout validates with the fixture's **200 ms** dwell.

**Repair:** validate combined cadence/window/history/no-edge/age/dwell/timeout inequalities, including strict timeout headroom. Passing arithmetic checks is not evidence the values suit the real encoder.

### M4 — Global polarity validation checks only the forward profile

**Locations:** `src/VehicleConfig.h:766–777`; `lib/evcore/src/MotionProfile.h:675–701,1090–1092,1230–1246`.

The reverse set is validated individually, but its copy of global positive-command direction is not compared against controller/tick polarity. A contradictory reverse sign is accepted and the local shape-along-leg predicate agrees with that same bad sign.

**Fresh evidence:** reverse profile with opposite global polarity validates, the reverse target passes the leg predicate, and the controller emits DriveForward (`core-probe.log`). The shipped builder currently constructs consistent copies; this is a latent configuration gate gap.

**Repair:** cross-check both legs against the one global sign contract, preferably without per-leg duplication of a global fact.

### M5 — Unknown enum values can pass safety-facing configuration gates

**Locations:** `lib/evcore/src/DriverFault.h:141–166,176–188`; `lib/evcore/src/RunAxis.h:206–223`; `lib/evcore/src/MotionProfile.h:733–766`; `lib/evcore/src/SafetyLimits.h:237–243,265–268`.

Measured fault polarity is accepted if it is merely not Unverified, rather than one of ActiveLow/ActiveHigh. Unknown directions are interpreted as Reverse in conditional branches; equality-based sign checks do not prove a value is a valid direction.

**Fresh evidence:** `DriverFaultPolarity(255)` validates for Installed and neither electrical level produces a fault. `MotionDirection(255)` marked Measured returns a **usable** reverse-signed position. No shipped constant uses these values, and memory-corruption resilience is not claimed by this audit.

**Repair:** explicitly validate closed enum vocabularies and refuse unknown capabilities/signs rather than map them onto a valid physical meaning.

### M6 — Repaired bootstrap documentation violates its own provenance distinction

**Locations:** `docs/bringup/P-H6-ff-pi-tuning.md:62–79`; `docs/bringup/README.md:82–112`; `docs/bringup/P-H14-calibration-checklist.md:239–244`; `lib/evcore/src/Units.h:18–23`; `lib/evcore/src/VelocityController.h:147–156`.

H6 tells the team to compute a conservative proportional fraction from measured feed-forward, choose integral at/near zero, and promote that pair as **Measured** before any closed-loop test. A cited formula or pre-registered safety policy does not measure the gain pair or establish its closed-loop adequacy. `ValueSource::Derived` explicitly exists for computed numbers that must never be relabelled Measured; the controller's Measured-only requirement is what the procedure is working around.

**Evidence:** direct documentation/type-contract contradiction. The procedure honestly labels adequacy untested, which is good, but that does not make the provenance label correct. No promotion has occurred in this audit.

**Repair:** resolve the bootstrap policy explicitly: a narrowly authorized, bounded diagnostic control experiment or a reviewed provenance contract for evidence-backed candidates. Do not solve a bootstrap cycle by changing the meaning of Measured.

### M7 — Timing is sized against rule geometry and a single ramp pair

**Locations:** `src/VehicleConfig.h:580–610`; `lib/evcore/src/RunAxis.h:226–239`; `lib/evcore/src/MotionProfile.h` timing-plan arithmetic; `src/VehicleRuntime.cpp:963–994`.

The diagnostic models total rule distance as one start/stop trip. Actual execution extends beyond the Bottle Line, stops/reverses, then accelerates/decelerates again; strategy-phase ceilings further alter timing. Reserving reversal dwell alone does not account for these differences.

**Fresh evidence:** same synthetic `v=a=decel=1`: rule distance **7.0 m** versus execution **7.2 m**; one trip **8.0 s** versus two stopped legs **9.2 s**, before other omissions. `kRunTimingModelValidated=false` keeps this diagnostic from choosing production behavior today.

**Repair:** retain the disabled diagnostic boundary; reconcile two-leg execution geometry/phase strategy and measure realized times before enabling it.

### M8 — A benign 1 ms reorder still becomes 49.7 days

**Locations:** `tools/telemetry/evtelemetry/parse.py:647–661,694–728,809–827,841–859`; `tools/telemetry/evtelemetry/metrics.py:978–996`.

Backward steps are classified, but `_unwrap()` still applies modulo-uint32 arithmetic to **every** backward step. Metrics suppress duration only for restart_suspected, not reordered. The repair names the reorder without repairing its elapsed-time interpretation.

**Supported CLI evidence:** samples at **1000,999,1020 ms** return exit 0, one reordered reading, no suspected restart, and **4294967.316 s** log duration. Phase spans, plot axes and sample spacing inherit the artificial epoch too.

**Repair:** maintain an epoch only for credible rollovers; preserve small reorder timestamps in the current epoch, and mark elapsed metrics unavailable when ordering cannot be trusted. Test both telemetry lanes.

### M9 — Metrics selection is not applied to charts

**Locations:** `tools/telemetry/evtelemetry/metrics.py:865–940`; `tools/telemetry/evtelemetry/report.py:461–483,581–584`.

Metrics select one last run/session. `run_plots()` instead iterates `log.samples`, including excluded earlier boots/runs, while phase bands and event markers come from selected metrics. Charts and metrics therefore describe different inputs; reset clocks can overlap on the same chart.

**Evidence:** supported CLI capture with two boots: metrics count **1 sample**, chart path builds its position series with **2 samples**, including earlier-session position 99 m versus selected 1 m. Series membership was inspected at the renderer boundary as well as generated SVG output.

**Repair:** share the exact selected records with all report consumers; ensure chart series, bands, markers, summary, and manifest use the same selection and clock origin.

### M10 — Earlier-run events remain in last-run metrics

**Locations:** `tools/telemetry/evtelemetry/metrics.py:894–928,938–940,945–965,971–975,1044–1056`.

`_select_run()` computes `run_events` but also returns all session events. Most event counts/transitions/faults/window calculations use the latter; excluded-event accounting counts only other sessions. The run_events filter itself compares raw t_ms, which is not a safe chronology across rollover, and starts at the first sampled tick rather than the run's actuation.

**Supported CLI evidence:** run 1 command event at **1100 ms**, selected run 2 sample at **2000 ms**: metrics count that old event and start the selected window at **1100 ms**, despite excluding run 1 samples.

**Repair:** use one well-defined selected run record interval on an epoch-aware timeline; separately label session-level diagnostics rather than mix them into run results.

### M11 — A latched stop-verification flag does not identify the endpoint sample

**Locations:** `tools/telemetry/evtelemetry/metrics.py:356–373,388–418,464–479`; `lib/evcore/src/CompetitionStateMachine.h:1050–1067`; `src/VehicleRuntime.cpp:469–480`.

The first available usable sample with stop_verified_ok is treated as the verified stop position. That flag and verification timestamp repeat in all later Done samples. If the verifying sample is dropped, or telemetry starts late, the first observed Done sample can be after retrieval/manual handling. Position at that later sample is not the recorded position at stop verification; the firmware does not preserve/transmit a separate endpoint position.

**Supported CLI evidence:** FinalBrake at 5 m, no sample at the recorded verification **3100 ms**, first Done sample **6000 ms at 8 m**. The report labels 8 m `verified_final_stop` and permits endpoint use. The capture is synthetic and intentionally models post-stop handling.

**Repair:** distinguish observed verification-tick position from later latched timeline evidence; report endpoint unknown/uncertain when the verification sample is absent, or add a bounded latched endpoint fact. A difference between adjacent positions is not a general physical uncertainty bound.

### M12 — Endpoint comparability omits known capture ambiguity/damage

**Locations:** `tools/telemetry/evtelemetry/endpoints.py:364–389`; `tools/telemetry/evtelemetry/metrics.py:889–923,978–996`; `tools/telemetry/evtelemetry/cli.py:269–307`.

Comparability checks only mixed sample sessions/runs and a verified-position source. It does not refuse suspected unsegmented restart, permissively skipped parse errors, or event-only extra boots. `mixed_sessions` is derived from sample sessions, although session_count includes event-only boots. These are attribution/integrity concerns, not merely log-duration concerns.

**Supported CLI evidence:** a capture with restart_suspected=1 still writes `comparable=true` and a delta. A capture with a second **Boot but no second-session samples** reports session_count=2, mixed_sessions=false and comparable=true. Permissive parse-error omission is source-confirmed; not claimed as a separate CLI reproduction here.

**Repair:** make comparison eligibility consider the whole capture's integrity and boot/run attribution, and provide explicit refusal reasons. Preserve descriptive numbers without presenting an attributable calibration delta.

### M13 — Arbitrary first comment hides later synthetic provenance

**Locations:** `tools/telemetry/evtelemetry/parse.py:665–679,801–805`; `tools/telemetry/evtelemetry/report.py:124–169`.

Every comment's first token is considered a provenance declaration, and only the first is kept. An export annotation before `# SYNTHETIC ...` blocks the authoritative warning. This is a narrower regression in the otherwise improved filename-independent provenance repair.

**Supported CLI evidence:** `# capture exported by student` then `# SYNTHETIC fixture` under neutral name: declared_provenance=CAPTURE and manifest synthetic=false. In addition, `_note_for()` labels any declared non-synthetic provenance as synthetic, so JSON/text/SVG can disagree in the other direction.

**Repair:** recognize explicit provenance grammar; collect declarations with SYNTHETIC taking irreversible precedence. Ordinary comments must not suppress or invent provenance.

### M14 — `--no-plots` can delete SVGs the tool never produced

**Locations:** `tools/telemetry/evtelemetry/report.py:597–625`.

Reconciliation enumerates **every `.svg`** in the plot directory and removes all not in the current artifact set, despite promising to touch only files this tool owns. A student's hand annotation/plot is not a known analyzer artifact.

**Supported CLI evidence:** an unrelated `plots/student-note.svg` was created inside the local audit output; rerunning analyze with `--no-plots` deleted it. No unrelated repository/user data was used in the test.

**Repair:** reconcile only a fixed known filename set or prior tool-owned artifact manifest; leave unknown files untouched and report them if useful.

### M15 — Root reports remain stale after single-run/no-measurements reruns

**Locations:** `tools/telemetry/evtelemetry/cli.py:311–373`; `tools/telemetry/evtelemetry/report.py:628–700`.

Per-run output is reconciled, but root comparison/endpoints files and old run directories are not. Running two inputs, then one input to the same --out updates the manifest but leaves comparison.json/txt describing the older pair. Omitting --measurements similarly leaves earlier endpoint output.

**Supported CLI evidence:** final manifest lists **1 input**, surviving comparison.json lists **2 runs**. The endpoint-omission case follows the same source path but was not separately executed.

**Repair:** reconcile tool-owned root outputs and clearly label retained prior run directories, with unknown files protected. Consider publishing a complete report generation transaction rather than a mix if a later write fails.

### M16 — Reply-loss policy is not exposed in the diagnostic counters

**Locations:** `lib/evcore/src/SerialLineFraming.h:96–103,124–145,238–240`; `src/VehicleRuntime.cpp:706–742,1180–1197`; `src/bench/BenchConsole.h:324–333,411–413`.

The two-slot repair correctly preserves active framing. A second urgent response can still retire an earlier waiting reply. `stage()` succeeds, so runtime responsesLost_ and bench responses_lost remain unchanged. The framer's abandonment counter exists but neither ordinary operator output nor bench health exposes it. Comments claiming one command per pass prevents earlier-answer displacement are still false under backpressure.

**Fresh evidence:** first reply partially sent, SECOND waiting, THIRD staged → wire `FIRST\r\nTHIRD\r\n`, internal abandoned=1. This is a documented bounded policy, not renewed framing corruption; the defect is undiscoverable/incorrect reply-loss accounting and the stronger response-delivery prose.

**Repair:** expose truthful abandonment/refusal accounting and correct delivery guarantees. Any stronger queue/backpressure policy must keep emergency stop handling responsive.

### M17 — Tests still encode the unsafe lifecycle assumptions and bypass composed liveness

**Locations:** `test/test_safety_authority/test_main.cpp:732–757`; `test/test_reversal_sequencer/test_main.cpp:248–267`; `test/test_scenario/ScenarioHarness.h`; `platformio.ini` native test configuration.

Tests expressly expect reset to forget direction and a later moving observation to preserve reversal permission. Scenario scripts advance ticks independently of motor output; a green scripted whole run cannot demonstrate the controller can reach its next transition landmark (H3). The registered host suite excludes the actual runtime/adapter composition; audit-only mock probes have caught bugs not represented there.

**Evidence:** all 664 cases pass alongside H1–H4 reproductions. Existing arithmetic, legal-grid and module tests remain useful; this finding does not dismiss them or claim measured coverage.

**Repair:** revise lifecycle assertions with the safety contract, add a small output-coupled liveness model, and persist minimal runtime/dispatch mock regressions as supported tests. Never represent simulation as hardware validation.

### M18 — Finite controller input/configuration is not enough to keep terms finite

**Locations:** `lib/evcore/src/VelocityController.h:147–183,390–451`.

Validation bounds sign/finiteness but not gain magnitude. Products/sums can overflow; +infinity feed-forward plus -infinity proportional can make NaN demanded effort. The clamp only compares < and >, so NaN passes through to rounding; the rounded >=1 guard happens to leave Disabled in the reproduced case, but the result is not an explicit InvalidTarget/InvalidMeasurement/arithmetical refusal and its diagnostic terms are non-finite. Other extreme products saturate while reporting ordinary control status.

**Fresh evidence:** accepted finite gains **1e308**, target 2 and measured 4 produce +inf and -inf terms. The current NaN comparison leaves output Disabled; **no powered NaN conversion or unsafe torque is claimed**.

**Repair:** guard computed terms/demand and return a named safe arithmetic refusal; add representability-boundary tests. Do not invent physical gain ceilings solely to make extreme software inputs pass.

## Low findings

### L1 — Bench health counters are not counts of command outcomes

**Locations:** `src/bench/BenchConsole.h:411–413,669–724,944–990`.

Accepted arm/stop/reset/read-only verbs omit acceptedLines increments; many invalid/refused arm/drive paths omit refusedLines increments. The health wording presents them as typed/applied/refused command evidence. Actual dispatch probe confirms an accepted `bench arm` and refused above-ceiling drive leave the respective counters unchanged.

**Repair:** centralize outcome accounting or rename/document the narrower quantities. Do not double-count forwarded production commands as bench commands.

### L2 — Operator events use cached tick time/fault

**Locations:** `src/VehicleRuntime.cpp:1209–1218` and its command call sites.

`pushOperatorEvent()` stamps telemetry_.nowMs and telemetry_.fault rather than the command's nowMs and live latch. Several commands between ticks share a stale time; ChainReset can carry a cleared historical fault as current fault. A reset at **2001 ms** emits event **t=2000 ms** in the runtime probe. Ordinary lateness is bounded by tick cadence, but a delayed pass or direct command interface can widen it.

**Repair:** stamp events from the actual action clock and current owner state; keep discarded fault in detail, not an ambiguous current fault field.

### L3 — Firmware identity is constant across materially different builds

**Locations:** `src/VehicleConfig.h:63`; `src/VehicleRuntime.cpp:674–690,812–817`; `src/bench/BenchConsole.h:380–389`.

`ev-nano-r4-p7b` identifies neither source revision nor dirty tree/calibration; image=bench distinguishes broad image family only. A board left with an earlier bench firmware produces the same ID, despite the requirement to associate safety evidence with the exact image.

**Repair:** report a reproducible revision/build identity (with dirty-state/calibration distinction if needed) and image variant. Do not pretend the existing ELF evidence hashes are available over the serial interface.

### L4 — Scheduler wait calculation has an undefined signed-negation boundary

**Location:** `lib/evcore/src/ControlScheduler.h:172–178`.

If signed sinceDeadlineMs is INT32_MIN, `-sinceDeadlineMs` overflows before conversion to uint32. Probe reaches the path with now=0x80000014 and deadline=20. Such a 24.8-day ambiguity is outside normal event timing, but the API does not reject it and its advertised wrap arithmetic should avoid C++ undefined behavior.

**Repair:** form the wait with unsigned subtraction or explicitly validate the half-range assumption. Test the exact boundary rather than only near ordinary wrap.

### L5 — Signed quadrature count lacks an overflow policy

**Location:** `lib/evcore/src/QuadratureDecoder.h:125–126`.

`ticks_ += sense` has undefined signed overflow at INT32 limits. The reason given is that a single run cannot reach the range, but the ISR runs continuously from boot and reset is operator-driven; the count is not intrinsically bounded to one run. No ordinary competition run reaches this bound, and no physical overflow was observed.

**Repair:** define saturation/fault or a consistently modular count/delta contract. Avoid silently wrapping only the decoder while odometry assumes non-wrapped signed differences.

### L6 — Safety/evidence documents and comments still contradict current behavior

**Locations:** `README.md` Current state/Next; `docs/limitations.md` sections F/G; `VERIFIED_STATE.md` software table; `docs/bringup/P-H7-distance-braking-reversal.md:89–104`; `src/EncoderInput.cpp:43–64`; `src/bench/BenchMain.cpp:30–39`.

Examples worth correcting before executing protocols:

- README says every arming refusal names a failed check, but S16's ExecutionPlanNotEstablished is deliberately a state refusal outside that vocabulary.
- H7's ordered list places loaded tracking recheck **before** a run may be announced/armed, while the next paragraph correctly says it requires the real run path.
- limitations says MeasuredValuesCiteEvidence fails while placeholders remain; code intentionally passes it vacuously for provisional values. It also calls S12 counts the current tree although later stages have newer counts in the log.
- Encoder comments say masking interrupts prevents an edge between pin reads or that a pending edge cannot be lost. Masking CPU interrupts does not stop physical levels changing, and multiple edges can coalesce; these are hardware conditions to measure, not guarantees from PRIMASK.
- Bench entry-point prose promises the next pass's tick writes de-energized regardless, although not every pass has a tick and ownership deliberately skips that write.

**Repair:** align live guidance with source while preserving historical records and explicitly dated old measurements. This is not a reason to retroactively rewrite raw evidence.

## Prior-audit repair status

| October 6 item | Current assessment |
|---|---|
| H1 / M1 ordinary bench disarm/reset and release-to-OFF | Repaired path inspected; fresh actual-dispatch/non-tick-expiry mock checks pass |
| H2 / M3 bench direction, malformed verbs, repeated-arm budget | Same-arm direction restriction and grammar/budget fixes hold. Reset remains an operator-paced stationary boundary, **not** a measured stop. No code-only physical safety certification |
| H3 maximum-command stall reachability | Fixed: 400 ms window vs 500 ms maximum; fresh shipped-limit max-command test latches |
| M2 partial serial-line corruption | Fixed by separate active/waiting buffers; remaining response-loss observability is M16 here |
| M4 coherent encoder reset | Incomplete: adapter's second reset is protected, original chain reset still isn't (M1 here) |
| M6 execution-plan arm gate | S16 live plan gate present and checked again immediately before authority.arm; no old plan-gate bypass claimed |
| M7–M11 / L2–L3 tooling repairs | Substantial repairs exist; narrower integrity regressions documented above, not the same unrepaired cases wholesale |
| M12 runtime measurement-cache reset | Fixed; actual runtime probe confirms last-valid cache removed after reset |
| L1 empty evidence citation | Fixed: citesEvidence requires a nonempty string |
| M14–M15 / L4 protocol repair | Open-loop versus PI attribution and bootstrap ordering improved. Derived-as-Measured instructions and H7 list contradiction remain |
| H4–H7 / M5 / M13 / M16 | Relevant remaining components freshly revalidated above |

## Additional observations and physical blockers (not extra defect counts)

- **Production and ordinary bench watchdogs are deliberately disabled.** A hung powered bench loop cannot execute command expiry or serial stop. The physical kill switch/current-limited supply remains essential; qualified timeout and electrical reset safety must precede relying on a watchdog during powered tests. This is a documented enablement decision, not a newly discovered secret.
- **Repeated short bench pulses do not accumulate stall time.** Eight 300 ms commands with fixed encoder consume **2400 ms** without a stall latch, because each starts a new 400 ms watch. The finite eight-command budget and per-command expiry still apply. Do not read the repaired maximum-duration stall demonstration as coverage of every command duration.
- **External nFAULT, battery voltage, and current measurement are unavailable on this harness.** Their absence is explicit. Raw ADC counts from unconnected pins must not be described as voltage/current. No new hardware is recommended without measured need.
- **Actual overspeed is not separately checked against velocity limits.** Target shaping limits commanded speed, not downhill/runaway physical speed; the existing limitation is accurate. Encoder/velocity fault policy and physical overspeed risk need an explicit decision before loaded competition operation.
- **Triggered-start level has no release/edge/debounce qualification.** A held active trigger will start after deliberate arm once Armed is reached. Whether that is intentional/mechanically safe needs H1B and event-interface agreement; no hardware truth table is invented here.
- **Wake/sleep/PH-to-EN timing is unmeasured.** Pin-write ordering is not proof the actual driver de-energized before direction changes. Sequential digital pin reads are not simultaneous encoder sampling. H1A/H2/H3 remain necessary.
- **Finite but extreme measurement CSV values can still crash distribution calculation.** Accepted 1e308 entries reproduce an uncaught `OverflowError: intermediate overflow in fsum` through the supported CLI. Nonfinite input rejection/strict JSON already landed, so this is a narrower robustness observation, not renewed NaN acceptance.
- **Output publication is per-file, not per-report transactional.** JSON rename is helpful, but a late I/O failure can leave new per-run output with an old root manifest. Fixed `.partial` names also do not support concurrent same-target writers. Concurrent use is not established as a supported requirement.
- **Host portability/reproducibility:** native framework/toolchain packages are not pinned; unconditional MinGW package/static flags are Windows-oriented despite Linux/macOS comments. Windows is the primary documented platform; no non-Windows failure is claimed without a run there.
- **Rules corrections remain unverified**, as `docs/rules/README.md` honestly states. This software review checks the repository's encoded contracts, not latest official competition clarifications. No online/current-rules certification is made.

## Coverage and limitations

- Reviewed the current entry points, runtime stages/operator lifecycle, configuration builders/provenance, encoder/driver/input/watchdog adapters, serial framing/transport, bench grammar/drive/arbitration/dispatch, stop/reversal/safety boundaries, run geometry/execution plan/state transitions, estimator/controller/profile/timing, scheduler, telemetry records/queue, and related pure contracts.
- Reviewed all Python implementation modules at their relevant parsing/segmentation/metrics/endpoint/plot/report/CLI/distribution/generator boundaries, both build scripts, the test suite inventory and targeted unsafe/repair regression bodies, and current architecture/limitations/bring-up/rules guidance. Automated suites were run in full.
- This is **not a line-by-line audit of every test body**, instrumented coverage measurement, vendor/framework-source audit, exhaustive historical-evidence requalification, electrical review, or formal verification. Generated `.pio/` dependencies/build products were used for compilation/symbol evidence, not treated as project code under review. The copyright rules PDF was not independently re-extracted or checked against current corrections.
- Core/control reproductions use explicitly synthetic measured fixtures. Runtime probe uses private host-object fixture injection only to isolate requested-effort behavior; unchanged production gates still refuse powered authorization. Hardware protection effectiveness cannot be concluded from mock pin writes.
- No performance improvement is claimed. Build times are verification timings, not vehicle/control-loop performance measurements.

## Recommended repair order

1. Fix **H1/H2/M1** together: current reversal permission, retained physical-history barrier, and sole atomic encoder-reset ownership. Persist actual runtime/dispatch regressions.
2. Fix **H3/H4/M3/M4/M5**: travel/brake acceptance semantics, bounded encoder progress, and combined configuration validity. Keep every physical placeholder unpromoted.
3. Correct **M2/M6/M7** before using watchdog measurements, bootstrap provenance, or target-time diagnostics as readiness evidence.
4. Fix **M8–M16** before calibration logs become authoritative inputs, starting with unrelated-file deletion and endpoint/session integrity.
5. Update the unsafe tests and diagnostic/documentation issues. Then perform the exact physical protocols with wheels unloaded where required, current limit and kill switch ready, recording commanded direction/duty, raw ticks, timestamped output, measured stop positions and repeated trials. Only those records may promote hardware facts.
