// test_follow_voice_direction — F1: a FOLLOW voice row must honour its DIRECTION.
//
// THE DEFECT (Rodney, 2026-12-18): "So far I never saw ping pong or pendulum working
// for voice lane." That has TWO independent causes. In Phrase, phraseWindow_ rewrites the
// voice window to the transport's 32 and a bounce over 32 has period 62 or 64, so it cannot
// complete inside one phrase — that one is what the resync multiple (UAS V3) exists for and
// is NOT this suite. In FOLLOW the direction is discarded outright. This suite is Follow.
//
// MEASURED ON master @452e710b BEFORE THE FIX — all four directions identical, both lengths:
//   TL= 8 Follow Fwd/Rev/Pend/PiPo : 1 2 3 4 5 6 7 8 1 2 3 4 5 6 7 8 1
//   TL=16 Follow Fwd/Rev/Pend/PiPo : 1 2 3 .. 16 1
//
// THE CAUSE: voiceFrameTickAt's identity branch (SequencerEngine.cpp:952) returns the driver
// tick with no walkFold and never reads the row's LaneDir at all:
//     if (voiceLorIdentity(v)) { if (framePhaseOut) *framePhaseOut = tNowV - 1; return tNowV; }
//
// WHAT FOLLOW'S DIRECTION MEANS. Follow is resync ∞ (UAS V3 §2): the row has no cycle of its
// own and its L/O/R are inert (SequencerEngine.hpp:1329), so there is no rotation to apply and
// no window of its own — the direction applies over THE TRANSPORT'S window. Reverse is then the
// exact retrograde of the forward lap, which is the boundary law of #537 (reverse enters R-1,
// and with the row's R inert that is the window's last step).
//
// WHAT THIS SUITE DELIBERATELY DOES NOT PIN: the exact lane row under a reversed Follow voice.
// Gap 2 (UAS V3 §5) is live on master — a reversed parent's lane does not enter at R-1 unless
// the lane length divides the window — and PR #540 fixes it. Pinning the row here would pin
// gap 2's wrong answer and then fight #540. Section 3 pins only that the parent's direction
// REACHES the lane, which is true before and after #540.

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

using dotModular::VoiceResolver;
using SE = SequencerEngine;
using D  = SE::LaneDir;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) { ++g_pass; }
    else    { ++g_fail; std::printf("  FAIL: %s\n", what); }
}
static const char* dn(D d) {
    return d == D::Forward ? "Fwd" : d == D::Reverse ? "Rev" : d == D::Pendulum ? "Pend" : "PiPo";
}

// The voice read row for a FOLLOW row over a transport window of TL.
static std::vector<int> followRow(int TL, D vd, int steps) {
    auto slot = VoiceResolver::slot(2);
    SE eng; eng.reset(); eng.numPolyVoices = 4;
    eng.updateWindow((float)TL, 0.f, false, 0.f, 0.f, false);
    eng.setMacroCycleMode(SE::CycleMode::Follow);
    for (int v = 0; v < 16; ++v) eng.setVoiceCycleMode(v, SE::CycleMode::Follow);
    eng.macroVoiceLorDir_ = vd;
    std::vector<int> o;
    for (int t = 0; t < steps; ++t) {
        eng.advancePlayhead(1, nullptr);
        o.push_back(eng.voiceReadPosition(slot) + 1);
    }
    return o;
}

// The melody-lane read row under a FOLLOW voice, the lane carrying its own direction.
static std::vector<int> followLaneRow(int TL, D voiceDir, int laneLen, D laneDir, int steps) {
    const int LANE = dotModular::STRAND_MELODY;
    auto slot = VoiceResolver::slot(2);
    SE eng; eng.reset(); eng.numPolyVoices = 4;
    eng.updateWindow((float)TL, 0.f, false, 0.f, 0.f, false);
    eng.setMacroCycleMode(SE::CycleMode::Follow);
    for (int v = 0; v < 16; ++v) eng.setVoiceCycleMode(v, SE::CycleMode::Follow);
    eng.macroVoiceLorDir_ = voiceDir;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_LEN) = laneLen;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_OFF) = 0;
    eng.polyLORRef(slot, dotModular::LaneId{SE::PL_MELODY}, SE::LOR_ROT) = 0;
    eng.voiceDirLatch_.seed(slot.v, LANE, laneDir);
    std::vector<int> o;
    for (int t = 0; t < steps; ++t) {
        eng.advancePlayhead(1, nullptr);
        o.push_back(eng.getStrandIdx(eng.laneTickV_[slot.v][LANE], laneLen, 0, 0) + 1);
    }
    return o;
}

static void dump(const char* tag, const std::vector<int>& v) {
    std::printf("      %-10s", tag);
    for (int x : v) std::printf("%3d", x);
    std::printf("\n");
}

// The RULED row, built from the walk the ruling names: direction over the transport's
// window, no rotation (Follow's R is inert).
static std::vector<int> ruled(int TL, D vd, int steps) {
    std::vector<int> o;
    for (int t = 1; t <= steps; ++t) {
        const int64_t w = SE::walkFold(vd, (int64_t)t, TL);
        o.push_back((int)(((w % TL) + TL) % TL) + 1);
    }
    return o;
}

