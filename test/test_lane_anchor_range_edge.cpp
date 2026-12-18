// test_lane_anchor_range_edge.cpp — THE UAS ANCHOR RULING (Rodney, 2026-12-17), forward half.
//
// THE RULE, at every tier:
//
//   The child's playhead is at the START of its ROTATION step (the end of the step
//   before) when the PARENT's playhead is at the PARENT'S RANGE EDGE — with direction
//   deciding which side of each boundary is read.
//
// The transport has no rotation, so at level 1 its range edge is its only edge, and the
// voice already satisfies the rule: at voice rotation R the voice reads cell R at t=1.
// Level 2 is the same rule with the voice as parent, and the voice DOES have a rotation,
// so its range edge (where it reads cell 1) separates from its lap edge (t=1).
//
// WHY THE CHILD'S ROTATION AND NOT ITS EDGE: the alternative leaves the child's rotation
// with no role at either level. Rodney: "lane edge, rotation has no role. rotation,
// rotation can be range edge or elsewhere."
//
// WHY RE-DECIDED AND NOT INHERITED: the sync point was moved from EDGE to ROTATION
// alignment (the "ROTATION-ALIGNMENT EXPERIMENT" frameT0 term, `wnow - rho`) to work
// around an off-by-one seen in voice reverse. #537's boundary law removed that off-by-one
// at its source, so the reason no longer holds and the choice was re-made on merit.
//
// RESTART, NOT PHASE-CONTINUITY. The rule constrains one instant per parent lap. A child
// whose period does not divide the parent's is therefore CUT OFF at the anchor and
// re-seated on its rotation — the 3 3 2 tresillo. A phase-continuous reading (carry the
// lane's phase through the anchor) produces different sequences and is NOT the ruling; it
// was written down in error during this session and is recorded here so it is not
// re-derived. Rodney's own hand-written case is the anchor for the correct reading:
//
//     voice rot 3, lane 3, lane rot 0
//     voice:  4 5 6 7 8 1 2 3     (reads cell 1 at t=6)
//     lane:   1 2 3 1 2 1 2 3     (cut at t=5, re-seated at t=6)
//
// TWO GAPS, BOTH PINNED HERE.
//   GAP 1, the ANCHOR MOMENT: the lane hung off the voice's LAP edge (invariant) rather
//     than its RANGE edge (which moves with voice rotation). Visible at any non-zero voice
//     rotation, in either direction.
//   GAP 2, the LANE'S COORDINATE: a lane under a reversed voice walked FORWARD over a
//     coordinate that counted DOWN — and frameT0 is a position wrapped into [0, L), so it
//     jumped by L one step after the anchor. A lane whose length divides L steps over the
//     jump onto the same cell; at 3 or 5 under an 8 it lands wrong either side of it. The
//     fix puts the PARENT's direction in the coordinate and leaves the lane's own knob in
//     its walk, so the two negations cancel for free when both are reversed (§6B).
// They are separable and were found separately: lane 4 / Rev / rot 3 shows gap 1 with gap
// 2 absent, lane 3 / Rev / rot 0 shows gap 2 with gap 1 absent. Both appear below.
//
// EVERY MEASUREMENT IN THIS REPO BEFORE 2026-12-17 USED VOICE ROTATION 0, where the lap
// edge and the range edge coincide. That is why gap 1 survived this long, and why the
// non-zero-rotation rows below are the ones that matter.

#include <cstdio>
#include <vector>
#include <initializer_list>
#include <algorithm>
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

using dotModular::VoiceResolver;
using SE = SequencerEngine;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) { ++g_pass; }
    else    { ++g_fail; std::printf("  FAIL: %s\n", what); }
}

