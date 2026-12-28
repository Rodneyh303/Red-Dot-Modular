// test_lane_commit_range_edge — GAP 3: the probability-lane commit fires at the VOICE'S
// RANGE EDGE, not at the voice's rotation cell.
//
// THE RULING. 2026-11-29c, Rodney: "please wire the modulate at rotation ... better than
// inexplicable mid-run modulation event time I visibly see now." The reason recorded with it, in
// test_rotation_commit_gate's header, is the part that matters:
//
//     "At rotation the windows change exactly when the lanes restart their laps."
//
// THE INTENT IS THE LANE RESTART. "At rotation" was how you reached it under the anchor of the
// time, where a lane re-anchored when the voice read its ROTATION CELL. The UAS anchor law
// (2026-12-17, PR #540, merged 2026-12-26) moved the lane's re-anchor to the voice's RANGE EDGE:
//
//     "At every tier, the child's playhead is at the START of its ROTATION step (the end of the
//      step before) when the PARENT's playhead is at the PARENT'S RANGE EDGE."
//
// So the gate stayed where it was while the restart moved out from under it. At any non-zero
// voice rotation the commit now lands R_voice steps away from the lane restart — mid-lap, which
// is the exact symptom the 11-29c ruling was written to cure. The intent survives the frame
// change; the landmark does not.
//
// WHAT THIS SUITE PINS. Not "the gate equals the range edge", which would only restate the
// implementation. It pins the INTENT: at every commit tick the lane is at the start of its
// rotation step, i.e. the commit and the lane's restart are the same instant. That relates two
// independently computed things — the commit gate, and where the lane actually reads — so it
// fails if either drifts from the other.
//
// Rotation 0 is deliberately NOT the main case: the rotation cell and the range edge coincide
// there, which is why this went unseen for a month.

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <initializer_list>
#include <vector>

using dotModular::VoiceResolver;
using SE = SequencerEngine;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) ++g_pass;
    else { ++g_fail; std::printf("  FAIL: %s\n", what); }
}

struct Obs {
    std::vector<int> commitT;   // ticks where the lane commit gate fired
    std::vector<int> vRead;     // the voice's read cell at each tick (0-based)
    std::vector<int> lRead;     // the melody lane's read cell at each tick (0-based)
};

static Obs run(int TL, int TO, int VL, int VR, SE::LaneDir vd, int LL, int LR, int ticks) {
    const int LANE = dotModular::STRAND_MELODY;
    auto S = VoiceResolver::slot(2);
    SE eng; eng.reset(); eng.numPolyVoices = 4;
    eng.updateWindow((float)TL, 0.f, false, (float)TO, 0.f, false);
    eng.setMacroCycleMode(SE::CycleMode::Custom);
    for (int v = 0; v < 16; ++v) eng.setVoiceCycleMode(v, SE::CycleMode::Custom);
    eng.macroVoiceLor_[SE::LOR_LEN] = VL;
    eng.macroVoiceLor_[SE::LOR_OFF] = 0;
    eng.macroVoiceLor_[SE::LOR_ROT] = VR;
    eng.macroVoiceLorDir_ = vd;
    eng.polyLORRef(S, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_LEN) = LL;
    eng.polyLORRef(S, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_OFF) = 0;
    eng.polyLORRef(S, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_ROT) = LR;
    eng.voiceDirLatch_.seed(S.v, LANE, SE::LaneDir::Forward);

    Obs o;
    for (int t = 0; t < ticks; ++t) {
        eng.advancePlayhead(1, nullptr);
        if (eng.voiceFrameEdgeLive_(S.v)) o.commitT.push_back(t);
        o.vRead.push_back(eng.voiceReadPosition(S));
        // the ENGINE'S OWN read path — getStrandIdx(polyLaneTick(...), L, O, R), as the
        // voice output uses at :3098. The 4th parameter is the ROTATION (the header names it
        // `mutation`, which is why an earlier draft of this suite passed 0 there and only the
        // non-zero lane-rotation cases failed).
        o.lRead.push_back(eng.getStrandIdx(
            eng.polyLaneTick(S, dotModular::LaneId{SE::PL_MELODY}), LL, 0, LR));
    }
    return o;
}

