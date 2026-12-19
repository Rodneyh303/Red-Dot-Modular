// test_netsteps_model — the NET-STEPS model (Rodney 2026-11-25) reproduces the engine's CYCLE
// read with a SINGLE signed counter. The full read law, verified below:
//
//     read = O + ((netSteps + R + advanceOffset) mod L)
//
//   - netSteps : +1 per forward step, -1 per back, 0 per hold; first motion enters (netSteps==0);
//                reset re-initialises it; it NEVER re-parks / re-arms on a window change.
//   - R, advanceOffset : window-relative PHASE — added INSIDE mod L (rotation; per-voice phase).
//   - O (voice LOR offset) : window PLACEMENT — added OUTSIDE mod L.
//   - the GLOBAL transport offset is NOT in the read value — it places the played COLUMN only.
//
// The claim, pinned against the live engine: the counter equals the engine read for forward, a
// mid-phrase FLIP (retrace), HOLDs, rotation, static voice/global offset, and per-voice
// advanceOffset. It diverges ONLY on a re-anchor: a reverse that begins right after a window
// change, and (same family) a mid-run OFFSET change. Those are the deliberate C3 cases.
// Compile: see test/run_all.sh.
#include <cstdio>
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
using dotModular::VoiceResolver; using LaneId = dotModular::LaneId;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)
static const int kLanes[7] = { SequencerEngine::PL_MELODY, SequencerEngine::PL_OCTAVE, SequencerEngine::PL_QMIX,
    SequencerEngine::PL_REST, SequencerEngine::PL_ACCENT, SequencerEngine::PL_VARIATION, SequencerEngine::PL_LEGATO };

static SequencerEngine eng;
static dotModular::VoiceSlot V = VoiceResolver::slot(1);
static int L = 8, O = 0, R = 2, AOFF = 0, GOFF = 0;

static void setup() {
    eng.reset(); eng.numPolyVoices = 1;
    for (int i=0;i<16;i++){ eng.pe.melodyRandom[i]=.3f; eng.pe.octaveRandom[i]=.4f; eng.pe.qmixRandom[i]=.5f;
        eng.pe.rhythmRandom[i]=.6f; eng.pe.accentRandom[i]=.2f; eng.pe.variationRandom[i]=.7f; eng.pe.legatoRandom[i]=.1f; }
    for (int l=0;l<7;l++) for (int i=0;i<16;i++) eng.pe.polyRandom(V, LaneId{kLanes[l]})[i]=.5f;
    eng.setVoiceLorLocalEast(V, true);
    eng.voiceLorDir_[V.v] = SequencerEngine::LaneDir::Forward;
    L=8; O=0; R=2; AOFF=0; GOFF=0;
}
static void win() { eng.voiceLorRef(V,SequencerEngine::LOR_LEN)=L; eng.voiceLorRef(V,SequencerEngine::LOR_OFF)=O;
    eng.voiceLorRef(V,SequencerEngine::LOR_ROT)=R; eng.updateWindow((float)L,0.f,false,(float)GOFF,0.f,false);
    eng.advanceOffset_[V.v]=AOFF; }

static int model() { long long n = eng.pos_.netSteps(); long long w = (((n + R + AOFF) % L) + L) % L; return (int)((O + (int)w) % 16); }
static int step(int motion) { eng.advancePlayhead(motion, nullptr); return eng.voiceRead_[V.v]; }