// One voice lap of the melody lane's read cells (1-based). Custom at both tiers so the
// authored window is the one used — Phrase and Follow rewrite it to the transport's.
static std::vector<int> laneRow(int L, int laneLen, int voiceRot, int laneRot, int steps,
                                SE::LaneDir voiceDir = SE::LaneDir::Forward,
                                SE::LaneDir laneDir  = SE::LaneDir::Forward) {
    const int LANE = dotModular::STRAND_MELODY;
    auto slot = VoiceResolver::slot(2);
    SE eng; eng.reset(); eng.numPolyVoices = 4;
    eng.setMacroCycleMode(SE::CycleMode::Custom);
    for (int v = 0; v < 16; ++v) eng.setVoiceCycleMode(v, SE::CycleMode::Custom);
    eng.macroVoiceLor_[SE::LOR_LEN] = L;
    eng.macroVoiceLor_[SE::LOR_OFF] = 0;
    eng.macroVoiceLor_[SE::LOR_ROT] = voiceRot;
    eng.macroVoiceLorDir_ = voiceDir;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_LEN) = laneLen;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_OFF) = 0;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_ROT) = laneRot;
    eng.voiceDirLatch_.seed(slot.v, LANE, laneDir);   // the lane's OWN knob (the parent's is above)
    std::vector<int> o;
    for (int t = 0; t < steps; ++t) {
        eng.advancePlayhead(1, nullptr);
        o.push_back(eng.getStrandIdx(eng.laneTickV_[slot.v][LANE], laneLen, 0, laneRot) + 1);
    }
    return o;
}

static bool eq(const std::vector<int>& got, std::initializer_list<int> want) {
    if (got.size() != want.size()) return false;
    size_t i = 0; for (int w : want) if (got[i++] != w) return false;
    return true;
}
static void dump(const std::vector<int>& v) {
    std::printf("      got      ");
    for (int x : v) std::printf("%3d", x);
    std::printf("\n");
}
#define PIN_DIR(len, vrot, lrot, vdir, ...)                                             \
    do {                                                                                 \
        auto got = laneRow(8, (len), (vrot), (lrot), 8, (vdir), SE::LaneDir::Forward);   \
        const bool ok = eq(got, {__VA_ARGS__});                                           \
        if (!ok) dump(got);                                                              \
        char msg[160];                                                                   \
        std::snprintf(msg, sizeof msg, "%s lane %d / voiceRot %d / laneRot %d",           \
                      (vdir) == SE::LaneDir::Reverse ? "REV" : "FWD",                     \
                      (len), (vrot), (lrot));                                             \
        check(ok, msg);                                                                  \
    } while (0)
#define PIN_REV(len, vrot, lrot, ...) PIN_DIR(len, vrot, lrot, SE::LaneDir::Reverse, __VA_ARGS__)

#define PIN(len, vrot, lrot, ...)                                                        \
    do {                                                                                 \
        auto got = laneRow(8, (len), (vrot), (lrot), 8);                                 \
        const bool ok = eq(got, {__VA_ARGS__});                                           \
        if (!ok) dump(got);                                                              \
        char msg[160];                                                                   \
        std::snprintf(msg, sizeof msg,                                                   \
                      "lane %d / voiceRot %d / laneRot %d", (len), (vrot), (lrot));       \
        check(ok, msg);                                                                  \
    } while (0)