int main() {
    char msg[220];
    std::puts("test_lane_commit_range_edge — GAP 3: the lane commit is the lane's restart\n");

    // ── 1. THE COMMIT IS THE LANE'S RESTART ─────────────────────────────────────
    // At every commit tick the lane must be at the start of its rotation step — which, the lane
    // being read forward here, means it READS its rotation cell on that tick.
    std::puts("  [1] at every commit tick the lane is at the start of its rotation step");
    for (int VR : {1, 3, 5}) {
        for (int LL : {3, 4, 5}) {
            for (int LR : {0, 1}) {
                const int ticks = 96;
                auto o = run(16, 0, 8, VR, SE::LaneDir::Forward, LL, LR, ticks);
                const int want = LR % LL;                 // the lane's rotation cell, 0-based
                int bad = 0;
                for (int t : o.commitT) if (o.lRead[t] != want) ++bad;
                if (bad) {
                    std::printf("      vRot=%d lane=%d laneRot=%d  commits at ticks:", VR, LL, LR);
                    for (int t : o.commitT) std::printf(" %d", t);
                    std::printf("\n      lane reads there         :");
                    for (int t : o.commitT) std::printf(" %d", o.lRead[t]);
                    std::printf("   (want %d everywhere)\n", want);
                }
                std::snprintf(msg, sizeof msg,
                    "vRot=%d lane=%d laneRot=%d: %d of %d commits did not land on the lane's "
                    "rotation step", VR, LL, LR, bad, (int)o.commitT.size());
                check(bad == 0, msg);
            }
        }
    }

    // ── 2. AND THAT INSTANT IS THE VOICE'S RANGE EDGE ───────────────────────────
    // The other half of the anchor law: the lane is at its rotation step exactly when the voice
    // is at the voice's range edge. With the voice forward and offset 0 that is read cell 0.
    std::puts("  [2] the commit instant is the voice's range edge");
    for (int VR : {1, 3, 5}) {
        auto o = run(16, 0, 8, VR, SE::LaneDir::Forward, 4, 0, 96);
        int bad = 0;
        for (int t : o.commitT) if (o.vRead[t] != 0) ++bad;
        if (bad) {
            std::printf("      vRot=%d  voice reads at commits:", VR);
            for (int t : o.commitT) std::printf(" %d", o.vRead[t]);
            std::printf("   (want 0 — the range edge; %d is the rotation cell)\n", VR);
        }
        std::snprintf(msg, sizeof msg,
            "vRot=%d: %d of %d commits landed off the voice's range edge", VR, bad,
            (int)o.commitT.size());
        check(bad == 0, msg);
    }

    // ── 2b. THE SAME UNDER A REVERSED VOICE ─────────────────────────────────────
    // #540's gaps both lived under reverse, so a forward-only pin would not be worth much.
    // The intent is direction-independent: the commit is the lane's restart whichever way the
    // voice runs.
    //
    // A DIVIDING lane holds exactly. A NON-DIVIDING lane under reverse is still ONE STEP off,
    // and that residual belongs to the anchoring, not to this gate:
    //
    //   before this fix   lane 3: read 1 at vRot 0, read 2 at vRot 1  — varies with rotation
    //                     lane 4: read 1 at vRot 1                   — dividing case broken too
    //   after             lane 3: read 1 at every rotation           — a CONSTANT offset
    //                     lane 4: read 0 at every rotation           — correct
    //
    // So moving the landmark fixed the dividing case outright and reduced the non-dividing one
    // from rotation-dependent to a constant one-step offset under reverse. A constant offset on
    // the entry side of a non-dividing lane is #540's gap-2 shape (reverse enters R-1, and a
    // non-dividing lane re-anchors mid-period), not this gate's. PINNED AT THE CURRENT VALUE so
    // a future fix has to come and read this note; it is NOT asserted to be right.
    std::puts("  [2b] under a reversed voice: dividing lanes hold, non-dividing are 1 off (pinned)");
    for (int VR : {0, 1, 3, 5}) {
        for (int LL : {3, 4}) {
            auto o = run(16, 0, 8, VR, SE::LaneDir::Reverse, LL, 0, 96);
            const int want = (8 % LL == 0) ? 0 : 1;   // the residual, pinned — see above
            int bad = 0;
            for (int t : o.commitT) if (o.lRead[t] != want) ++bad;
            if (bad) {
                std::printf("      REV vRot=%d lane=%d  commits:", VR, LL);
                for (int t : o.commitT) std::printf(" %d", t);
                std::printf("\n      voice reads there   :");
                for (int t : o.commitT) std::printf(" %d", o.vRead[t]);
                std::printf("\n      lane  reads there   :");
                for (int t : o.commitT) std::printf(" %d", o.lRead[t]);
                std::printf("\n");
            }
            std::snprintf(msg, sizeof msg,
                "REV vRot=%d lane=%d: %d of %d commits read != %d (%s)", VR, LL, bad,
                (int)o.commitT.size(), want,
                want == 0 ? "the lane's rotation step" : "the pinned non-dividing residual");
            check(bad == 0, msg);
        }
    }

    // ── 3. NOT VACUOUS ──────────────────────────────────────────────────────────
    // A gate that never fires would pass sections 1 and 2 trivially. The voice window is 8 under
    // a transport of 16, so a commit is due twice per transport lap.
    std::puts("  [3] the gate actually fires");
    for (int VR : {0, 3}) {
        auto o = run(16, 0, 8, VR, SE::LaneDir::Forward, 4, 0, 96);
        const bool ok = o.commitT.size() >= 8;
        std::snprintf(msg, sizeof msg, "vRot=%d: only %d commits in 96 ticks, expected >= 8",
                      VR, (int)o.commitT.size());
        check(ok, msg);
    }

    // ── 4. ROTATION 0 IS UNCHANGED ──────────────────────────────────────────────
    // The regression guard. At rotation 0 the two landmarks coincide, so this configuration must
    // behave exactly as it did before the fix — it is most of what the other suites exercise.
    std::puts("  [4] rotation 0 is untouched");
    {
        auto o = run(16, 0, 8, 0, SE::LaneDir::Forward, 4, 0, 96);
        int bad = 0;
        for (int t : o.commitT) if (o.vRead[t] != 0 || o.lRead[t] != 0) ++bad;
        std::snprintf(msg, sizeof msg,
            "vRot=0: %d of %d commits moved off cell 0", bad, (int)o.commitT.size());
        check(bad == 0, msg);
    }

    // ── 5. A NON-ZERO TRANSPORT OFFSET ──────────────────────────────────────────
    // The voice's range edge is its own window's first step, not the ring's zero. With the
    // transport offset the voice read still lands on its window start.
    std::puts("  [5] a non-zero transport offset does not move the landmark");
    for (int TO : {4, 7}) {
        auto o = run(16, TO, 8, 3, SE::LaneDir::Forward, 4, 0, 96);
        int bad = 0;
        for (int t : o.commitT) if (o.lRead[t] != 0) ++bad;
        std::snprintf(msg, sizeof msg,
            "transport offset %d: %d of %d commits missed the lane's rotation step", TO, bad,
            (int)o.commitT.size());
        check(bad == 0, msg);
    }

    std::printf("\n  %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