int main() {
    std::printf("test_netsteps_model: read == O + ((netSteps + R + advanceOffset) mod L)\n");
    char m[160];

    // T1: direction + hold at a FIXED window — forward, a mid-phrase FLIP (retrace), HOLDs, forward.
    { setup(); win(); int bad=0,c=0; auto t=[&](int mo){ if (step(mo)!=model()) ++bad; ++c; };
      for(int i=0;i<6;i++) t(+1); for(int i=0;i<4;i++) t(-1); t(0); t(0); for(int i=0;i<2;i++) t(+1);
      std::snprintf(m,sizeof m,"T1 forward/flip/hold (fixed window): %d/%d differ (expect 0)",bad,c); CHECK(bad==0,m); }

    // T2: cold reverse from transport zero (aligns at R, steps back).
    { setup(); win(); int bad=0; for(int i=0;i<8;i++) if (step(-1)!=model()) ++bad;
      std::snprintf(m,sizeof m,"T2 cold reverse from zero: %d/8 differ (expect 0)",bad); CHECK(bad==0,m); }

    // T3: THE divergence — reverse right after a REAL window change (engine re-parks; model stays drift-free).
    { setup(); L=4; win(); for(int i=0;i<6;i++) step(+1); L=8; win();
      int diverged=0; long long prevN=eng.pos_.netSteps(); bool first=true;
      for(int i=0;i<4;i++){ int e=step(-1); long long n=eng.pos_.netSteps();
        if(!first && n!=prevN-1){ std::printf("  FAIL: netSteps not strictly decrementing\n"); ++g_fail; } prevN=n; first=false;
        if(e!=model()) ++diverged; }
      // INTEGRATION (netsteps edge, PR #369): the re-park divergence this test originally pinned
      // (>0) is the exact gap the arc closes — with the edges on the counter the engine is
      // drift-free across the window change, agreeing with the model everywhere. Expect 0.
      // (#380 then RETIRES the now-inert in-window re-seed; measured: already 0/4 without it.)
      std::snprintf(m,sizeof m,"T3 reverse-after-window-change: engine diverges on %d/4 (arc closed the re-park; expect 0)",diverged);
      CHECK(diverged==0,m); }

    // T4: static voice LOR offset — O places the read OUTSIDE mod L.
    { setup(); O=3; R=0; win(); int bad=0; for(int i=0;i<8;i++) if (step(+1)!=model()) ++bad;
      std::snprintf(m,sizeof m,"T4 static voice offset O=3 (outside mod L): %d/8 differ (expect 0)",bad); CHECK(bad==0,m); }

    // T5: per-voice advanceOffset — PHASE shift INSIDE mod L.
    { setup(); R=0; AOFF=2; win(); int bad=0; for(int i=0;i<8;i++) if (step(+1)!=model()) ++bad;
      std::snprintf(m,sizeof m,"T5 advanceOffset=2 (inside mod L): %d/8 differ (expect 0)",bad); CHECK(bad==0,m); }

    // T6: the GLOBAL transport offset is NOT in the read — it moves the played column only.
    { setup(); O=0; R=0; GOFF=3; win(); int bad=0, colShift=0;
      for(int i=0;i<8;i++){ int e=step(+1); if(e!=model()) ++bad; if(eng.pos_.playedColumn()!=(int)eng.pos_.netSteps()) ++colShift; }
      std::snprintf(m,sizeof m,"T6 global offset: read diffs %d/8 (expect 0), column shifted %d/8 (expect >0)",bad,colShift);
      CHECK(bad==0 && colShift>0,m); }

    // T7: a mid-run ROTATION change is window-relative — clean (no re-anchor), unlike an offset change.
    { setup(); win(); int bad=0; for(int i=0;i<4;i++) if(step(+1)!=model()) ++bad;
      R=5; win(); for(int i=0;i<4;i++) if(step(+1)!=model()) ++bad;
      std::snprintf(m,sizeof m,"T7 mid-run rotation R 2->5: %d/8 differ (expect 0)",bad); CHECK(bad==0,m); }

    // ── T8: THE SWAP-EQUIVALENCE PIN (slice 1). The eventual swap replaces readCoord() (the col_
    //    coordinate) with netSteps() as the input to the read fold. The engine reduces the
    //    coordinate mod lenG BEFORE any fold (vCoord = wrapMod(coord + advanceOffset, lenG)), so if
    //    netSteps ≡ readCoord (mod lenG) the swap is byte-identical — for EVERY downstream fold
    //    (per-voice advanceOffset, per-lane walkFold incl. pendulum/ping-pong, getStrandIdx,
    //    sub-windows), because the fold is unchanged and sees the same reduced value. Pin that
    //    congruence across forward, a mid-phrase FLIP (incl. wrapping past the window start), HOLD,
    //    and cold reverse. lenG == L here. ──
    auto congr = [&](){ long long n=eng.pos_.netSteps(), r=eng.pos_.readCoord();
        return (int)(((n%L)+L)%L) == (int)(((r%L)+L)%L); };
    {
        setup(); win(); int bad=0,c=0; auto t=[&](int mo){ step(mo); if(!congr()) ++bad; ++c; };
        for(int i=0;i<6;i++) t(+1); for(int i=0;i<6;i++) t(-1); t(0); for(int i=0;i<3;i++) t(+1);
        std::snprintf(m,sizeof m,"T8 netSteps ≡ readCoord (mod lenG) [swap-equivalence]: %d/%d violate (expect 0)",bad,c);
        CHECK(bad==0,m);
    }

    // ── T9: and it must DIVERGE on the one re-anchor case — reverse after a real window change —
    //    so the swap is NOT a silent no-op there (that is the deliberate drift-free C3 delta). ──
    {
        setup(); L=4; win(); for(int i=0;i<6;i++) step(+1); L=8; win();
        int diverged=0; for(int i=0;i<4;i++){ step(-1); if(!congr()) ++diverged; }
        // INTEGRATION (#369): counter and fold stay congruent through the window change. Expect 0.
        std::snprintf(m,sizeof m,"T9 reverse-after-window: netSteps/readCoord diverge on %d/4 (arc closed; expect 0)",diverged);
        CHECK(diverged==0,m);
    }

    // ── T10: the swap only changes the TRANSPORT coordinate (pos_). Lane LOR (L/O/R), lane
    //    direction (pendulum/ping-pong), and poly advanceOffset are all DOWNSTREAM folds, unchanged
    //    by the swap, and the engine reduces the coordinate mod lenG before each — so T8's congruence
    //    covers them by construction. The one way that could break is if POLY advance fed back into
    //    the shared pos_. Pin that it does not: two voices, the transport congruence still holds. ──
    {
        eng.reset(); eng.numPolyVoices = 2;
        for (int i=0;i<16;i++){ eng.pe.melodyRandom[i]=.3f; eng.pe.octaveRandom[i]=.4f; eng.pe.qmixRandom[i]=.5f;
            eng.pe.rhythmRandom[i]=.6f; eng.pe.accentRandom[i]=.2f; eng.pe.variationRandom[i]=.7f; eng.pe.legatoRandom[i]=.1f; }
        for (int vv=1; vv<=2; ++vv){ auto S=VoiceResolver::slot(vv); for(int l=0;l<7;l++) for(int i=0;i<16;i++) eng.pe.polyRandom(S,LaneId{kLanes[l]})[i]=.5f; }
        L=8; O=0; R=0; GOFF=0; eng.updateWindow(8.f,0.f,false,0.f,0.f,false);
        int bad=0; auto t=[&](int mo){ eng.advancePlayhead(mo,nullptr); if(!congr()) ++bad; };
        for(int i=0;i<6;i++) t(+1); for(int i=0;i<4;i++) t(-1);
        std::snprintf(m,sizeof m,"T10 poly (2 voices) leaves transport congruence intact: %d violate (expect 0)",bad);
        CHECK(bad==0,m);
    }

    // ── T11. THE RETRACE GUARANTEE ON *FOLLOW* ROWS (F1, Rodney 2026-12-19) ──────
    //    Until F1 a Follow row had no direction, so there was nothing here to test. Now that it
    //    walks, it must obey the same rule as every other row — LANE_POSITION_MODEL.md:
    //
    //        "position is a pure function of a signed index."
    //
    //    That rule already covers Pendulum and PingPong, which is the point of it. The doc's own
    //    measured case is a len-4 pendulum:
    //        closed form  fwd : 0 1 2 3 2 1 0      walker  fwd : 0 1 2 3 2 1 0
    //        closed form  back: 0 1 2 3 2 1 0      walker  back: 3 0 3 0 3 0   <- garbage
    //    A walker is an integrator whose update rule is time-asymmetric (the bounce test fires on
    //    one side), so running it backward runs a DIFFERENT SYSTEM.
    //
    //    SO THIS IS TESTED AS A RETRACE, NOT AS AN ACCUMULATION. An earlier version of this
    //    section summed the reported sign into a netSteps counter and needed an entry-edge term
    //    to fix up the indexing — which is a walker, and it passed for Pendulum only because
    //    summing +/-1 happens to reproduce a triangle. Driving forward and then back is the
    //    property the rule actually asserts, and it is what would catch a walker if one were ever
    //    reintroduced. (CC_PROMPT_CLOCK_GATE_REVERSE.md states the stronger reason it holds at
    //    all: draw content is a pure function of an ADDRESSABLE counter, so "the route taken to
    //    get there does not matter" — it survives runs of different lengths, scrubs, and the
    //    drive-mode handover, where snapTo re-seeds as a position authority.)
    {
        const int LF = 8;
        const SequencerEngine::LaneDir D4[4] = {
            SequencerEngine::LaneDir::Forward,  SequencerEngine::LaneDir::Reverse,
            SequencerEngine::LaneDir::Pendulum, SequencerEngine::LaneDir::PingPong };
        const char* N4[4] = { "Forward", "Reverse", "Pendulum", "PingPong" };
        for (int di = 0; di < 4; ++di) {
            auto S = VoiceResolver::slot(2);
            eng.reset(); eng.numPolyVoices = 4;
            eng.updateWindow((float)LF, 0.f, false, 0.f, 0.f, false);
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
            for (int vv = 0; vv < 16; ++vv)
                eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
            eng.macroVoiceLorDir_ = D4[di];
            // settle the direction latch, then record the outbound reads
            for (int t = 0; t < LF; ++t) eng.advancePlayhead(+1, nullptr);
            int out[24];
            for (int t = 0; t < 24; ++t) { eng.advancePlayhead(+1, nullptr); out[t] = eng.voiceReadPosition(S); }
            // and walk the same ground backwards
            int back[24];
            for (int t = 23; t >= 0; --t) { eng.advancePlayhead(-1, nullptr); back[t] = eng.voiceReadPosition(S); }
            int moved = 0, bad = 0;
            for (int t = 1; t < 24; ++t) if (out[t] != out[0]) ++moved;
            for (int t = 0; t < 23; ++t) if (back[t + 1] != out[t]) ++bad;
            // "it retraced" is worthless if it never moved
            std::snprintf(m, sizeof m, "T11 Follow %s: the forward run never moved", N4[di]);
            CHECK(moved > 0, m);
            std::snprintf(m, sizeof m,
                "T11 Follow %s: reverse did not retrace the forward reads at %d of 23 ticks (expect 0)",
                N4[di], bad);
            CHECK(bad == 0, m);
        }

        // ── T11b. THE DOUBLE-TAP LAW (Rodney 2026-12-19) ──────────────────────────
        //    "Ping pong double tap basically means one tap in first direction and another in
        //    next direction should just be seen as fwd then rev or rev then fwd. If fwd and rev
        //    are ok so must ping pong."
        //
        //    Verified arithmetically before implementing: with netSteps RESET at each turn and
        //    each run read with its OWN entry edge (0 forward, L-1 reverse), the net-steps law
        //    reproduces the pingpong read exactly, all 18 ticks of an L=8 row. So pingpong is
        //    forward-then-reverse with a reset at the turn, which is also 11-29f's "only sync at
        //    reset" with the turn BEING the reset.
        //
        //    What that fixes: the double tap's second cell is the FIRST STEP of the new run, so
        //    the cue must carry the NEW run's direction. It used to carry the stale value from
        //    the tick before, because the sign assignment has no else and a hold kept its old
        //    value. Measured before the fix, transport 8, a Follow PingPong row:
        //        read : 1 2 3 4 5 6 7 8 8 7 6 5 4 3 2 1 1 2
        //        sign : 0 1 1 1 1 1 1 1 1 -1 -1 -1 -1 -1 -1 -1 -1 1   <- +1 on the second 8
        //    and after:
        //        sign : 1 1 1 1 1 1 1 1 -1 -1 -1 -1 -1 -1 -1 -1 1 1   <- -1, the new run
        //
        //    PINNED AS A CONSISTENCY LAW between two independent outputs, which holds for all
        //    four directions without restating any one policy's walk:
        //        a tick that MOVES  -> the cue equals the direction it moved
        //        a tick that HOLDS  -> the cue equals the direction of the NEXT move
        {
            const SequencerEngine::LaneDir D4[4] = {
                SequencerEngine::LaneDir::Forward,  SequencerEngine::LaneDir::Reverse,
                SequencerEngine::LaneDir::Pendulum, SequencerEngine::LaneDir::PingPong };
            const char* N4[4] = { "Forward", "Reverse", "Pendulum", "PingPong" };
            for (int di = 0; di < 4; ++di) {
                auto S = VoiceResolver::slot(2);
                eng.reset(); eng.numPolyVoices = 4;
                eng.updateWindow((float)LF, 0.f, false, 0.f, 0.f, false);
                eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
                for (int vv = 0; vv < 16; ++vv)
                    eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
                eng.macroVoiceLorDir_ = D4[di];
                int rd[48], sg[48];
                for (int t = 0; t < 48; ++t) {
                    eng.advancePlayhead(1, nullptr);
                    rd[t] = eng.voiceReadPosition(S);
                    sg[t] = eng.voiceReadSign(S);
                }
                auto stepSign = [&](int a, int b) {           // wrap-aware position delta
                    const int d = b - a;
                    if (d == 0) return 0;
                    if (d == 1 || d == -(LF - 1)) return +1;
                    if (d == -1 || d == LF - 1)   return -1;
                    return 99;                                 // a jump: not a single step
                };
                int bad = 0, holdsSeen = 0;
                for (int t = 1; t < 47; ++t) {
                    const int moved = stepSign(rd[t - 1], rd[t]);
                    if (moved == 99) { ++bad; continue; }
                    if (moved != 0) { if (sg[t] != moved) ++bad; }
                    else {
                        ++holdsSeen;
                        const int next = stepSign(rd[t], rd[t + 1]);   // the new run's direction
                        if (next != 99 && sg[t] != next) ++bad;
                    }
                }
                std::snprintf(m, sizeof m,
                    "T11b Follow %s: cue disagrees with the read at %d of 46 ticks (expect 0)",
                    N4[di], bad);
                CHECK(bad == 0, m);
                if (D4[di] == SequencerEngine::LaneDir::PingPong) {
                    // without a dwell the hold arm above is never exercised, so the law would
                    // pass vacuously and the double-tap ruling would go untested
                    std::snprintf(m, sizeof m,
                        "T11b PingPong: no DWELL in 46 ticks, so the double-tap arm never ran (%d)",
                        holdsSeen);
                    CHECK(holdsSeen > 0, m);
                }
            }
        }
    }

    std::printf(g_fail ? "\nFAILED (%d)\n" : "\nOK\n", g_fail);
    return g_fail ? 1 : 0;
}
