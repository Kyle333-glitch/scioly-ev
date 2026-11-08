# Ultra-deep software audit — 2026-10-06

**Status: COMPLETE — software review of the revision below; physical validation unavailable.** Compiled incrementally during review. **27 findings: 7 High, 16 Medium, 4 Low.** No source fixes or evidence promotions were made.

## Scope and acceptance criteria

- Audited revision: `370435d2c9459e00f9c5a424c9cd79ba520ac08d` (`main`), clean working tree at entry.
- Requested scope: all project code, with **no hardware verification available**.
- Deliverable: this severity-ranked audit, including exact source locations, applicability, evidence, recommendations, software checks, coverage, and unresolved physical limitations.
- Review production and bench firmware, every pure-core module, Python analysis/build tooling, tests, configuration, and current documentation/evidence contracts. Generated dependencies/build output are supporting context, not project source under review.
- Preserve source behavior, calibration provenance, historical evidence, and previous reviews. No fixes, upload, serial connection, commit, push, or evidence promotion are part of this task.
- Store reproducibility probes and raw software-check output locally under `.agent-work/reviews/ultra-deep-2026-10-06/`; this report is the durable deliverable.
- Distinguish demonstrated software defects from configuration-gated defects, design/test risks, and questions that only physical measurements can resolve. A passing compile/simulation does not verify motor or vehicle behavior.

## Executive assessment

**Do not treat the pre-hardware freeze or green suites as powered-test readiness.** Production remains correctly locked out by provisional calibration/policy; the currently motion-capable **bench image** has directly reproduced stop/expiry/grammar protection gaps. Resolve the first-power blockers before connecting a motor for formal powered testing. The later production defects must be addressed before promoting calibration and relying on the run path.

The strongest findings are composition/lifecycle defects, not a reason to replace the platform or add sensors/advanced control. Useful foundations remain: centralized motor writes, explicit fail-safe boot, bounded buffers, immutable execution geometry, well-covered pure arithmetic, configured provenance and clearly separated physical evidence. Their individual correctness does not establish the composed behavior.

### Severity-ranked index

| ID | Issue | Reachability / next gate |
|---|---|---|
| H1 | Ordinary disarm/reset leave bench drive active | Shipped bench; first-power blocker |
| H2 | Bench accepts opposite-direction commands without stop/settle | Shipped bench; first-power blocker |
| H3 | Shipped stall window exceeds maximum command duration | Shipped bench; H3 protocol cannot normally pass |
| H4 | Historical reversal permission survives fresh motion and a gap | Production after calibration |
| H5 | Reset/re-arm forgets the powered-direction barrier | Production after calibration |
| H6 | Taper stops short of required forward/reverse transition landmark | Production after calibration; liveness counterexample |
| H7 | Fresh frozen encoder can sustain powered travel without a fault | Production after calibration; known H9 enforcement gap |
| M1 | Bench ownership release precedes actual OFF write | Shipped bench; measured mock write delay |
| M2 | Urgent serial preemption joins/corrupts partial lines | All images under backpressure |
| M3 | Bench arity omission and re-arm budget bypass | Shipped bench |
| M4 | Encoder reset/reference not synchronized with ISR | Source-confirmed; no physical race claimed |
| M5 | Missing estimator/stop-age/polarity cross-checks | Latent accepted configurations |
| M6 | Arm/announce omit actual execution-plan validity | Latent gate gap; still fails closed on absent target |
| M7 | Timestamp reconstruction ignores reboot/run sessions | Supported host CLI |
| M8 | Wrong endpoint selection and reverse target sign | Supported host CLI |
| M9 | CSV measurement loss, NaN crash and nonfinite JSON | Supported host CLI |
| M10 | Run-ID path collisions silently overwrite reports | Supported host CLI |
| M11 | Renaming synthetic capture removes provenance warning | Supported host CLI |
| M12 | Runtime reset retains old measurement caches | Actual runtime with synthetic scale, mock I/O |
| M13 | Tests duplicate runtime and endorse unsafe lifecycle assumptions | Explains missing adversarial coverage |
| M14 | Tuning protocol's open-loop command cannot exercise PI | Code/procedure mismatch; actual bench attribution probe |
| M15 | Calibration prerequisites form a bootstrap cycle | Protocols blocked by their own current gates |
| M16 | Timing approximation omits second leg ramps/execution margin | Diagnostic only today; keep enablement off |
| L1 | Empty evidence citation passes the gate | Latent provenance weakness |
| L2 | Synthetic writer overwrites without force | Supported host CLI; fixed fixture filenames |
| L3 | Stale report artifacts and misleading phase dwell spans | Supported host CLI / source |
| L4 | Obsolete safety-facing procedure text | Correct before executing procedures |

**Suggested repair order:**

1. Bench stop/reset ownership, same-pass OFF, exact grammar, finite budget, direction barrier and reachable stall policy (**H1–H3, M1, M3**), with actual dispatch/pin-write regression tests.
2. Coherent encoder/new-run reset and current stop/reversal permission (**H4–H5, M4, M12**); preserve relevant history across software reset rather than interpreting reset as standstill.
3. Actual plan/configuration gate, frozen-count fault response and taper/phase liveness (**H6–H7, M5–M6**), keeping all calibration placeholders unpromoted.
4. Atomic serial framing and trustworthy host analysis/data preservation (**M2, M7–M11, L2–L3**). These are prerequisites for usable calibration logs, not optional polish.
5. Reconcile the test specification/runtime and rewrite the calibration dependency graph (**M13–M15, L4**). Keep the timing estimate diagnostic until **M16** and physical adequacy are resolved.

These are scoped follow-up recommendations, **not fixes performed by this audit**. Repairs that change frozen contracts should include a reasoned development-log entry and targeted regression evidence, as the freeze already permits for demonstrated failures.

## Severity convention

