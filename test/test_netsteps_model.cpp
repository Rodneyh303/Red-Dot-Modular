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

    // ── T11. THE MODEL EXTENDS TO *FOLLOW* ROWS (F1, Rodney 2026-12-19: "Pin it") ──
    //    Until F1 a Follow row had no direction, so there was nothing here to model. Now that
    //    it walks, the same single signed counter should describe its read — with ONE extra
    //    term, the ENTRY EDGE, because a reversed row enters at O + L - 1 rather than at O:
    //
    //        read = O + ((netSteps + entryEdge(d, L) + R + advanceOffset) mod L)
    //
    //    For a Follow row O and R are inert, so this reduces to netSteps + entryEdge, mod the
    //    TRANSPORT's window. Two independent engine outputs are cross-checked here: the read
    //    cache, and the reported SIGN accumulated into netSteps. A row whose read moved while
    //    its sign did not (or the reverse) fails, which is exactly the parent/child
    //    disagreement that PINGPONG'S TURN DWELL would cause if the lane stepped at the turn
    //    while the parent repeated its end cell. The dwell is the model's "0 per hold" case.
    //
    //    entryEdge is written out BY HAND rather than taken from the engine's own walkEdge, so
    //    this predicts the read from the law instead of restating the implementation.
    {
        const int LF = 8;
        const SequencerEngine::LaneDir DIRS4[4] = {
            SequencerEngine::LaneDir::Forward,  SequencerEngine::LaneDir::Reverse,
            SequencerEngine::LaneDir::Pendulum, SequencerEngine::LaneDir::PingPong };
        const char* DNAMES[4] = { "Forward", "Reverse", "Pendulum", "PingPong" };
        // PINGPONG IS EXCLUDED FROM THE READ LAW HERE, and section B below says why.
        for (int di = 0; di < 3; ++di) {
            // the law's entry term: reverse enters the window's LAST step, the rest its first
            const int entryEdge = (DIRS4[di] == SequencerEngine::LaneDir::Reverse) ? (LF - 1) : 0;
            auto S = VoiceResolver::slot(2);
            eng.reset(); eng.numPolyVoices = 4;
            eng.updateWindow((float)LF, 0.f, false, 0.f, 0.f, false);
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
            for (int vv = 0; vv < 16; ++vv)
                eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
            eng.macroVoiceLorDir_ = DIRS4[di];
            int64_t netSteps = 0;
            int bad = 0, holds = 0;
            for (int t = 0; t < 40; ++t) {
                eng.advancePlayhead(1, nullptr);
                if (t > 0) netSteps += eng.voiceReadSign(S);     // first motion only ENTERS
                if (t > 0 && eng.voiceReadSign(S) == 0) ++holds;
                const int want = (int)(((netSteps + entryEdge) % LF + LF) % LF);
                if (eng.voiceReadPosition(S) != want) ++bad;
            }
            std::snprintf(m, sizeof m,
                "T11 Follow %s: read != O + ((netSteps + entry) mod L) at %d of 40 ticks (expect 0)",
                DNAMES[di], bad);
            CHECK(bad == 0, m);
            (void)holds;
        }

        // ── T11b. PINGPONG: THE READ DWELLS BUT THE SIGN DOES NOT HOLD — OPEN ──────
        //    Found by writing T11, 2026-12-19. walkFold(PingPong, t, L) genuinely REPEATS its
        //    end cell, so the read dwells for one tick at each turn. The reported sign does not:
        //
        //        if (gd > 0)      voiceSign_[v] = +1;
        //        else if (gd < 0) voiceSign_[v] = -1;
        //                      // <- no else, so gd == 0 LEAVES THE PREVIOUS VALUE STANDING
        //
        //    Measured, transport 8, a Follow PingPong row:
        //        read : 1 2 3 4 5 6 7 8 8 7 6 5 4 3 2 1 1 2
        //        sign : 0 1 1 1 1 1 1 1 1 -1 -1 -1 -1 -1 -1 -1 -1 1
        //    At the turn the read repeats 8 while the sign still says +1 — the stale value from
        //    the tick before. Accumulating that sign as netSteps therefore drifts by one step at
        //    every turn, which is why PingPong fails the read law above.
        //
        //    THIS IS NOT SIMPLY A MISSING else. voiceSign_ serves two purposes: a DISPLAY CUE,
        //    where keeping the last direction through a hold is defensible, and the STEP
        //    ACCUMULATOR the netSteps law needs, where a hold must read 0. The two want opposite
        //    things from one variable, and the omission predates F1 — F1 only made gd == 0
        //    reachable for a voice row, since before it no voice row ever actually dwelt.
        //    Rodney's call: blank the cue on a hold, or split the cue from the accumulator.
        //    Current behaviour is pinned so neither gets changed by accident.
        {
            auto S = VoiceResolver::slot(2);
            eng.reset(); eng.numPolyVoices = 4;
            eng.updateWindow((float)LF, 0.f, false, 0.f, 0.f, false);
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
            for (int vv = 0; vv < 16; ++vv)
                eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
            eng.macroVoiceLorDir_ = SequencerEngine::LaneDir::PingPong;
            int dwells = 0, dwellsWithZeroSign = 0, prev = -1;
            for (int t = 0; t < 40; ++t) {
                eng.advancePlayhead(1, nullptr);
                const int rd = eng.voiceReadPosition(S);
                if (t > 0 && rd == prev) { ++dwells; if (eng.voiceReadSign(S) == 0) ++dwellsWithZeroSign; }
                prev = rd;
            }
            std::snprintf(m, sizeof m,
                "T11b PingPong: the read should DWELL at each turn (%d dwells in 40, expect > 0)", dwells);
            CHECK(dwells > 0, m);
            std::snprintf(m, sizeof m,
                "T11b PingPong: the sign is STICKY through the dwell — pinned as found, see the note "
                "(%d of %d dwells reported 0; expect 0 until Rodney rules)", dwellsWithZeroSign, dwells);
            CHECK(dwellsWithZeroSign == 0, m);
        }
    }

    std::printf(g_fail ? "\nFAILED (%d)\n" : "\nOK\n", g_fail);
    return g_fail ? 1 : 0;
}