int main() {
    // ── RODNEY'S CASE — the sequence the ruling was stated with. If only one row in this
    // file survives a refactor, it should be this one.
    PIN(3, 3, 0, 1,2,3,1,2,1,2,3);

    // ── VOICE ROTATION 0 — lap edge and range edge coincide, so the ruling changes
    // nothing. These passed before the fix and must keep passing.
    PIN(3, 0, 0, 1,2,3,1,2,3,1,2);     // the 3 3 2 tresillo
    PIN(4, 0, 0, 1,2,3,4,1,2,3,4);     // dividing lane
    PIN(5, 0, 0, 1,2,3,4,5,1,2,3);
    PIN(3, 0, 2, 3,1,2,3,1,2,3,1);     // the lane's own rotation still seats it
    PIN(4, 0, 2, 3,4,1,2,3,4,1,2);
    PIN(5, 0, 2, 3,4,5,1,2,3,4,5);

    // ── GAP 1 — non-zero voice rotation moves the voice's RANGE edge, so the lane's
    // rotation-hit moves with it. Every row here read differently before the fix.
    PIN(3, 1, 0, 2,3,1,2,3,1,2,1);
    PIN(3, 1, 2, 1,2,3,1,2,3,1,3);
    PIN(3, 3, 2, 3,1,2,3,1,3,1,2);
    PIN(4, 1, 0, 2,3,4,1,2,3,4,1);
    PIN(4, 1, 2, 4,1,2,3,4,1,2,3);
    PIN(4, 3, 0, 4,1,2,3,4,1,2,3);     // a DIVIDING lane still moves: gap 1 is not divisibility
    PIN(4, 3, 2, 2,3,4,1,2,3,4,1);
    PIN(5, 1, 0, 2,3,4,5,1,2,3,1);
    PIN(5, 1, 2, 4,5,1,2,3,4,5,3);
    PIN(5, 3, 0, 4,5,1,2,3,1,2,3);
    PIN(5, 3, 2, 1,2,3,4,5,3,4,5);

    // ── GAP 2 — a lane under a REVERSED voice. Its own knob stays Forward, so its net
    // travel is the voice's. Every row here read differently before the coordinate fix.
    PIN_REV(3, 0, 0, 3,2,1,3,2,1,3,2);
    PIN_REV(3, 0, 2, 2,1,3,2,1,3,2,1);
    PIN_REV(3, 1, 0, 2,3,2,1,3,2,1,3);
    PIN_REV(3, 1, 2, 1,2,1,3,2,1,3,2);
    PIN_REV(3, 3, 0, 1,3,2,3,2,1,3,2);
    PIN_REV(3, 3, 2, 3,2,1,2,1,3,2,1);
    PIN_REV(4, 0, 0, 4,3,2,1,4,3,2,1);   // 4 divides 8: gap 2 absent, this one was right before
    PIN_REV(4, 0, 2, 2,1,4,3,2,1,4,3);
    PIN_REV(4, 1, 0, 1,4,3,2,1,4,3,2);
    PIN_REV(4, 1, 2, 3,2,1,4,3,2,1,4);
    PIN_REV(4, 3, 0, 3,2,1,4,3,2,1,4);   // gap 1 alone: dividing lane, non-zero rotation
    PIN_REV(4, 3, 2, 1,4,3,2,1,4,3,2);
    PIN_REV(5, 0, 0, 5,4,3,2,1,5,4,3);
    PIN_REV(5, 0, 2, 2,1,5,4,3,2,1,5);
    PIN_REV(5, 1, 0, 3,5,4,3,2,1,5,4);
    PIN_REV(5, 1, 2, 5,2,1,5,4,3,2,1);
    PIN_REV(5, 3, 0, 5,4,3,5,4,3,2,1);
    PIN_REV(5, 3, 2, 2,1,5,2,1,5,4,3);

    // ── THE BOUNCES, by property rather than by table. Where the lane's PERIOD divides the
    // voice window there is no truncation, so reversing the voice must play the same cells
    // backward — the boundary law's own promise, and a check that does not depend on how
    // the walk is computed. Pendulum and PingPong are covered here rather than assumed to
    // follow the monotone cases: their periods are 2(L-1) and 2L, so they truncate at
    // lengths where Forward and Reverse do not.
    {
        const SE::LaneDir dirs[4] = { SE::LaneDir::Forward, SE::LaneDir::Reverse,
                                      SE::LaneDir::Pendulum, SE::LaneDir::PingPong };
        const char* names[4] = { "Fwd", "Rev", "Pend", "PiPo" };
        int covered = 0;
        for (int len : {2, 3, 4, 5, 8}) {
            for (int i = 0; i < 4; ++i) {
                const int P = SE::walkPeriod(dirs[i], len);
                if (P <= 0 || 8 % P != 0) continue;      // truncated — retrograde cannot hold
                auto f = laneRow(8, len, 0, 0, 8, SE::LaneDir::Forward,  dirs[i]);
                auto r = laneRow(8, len, 0, 0, 8, SE::LaneDir::Reverse, dirs[i]);
                std::vector<int> retro(f.rbegin(), f.rend());
                bool match = (r == retro);
                if (!match) { std::rotate(retro.begin(), retro.begin() + 1, retro.end());
                              match = (r == retro); }
                ++covered;
                char msg[160];
                std::snprintf(msg, sizeof msg,
                              "BOUNCE: lane %d %s (period %d divides 8) — reversing the voice "
                              "plays the lap backward", len, names[i], P);
                check(match, msg);
            }
        }
        check(covered >= 10, "BOUNCE: the property covered at least 10 length/direction pairs");
    }

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
