// test_reverse_boundary_anchor — the BOUNDARY LAW for rotation (Rodney, 2026-12-16)
//
// Compile: see test/run_all.sh (the registry is the source of truth)
//
// THE LAW, in Rodney's words, replacing the cell-based UAS statement:
//
//   "Start of R or end of R-1 is the voice playhead when the global playhead is at the
//    start of its first step, any direction."
//
// R names a BOUNDARY, not a cell. At the global's first step every row sits on that same
// boundary and takes the side it is travelling toward: forward, pendulum and pingpong enter
// R; reverse enters R-1. The old statement ("R is the CELL the voice is at ... any
// direction") forced reverse onto R as well, which cost a step of the retrograde:
// CC_PROMPT_REVERSE_ANCHOR_OFFBYONE.md added WalkRev::anchorBias() = 1 to buy it.
//
// WHAT THAT BOUGHT AND WHAT IT COST. With the bias, a reverse row read 0,7,6,5,4,3,2,1 at
// L=8 R=0 — which is not the retrograde of 0,1,2,3,4,5,6,7. It is the retrograde ROTATED BY
// ONE. So flipping a row to reverse did not play back what it played forward; it played that
// shifted a cell. The boundary law restores the retrograde, and it does so by REMOVING the
// bias rather than adding anything: WalkFwd, WalkPend and WalkPP were always 0, so the law is
// satisfied by all four being 0 and anchorBias becomes a no-op.
//
// WHAT THIS TEST DOES NOT ASSERT, and why. The off-by-one prompt's regression row was "the
// per-step sign cue is identical to pre-fix at EVERY step". That invariant cannot hold here
// and asking for it was my error: shifting the walk phase by one rotates the cue sequence
// with it, so the cue at step k becomes what step k+1 showed. Measured against the pre-change
// fixture, 12 of 36 cue rows move, all of them reverse rows, and the movement is the rotation
// — not a broken cue. The reads are the unambiguous surface, so the assertions below are on
// reads.
//
// SEPARATE OBSERVATION, not fixed here: macroLaneDisplay's sign cue for a REVERSE lane reads
// +1 at most steps both before and after this change (fixture rows "cues"). That looks wrong
// on its own account and is independent of the anchor — see DIRECTION_COMPOSITION_AUDIT.md.

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "ui/SandsRangeGestureCore.hpp"
#include <cstdio>
#include <vector>

using redDot::SandsRangeGestureCore;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", m); ++g_fail; } } while (0)

using SE = SequencerEngine;
using D  = SE::LaneDir;
static constexpr int RING = 32;

struct Cfg { int lenG, offG, L, O, R; };
static const Cfg kCfgs[] = {
    {8, 4, 8, 0, 3},     // Rodney's config from the off-by-one prompt
    {8, 4, 7, 1, 4},     // voice shorter than the global window
    {16, 0, 7, 2, 4},    // full-ring global, non-dividing voice
    {12, 5, 5, 2, 3},    // odd global window + voice
    {16, 0, 12, 0, 0},   // the lane-12 case Rodney asked about
    {8, 0, 8, 0, 0},     // the plain case
};

// One lap of macroFrameRead for a row in direction `d`, transport running `transportDir`.
static std::vector<int> lap(const Cfg& c, D d, int transportDir, int steps) {
    SE eng; eng.reset();
    eng.updateWindow((float)c.lenG, 0.f, false, (float)c.offG, 0.f, false);
    eng.numPolyVoices = 4;
    eng.maskMacroKind_ = SE::MASK_CYCLE;
    eng.macroVoiceLor_[SE::LOR_LEN] = c.L;
    eng.macroVoiceLor_[SE::LOR_OFF] = c.O;
    eng.macroVoiceLor_[SE::LOR_ROT] = c.R;
    eng.macroVoiceLorDir_ = d;
    std::vector<int> out;
    for (int t = 0; t < steps; ++t) { eng.advancePlayhead(transportDir, nullptr); out.push_back(eng.macroFrameRead()); }
    return out;
}

