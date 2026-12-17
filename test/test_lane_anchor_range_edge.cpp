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
// SCOPE — FORWARD ONLY. This file pins GAP 1, the anchor moment. GAP 2 — a reversed lane
// entering the far side of its OWN rotation boundary, #537's law carried to the lane tier
// — is a separate term at a separate site and is NOT fixed here. Measured after this
// change: all 18 forward configurations match the ruling, 12 of 18 reverse ones still do
// not. Reverse belongs to gap 2's test, so that neither fix can hide behind the other.
//
// EVERY MEASUREMENT IN THIS REPO BEFORE 2026-12-17 USED VOICE ROTATION 0, where the lap
// edge and the range edge coincide. That is why gap 1 survived this long, and why the
// non-zero-rotation rows below are the ones that matter.

#include <cstdio>
#include <vector>
#include <initializer_list>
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
static std::vector<int> laneRow(int L, int laneLen, int voiceRot, int laneRot, int steps) {
    const int LANE = dotModular::STRAND_MELODY;
    auto slot = VoiceResolver::slot(2);
    SE eng; eng.reset(); eng.numPolyVoices = 4;
    eng.setMacroCycleMode(SE::CycleMode::Custom);
    for (int v = 0; v < 16; ++v) eng.setVoiceCycleMode(v, SE::CycleMode::Custom);
    eng.macroVoiceLor_[SE::LOR_LEN] = L;
    eng.macroVoiceLor_[SE::LOR_OFF] = 0;
    eng.macroVoiceLor_[SE::LOR_ROT] = voiceRot;
    eng.macroVoiceLorDir_ = SE::LaneDir::Forward;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_LEN) = laneLen;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_OFF) = 0;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_ROT) = laneRot;
    eng.voiceDirLatch_.seed(slot.v, LANE, SE::LaneDir::Forward);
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

    std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