- **High:** material powered-test safety gap or core run-correctness defect, with reachability stated explicitly.
- **Medium:** bounded safety-contract, observability/data-integrity, configuration, tooling, or test-fidelity defect.
- **Low:** smaller reproducibility/documentation/diagnostic issue.
- Do not infer physical outcomes from requested pin writes or synthetic trajectories; no Critical rating without evidence justifying it.

## Verification ledger

| Check | Status | Evidence |
|---|---|---|
| Clean entry and revision | PASS | `git status --short` empty; `git rev-parse HEAD` as above |
| Native logic suite | PASS | 628/628 tests in 35 suites, including legal-grid sweep; `native.log` |
| Production/bench/bench-watchdog builds | PASS (clean rebuild also) | `pio run -e nano_r4 -e bench -e bench-watchdog -t clean`, then all three rebuilt: SUCCESS, no compiler warning/error lines, 30.665 s. RAM 6772/6972/6956 B, Flash 74540/81380/80808 B; `clean.log`, `build-clean.log` (`AUDIT_EXIT=0`). Earlier incremental run retained in `build.log`. |
| Built-image partition / identity | PASS | Fresh ARM `nm -C`: production 0 bench/0 H1A; bench 36 bench/5 H1A; bench-watchdog 31 bench/0 H1A. All three 0 emergency/hang and exactly one setup/loop. ELF hashes match the recorded S13 freeze; `image-separation.json`, per-image symbol dumps. |
| Python analysis suite | PASS | 119 tests; `python-tests.log` |
| Adversarial core/runtime/bench/transport probes | REPRODUCED | Fresh `core_probe.cpp`, `integration_probe.cpp`, and `reset_probe.cpp` against audited source; logs under local review directory. Passing probe assertions confirm defects, not safe behavior. Mock I/O is not physical validation. |
| Supported analyzer CLI | REPRODUCED | Fresh `tooling_probe.py`, CLI stdout/stderr/argv/status and generated reports under `tooling/`; ordinary and adversarial inputs. Probe exited 0; expected product failures are recorded individually. |
| Final report/diff validation | PASS | All 27 unique finding IDs, named source paths and line-range bounds checked; final tracked source diff empty; only `docs/audits/2026-10-06-software-audit.md` added. No commit/push. |
| Physical behavior | NOT RUN / unavailable | Explicit user constraint |

## Review coverage ledger

| Area | Status | Notes |
|---|---|---|
| Entry points, build isolation, upload/native scripts | Reviewed | All entry points, PlatformIO environments and both Python scripts; clean build/symbol checks. No upload/touch executed. |
| Runtime, configuration, operator boundary | Reviewed | Complete behavioral runtime/config source; dispatch and reset probes; M6/M12. |
| Driver, encoder, input, watchdog adapters | Reviewed | Source plus actual mock-I/O calls; ResetCause/WatchdogRegisters read directly. No interrupt/waveform/target-register validation. |
| Bench grammar, drive, arbitration, dispatch | Reviewed | Complete behavioral source and ordinary command interface reproductions; H1–H3/M1/M3. |
| Safety authority, faults, reset, reversal, stop verification | Reviewed | Pure modules, runtime mapping and independent lifecycle probes; H4/H5/H7/M5. |
| Rule/run geometry, plan, state machine, duration | Reviewed | Execution-plan/landmark owner, transition conditions and duration consumer; H6/M6/M16. No claim of current rule-correction verification. |
| Odometry, decoder, velocity estimation/control, target shaping | Reviewed | All pure modules and runtime composition; fixture arithmetic and target-coupled liveness counterexample. |
| Scheduler, tick order, snapshots, units, timers | Reviewed | Complete behavioral modules; native boundary/wrap tests and runtime pass order. |
| Serial parser, formatters, queues, transport, greeting | Reviewed | Pure and adapter code; actual partial-write probe and analyzer rejection. |
| Python parser/schema/metrics/endpoints/distribution/report/plots/CLI/fixtures | Reviewed | All implementation modules read; all 119 tests; 14 CLI invocations across 13 independent reproduction cases and artifact inspection. No new dependency. |
| All test suites, harness fidelity, missing adversarial coverage | Reviewed at suite/contract level | All 35 native suites' case/registration inventory and coverage ledger; relevant harness/fixtures/assertion/property bodies examined directly. **Not a line-by-line audit of every test body or a coverage measurement.** All 5 Python test modules read. |
| Architecture, limitations, freeze, bring-up/evidence/rules contracts | Reviewed | Current contracts and all bring-up protocols examined against live behavior; raw historic captures used only as recorded historical context, not independently requalified. Append-only development history/PDF/vendor dependencies were not exhaustively re-audited. |

## Confirmed findings

Finding IDs stayed stable while this report was compiled; the severity-ranked index above is the reading order. Some Medium findings (test fidelity, calibration workflow) are source/procedure defects rather than executable product failures; evidence and scope are stated in each entry.

### H1 — Ordinary `disarm` acknowledges a stop but leaves bench drive active; ordinary `reset` resets a live bench test

**Locations:** `src/bench/BenchConsole.h:792–798`; `src/VehicleRuntime.cpp:846–855,1056–1100`; `src/bench/BenchMain.cpp:167–188`.
**Applicability:** current bench images, no production-calibration promotion needed.

Non-bench commands are forwarded to the production authority. That authority is already disarmed during bench drive; its `disarm()` does not abort `BenchDrive`. The console therefore returns `OK,cmd=disarm` while bench arbitration continues applying effort. Similarly `reset` is admitted because the production run is Idle, and resets shared encoder/control state during active bench output.

**Independent evidence:** actual console/runtime/driver source compiled against mock Arduino I/O: `DISARM` acknowledged while Driving and PWM count 38 remained; `RESET` accepted and PWM count 38 remained (`integration-probe.log`). This proves software/pin-command persistence, not physical torque.

**Recommendation:** make the stop boundary affect every motor owner; reject or abort a production reset during bench drive. Add dispatch-level regression tests. Physical supply cut remains the primary stop; `bench stop` is the currently effective bench software abort.

### H2 — Bench direction changes do not require stop/settle evidence

