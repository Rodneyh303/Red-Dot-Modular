// test_arming_gate_scan — the ONE arming-gate edge detector.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).
//
// WHY THIS CORE EXISTS. A gate that ARMS something (direction cycle, delegation flip, dice
// action, reverse) does not land where it is detected: the value goes into a LatchedControl and
// commits at a musical boundary, Phrase by default. So what matters is that every family sees its
// edge at the SAME point relative to the advance -- four families used to detect four different
// ways, and a gate arriving on the sample a phrase wrapped got a different answer depending only
// on which jack it was patched to.
//
// WHAT IS PINNED HERE is the detection half, which is pure: rising-edge counting per polyphony
// channel, wrap-safe consumption, the 1-channel broadcast convention, and the disconnect rule.
// The counting (rather than a sticky bool) is the part that lets the scan run slower than the
// consumer without losing an edge -- at control rate with a frame-rate consumer, two rises
// between consumptions is an ordinary case, not a corner.
#include <cstdio>
#include <cstdint>
#include <vector>

#include "dsp/ArmingGateScan.hpp"

static int failures = 0;
static int checks   = 0;

static void checkEq(int got, int want, const char* what) {
    ++checks;
    if (got != want) { ++failures; std::printf("  FAIL: %s (got %d, want %d)\n", what, got, want); }
}

