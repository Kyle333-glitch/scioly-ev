#include <cstddef>
#include <cstdint>
#include <cstdio>

#include <unity.h>

#include <DistanceTest.h>

// ---------------------------------------------------------------------------
// Durable independent regression coverage for the original distance-test path
// ---------------------------------------------------------------------------
//
// The tables below were generated once, mechanically, by driving the
// distance-test controller as it existed at commit `9bdec87` (the revision
// before the bottle-aware profile). The generator and its pinned worktree live
// under `.agent-work/` and are deliberately not committed; the recipe is in
// `docs/standalone-ev-operation.md` ("Legacy golden-trace regression").
//
// They are the ORIGINAL implementation's observed output, not a second
// configuration of the current controller (`test_distance_bottle_profile`
// already compares the current controller with the optional profile off
// against the current controller with it on, which cannot catch a change in
// shared behavior). Preserving these rows is what makes "disabled profile
// preserves legacy behavior" a check against the actual baseline instead of
// against another instance of the same code.
//
// Each row is:
//   (offset from begin(), raw trigger, encoder ticks,
//    state, motor mode, commanded permille, fault, indicator, flag bits)
// Flag bits: 0x01 encoder reset requested, 0x02 forward started, 0x04 forward
// target reached, 0x08 reverse started, 0x10 reverse target reached,
// 0x20 finished, 0x40 fault latched.
//
// Do not edit a row to make a failing run pass. A mismatch means the non-bottle
// path changed behavior; either restore the behavior or deliberately re-pin the
// baseline and regenerate every table.

void setUp(void) {}
void tearDown(void) {}