**Locations:** `lib/evcore/src/BenchDrive.h:261–301,348–356`; `src/MotorDriver.h:258–260`.
**Applicability:** current bench images.

Expiry returns to Armed and forgets the drive mode; the next command can request the opposite direction immediately. The path intentionally uses a separate authority and has no near-zero or direction-change barrier. PH write ordering is not proof of a stopped drivetrain.

**Independent evidence:** `REVERSE` in `integration-probe.log` accepted reverse immediately after forward expiry without stop evidence.

**Recommendation:** define a conservative first-bring-up direction restriction (for example, one direction per deliberate arm) and a separate verified-stationary reset boundary; do not invent a physical settling time.

### M1 — Bench expiry drops ownership before OFF is written

**Locations:** `src/bench/BenchConsole.h:918–975,1010–1019`; `src/VehicleRuntime.cpp:97–108`.
**Applicability:** current bench images, including temporary H1A hold expiry/arbitration revocation.

`beginPass()` expires the instrument and then computes ownership from its disabled output. On a pass with no control tick, neither runtime nor `applyOutput()` writes OFF. The previous output survives until the next scheduled tick. The comment promising same-pass expiry is therefore false.

**Independent evidence:** a 500 ms command starting at 22 ms expires at 522 ms; actual runtime/console source leaves PWM count 38 through 539 ms and writes zero at 540 ms: **18 ms beyond expiry**. A stalled loop can make this larger; 20 ms is only the healthy nominal cadence.

**Recommendation:** explicitly write fail-safe on an ownership-release pass. Test every expiry offset and arbitration-revocation path, including wraparound and the H1A hold.

### M2 — Urgent responses corrupt partially emitted serial records

**Locations:** `src/SerialTransport.h:83–109,137–177`; `src/VehicleRuntime.cpp:1120–1135`.
**Applicability:** production and bench serial paths under backpressure.

Formatting overwrites the same buffer that contains the unsent remainder; urgent staging discards the old cursor without closing the partially emitted line. A telemetry prefix and an operator reply reach the host as one malformed record. The same priority can destroy an earlier operator response; one command per pass is not one fully delivered response per pass.

**Independent evidence:** actual `LineTransport` sends 64 bytes of EVS3, then `OK,cmd=disarm` is concatenated without intervening CRLF (`preempted-serial.log`, `SERIAL_PREEMPT`).

**Recommendation:** protect in-flight bytes and line termination; use bounded separate response staging or defer formatting. Account for sample/event/response losses, not only an undifferentiated transport abandonment.

### M3 — Malformed bench arm executes, and re-arm can erase the per-arm budget

**Locations:** `src/bench/BenchConsole.h:810–856`; `lib/evcore/src/BenchCommand.h:173–221`; `lib/evcore/src/BenchDrive.h:235–243`.
**Applicability:** current bench images.

Most no-argument verbs ignore trailing tokens when the global six-token buffer has not overflowed. `bench arm invalid-trailing-argument` actually arms. `arm()` also accepts Armed/Driving, removes the active command and resets `commandsIssued_`, so repeated arm bypasses the advertised eight-command per-arm bound.

**Independent evidence:** actual dispatch executes the malformed arm (`MALFORMED_ARM`); arm state transition/budget reset directly confirmed in source. Pure-core `REARM` also reproduced eight-command budget exhaustion followed by re-arm and acceptance of command nine (`core-probe.log`).

**Recommendation:** check exact arity before side effects and admit arm only from a defined disarmed state, preserving budget on repeated arm.

### H3 — Shipped bench stall protection cannot trip during normally serviced commands

**Locations:** `src/bench/BenchConsole.h:103–117`; `lib/evcore/src/BenchDrive.h:294–301,324–355`.
**Applicability:** current bench images.

The maximum command is **500 ms**, but stall detection needs encoder non-change for **more than 1000 ms**. Each command resets the timer, and the first observation resets it again. Healthy servicing therefore expires every command before stall protection can latch. An exceptionally late update can trip it, but that is not ordinary stalled-encoder protection.

**Independent evidence:** eight maximum-duration commands, fixed encoder for **4000 ms**, zero stall faults (`STALL`, `core-probe.log`).

**Recommendation:** define a conservative, internally reachable startup/stall budget and validate its relationship to expiry. Do not simply lengthen powered tests. H3's fault qualification cannot pass as written on this configuration.

### H4 — Historical reversal permission remains usable after fresh evidence shows motion

**Locations:** `lib/evcore/src/ReversalSequencer.h:289–301`; `lib/evcore/src/CompetitionStateMachine.h:1088–1137`; `lib/evcore/src/SafetyAuthority.h:284–289,362–365`; `src/VehicleRuntime.cpp:416`.
**Applicability:** production after usable calibration/policy; blocked by today's placeholders.

Once DirectionChangeReady is earned, neither current evidence nor sequence timeout is checked. The pending handoff unconditionally consumes that permission on the next update. The preceding verified Brake has already cleared the authority's powered-direction memory, so the authority cannot independently reject the stale handoff.

**Independent evidence:** verified stop, then **+1.0 m/s**, no zero-speed claim, and **2000 ms** without updates → run enters Reverse and authority authorizes DriveReverse (`STALE_REVERSAL`).

**Recommendation:** preserve historical completion as a diagnostic, but revalidate current stop evidence and bounded handoff age before consuming powered reversal permission. Maintain an independent direction barrier until that consumption is valid.

### H5 — Software reset/re-arm erases reversal protection without proving standstill

**Locations:** `lib/evcore/src/SafetyAuthority.h:193–197`; `lib/evcore/src/MotionChainReset.h:114–136`; `lib/evcore/src/OperatorPolicy.h:275–289`; `src/VehicleRuntime.cpp:1021–1100`.
**Applicability:** production after calibration; Fault/reset/new announcement/new arm is an admitted lifecycle.

Reset clears direction memory and all stop evidence. Neither reset nor arm requires verified standstill. A faulted reverse run can therefore be reset and start a new forward run while still moving backward. Deliberate commands do not establish the required mechanical stop.