int main() {
    using redDot::ArmingJack;
    using redDot::scanArmingJack;
    using redDot::takeArmingEdges;
    using redDot::armingSourceChannel;

    // ── A. a rise is one edge, and a HELD gate is still one ──────────────────────────────────
    {
        ArmingJack j;
        float v[1] = {0.f};
        checkEq(scanArmingJack(j, 1, v), 0, "A1: low is no edge");
        v[0] = 5.f;
        checkEq(scanArmingJack(j, 1, v), 1, "A2: the rise is one edge");
        checkEq(scanArmingJack(j, 1, v), 0, "A3: still high is NOT another edge");
        checkEq(scanArmingJack(j, 1, v), 0, "A4: and not on the third look either");
        v[0] = 0.f;
        checkEq(scanArmingJack(j, 1, v), 0, "A5: the fall is not an edge");
        v[0] = 5.f;
        checkEq(scanArmingJack(j, 1, v), 1, "A6: the next rise counts again");
        checkEq((int)j.edges[0], 2, "A7: two rises, two counted");
    }

    // ── B. SCHMITT thresholds: rise above 1V, re-arm only below 0.1V ─────────────────────────
    // G4 and the Raffles gates were already called with exactly this pair via dsp::SchmittTrigger;
    // Macro's dir-mod and East's dir/deleg used a bare `> 1.f`, so a gate sitting near 1V
    // chattered on two panels and not the other two. One detector, one answer.
    {
        ArmingJack j;
        float v[1] = {0.9f};
        checkEq(scanArmingJack(j, 1, v), 0, "B1: 0.9V is below the 1V rise threshold");
        v[0] = 1.f;
        checkEq(scanArmingJack(j, 1, v), 0, "B2: exactly 1V is not above it");
        v[0] = 1.01f;
        checkEq(scanArmingJack(j, 1, v), 1, "B3: just above 1V rises");
        // the hysteresis itself: falling into the dead band must NOT re-arm
        v[0] = 0.5f;
        checkEq(scanArmingJack(j, 1, v), 0, "B4: falling to 0.5V is not an edge");
        v[0] = 5.f;
        checkEq(scanArmingJack(j, 1, v), 0, "B5: and rising again from 0.5V does NOT re-rise");
        v[0] = 0.05f;
        checkEq(scanArmingJack(j, 1, v), 0, "B6: falling below 0.1V re-arms, silently");
        v[0] = 5.f;
        checkEq(scanArmingJack(j, 1, v), 1, "B7: now it rises again");
        checkEq((int)j.edges[0], 2, "B8: two edges total, not three");
    }

    // ── C. channels are independent events ───────────────────────────────────────────────────
    // A direction cycle on voice 7 is not a direction cycle on voice 3.
    {
        ArmingJack j;
        float v[4] = {0.f, 0.f, 0.f, 0.f};
        scanArmingJack(j, 4, v);
        v[2] = 5.f;
        checkEq(scanArmingJack(j, 4, v), 1, "C1: one channel rising is one edge");
        checkEq((int)j.edges[2], 1, "C2: counted on ITS channel");
        checkEq((int)j.edges[0], 0, "C3: not on channel 0");
        checkEq((int)j.edges[3], 0, "C4: not on channel 3");
        v[0] = 5.f; v[3] = 5.f;
        checkEq(scanArmingJack(j, 4, v), 2, "C5: two channels rising at once is two edges");
    }

    // ── D. UNSIGNED CONSUMPTION, including the wrap ──────────────────────────────────────────
    // The counter is uint8_t. The consumer's diff must be right across 255->0, or a patch left
    // running long enough would lose or repeat a cycle at the wrap.
    {
        ArmingJack j;
        uint8_t seen = 0;
        float v[1] = {0.f};
        for (int i = 0; i < 3; ++i) { v[0] = 5.f; scanArmingJack(j, 1, v); v[0] = 0.f; scanArmingJack(j, 1, v); }
        checkEq(takeArmingEdges(j, seen, 0), 3, "D1: three edges taken at once");
        checkEq(takeArmingEdges(j, seen, 0), 0, "D2: taking again yields nothing");
        // drive it right up to the wrap
        j.edges[0] = 254; seen = 254;
        v[0] = 5.f; scanArmingJack(j, 1, v);           // 255
        v[0] = 0.f; scanArmingJack(j, 1, v);
        v[0] = 5.f; scanArmingJack(j, 1, v);           // 0, wrapped
        checkEq((int)j.edges[0], 0, "D3: the counter wrapped to 0 as designed");
        checkEq(takeArmingEdges(j, seen, 0), 2, "D4: the unsigned diff reads 2 ACROSS the wrap");
        checkEq((int)seen, 0, "D5: seen advanced to the wrapped value");
    }

    // ── E. the 1-channel BROADCAST convention ────────────────────────────────────────────────
    // A mono cable means "apply this everywhere", which is the VCV poly norm -- not "apply it to
    // channel 0", which is all channel 0 would mean under a channel==voice reading.
    {
        ArmingJack mono;
        float v[1] = {5.f};
        scanArmingJack(mono, 1, v);
        checkEq(mono.chans, 1, "E1: mono cable records one channel");
        checkEq(armingSourceChannel(mono, 0),  0, "E2: broadcast -> channel 0 reads counter 0");
        checkEq(armingSourceChannel(mono, 7),  0, "E3: broadcast -> channel 7 ALSO reads counter 0");
        checkEq(armingSourceChannel(mono, 15), 0, "E4: broadcast -> channel 15 too");

        ArmingJack poly;
        float pv[8] = {5.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        scanArmingJack(poly, 8, pv);
        checkEq(armingSourceChannel(poly, 0), 0, "E5: poly -> per channel");
        checkEq(armingSourceChannel(poly, 7), 7, "E6: poly -> channel 7 reads counter 7");
    }

    // ── F. DISCONNECT clears the level ───────────────────────────────────────────────────────
    // Unpatch while high, repatch high: that must read as a fresh rise. Leaving prev[] high would
    // make the jack look stuck until something drove it low.
    {
        ArmingJack j;
        float v[1] = {5.f};
        checkEq(scanArmingJack(j, 1, v), 1, "F1: patched high rises");
        checkEq(scanArmingJack(j, 0, nullptr), 0, "F2: unpatching is not an edge");
        checkEq(j.chans, 0, "F3: and the channel count drops to 0");
        checkEq(scanArmingJack(j, 1, v), 1, "F4: repatched high is a FRESH rise");
    }

    // ── G. shrinking the channel count forgets the dropped channels ──────────────────────────
    {
        ArmingJack j;
        float v[4] = {5.f, 5.f, 5.f, 5.f};
        checkEq(scanArmingJack(j, 4, v), 4, "G1: four channels rise");
        checkEq(scanArmingJack(j, 2, v), 0, "G2: narrowing to 2 is no edge");
        checkEq(scanArmingJack(j, 4, v), 2, "G3: widening back re-rises the two that were dropped");
    }

    // ── H. out-of-range reads are inert, not undefined ───────────────────────────────────────
    {
        ArmingJack j;
        uint8_t seen = 0;
        checkEq(takeArmingEdges(j, seen, -1), 0, "H1: negative channel yields nothing");
        checkEq(takeArmingEdges(j, seen, 16), 0, "H2: channel 16 is past the end");
        checkEq(takeArmingEdges(j, seen, 99), 0, "H3: and so is 99");
    }

    // ── I. a null voltage pointer is an unpatched jack ───────────────────────────────────────
    {
        ArmingJack j;
        float v[1] = {5.f};
        scanArmingJack(j, 1, v);
        checkEq(scanArmingJack(j, 4, nullptr), 0, "I1: null volts counts nothing");
        checkEq(j.chans, 0, "I2: and reads as unpatched whatever the channel count says");
    }

    if (failures == 0) {
        std::printf("test_arming_gate_scan: %d checks passed / 0 failed\n", checks);
        return 0;
    }
    std::printf("test_arming_gate_scan: %d checks, %d failed\n", checks, failures);
    return 1;
}
