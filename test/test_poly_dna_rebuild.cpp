// test_poly_dna_rebuild — the poly draw field is reconstructed from seed + counter, so it does
// not need persisting.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).
//
// 2026-12-02. Rodney: "Why do we need to persist random draw? Instead of seed and key for
// philox?" He was right, and more so than expected.
//
// The patch used to carry polyRhythmRandom / polyMelodyRandom / polyOctaveRandom — 3 x 240
// floats holding polyRandom, which is the POST-everything final (after spread, warp, LOR and
// Change Alley), not the raw draw. The file already carries what regenerates it: the seed keys,
// drawCtrR/M/Q, the latched slew, the depths, the mixes and firstDraw. The load path seeds
// Philox, re-applies the counter and calls regenerate{Rhythm,Melody}B(), which are
// recomputeEffective{Rhythm,Melody} and rewrite the poly finals FULL-FIELD. Those carry no lock
// gate — the gates are in redrawRhythm/redrawMelody, the dice path — so the rebuild ran
// unconditionally and overwrote every cell the arrays had restored.
//
// THIS TEST IS WHAT MAKES THE DELETION SAFE. It poisons every cell the old format carried, runs
// the rebuild, and asserts the field comes out bit-identical to an engine that was never
// poisoned. If a lock gate is ever added to recomputeEffective*, or the rebuild stops covering
// a voice, a lane or a step, this fails and the arrays need reconsidering rather than quietly
// going missing from saved patches.
//
// Bit-identity via memcmp, not a tolerance: the claim is that the loaded values are irrelevant,
// which is only true if the rebuild reproduces the field exactly.

#include "test_stubs.hpp"
#include "PatternEngine.hpp"
#include "SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <cstring>

using PL = SequencerEngine;

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("  FAIL: %s\n", (msg)); } } while (0)

// Everything the patch file restores before the rebuild runs, and nothing else.
static void restoreFromPatch(PatternEngine& pe, float seed, int64_t ctr, int depthR, int depthM) {
    pe.numPolyVoicesHint = 15;
    pe.seedRhythmPhilox(seed);  pe.seedMelodyPhilox(seed);
    pe.rhythmWin_.stageSlew(0.63f);  pe.melodyWin_.stageSlew(0.41f);
    pe.rhythmWin_.seedDepth(depthR); pe.melodyWin_.seedDepth(depthM);
    pe.rhythmMixLatched = 0.37f;     pe.melodyMixLatched = 0.82f;
    pe.rhythmFirstDraw = false;      pe.melodyFirstDraw = false;
    pe.rhythmDrawCtr = ctr;          pe.melodyDrawCtr = ctr;
    // the spread amounts the managers republish every control block from persisted stores
    for (int v = 0; v < 16; ++v)
        for (int l = 0; l < PL::PL_LANES; ++l) pe.setPolySpread(v, l, 0.05f * v - 0.3f * l);
    pe.cachedSpreadInitialized = true;
    pe.cachedSpreadLiveR = pe.cachedSpreadLiveM = true;
}

static void rebuild(PatternEngine& pe) {
    pe.recomputeEffectiveRhythm();   // what regenerateRhythmB() is
    pe.recomputeEffectiveMelody();   // what regenerateMelodyB() is
}

int main() {
    // The three lanes the deleted arrays carried.
    const int lanes[] = { PL::PL_REST, PL::PL_MELODY, PL::PL_OCTAVE };

    // Several (counter, depth) pairs, including a NEGATIVE counter — reverse mode drives the
    // draw axis below zero, and the counter is saved as a string precisely to keep that range.
    struct Case { float seed; int64_t ctr; int dR, dM; const char* name; };
    const Case cases[] = {
        { 0.4217f,  137, 32, 64, "mid-stream, mixed depths" },
        { 0.4217f,    0, 64, 64, "counter at the origin" },
        { 0.9003f,  -97, 16, 32, "NEGATIVE counter (reverse drove the axis below zero)" },
        { 0.1250f, 4096,  1, 96, "deep counter, K=1 against the new 96 ceiling" },
    };

    for (const Case& c : cases) {
        PatternEngine ref, poisoned;
        restoreFromPatch(ref, c.seed, c.ctr, c.dR, c.dM);
        restoreFromPatch(poisoned, c.seed, c.ctr, c.dR, c.dM);

        // Poison exactly what the old format restored: 15 poly voices x 3 lanes x 16 steps.
        int poisonedCells = 0;
        for (int v = 1; v < 16; ++v) {
            const auto vs = dotModular::VoiceResolver::slot(v + 1);
            for (int l : lanes)
                for (int i = 0; i < 16; ++i) {
                    poisoned.polyRandom(vs, dotModular::LaneId{l})[i] = -7.5f;   // out of any legal range
                    ++poisonedCells;
                }
        }
        CHECK(poisonedCells == 720, "the poison covers the 720 cells the old format carried");

        rebuild(ref);
        rebuild(poisoned);

        int diff = 0, survived = 0;
        for (int v = 1; v < 16; ++v) {
            const auto vs = dotModular::VoiceResolver::slot(v + 1);
            for (int l : lanes)
                for (int i = 0; i < 16; ++i) {
                    const float a = ref.polyRandom(vs, dotModular::LaneId{l})[i];
                    const float b = poisoned.polyRandom(vs, dotModular::LaneId{l})[i];
                    if (std::memcmp(&a, &b, sizeof(float)) != 0) ++diff;
                    if (b == -7.5f) ++survived;
                }
        }
        char m1[160], m2[160];
        std::snprintf(m1, sizeof m1,
                      "%s: the rebuild left %d poisoned cells in place — those cells are NOT "
                      "reconstructed, so deleting the saved arrays loses them", c.name, survived);
        CHECK(survived == 0, m1);
        std::snprintf(m2, sizeof m2,
                      "%s: %d of 720 cells differ from a never-poisoned engine — the rebuild is "
                      "not bit-identical, so the saved values were carrying information", c.name, diff);
        CHECK(diff == 0, m2);
    }

    // And the rebuild is a pure function of the restored state: same patch, same field.
    {
        PatternEngine a, b;
        restoreFromPatch(a, 0.4217f, 137, 32, 64);
        restoreFromPatch(b, 0.4217f, 137, 32, 64);
        rebuild(a); rebuild(b);
        int diff = 0;
        for (int v = 1; v < 16; ++v) {
            const auto vs = dotModular::VoiceResolver::slot(v + 1);
            for (int l : lanes)
                for (int i = 0; i < 16; ++i) {
                    const float x = a.polyRandom(vs, dotModular::LaneId{l})[i];
                    const float y = b.polyRandom(vs, dotModular::LaneId{l})[i];
                    if (std::memcmp(&x, &y, sizeof(float)) != 0) ++diff;
                }
        }
        CHECK(diff == 0, "two engines restored from the same patch state rebuild the same field");
    }

    std::printf("test_poly_dna_rebuild: %d checks, %d failed\n", checks, failures);
    if (failures) { std::printf("test_poly_dna_rebuild: FAILED\n"); return 1; }
    std::printf("test_poly_dna_rebuild: ALL PASS\n");
    return 0;
}