**Independent evidence:** authorized reverse, disarm/reset/re-arm, `atZeroSpeed=false` → authorized forward (`RESET_DIRECTION`).

**Recommendation:** retain a stop-required/direction barrier across software reset, or require current stop verification at new-run arm. Do not conflate software reset with electrical power-on safety.

### H6 — A shared forward target did not remove the taper/landmark short-stop trap

**Locations:** `lib/evcore/src/MotionProfile.h:1094–1099,1146–1148`; `lib/evcore/src/RunExecutionPlan.h:546–556`; `lib/evcore/src/CompetitionStateMachine.h:1008–1012,1027–1030`; `src/VehicleRuntime.cpp:193–206,346–355`.
**Applicability:** production after calibration; forward and reverse legs.

The profile reaches zero inside a positive brake offset, but forward Push must reach the physical stop target and reverse FinalApproach must reach/past the Target Point. A vehicle stopped short of the landmark receives a zero target forever and only exits by timeout. S4 correctly unified the forward endpoint, but offset subtraction still implicitly relies on unverified coasting to bridge the remaining distance.

**Independent evidence:** real production plan with synthetic fixture stop **6.100000 m**; a 20 ms ideal target-following trace settles at **6.059898 m**, target zero, Push incomplete after 40 s. Reverse remaining **0.04 m** inside a **0.05 m** offset → zero target while still FinalApproach (`FORWARD_TRAP`, `REVERSE_TRAP`). This is a liveness counterexample, not a prediction of real coasting.

**Recommendation:** define explicit brake-entry and final-stop acceptance semantics, including a safe bounded short-stop outcome; use physical braking evidence later to select the policy. Add a plant-coupled software liveness test rather than prescribing movement past the zero target.

### M4 — Encoder reset/reference mutations are not atomic with the ISR

**Locations:** `src/EncoderInput.cpp:37–51,62`; `src/VehicleRuntime.cpp:1061–1065`; `lib/evcore/src/MotionChainReset.h:122`; `lib/evcore/src/QuadratureDecoder.h:156–162`.
**Evidence:** source-confirmed synchronization omission, not a measured physical race.

Snapshots save/restore PRIMASK, but reset mutates the ISR-owned decoder's multiple fields with interrupts enabled, and reference sampling calls `update()` outside that protection. An edge can interleave between reset/reference writes or the two pin reads. H1 makes this boundary reachable during bench drive today. De-energizing the motor does not guarantee a stationary wheel.

**Recommendation:** put coherent reset plus reference sampling under encoder-adapter ownership and a PRIMASK-preserving critical section. Define stationary and pending-edge requirements; make a deterministic interrupt-injection test where practical.

### M5 — Configuration checks miss stop-evidence and reverse-polarity relationships

**Locations:** `lib/evcore/src/VelocityEstimator.h:97–110,288–300`; `lib/evcore/src/NearZeroVerifier.h:228–234`; `src/VehicleConfig.h:756–769`.
**Applicability:** latent configuration errors; current common builder uses consistent signs/window.

A positive estimator window greater than or equal to no-edge timeout passes validation. At rest the no-edge claim wins before a window-derived zero exists, leaving no usable retained speed for stop verification. The age check compares only dwell and omits time already consumed before the claim. Separately only the forward profile's global sign is compared with controller/tick polarity; both leg validators can pass with contradictory reverse polarity.

**Independent evidence:** `window=timeout=100 ms` accepted and never produces a valid stationary estimate. A reverse leg with a contradictory accepted global sign produces DriveForward effort and passes `targetVelocityPointsAlongLeg` (`STOP_CONFIG`, `POLARITY`).

**Recommendation:** validate relationships with cadence, history capacity, no-edge interval, speed age and dwell; validate both leg signs against the single global polarity contract. Do not claim these checks alone prove physical adequacy.

### M6 — Arm/announce checks do not require a usable execution plan

**Locations:** `src/VehicleRuntime.cpp:954–1020,1021–1054`; `src/VehicleConfig.h:648–697,737–773`; `lib/evcore/src/OperatorPolicy.h:423–443,475–481`.
**Applicability:** production once other calibration checks pass; presently fail-closed, no demonstrated drive bypass.

The two `runExecutionDependencies()` inputs are absent from both arming checks and the provenance aggregate. A legal announcement can adopt a refused plan and arm if all existing checks pass. Triggering then requests no forward travel and ends in a phase timeout instead of a named plan refusal at announcement/arm.

**Independent evidence:** all **16** named checks true while the production plan builder refuses `MissingForwardExecutionTarget` (`PLAN_GATE`); runtime source confirms no further plan gate. The previous S13R review also raised this issue; its reported 17-check count was incorrect on this revision.

**Recommendation:** gate arm on the actual held plan's validity for the announcement, expose its named refusal, and include all execution dependencies in provenance checks. Adding a seventeenth named check also requires widening the current **16-bit failure mask** and its schema/formatter bounds, not just adding a bool.

### L1 — An empty string satisfies the evidence-citation gate

**Locations:** `lib/evcore/src/Units.h:48–49`; `src/VehicleConfig.h:627–630`.

`citesEvidence()` checks only `evidence != nullptr`. A Measured value citing `""` passes. No shipped value was found to exploit it, and this is not evidence fabrication by the current configuration, but the advertised safeguard is weaker than its name.

**Independent evidence:** `PROVENANCE` in `core-probe.log`.

**Recommendation:** require a nonempty citation at minimum; documentation/review must still verify the pointer resolves to appropriate raw evidence.

### M7 — Analyzer reconstructs reboot as a 49.7-day timestamp wrap and merges run identities

**Locations:** `tools/telemetry/evtelemetry/parse.py:578–641`; `tools/telemetry/evtelemetry/metrics.py:454–533`.