int main() {
    char msg[200];
    std::puts("test_follow_voice_direction — F1: a Follow row honours its direction\n");

    // ── 1. THE FOUR DIRECTIONS over the transport's window ──────────────────────
    std::puts("  [1] the four directions, transport windows 8 and 16");
    for (int TL : {8, 16}) {
        for (D vd : {D::Forward, D::Reverse, D::Pendulum, D::PingPong}) {
            const int steps = 2 * SE::walkPeriod(vd, TL) + 1;
            auto got  = followRow(TL, vd, steps);
            auto want = ruled(TL, vd, steps);
            const bool ok = (got == want);
            if (!ok) { dump("got", got); dump("ruled", want); }
            std::snprintf(msg, sizeof msg, "TL=%d Follow %s: read row != the ruled walk", TL, dn(vd));
            check(ok, msg);
        }
    }

    // ── 2. THE FORWARD REGRESSION GUARD ─────────────────────────────────────────
    // Forward must stay exactly what master produced: 1..TL repeating, unchanged by the
    // fix. This is the half of the branch that must NOT move, and it is pinned
    // independently of ruled() so a bug in ruled() cannot hide a forward regression.
    std::puts("  [2] forward is byte-identical to the pre-fix behaviour");
    for (int TL : {8, 16, 32}) {
        auto got = followRow(TL, D::Forward, 2 * TL + 1);
        bool ok = true;
        for (int t = 0; t < (int)got.size(); ++t) ok = ok && (got[t] == (t % TL) + 1);
        if (!ok) dump("got", got);
        std::snprintf(msg, sizeof msg, "TL=%d Follow Fwd: must read 1..%d repeating", TL, TL);
        check(ok, msg);
    }

    // ── 3. THE PARENT'S DIRECTION MULTIPLIES INTO THE LANES ─────────────────────
    // Rodney, 2026-12-18: "Cycle mode prob lanes register direction change at lane end so
    // why cant prob lanes in follow mode do the same? ... And it should multiply with voice
    // and transport." The lanes keep their own free-running congruence (the 2026-11-21
    // polymeter ruling is NOT disturbed — nothing re-seats them); what changes is the
    // DIRECTION they free-run in, which composes through the row's effective clock kV.
    //
    // The multiplication is pinned as a SIGN PRODUCT rather than a row, so this survives
    // gap 2 landing on #540: a forward lane under a reversed parent must DESCEND, and a
    // reversed lane under a reversed parent must ASCEND. Lengths that divide the window are
    // used so the retrograde is exact either side of #540.
    std::puts("  [3] the parent's direction multiplies into the lanes");
    {
        // The FIRST lap is skipped throughout: laneFlipQuant defaults to Phrase, so a
        // direction set before the first advance is not latched until the first wrap, and
        // the opening tick still reads the pre-latch cell. That is the latch working, not a
        // defect, so the steady state is what gets pinned.
        for (int laneLen : {2, 4}) {
            for (D ld : {D::Forward, D::Reverse}) {
                auto row = followLaneRow(8, D::Reverse, laneLen, ld, 6 * laneLen);
                const int want = (ld == D::Reverse) ? +1 : -1;   // two reversals cancel
                bool ok = true;
                for (int t = 3 * laneLen; t < (int)row.size(); ++t) {
                    const int diff = row[t] - row[t - 1];
                    // a lap wrap reads as the complement; everything else must be one step
                    // the expected way
                    const bool step = (diff == want);
                    const bool wrap = (diff == -want * (laneLen - 1));
                    ok = ok && (step || wrap);
                }
                if (!ok) dump("row", row);
                std::snprintf(msg, sizeof msg,
                              "lane %d %s under a Reverse parent should run %s", laneLen, dn(ld),
                              want > 0 ? "ASCENDING (two reversals cancel)" : "DESCENDING");
                check(ok, msg);
            }
        }

        // A PENDULUM LANE IS INVARIANT UNDER PARENT REVERSAL, and that is arithmetic rather
        // than a gap: walkFold(Pendulum, t, L) is an EVEN function of t — the walk is
        // symmetric about its turn — so walking the parent backwards maps the pendulum onto
        // itself. PingPong is NOT even (it repeats its end cell, which shifts the symmetry by
        // one), so it does move. Pinned both ways so neither gets "fixed" by mistake.
        std::puts("      (Pendulum lanes are invariant by symmetry — pinned, not a gap)");
        for (int laneLen : {3, 4}) {
            for (D ld : {D::Forward, D::Reverse, D::Pendulum, D::PingPong}) {
                auto fwdParent = followLaneRow(8, D::Forward, laneLen, ld, 16);
                auto revParent = followLaneRow(8, D::Reverse, laneLen, ld, 16);
                const bool wantSame = (ld == D::Pendulum);
                const bool ok = ((fwdParent == revParent) == wantSame);
                if (!ok) { dump("fwd par", fwdParent); dump("rev par", revParent); }
                std::snprintf(msg, sizeof msg, "lane %d %s under a Reverse parent should %s",
                              laneLen, dn(ld),
                              wantSame ? "be INVARIANT (even walk)" : "MOVE");
                check(ok, msg);
            }
        }
    }

    // ── 4. THE LANE'S OWN DIRECTION STILL WORKS ─────────────────────────────────
    // Measured healthy on master before the fix (lane 4 Rev reads 4 3 2 1, Pendulum and
    // PingPong both bounce). The fix must not disturb it.
    std::puts("  [4] the lane's own direction under a FORWARD Follow parent is untouched");
    {
        struct { D d; std::initializer_list<int> want; } cases[] = {
            { D::Forward,  {1,2,3,4,1,2,3,4} },
            { D::Reverse,  {4,3,2,1,4,3,2,1} },
            { D::Pendulum, {1,2,3,4,3,2,1,2} },
            { D::PingPong, {1,2,3,4,4,3,2,1} },
        };
        for (auto& c : cases) {
            auto got = followLaneRow(8, D::Forward, 4, c.d, 8);
            std::vector<int> want(c.want);
            const bool ok = (got == want);
            if (!ok) { dump("got", got); dump("want", want); }
            std::snprintf(msg, sizeof msg, "lane 4 %s under Follow/Fwd changed", dn(c.d));
            check(ok, msg);
        }
    }

    std::printf("\n  %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