namespace {

struct GoldenSample {
    uint32_t tOffsetMs;
    bool trigger;
    int32_t ticks;
    int state;
    int mode;
    uint16_t permille;
    int fault;
    int indicator;
    uint8_t flags;
};

constexpr uint32_t kFlagResetEncoder = 0x01U;
constexpr uint32_t kFlagForwardStarted = 0x02U;
constexpr uint32_t kFlagForwardTargetReached = 0x04U;
constexpr uint32_t kFlagReverseStarted = 0x08U;
constexpr uint32_t kFlagReverseTargetReached = 0x10U;
constexpr uint32_t kFlagFinished = 0x20U;
constexpr uint32_t kFlagFaulted = 0x40U;

// `begin()` timestamp for the rollover table: 256 ms before `millis()` wraps.
constexpr uint32_t kMillisWraparoundBase = 0xFFFFFF00U;

// effort=300 fwd=8000 rev=3000 brake=500 settle=500/3000 progress=1500 drive=30000
static const GoldenSample kLegacyNormalRun300[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 10, 3, 3, 300U, 0, 2, 0x00U},
    {300U, false, 400, 3, 3, 300U, 0, 2, 0x00U},
    {400U, false, 1200, 3, 3, 300U, 0, 2, 0x00U},
    {500U, false, 2200, 3, 3, 300U, 0, 2, 0x00U},
    {600U, false, 3400, 3, 3, 300U, 0, 2, 0x00U},
    {700U, false, 4600, 3, 3, 300U, 0, 2, 0x00U},
    {800U, false, 5800, 3, 3, 300U, 0, 2, 0x00U},
    {900U, false, 7000, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 7999, 3, 3, 300U, 0, 2, 0x00U},
    {1020U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {1200U, false, 8040, 4, 2, 0U, 0, 2, 0x00U},
    {1520U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {1620U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {2020U, false, 8040, 6, 4, 300U, 0, 2, 0x08U},
    {2200U, false, 7600, 6, 4, 300U, 0, 2, 0x00U},
    {2400U, false, 6500, 6, 4, 300U, 0, 2, 0x00U},
    {2600U, false, 5400, 6, 4, 300U, 0, 2, 0x00U},
    {2700U, false, 5051, 6, 4, 300U, 0, 2, 0x00U},
    {2720U, false, 5050, 6, 4, 300U, 0, 2, 0x00U},
    {3220U, false, 5030, 7, 2, 0U, 0, 2, 0x10U},
    {3300U, false, 5030, 7, 2, 0U, 0, 2, 0x00U},
    {3720U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4000U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4200U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4220U, false, 5030, 9, 0, 0U, 0, 3, 0x20U},
    {4300U, true, 5030, 9, 0, 0U, 0, 3, 0x00U},
    {4400U, false, 5030, 9, 0, 0U, 0, 3, 0x00U},
};

// same geometry at the historical 900-permille diagnostic effort
static const GoldenSample kLegacyNormalRun900[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 900U, 0, 2, 0x03U},
    {200U, false, 10, 3, 3, 900U, 0, 2, 0x00U},
    {300U, false, 400, 3, 3, 900U, 0, 2, 0x00U},
    {400U, false, 1200, 3, 3, 900U, 0, 2, 0x00U},
    {500U, false, 2200, 3, 3, 900U, 0, 2, 0x00U},
    {600U, false, 3400, 3, 3, 900U, 0, 2, 0x00U},
    {700U, false, 4600, 3, 3, 900U, 0, 2, 0x00U},
    {800U, false, 5800, 3, 3, 900U, 0, 2, 0x00U},
    {900U, false, 7000, 3, 3, 900U, 0, 2, 0x00U},
    {1000U, false, 7999, 3, 3, 900U, 0, 2, 0x00U},
    {1020U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {1200U, false, 8040, 4, 2, 0U, 0, 2, 0x00U},
    {1520U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {1620U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {2020U, false, 8040, 6, 4, 900U, 0, 2, 0x08U},
    {2200U, false, 7600, 6, 4, 900U, 0, 2, 0x00U},
    {2400U, false, 6500, 6, 4, 900U, 0, 2, 0x00U},
    {2600U, false, 5400, 6, 4, 900U, 0, 2, 0x00U},
    {2700U, false, 5051, 6, 4, 900U, 0, 2, 0x00U},
    {2720U, false, 5050, 6, 4, 900U, 0, 2, 0x00U},
    {3220U, false, 5030, 7, 2, 0U, 0, 2, 0x10U},
    {3300U, false, 5030, 7, 2, 0U, 0, 2, 0x00U},
    {3720U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4000U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4200U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4220U, false, 5030, 9, 0, 0U, 0, 3, 0x20U},
    {4300U, true, 5030, 9, 0, 0U, 0, 3, 0x00U},
    {4400U, false, 5030, 9, 0, 0U, 0, 3, 0x00U},
};

// same run as kLegacyNormalRun300, based 256 ms before the millis() rollover
static const GoldenSample kLegacyMillisWraparound[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 10, 3, 3, 300U, 0, 2, 0x00U},
    {300U, false, 400, 3, 3, 300U, 0, 2, 0x00U},
    {400U, false, 1200, 3, 3, 300U, 0, 2, 0x00U},
    {500U, false, 2200, 3, 3, 300U, 0, 2, 0x00U},
    {600U, false, 3400, 3, 3, 300U, 0, 2, 0x00U},
    {700U, false, 4600, 3, 3, 300U, 0, 2, 0x00U},
    {800U, false, 5800, 3, 3, 300U, 0, 2, 0x00U},
    {900U, false, 7000, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 7999, 3, 3, 300U, 0, 2, 0x00U},
    {1020U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {1200U, false, 8040, 4, 2, 0U, 0, 2, 0x00U},
    {1520U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {1620U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {2020U, false, 8040, 6, 4, 300U, 0, 2, 0x08U},
    {2200U, false, 7600, 6, 4, 300U, 0, 2, 0x00U},
    {2400U, false, 6500, 6, 4, 300U, 0, 2, 0x00U},
    {2600U, false, 5400, 6, 4, 300U, 0, 2, 0x00U},
    {2700U, false, 5051, 6, 4, 300U, 0, 2, 0x00U},
    {2720U, false, 5050, 6, 4, 300U, 0, 2, 0x00U},
    {3220U, false, 5030, 7, 2, 0U, 0, 2, 0x10U},
    {3300U, false, 5030, 7, 2, 0U, 0, 2, 0x00U},
    {3720U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4000U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4200U, false, 5030, 8, 0, 0U, 0, 2, 0x00U},
    {4220U, false, 5030, 9, 0, 0U, 0, 3, 0x20U},
    {4300U, true, 5030, 9, 0, 0U, 0, 3, 0x00U},
    {4400U, false, 5030, 9, 0, 0U, 0, 3, 0x00U},
};

// boot-held trigger, 20 ms bounce ignored, fresh press starts one run
static const GoldenSample kLegacyTriggerQualification[] = {
    {0U, true, 0, 1, 0, 0U, 0, 0, 0x00U},
    {300U, true, 0, 1, 0, 0U, 0, 0, 0x00U},
    {1000U, true, 0, 1, 0, 0U, 0, 0, 0x00U},
    {1200U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {1310U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1400U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1410U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1420U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1500U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1600U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1620U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {1640U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {1660U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {1700U, false, 20, 3, 3, 300U, 0, 2, 0x00U},
    {1800U, false, 100, 3, 3, 300U, 0, 2, 0x00U},
    {1900U, false, 500, 3, 3, 300U, 0, 2, 0x00U},
    {2000U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {2200U, false, 8000, 4, 2, 0U, 0, 2, 0x00U},
    {2800U, false, 8000, 5, 0, 0U, 0, 2, 0x00U},
    {3400U, false, 8000, 6, 4, 300U, 0, 2, 0x08U},
    {3600U, false, 8000, 6, 4, 300U, 0, 2, 0x00U},
};

// forward leg stalls: no_encoder_progress latches after 1500 ms without an edge
static const GoldenSample kLegacyForwardNoProgress[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {500U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {1679U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {1680U, false, 0, 10, 0, 0U, 3, 4, 0x40U},
    {1720U, false, 0, 10, 0, 0U, 3, 4, 0x00U},
};

// forward leg advances but exceeds a 3000 ms hard drive bound
static const GoldenSample kLegacyDriveTimeoutWhileAdvancing[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 0, 3, 3, 300U, 0, 2, 0x00U},
    {500U, false, 3, 3, 3, 300U, 0, 2, 0x00U},
    {600U, false, 4, 3, 3, 300U, 0, 2, 0x00U},
    {700U, false, 5, 3, 3, 300U, 0, 2, 0x00U},
    {800U, false, 6, 3, 3, 300U, 0, 2, 0x00U},
    {900U, false, 7, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 8, 3, 3, 300U, 0, 2, 0x00U},
    {1100U, false, 9, 3, 3, 300U, 0, 2, 0x00U},
    {1200U, false, 10, 3, 3, 300U, 0, 2, 0x00U},
    {1300U, false, 11, 3, 3, 300U, 0, 2, 0x00U},
    {1400U, false, 12, 3, 3, 300U, 0, 2, 0x00U},
    {1500U, false, 13, 3, 3, 300U, 0, 2, 0x00U},
    {1600U, false, 14, 3, 3, 300U, 0, 2, 0x00U},
    {1700U, false, 15, 3, 3, 300U, 0, 2, 0x00U},
    {1800U, false, 16, 3, 3, 300U, 0, 2, 0x00U},
    {1900U, false, 17, 3, 3, 300U, 0, 2, 0x00U},
    {2000U, false, 18, 3, 3, 300U, 0, 2, 0x00U},
    {2100U, false, 19, 3, 3, 300U, 0, 2, 0x00U},
    {2200U, false, 20, 3, 3, 300U, 0, 2, 0x00U},
    {2300U, false, 21, 3, 3, 300U, 0, 2, 0x00U},
    {2400U, false, 22, 3, 3, 300U, 0, 2, 0x00U},
    {2500U, false, 23, 3, 3, 300U, 0, 2, 0x00U},
    {2600U, false, 24, 3, 3, 300U, 0, 2, 0x00U},
    {2700U, false, 25, 3, 3, 300U, 0, 2, 0x00U},
    {2800U, false, 26, 3, 3, 300U, 0, 2, 0x00U},
    {2900U, false, 27, 3, 3, 300U, 0, 2, 0x00U},
    {3000U, false, 28, 3, 3, 300U, 0, 2, 0x00U},
    {3100U, false, 29, 3, 3, 300U, 0, 2, 0x00U},
    {3200U, false, 30, 10, 0, 0U, 2, 4, 0x40U},
};

// reverse leg starts only after the forward settle, then stalls
static const GoldenSample kLegacyReverseNoProgress[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 10, 3, 3, 300U, 0, 2, 0x00U},
    {300U, false, 400, 3, 3, 300U, 0, 2, 0x00U},
    {400U, false, 1200, 3, 3, 300U, 0, 2, 0x00U},
    {500U, false, 2200, 3, 3, 300U, 0, 2, 0x00U},
    {600U, false, 3400, 3, 3, 300U, 0, 2, 0x00U},
    {700U, false, 4600, 3, 3, 300U, 0, 2, 0x00U},
    {800U, false, 5800, 3, 3, 300U, 0, 2, 0x00U},
    {900U, false, 7000, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 7999, 3, 3, 300U, 0, 2, 0x00U},
    {1020U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {1200U, false, 8040, 4, 2, 0U, 0, 2, 0x00U},
    {1520U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {1620U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {2020U, false, 8040, 6, 4, 300U, 0, 2, 0x08U},
    {2200U, false, 7600, 6, 4, 300U, 0, 2, 0x00U},
    {2300U, false, 8040, 6, 4, 300U, 0, 2, 0x00U},
    {3000U, false, 8040, 6, 4, 300U, 0, 2, 0x00U},
    {3699U, false, 8040, 6, 4, 300U, 0, 2, 0x00U},
    {3700U, false, 8040, 10, 0, 0U, 3, 4, 0x40U},
    {3740U, false, 8040, 10, 0, 0U, 3, 4, 0x00U},
};

// forward settle never observes a stable encoder: did_not_settle
static const GoldenSample kLegacySettleNeverStops[] = {
    {0U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {50U, false, 0, 1, 0, 0U, 0, 0, 0x00U},
    {100U, false, 0, 2, 0, 0U, 0, 1, 0x00U},
    {140U, true, 0, 2, 0, 0U, 0, 1, 0x00U},
    {180U, true, 0, 3, 3, 300U, 0, 2, 0x03U},
    {200U, false, 10, 3, 3, 300U, 0, 2, 0x00U},
    {400U, false, 4000, 3, 3, 300U, 0, 2, 0x00U},
    {1000U, false, 7999, 3, 3, 300U, 0, 2, 0x00U},
    {1020U, false, 8000, 4, 2, 0U, 0, 2, 0x04U},
    {1200U, false, 8010, 4, 2, 0U, 0, 2, 0x00U},
    {1520U, false, 8025, 5, 0, 0U, 0, 2, 0x00U},
    {1620U, false, 8026, 5, 0, 0U, 0, 2, 0x00U},
    {1720U, false, 8027, 5, 0, 0U, 0, 2, 0x00U},
    {1820U, false, 8028, 5, 0, 0U, 0, 2, 0x00U},
    {1920U, false, 8029, 5, 0, 0U, 0, 2, 0x00U},
    {2020U, false, 8030, 5, 0, 0U, 0, 2, 0x00U},
    {2120U, false, 8031, 5, 0, 0U, 0, 2, 0x00U},
    {2220U, false, 8032, 5, 0, 0U, 0, 2, 0x00U},
    {2320U, false, 8033, 5, 0, 0U, 0, 2, 0x00U},
    {2420U, false, 8034, 5, 0, 0U, 0, 2, 0x00U},
    {2520U, false, 8035, 5, 0, 0U, 0, 2, 0x00U},
    {2620U, false, 8036, 5, 0, 0U, 0, 2, 0x00U},
    {2720U, false, 8037, 5, 0, 0U, 0, 2, 0x00U},
    {2820U, false, 8038, 5, 0, 0U, 0, 2, 0x00U},
    {2920U, false, 8039, 5, 0, 0U, 0, 2, 0x00U},
    {3020U, false, 8040, 5, 0, 0U, 0, 2, 0x00U},
    {3120U, false, 8041, 5, 0, 0U, 0, 2, 0x00U},
    {3220U, false, 8042, 5, 0, 0U, 0, 2, 0x00U},
    {3320U, false, 8043, 5, 0, 0U, 0, 2, 0x00U},
    {3420U, false, 8044, 5, 0, 0U, 0, 2, 0x00U},
    {3520U, false, 8045, 5, 0, 0U, 0, 2, 0x00U},
    {3620U, false, 8046, 5, 0, 0U, 0, 2, 0x00U},
    {3720U, false, 8047, 5, 0, 0U, 0, 2, 0x00U},
    {3820U, false, 8048, 5, 0, 0U, 0, 2, 0x00U},
    {3920U, false, 8049, 5, 0, 0U, 0, 2, 0x00U},
    {4020U, false, 8050, 5, 0, 0U, 0, 2, 0x00U},
    {4120U, false, 8051, 5, 0, 0U, 0, 2, 0x00U},
    {4220U, false, 8052, 5, 0, 0U, 0, 2, 0x00U},
    {4320U, false, 8053, 5, 0, 0U, 0, 2, 0x00U},
    {4420U, false, 8054, 5, 0, 0U, 0, 2, 0x00U},
    {4520U, false, 8055, 10, 0, 0U, 4, 4, 0x40U},
    {4620U, false, 8056, 10, 0, 0U, 4, 4, 0x00U},
    {4720U, false, 8057, 10, 0, 0U, 4, 4, 0x00U},
};

// zero effort is an invalid configuration and never drives
static const GoldenSample kLegacyInvalidConfig[] = {
    {0U, false, 0, 10, 0, 0U, 1, 4, 0x00U},
    {100U, false, 0, 10, 0, 0U, 1, 4, 0x00U},
    {200U, true, 0, 10, 0, 0U, 1, 4, 0x00U},
    {300U, false, 0, 10, 0, 0U, 1, 4, 0x00U},
};

uint8_t flagBitsOf(const ev::DistanceTestStep& step) {
    return static_cast<uint8_t>((step.resetEncoderThisPass ? kFlagResetEncoder : 0U) |
                                (step.forwardStartedThisPass ? kFlagForwardStarted : 0U) |
                                (step.forwardTargetReachedThisPass ? kFlagForwardTargetReached : 0U) |
                                (step.reverseStartedThisPass ? kFlagReverseStarted : 0U) |
                                (step.reverseTargetReachedThisPass ? kFlagReverseTargetReached : 0U) |
                                (step.finishedThisPass ? kFlagFinished : 0U) |
                                (step.faultedThisPass ? kFlagFaulted : 0U));
}

ev::DistanceTestConfig normalConfig(uint16_t effortPermille) {
    return ev::DistanceTestConfig(effortPermille, 8000, 3000, 500U, 500U, 3000U, 1500U,
                                  30000U, ev::kDefaultStartTriggerConfig);
}

// Replays one golden table through the current controller and compares every
// observable the original controller produced. Returns the last step so a test
// can assert its terminal condition explicitly.
ev::DistanceTestStep assertTraceMatches(const GoldenSample* rows, std::size_t count,
                                        uint32_t baseMs,
                                        const ev::DistanceTestConfig& config) {
    ev::DistanceTestController controller(config);
    controller.begin(baseMs);

    ev::DistanceTestStep step;
    char message[64];
    for (std::size_t i = 0; i < count; ++i) {
        const GoldenSample& row = rows[i];
        step = controller.update(baseMs + row.tOffsetMs, row.trigger, row.ticks);

        std::snprintf(message, sizeof(message), "golden row %u (t+%u ms)",
                      static_cast<unsigned>(i), static_cast<unsigned>(row.tOffsetMs));
        TEST_ASSERT_EQUAL_INT_MESSAGE(row.state, static_cast<int>(step.state), message);
        TEST_ASSERT_EQUAL_INT_MESSAGE(row.mode, static_cast<int>(step.output.mode()), message);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(row.permille,
                                         step.output.magnitudePermille(), message);
        TEST_ASSERT_EQUAL_INT_MESSAGE(row.fault, static_cast<int>(step.fault), message);
        TEST_ASSERT_EQUAL_INT_MESSAGE(row.indicator, static_cast<int>(step.indicator),
                                      message);
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(row.flags, flagBitsOf(step), message);

        // The disabled profile has exactly one forward phase: while the forward
        // leg is driving it reports CONSTANT; every other state reports NONE.
        const ev::DistanceTestForwardPhase expectedPhase =
            step.state == ev::DistanceTestState::FORWARD_DRIVING
                ? ev::DistanceTestForwardPhase::CONSTANT
                : ev::DistanceTestForwardPhase::NONE;
        TEST_ASSERT_EQUAL_INT_MESSAGE(static_cast<int>(expectedPhase),
                                      static_cast<int>(step.forwardPhase), message);
    }
    return step;
}

}  // namespace

// A complete normal run at the current 300-permille shipped effort: boot,
// qualification, one press, forward drive, brake, settle, reverse, brake,
// settle, terminal shutdown, and a post-finish press that must do nothing.
void test_golden_normal_run_at_300_permille_matches_original(void) {
    const ev::DistanceTestStep last =
        assertTraceMatches(kLegacyNormalRun300,
                           sizeof(kLegacyNormalRun300) / sizeof(kLegacyNormalRun300[0]),
                           0U, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(last.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(0U, last.output.magnitudePermille());
}

// The historical 900-permille diagnostic configuration stays covered as a
// synthetic regression case, not as a recommended first physical test setting.
void test_golden_normal_run_at_900_permille_matches_original(void) {
    const ev::DistanceTestStep last =
        assertTraceMatches(kLegacyNormalRun900,
                           sizeof(kLegacyNormalRun900) / sizeof(kLegacyNormalRun900[0]),
                           0U, normalConfig(900U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(last.state));
}

// The same run based 256 ms before the millis() rollover: the press, every
// drive/settle/brake interval and the terminal state must be unchanged.
void test_golden_trace_across_millis_wraparound_matches_original(void) {
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacyMillisWraparound,
        sizeof(kLegacyMillisWraparound) / sizeof(kLegacyMillisWraparound[0]),
        kMillisWraparoundBase, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FINISHED),
                          static_cast<int>(last.state));
}

// Trigger qualification: a trigger held through boot never arms or drives, a
// 20 ms bounce is ignored, and the first fresh press starts exactly one run.
void test_golden_trigger_qualification_matches_original(void) {
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacyTriggerQualification,
        sizeof(kLegacyTriggerQualification) / sizeof(kLegacyTriggerQualification[0]),
        0U, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::REVERSE_DRIVING),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::DriveReverse),
                          static_cast<int>(last.output.mode()));
    TEST_ASSERT_EQUAL_UINT16(300U, last.output.magnitudePermille());
}

// A stalled forward leg faults and de-energizes instead of driving on.
void test_golden_forward_no_progress_matches_original(void) {
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacyForwardNoProgress,
        sizeof(kLegacyForwardNoProgress) / sizeof(kLegacyForwardNoProgress[0]),
        0U, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(last.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(last.output.mode()));
}

// The hard per-leg drive bound fires even while the encoder keeps advancing.
void test_golden_drive_timeout_while_advancing_matches_original(void) {
    const ev::DistanceTestConfig shortTimeout(300U, 8000, 3000, 500U, 500U, 3000U,
                                              1500U, 3000U,
                                              ev::kDefaultStartTriggerConfig);
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacyDriveTimeoutWhileAdvancing,
        sizeof(kLegacyDriveTimeoutWhileAdvancing) /
            sizeof(kLegacyDriveTimeoutWhileAdvancing[0]),
        0U, shortTimeout);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DriveTimeout),
                          static_cast<int>(last.fault));
}

// The reverse leg is entered only after the forward brake and a stable settle,
// and a stalled reverse leg faults with the motor disabled.
void test_golden_reverse_no_progress_matches_original(void) {
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacyReverseNoProgress,
        sizeof(kLegacyReverseNoProgress) / sizeof(kLegacyReverseNoProgress[0]),
        0U, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::NoEncoderProgress),
                          static_cast<int>(last.fault));
}

// A settle that never observes a stable encoder faults rather than reversing.
void test_golden_settle_never_stops_matches_original(void) {
    const ev::DistanceTestStep last = assertTraceMatches(
        kLegacySettleNeverStops,
        sizeof(kLegacySettleNeverStops) / sizeof(kLegacySettleNeverStops[0]),
        0U, normalConfig(300U));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::DidNotSettle),
                          static_cast<int>(last.fault));
}

// An invalid configuration never drives: invalid_config with the motor off.
void test_golden_invalid_config_matches_original(void) {
    const ev::DistanceTestConfig invalid(0U, 8000, 3000, 500U, 500U, 3000U, 1500U,
                                         30000U, ev::kDefaultStartTriggerConfig);
    const ev::DistanceTestStep last =
        assertTraceMatches(kLegacyInvalidConfig,
                           sizeof(kLegacyInvalidConfig) / sizeof(kLegacyInvalidConfig[0]),
                           0U, invalid);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestState::FAULT),
                          static_cast<int>(last.state));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::DistanceTestFault::InvalidConfig),
                          static_cast<int>(last.fault));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ev::MotorMode::Disabled),
                          static_cast<int>(last.output.mode()));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_golden_normal_run_at_300_permille_matches_original);
    RUN_TEST(test_golden_normal_run_at_900_permille_matches_original);
    RUN_TEST(test_golden_trace_across_millis_wraparound_matches_original);
    RUN_TEST(test_golden_trigger_qualification_matches_original);
    RUN_TEST(test_golden_forward_no_progress_matches_original);
    RUN_TEST(test_golden_drive_timeout_while_advancing_matches_original);
    RUN_TEST(test_golden_reverse_no_progress_matches_original);
    RUN_TEST(test_golden_settle_never_stops_matches_original);
    RUN_TEST(test_golden_invalid_config_matches_original);
    return UNITY_END();
}