Every backwards timestamp becomes a uint32 wrap; Boot does not open a new session. Each lane also chooses an independent first epoch. Metrics assume one run per input and can combine the first verified stop's internal time with the last run's position. Correct uint32 subtraction *within one monotonic firmware session* does not justify this reconstruction across reboot, reordered records, or multiple runs.

**CLI evidence:** samples at 1000 ms, Boot at 0, then samples at 0/20 ms report **4294967.316 s** capture duration and **4294966296 ms** maximum sample spacing, exit 0 (`REBOOT_AS_WRAP`). The independent-lane wrap and mixed-run consequences are source-confirmed, not separately exercised here.

**Recommendation:** identify sessions and runs explicitly; recognize Boot/reset and disambiguate bounded wrap from restart/reordering. Align lane epochs, report ambiguity, and refuse a single endpoint comparison for an unsegmented multi-run capture.

### M8 — Endpoint position is the last log sample, not the verified stop; reverse target reconstruction has the wrong sign

**Locations:** `tools/telemetry/evtelemetry/metrics.py:261–293`; `tools/telemetry/evtelemetry/endpoints.py:303–362`; `src/VehicleRuntime.cpp:193–206`.

`end_position_m` uses the last usable position anywhere in the capture, including later manual handling or another run, yet the endpoint comparison describes it as where this run stopped. `believed_target_m = position + remaining` also assumes the forward definition. Production reverse remaining is **position − target**, so its target must be reconstructed with subtraction, not addition. After a fault or an incomplete capture, the latest position is similarly not a completed endpoint.

**CLI evidence:** a verified Done at 6 m followed by handling to 8 m produces endpoint **8 m** but retains the verified stop's 1 s internal time (`POST_DONE_ENDPOINT`). Reverse position **6.5 m**, remaining **0.5 m**, reports target **7 m** instead of **6 m** (`REVERSE_TARGET_SIGN`). These are adversarial schema-valid captures, not physical data.

**Recommendation:** select position at the verified stop of an identified run; separately expose latest/log endpoint, completion/abort status and sampling uncertainty. Reconstruct targets according to leg semantics, or transmit/use the held plan's explicit target.

### M9 — Measurement CSV accepts nonfinite values and silently discards structurally present measurements

**Locations:** `tools/telemetry/evtelemetry/endpoints.py:150–160,202–271`; `tools/telemetry/evtelemetry/distribution.py:61–92`; `tools/telemetry/evtelemetry/report.py:81–83`.

Header whitespace is normalized for validation but not assigned back to `DictReader`; a populated recognized column can become “not measured.” Duplicate headers overwrite earlier cells. Extra cells and short rows are not rejected. `float()` accepts NaN/infinity/overflow without a finite gate; statistics then crash or emit nonstandard JSON tokens. This matters directly to systematic/random-error analysis.

**CLI evidence:** `run_id, measured_end_position_m,accepted` with `A,6.5,yes` succeeds but loads **None**; duplicate endpoint headers with 6.5/7.5 silently load **7.5**. An accepted two-row NaN series exits **1 with a traceback** (`AttributeError: 'float' object has no attribute 'numerator'`) rather than documented input error 2; `1e309` succeeds and writes `Infinity` in JSON.

**Recommendation:** normalize the actual header mapping, reject duplicates and row-width errors, require finite numbers and column-appropriate domains, catch input errors at the CLI, and serialize with strict finite JSON. Do not silently drop bad measurement rows.

### M10 — Distinct run IDs collide and overwrite reports while the manifest claims both survived

**Locations:** `tools/telemetry/evtelemetry/cli.py:182–190,232–247`.

The sanitizer is many-to-one and has no uniqueness preflight. Identical log basenames, punctuation normalization and Windows case-insensitivity can map distinct inputs to the same output directory. Reports are written incrementally before all input/measurement validation, leaving partial artifacts on later failure.

**CLI evidence:** IDs `audit/A` and `audit?A` both map to `runs/audit_A`; command succeeds and manifest lists both inputs, but only **one metrics file**, for the second ID, exists (`RUN_DIRECTORY_COLLISION`). No tracked/user data was overwritten; this used a local audit output directory.

**Recommendation:** preflight all normalized paths and identities (including platform case behavior), reject collisions or use stable unique identities, validate all inputs before writing, and publish a consistent manifest atomically.

### M11 — Synthetic provenance disappears when a capture is renamed

**Locations:** `tools/telemetry/evtelemetry/parse.py:602–627`; `tools/telemetry/evtelemetry/report.py:86–89,137–143,316`.

The report decides “synthetic” solely from the run ID and path substring. It ignores the explicit SYNTHETIC header in capture bytes. Renaming/copying a fixture can therefore remove the promised prominent provenance warning without changing its contents. General believed-vs-measured warnings remain; this is not automatic evidence promotion.

**CLI evidence:** generated fixture retaining its SYNTHETIC header, copied to `capture.csv` with ID `BENCH-1`, yields a summary with **no SYNTHETIC marker** (`RENAMED_SYNTHETIC`).

**Recommendation:** preserve explicit capture provenance in parsed metadata and reports/manifests; names may add a warning, but must not erase one already present. Synthetic data must remain segregated from measured comparisons.

### L2 — `synth` overwrites a differing existing capture without `--force`

**Locations:** `tools/telemetry/evtelemetry/synthetic.py:627–642`; `tools/telemetry/evtelemetry/cli.py:115`.

The writer skips only byte-identical files. A differing existing file falls through to truncating write regardless of `force=False`, contradicting the CLI's overwrite permission switch.

**CLI evidence:** local sentinel `synthetic_a.csv` is overwritten by `synth --out ...` **without** `--force`, exit 0 (`SYNTH_OVERWRITE_WITHOUT_FORCE`). Scope is the three predictable fixture names, not arbitrary captures; rating is Low but avoid pointing the generator at raw-data directories.

**Recommendation:** refuse or preserve differing existing files unless explicitly forced; preflight all fixtures before any overwrite and test the refusal path.

### L3 — Reused report directories retain stale errors/plots; phase duration excludes its boundary interval