int main() {
    std::printf("== test_reverse_boundary_anchor ==\n");
    char msg[220];

    // ── 1. RETROGRADE. A reverse row's lap is the forward lap played backwards. ──────────
    // This is the whole point of the boundary law and the assertion that moves: before the
    // change every one of these configs failed, because reverse was the retrograde rotated
    // by one.
    std::printf("gate 1: reverse is the exact retrograde of forward\n");
    for (const Cfg& c : kCfgs) {
        const std::vector<int> f = lap(c, D::Forward, +1, c.L);
        const std::vector<int> r = lap(c, D::Reverse, +1, c.L);
        bool ok = (f.size() == r.size());
        for (size_t i = 0; ok && i < f.size(); ++i) ok = (r[i] == f[f.size() - 1 - i]);
        std::snprintf(msg, sizeof msg,
                      "lenG=%d offG=%d L=%d O=%d R=%d: reverse lap is not the retrograde of forward (fwd[0]=%d rev[0]=%d, want rev[0]==fwd[%d]=%d)",
                      c.lenG, c.offG, c.L, c.O, c.R, f.empty() ? -1 : f[0], r.empty() ? -1 : r[0],
                      (int)f.size() - 1, f.empty() ? -1 : f[f.size() - 1]);
        CHECK(ok, msg);
    }

    // ── 2. THE BOUNDARY, stated directly. ───────────────────────────────────────────────
    // Forward enters R at the global's first step; reverse enters the cell on the other side
    // of that same boundary, which is the forward lap's LAST cell. Equivalent to gate 1 for a
    // full lap, but this is the law as written, so it is worth failing by its own name.
    std::printf("gate 2: at the global's first step, forward enters R and reverse enters R-1\n");
    for (const Cfg& c : kCfgs) {
        const int rot = SandsRangeGestureCore::wrapMod(c.O + (c.R % c.L), RING);
        const std::vector<int> f = lap(c, D::Forward, +1, c.L);
        const std::vector<int> r = lap(c, D::Reverse, +1, 1);
        std::snprintf(msg, sizeof msg, "lenG=%d offG=%d L=%d O=%d R=%d: forward's first step is not R (got %d, want %d)",
                      c.lenG, c.offG, c.L, c.O, c.R, f.empty() ? -1 : f[0], rot);
        CHECK(!f.empty() && f[0] == rot, msg);
        std::snprintf(msg, sizeof msg, "lenG=%d offG=%d L=%d O=%d R=%d: reverse's first step is not the other side of R's boundary (got %d, want %d)",
                      c.lenG, c.offG, c.L, c.O, c.R, r.empty() ? -1 : r[0], f.empty() ? -1 : f[f.size() - 1]);
        CHECK(!r.empty() && !f.empty() && r[0] == f[f.size() - 1], msg);
    }

    // ── 3. THE BOUNCES DO NOT MOVE. ─────────────────────────────────────────────────────
    // WalkPend and WalkPP already carried anchorBias 0, so removing reverse's must leave them
    // byte-identical. Pinned against the pre-change fixture: both read the forward lap on the
    // way out, so forward's lap is the reference and needs no separate golden.
    std::printf("gate 3: pendulum and pingpong still enter at R, unchanged\n");
    for (const Cfg& c : kCfgs) {
        const std::vector<int> f = lap(c, D::Forward, +1, c.L);
        for (D d : {D::Pendulum, D::PingPong}) {
            const std::vector<int> b = lap(c, d, +1, c.L);
            bool ok = (b.size() == f.size());
            for (size_t i = 0; ok && i < f.size(); ++i) ok = (b[i] == f[i]);
            std::snprintf(msg, sizeof msg, "lenG=%d offG=%d L=%d O=%d R=%d: %s's outward lap diverged from forward's",
                          c.lenG, c.offG, c.L, c.O, c.R, d == D::Pendulum ? "pendulum" : "pingpong");
            CHECK(ok, msg);
        }
    }

    // ── 4. THE TRANSPORT'S REVERSE IS A DIFFERENT AXIS AND DOES NOT MOVE. ───────────────
    // Measured, not assumed: before the change a forward row under a reversed transport read
    // 0,7,6,5,4,3,2,1 at L=8 R=0, and it reads the same after. The transport reverses by
    // walking the TICK SEQUENCE backward (advancePlayhead(-1)), not by a walkFold, so
    // anchorBias never reaches it. I told Rodney the opposite before measuring; this gate is
    // here so the claim is checked rather than repeated.
    std::printf("gate 4: a reversed transport under a forward row still starts at R\n");
    for (const Cfg& c : kCfgs) {
        const int rot = SandsRangeGestureCore::wrapMod(c.O + (c.R % c.L), RING);
        const std::vector<int> t = lap(c, D::Forward, -1, 1);
        std::snprintf(msg, sizeof msg, "lenG=%d offG=%d L=%d O=%d R=%d: reversed transport's first step moved (got %d, want %d)",
                      c.lenG, c.offG, c.L, c.O, c.R, t.empty() ? -1 : t[0], rot);
        CHECK(!t.empty() && t[0] == rot, msg);
    }

    // ── 5. EVERY DIRECTION STAYS INSIDE ITS WINDOW. ─────────────────────────────────────
    // A phase shift that walked a row out of its own window would satisfy gate 1 and still be
    // wrong, so this holds the reads to [O, O+L) the way test_reverse_rotation_anchor does.
    std::printf("gate 5: no direction reads outside the window\n");
    for (const Cfg& c : kCfgs) {
        for (D d : {D::Forward, D::Reverse, D::Pendulum, D::PingPong}) {
            const std::vector<int> v = lap(c, d, +1, 3 * c.lenG);
            for (int r : v) {
                if (r < 0) continue;
                std::snprintf(msg, sizeof msg, "lenG=%d offG=%d L=%d O=%d R=%d dir=%d: read %d left the window",
                              c.lenG, c.offG, c.L, c.O, c.R, (int)d, r);
                CHECK(SandsRangeGestureCore::windowContains(c.O, c.L, r, RING), msg);
            }
        }
    }

    if (g_fail) { std::printf("FAILED: %d check(s)\n", g_fail); return 1; }
    std::printf("all checks passed\n");
    return 0;
}
