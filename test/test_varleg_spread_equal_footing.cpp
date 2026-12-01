// test_varleg_spread_equal_footing — VARIATION and LEGATO are probability lanes like any
// other, so every per-lane publisher must cover them.
//
// WHY (Rodney, 2026-12-01): "Wherever we have probability lane processing variation and
// legaton must be on equal footing." And the reason this went unnoticed is itself the
// finding — asked whether VAR/LEG spread reached the poly voices, I could not answer it by
// reading. The publishers hand-unroll the lane axis across six sites in five different
// shapes: five single-lane writes on the East path, a two-lane side loop for VAR/LEG, a
// four-lane unroll in the standalone-Macro path and a five-lane unroll in the MACRO_SOLE
// poly push. Counting assignment statements is not a way to audit lane coverage.
//
// THE DEFECT. refreshPolyRandomCell is lane-generic over all 7 lanes and applies
// cachedPolySpread[voice][lane]. In MACRO_SOLE nothing ever wrote the VARIATION or LEGATO
// cells, so the read took a default-initialised 0 and applied "no spread" — silently, with
// a plausible value. V1 got VAR/LEG spread in that config (the spv loop publishes all 7 to
// spreadERef(0, ·) and the mono pass applies VAR/LEG explicitly); V2..V16 did not. Mono
// special-cased again, in the lane pair that keeps getting it.
//
// WHAT THIS PINS. Not the managers — they need Rack and cannot run here. The engine-side
// coverage record: a lane read without a publisher having written it is noticed rather than
// applied as zero. That turns "do VAR/LEG get spread?" into one flag instead of a survey,
// and it fails for ANY lane a future publisher forgets, not just these two.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <cmath>

using dotModular::VoiceResolver;
using dotModular::LaneId;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)

static void seedDraws(SequencerEngine& eng) {
    for (int v = 0; v < 16; ++v)
        for (int s = 0; s < 32; ++s) {
            const float x = 0.19f + 0.011f * (float)(v * 7 + s);
            for (int l = 0; l < 7; ++l)
                eng.pe.polyRandom(VoiceResolver::slot(v + 1), LaneId{l})[s] = x * (0.9f + 0.01f * (float)l);
            eng.pe.slewedRhythm[v][s]    = x;          eng.pe.slewedMelody[v][s]    = x * 0.9f;
            eng.pe.slewedAccent[v][s]    = x * 1.1f;   eng.pe.slewedQmix[v][s]      = x * 0.8f;
            eng.pe.slewedOctave[v][s]    = x * 0.7f;   eng.pe.slewedVariation[v][s] = x * 0.6f;
            eng.pe.slewedLegato[v][s]    = x * 0.5f;
        }
    eng.pe.cachedSpreadInitialized = true;
}

// The five lanes the MACRO_SOLE poly push covers (MonsoonExpanderManager.cpp:1041-1045).
static const int MACRO_SOLE_LANES[5] = {
    SequencerEngine::PL_REST, SequencerEngine::PL_ACCENT, SequencerEngine::PL_MELODY,
    SequencerEngine::PL_OCTAVE, SequencerEngine::PL_QMIX
};

int main() {
    std::printf("test_varleg_spread_equal_footing: every lane the spread cache is READ for "
                "must be WRITTEN by a publisher\n");
    static_assert(SequencerEngine::PL_LANES == 7, "this suite walks all 7 probability lanes");

    // ── 1. THE DEFECT SHAPE: publish MACRO_SOLE's five lanes, then read all seven ──────
    // Reproduces what the MACRO_SOLE poly push does today. VAR and LEG are read by the
    // engine and were never published, so the coverage record must say so.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seedDraws(eng);

        for (int v = 1; v <= 15; ++v)
            for (int k = 0; k < 5; ++k)
                eng.pe.setPolySpread(v, MACRO_SOLE_LANES[k], 0.7f);

        for (int k = 0; k < 5; ++k)
            CHECKF(eng.pe.polySpreadWritten(1, MACRO_SOLE_LANES[k]),
                   "lane %d was published but the coverage record missed it",
                   MACRO_SOLE_LANES[k]);
        CHECK(!eng.pe.polySpreadWritten(1, SequencerEngine::PL_VARIATION),
              "VARIATION reads as published when MACRO_SOLE's five-lane push never wrote it "
              "— the coverage record cannot tell the gap from a real publish");
        CHECK(!eng.pe.polySpreadWritten(1, SequencerEngine::PL_LEGATO),
              "LEGATO reads as published when MACRO_SOLE's five-lane push never wrote it");

        // The engine reading the unpublished lane is where the silent zero happened.
        CHECK(!eng.pe.polySpreadUnwritten, "precondition: nothing has been read yet");
        eng.refreshPolyRandomCell(VoiceResolver::slot(2), LaneId{SequencerEngine::PL_VARIATION},
                                  eng.polyLaneStep(LaneId{SequencerEngine::PL_VARIATION},
                                                   VoiceResolver::slot(2)));
        CHECK(eng.pe.polySpreadUnwritten,
              "the engine applied VARIATION spread for a poly voice from a cell no publisher "
              "wrote, and nothing noticed — this is the MACRO_SOLE defect going quiet");
    }

    // ── 2. FULL COVERAGE IS CLEAN ──────────────────────────────────────────────────────
    // All seven published: reading every lane of every voice must raise nothing. Without
    // this leg the flag could be stuck on and leg 1 would pass for the wrong reason.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 8;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seedDraws(eng);

        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l)
                eng.pe.setPolySpread(v, l, 0.45f);

        for (int v = 1; v <= 15; ++v)
            for (int l = 0; l < 7; ++l)
                eng.refreshPolyRandomCell(VoiceResolver::slot(v + 1), LaneId{l},
                                          eng.polyLaneStep(LaneId{l}, VoiceResolver::slot(v + 1)));
        CHECK(!eng.pe.polySpreadUnwritten,
              "full 7-lane coverage still reported an unwritten lane — the check fires on "
              "correct publishers and would be ignored as noise");
    }

    // ── 3. VAR/LEG ARE NOT A SPECIAL CASE IN THE READER ────────────────────────────────
    // The amount reaches the value for VAR and LEG exactly as it does for the lanes that
    // always worked. If this failed, publishing them would not be enough.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 8;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seedDraws(eng);
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l) eng.pe.setPolySpread(v, l, 0.f);

        const int V = 3;   // a poly voice, not the anchor
        for (int l = 0; l < 7; ++l) {
            const int st = eng.polyLaneStep(LaneId{l}, VoiceResolver::slot(V + 1));
            eng.refreshPolyRandomCell(VoiceResolver::slot(V + 1), LaneId{l}, st);
            const float at0 = eng.pe.polyRandom(VoiceResolver::slot(V + 1), LaneId{l})[st];

            eng.pe.setPolySpread(V, l, 0.85f);
            eng.refreshPolyRandomCell(VoiceResolver::slot(V + 1), LaneId{l}, st);
            const float at85 = eng.pe.polyRandom(VoiceResolver::slot(V + 1), LaneId{l})[st];

            CHECKF(std::fabs(at85 - at0) > 1e-6f,
                   "lane %d: spread 0 -> 0.85 did not move a poly voice's value "
                   "(%.9g -> %.9g) — publishing the amount would not be enough",
                   l, (double)at0, (double)at85);
        }
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