**Locations:** `tools/telemetry/evtelemetry/report.py:475–502,681–699`; `tools/telemetry/evtelemetry/metrics.py:96–118`.

A clean rerun leaves the preceding `parse_errors.txt` because the no-error branch writes nothing. `--no-plots` similarly leaves older plots. Separately a phase segment's end is its last same-phase sample, not the next transition, so every complete segment loses one sample interval; a single-sample phase reports zero duration. Last-observation span is valid as a descriptive statistic, but is mislabeled as phase-boundary dwell timing.

**CLI evidence:** partial then clean capture under the same ID: metrics errors **0**, error file still present (`STALE_PARSE_ERRORS`). Approach at 1000 ms and Capture at 1020 ms reports **0 s** for Approach (`PHASE_DURATION`); stale-plot path is source-confirmed.

**Recommendation:** create clean/staged per-analysis artifacts or reconcile obsolete outputs; distinguish observed sample span from transition-bounded duration and mark the final censored segment.

### H7 — Fresh-but-frozen encoder counts do not stop a production travel command

**Locations:** `src/VehicleRuntime.cpp:159–183,250–281,385–400`; `lib/evcore/src/VelocityEstimator.h:288–300`; `lib/evcore/src/VelocityController.h:429–475`; `docs/bringup/P-H9-fault-injection.md:90–114`.
**Applicability:** production after usable calibration; a documented missing enforcement point, independently reproduced here. Current production placeholders block powered reachability.

The runtime timestamps every encoder snapshot as fresh even when the count is unchanged. The estimator eventually reports an invalid explicit zero-speed claim; velocity becomes unusable, but only position freshness gates authority. The controller then continues feed-forward toward the nonzero travel target. There is no encoder-loss/stall fault in this production path, so it can continue until a phase/global timeout, not an encoder-integrity bound. A window-derived zero is also not independent evidence that a disconnected encoder means a stopped vehicle.

**Independent evidence:** established *synthetic fixture* chain, Approach, after a moving history: unchanged fresh counts for **1000 ms**, zero-speed claim present, **50/50 ticks still authorize forward drive**, no fault (`ENCODER_LOSS`, `core-probe.log`). This establishes command behavior, not that real vehicle motion occurred. Unlike the ramp-down seam, the exercised travel/estimator/authority decisions agree with runtime source.

**Recommendation:** before promoting the production run, define a bounded, conservative fault response for non-change/wrong-direction/incoherent encoder evidence while travel is commanded. Choose adequacy from later low-speed physical traces; do not pretend one encoder can prove independent ground standstill. Preserve H9's block on H10, and do not solve this by making missing speed a trusted zero.

### M12 — Actual runtime reset retains per-run measurement caches that the scenario harness clears

**Locations:** `src/VehicleRuntime.cpp:169–173,308–310,1058–1093`; `src/VehicleRuntime.h:499–511`; `test/test_scenario/ScenarioHarness.h:734–745`.

Reset clears estimator history but not `hasEstimate_`, `hasLastValidEstimate_`, the held estimate/odometry or associated existence/readiness state. Pre-reset data can remain available to status/checks between ticks and enter a new stop-evidence packet until replaced or aged out. The scenario reset explicitly clears these flags, so its new-run test does not cover actual behavior.

**Independent evidence:** actual runtime/encoder source against mock I/O, injecting a labelled synthetic measured scale only: valid window estimate at **40 ms**, `reset` at **41 ms**, updates at 200/320 ms → **pre-reset speed is usable alongside a post-reset zero claim** (`RESET_CACHE`, `reset-probe.log`). The probe observes private cache state to isolate the omission; it does not demonstrate a powered reversal or a complete verified stop from it. No production value was edited/promoted.

**Recommendation:** invalidate all runtime-owned per-run caches at the shared boundary and refresh command-facing checks coherently. Add reset tests against the actual runtime, including skipped ticks, stationary/moving reference and command interleaving.

### M13 — Integration tests duplicate the runtime and positively pin unsafe lifecycle assumptions

**Locations:** `platformio.ini:101–121`; `test/test_scenario/ScenarioHarness.h:689–714,734–745,832–834,904–918`; `test/test_bench_drive/test_main.cpp:35,200–240`; `test/test_reversal_sequencer/test_main.cpp:250–265`; `test/test_safety_authority/test_main.cpp:732–757`; `test/test_serial_independence/test_main.cpp:138–432`.

The native suite excludes all Arduino runtime/console/transport wiring. Its harness uses the actual pure modules but reimplements their composition: it regulates **travel only**, whereas runtime regulates **travel or ramp-down**; it clears reset caches runtime retains; its arm checks are an independently composed subset rather than the actual provenance/check report. Scripted encoder movement proceeds independently of applied effort/target, which lets the legal sweep reach the landmark even if the taper would stop short. Unit bench stall tests use **200 ms**, not the shipped **1000 ms** window. Serial independence tests exercise a model consumer, not actual partial-byte transport.

Moreover two tests explicitly require the H4/H5 assumptions: later moving evidence must preserve reversal permission, and reset must forget direction memory. These are specification-level gaps, not merely forgotten edge cases; changing them requires explaining historical completion versus current permission and reset versus standstill.

**Evidence:** all **628 native cases pass**, while fresh runtime/console/transport probes reproduce H1/M1/M2/M3/M12 and core composition probes reproduce H3–H7. The harness does correctly reuse plan/landmark and duration arithmetic; S4/S5/S10/S11 improvements are real, not dismissed by this finding.

**Recommendation:** retain pure-module tests, but add actual mock-I/O seam tests/shared pure composition checks; compare harness and runtime decisions on identical traces. Add target-coupled liveness counterexamples and lifecycle/partial-write tests. Fix the safety specification where a passing test currently endorses the defect; never weaken assertions merely to go green.

### M14 — The tuning protocol invokes open-loop effort, not the PI loop, and its sample fields do not describe bench actuation

**Locations:** `docs/bringup/P-H6-ff-pi-tuning.md:8–9,33–49,67–79`; `docs/bringup/P-H5-velocity-trace.md:48–79`; `src/bench/BenchConsole.h:858–904,1010–1032`; `src/VehicleRuntime.cpp:376–393,531–532`.

`bench drive` supplies fixed effort directly through a separate adapter; it never invokes `VelocityController::update()`. Changing PI/integral-limit gains therefore cannot change that bench command's response. Meanwhile EVS3 `motor`/`effort_permille` report the *production requested* effort (a deliberate documented contract), not the bench owner or applied duty. H5/H6 ask for an effort–velocity/closed-loop tracking trace from those fields, so the protocol can compare measured rotation to **Disabled/0 effort and zero target** even while bench output is active. Bench replies/readouts can supply typed effort, but the analyzer ignores them and the protocol must not treat the production sample as an applied-command trace.

**Independent evidence:** actual runtime/console/driver probe: bench forward 150 permille commands PWM count **38** while the control tick snapshot reports **Disabled / 0**, target zero, regulator unstepped (`BENCH_TELEMETRY`). This proves attribution, not physical speed.

**Recommendation:** clearly separate open-loop plant characterization (typed bench effort plus timestamps) from a bounded closed-loop calibration procedure. Design that procedure only as the smallest instrumentation needed to execute the existing experiment safely; no placeholder promotion or production-gate bypass for convenience. Make active owner/request/applied-command semantics explicit in the record. H5's “zero-speed-claim latency” also incorrectly substitutes time to usable near-zero velocity; the explicit claim is intentionally `vel_ok=0` and is not transmitted as a distinct wire flag.

### M15 — The documented calibration order is circular under the current fail-closed gates

**Locations:** `docs/bringup/README.md:83–93`; `docs/bringup/P-H7-distance-braking-reversal.md:74–91,114–119,197–210`; `docs/bringup/P-H8-bottle-integration.md:18–20,124–139`; `docs/bringup/P-H14-calibration-checklist.md:119–197,200–254,267–289`; `src/VehicleConfig.h:737–773`.

H7 requires real production runs after measuring brake offsets; H8 requires H7 to have passed, but H8 is where bottle geometry and all three phase ceilings become measured. Those values already gate `RunPhaseConfig` and arm, and the plan needs H8's execution dependencies. H14 similarly requests full runs in steps 7–10/11 before the phase bounds/max duration/bottle dependencies those runs are supposed to measure exist. H6's closed-loop need cannot be met by its named B2 path (M14). Step 12 also requires target-time-dependent realized responses before enabling the flag that allows target time to affect control. Current fail-closed behavior is correct; the experiment plan does not supply a runnable bootstrap.

**Evidence:** dependency cycle follows directly from the protocols and actual builder/arm refusals. No hardware experiment was attempted, and no gate should be weakened to break the cycle.

**Recommendation:** revise the dependency graph into hand/mechanical measurements, bounded open-loop characterization, and explicitly scoped conservative calibration experiments that can establish each prerequisite before a full run. State exactly which interface executes each trial, distinguish candidate policy from established measured calibration, and independently validate the timing estimate before enabling it. This is an experiment design decision to resolve before hardware returns, not a request for an entire new firmware layer.

### L4 — Safety-facing procedure text contains obsolete commands, limits and reset assertions

**Locations:** `docs/bringup/P-H14-calibration-checklist.md:15–16,58–65,200–207`; `docs/bringup/P-H3-first-low-duty-drive.md:24–28`; `docs/bringup/P-H9-fault-injection.md:125–132`; `src/bench/ResetCause.h:58–61`; `README.md` current-state paragraphs.

H14 calls the production **300 permille** placeholder the bench ceiling (actual **150**), specifies `bench drive <permille>` with signs instead of the actual `bench drive <fwd|rev> <permille> <ms>`, and omits the deliberate arm. H3 still requires measured nFAULT polarity immediately before explaining that the line is not installed. H9 says a power cycle must not clear a latched fault, but all fault latches are RAM state and boot deliberately forgets the run while staying off. The ResetCause comment says watchdog flags persist across power cycles, contradicting the recorded D30 observation that a genuine power cycle clears RSTSR1. Broad “every value is Provisional” wording also ignores the cited 28 ms measured gap and rule-derived final dwell.

**Recommendation:** correct the procedures against actual interfaces/capabilities and differentiate volatile fault history, non-resumption and persistent diagnosis. Preserve dated historical observations rather than rewriting them as current-image evidence. These text contradictions are separate from the higher-severity code defects, not reasons to relax safety gates.

### M16 — Diagnostic timing models one rule-landmark trip rather than the actual two execution legs

**Locations:** `src/VehicleConfig.h:584–597`; `lib/evcore/src/RunAxis.h:224–227`; `lib/evcore/src/MotionProfile.h:522–608`; `src/VehicleRuntime.cpp:940–950,996–999`.
**Applicability:** diagnostic only today (`kRunTimingModelValidated=false`); affects cruise/delay only after that explicit future promotion.

The timing input is rule-geometry path length, excluding the execution plan's extra forward-stop margin on both legs. `travelDurationS(totalDistance, ...)` then charges one acceleration/deceleration pair across the whole out-and-back, not one per leg separated by a stop. It also omits phase-specific speed ceilings and their ramps. S7 correctly prevents this approximation from controlling/refusing today's run; enabling the flag cannot by itself repair the structural mismatch.

**Independent evidence:** synthetic fixture plan: rule distance **7.0 m**, actual execution-leg distance **7.2 m**. At synthetic cruise/accel/decel all 1 in the corresponding units, one-trip arithmetic is **8.0 s**, two separately stopped execution legs are **9.2 s**, before equal reversal reserve (`TIMING_APPROXIMATION`). This is an arithmetic comparison, not a real timing prediction.

**Recommendation:** retain diagnostic-only status; state the omitted effects explicitly, then compare against both execution-leg arithmetic and recorded physical traces before any timing-control enablement. A single empirical correction must not be assumed transferable across the full legal parameter space or different bottle ceilings.

## Verification interpretation and additional review notes

- The **628 native / 119 Python passes are real**, but prove only the assertions actually exercised. No coverage percentage, sanitizer run, exhaustive state-space proof, interrupt concurrency proof or worst-case execution time is claimed. Fake I/O detects commanded writes and byte framing, not electrical timing, motor torque or USB behavior on target.
- All **39 pure-core headers** and behavioral implementation in `src/`, both build scripts and all telemetry implementation modules were reviewed. Test review is explicitly suite/contract-level plus targeted body inspection; this is not a claim that every roughly 51,600 project/test/fixture line received equal scrutiny. Historical logs, generated dependencies and binary PDF content are not substitute current-image tests.
- **Build resource results are static image measurements:** roughly 21% RAM and 28–31% Flash. They do not measure peak stack, ISR latency, hardware PWM properties or loaded-loop margins. Do not infer timing headroom or a speedup from them.
- **Production is currently unarmable as intended.** No demonstrated public-command bypass of the provisional gates was found. Fixture `Measured` values used by probes are explicitly synthetic; they were never written into production or evidence files. Present lockout is a useful safeguard, not a repair of defects that become reachable after promotion.
- **The freeze's image separation is upheld.** Fresh symbol tables and ELF hashes match its recorded artifacts. This does not uphold every safety/protocol claim in the freeze: demonstrated composition failures are sufficient grounds for scoped repairs under its own rule.
- **Older reviews are not executable baselines.** `.agent-work/reviews/deep-audit-report.md` and `S13R.md` were preserved. Old local probe bodies have post-repair assertions/API differences and were not used as current-pass evidence. Fresh probes reused only fake hardware headers. S7's diagnostic-only timing, S8's internal timeline, S10's duration consumer and absent-battery capability are real improvements; old “duration unconsumed” or “armed/log time substituted” findings are not repeated here.
- **Synthetic fixtures mirror shape better than semantics.** They still model reverse remaining as `target − position` (masking M8), positive braking effort, Done Coast and an armed fault, unlike the current runtime tuple semantics. Keep useful malformed-shape fixtures, but add production-generated semantic captures; do not mistake their generator's kinematic arithmetic for a vehicle simulation. This is supporting evidence for M13/M8, not additional physical data.
- **Telemetry has intentional limits:** requested effort is not pin-applied effort; plan/estimator/stop-verifier internals in the in-memory snapshot are not all transmitted. BENCH is not EVS3 and is ignored by the analyzer. Cadence, saturation and stop-evidence experiments must use quantities the interface can actually expose and preserve owner/context (M14), not assume a field is on the wire because it is in the snapshot.
- **Bounded arithmetic still has long-session/internal-input assumptions.** Signed encoder accumulation can overflow at int32 limits; signed-difference time checks assume gaps below half the uint32 span. No representative event run was shown to approach those limits, so these are unmeasured edge/resource risks, not escalated current-run safety findings. Internal malformed enum/forged “Measured” objects are not public serial input pathways. The host compiler/package is not fully pinned; reproducible runtime tests should still record compiler identity.
- **Upload hook behavior is read, not exercised here.** It deliberately continues after touch/DFU detection failure; `Found DFU` detection is not board-identity validation, and its nominal 10 s polling window can be exceeded by a 30 s subprocess timeout. These are development-tool constraints, not powered vehicle control. No serial port/device was opened.
- **Evidence integrity remains unchanged:** all twelve numbered hardware rows stay UNVERIFIED. Known raw-capture line-ending normalization and unreconstructable intermediate historical images remain documented limitations. Rule-table consistency in source/docs was reviewed, but the official PDF and current corrections/clarifications were not independently requalified; that check is still required before competition freeze.

## Reproducing the software checks

From the project root, with the existing PlatformIO/Python environment:

```bash
pio test -e native
pio run -e nano_r4 -e bench -e bench-watchdog -t clean
pio run -e nano_r4 -e bench -e bench-watchdog
python -m unittest discover -s tools/telemetry/tests -t tools/telemetry
```

The `clean` target removes generated output only for the three named firmware environments. Nothing is uploaded. Audit probes live in the ignored local directory `.agent-work/reviews/ultra-deep-2026-10-06/`:

- `core_probe.cpp`: pure-core fixtures and independent lifecycle/encoder/taper/timing counterexamples.
- `integration_probe.cpp`: actual console/runtime/encoder/driver/transport source with fake Arduino I/O; command through `BenchConsole::handleLine`, real pass order, inspect pin writes/emitted bytes.
- `reset_probe.cpp`: actual runtime/reset with labelled fixture scale and private-cache observation; explicitly not a complete powered-run verification.
- `tooling_probe.py`: subprocess calls to `tools/telemetry/analyze.py`, saving inputs, CLI argv/status/stdout/stderr, report artifacts and `tooling/summary.json`. Run with `python .agent-work/reviews/ultra-deep-2026-10-06/tooling_probe.py`.

C++ probes were compiled with the project's managed MinGW `g++`, `-std=gnu++11 -Wall -Wextra -Wpedantic -O2 -static -static-libgcc -static-libstdc++`, includes `lib/evcore/src` and project root. Runtime probes additionally include `.agent-work/reviews/deep-audit/mock` and compile `src/VehicleRuntime.cpp src/EncoderInput.cpp`. Final probe builds emitted no diagnostics; final probe executions exited 0. **Their assertions deliberately reproduce defective behavior. They are not regression tests that safety passed.** The local directory/mocks are not included in the durable report's Git change; the finding descriptions above preserve the scenarios/results if those local artifacts are removed.

## Physical-only limitations

Production watchdog enablement, electrical OFF/brake truth table and transition timing, wiring/trigger levels, encoder reliability and scale, traction, gain/taper calibration, bottle interaction, actual stop/reversal, accuracy and repeatability remain outside this audit. Existing on-target USB/watchdog evidence is historical evidence for its recorded images, not validation of current powered behavior.
