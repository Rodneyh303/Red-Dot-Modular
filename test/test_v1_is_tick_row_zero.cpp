// test_v1_is_tick_row_zero — V1's lane walk lives at row 0 of the per-voice store.
//
// WHY (CONCEPT_ODR_AUDIT.md CA7): "mono is voice 0" was false in the engine's walk storage.
// V1's tick lived in its own array, laneTick_, while V2..V16 lived in laneTickV_ — and ROW 0
// OF laneTickV_ WAS NEVER ADVANCED. Both the advance loop (SequencerEngine.cpp:1554) and the
// reset loop (:199) start at v = 1. Two stores for one quantity, with a dead row sitting in
// the one that should have held it.
//
// That dead row is why masterLaneStep and polyLaneStep are separate functions at all, and why
// polyLaneTick carries a fall-back-to-mono branch: ask the per-voice store for V1 and it
// answered 0, so nobody could.
//
// laneTick_, laneSign_ and lanePingPongHold_ are now REFERENCES to row 0 of their per-voice
// counterparts — the same trick PatternEngine already uses for the mono draw rows
// (melodyRandom = random_[0][STRAND_MELODY]). One storage, V1 at index 0.
//
// WHAT THIS PINS, AND WHAT IT DOES NOT. It pins the storage: a write through either name is
// visible through the other, and the per-voice accessor answers for V1. It does NOT pin that
// masterLaneStep == polyLaneStep(slot 0) — those still read different LOR (the mono form
// takes its direction from macroDirLatch_, the poly form from voiceDirLatch_), and the advance
// policies differ legitimately: row 0 is advanced by the mono arm with the Mono window seed,
// rows 1..15 by the poly arm with the Poly window seed. V1's frame IS the mono frame. Only
// the storage split was accidental.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>

using dotModular::VoiceResolver;
using dotModular::LaneId;

static int failures = 0;
static int checks   = 0;
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)

int main() {
    std::printf("test_v1_is_tick_row_zero: V1's lane walk IS row 0 of the per-voice store (CA7)\n");
    static_assert(dotModular::NUM_STRANDS == 7, "this suite walks all 7 strands");

    // ── 1. A write through the V1 name is visible in the per-voice store at row 0 ───────
    // This is the leg that fails before the change: laneTick_ was a separate array, so
    // laneTickV_[0] stayed at its reset value and read 0 no matter what V1's walk did.
    {
        SequencerEngine eng; eng.reset();
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
            const int want = 3 + s * 2;
            eng.laneTick_[s] = want;
            CHECKF(eng.laneTickV_[0][s] == want,
                   "strand %d: V1's tick %d is not visible at laneTickV_[0] (reads %d) — the "
                   "per-voice store still has a dead row where V1 should be",
                   s, want, eng.laneTickV_[0][s]);
        }
    }

    // ── 2. And the reverse, so this is one object rather than a copy kept in step ───────
    {
        SequencerEngine eng; eng.reset();
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
            const int want = 11 - s;
            eng.laneTickV_[0][s] = want;
            CHECKF(eng.laneTick_[s] == want,
                   "strand %d: a write to laneTickV_[0] (%d) is not visible through laneTick_ "
                   "(reads %d) — the two are being synchronised, not shared",
                   s, want, eng.laneTick_[s]);
        }
    }

    // ── 3. The per-voice ACCESSOR answers for V1 ───────────────────────────────────────
    // polyLaneTick used to fall back to mono's array only for an out-of-range bank; for
    // slot 0 it read the dead row and returned 0. Now it returns V1's actual tick, which is
    // what lets a future masterLaneStep/polyLaneStep unification have anything to stand on.
    {
        SequencerEngine eng; eng.reset();
        for (int l = 0; l < SequencerEngine::PL_LANES; ++l) {
            const int strand = SequencerEngine::polyLaneStrand(l);
            const int want = 5 + l;
            eng.laneTick_[strand] = want;
            CHECKF(eng.polyLaneTick(VoiceResolver::mono(), LaneId{l}) == want,
                   "lane %d (strand %d): polyLaneTick(mono()) returns %d, not V1's tick %d",
                   l, strand, eng.polyLaneTick(VoiceResolver::mono(), LaneId{l}), want);
        }
    }

    // ── 4. Sign and ping-pong hold moved too, or V1's walk would be half-merged ────────
    {
        SequencerEngine eng; eng.reset();
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
            eng.laneSign_[s] = -1;
            CHECKF(eng.laneSignV_[0][s] == -1,
                   "strand %d: V1's lane SIGN is not row 0 of laneSignV_ (reads %d)",
                   s, eng.laneSignV_[0][s]);
            eng.lanePingPongHoldV_[0][s] = true;
            CHECKF(eng.lanePingPongHold_[s],
                   "strand %d: V1's ping-pong hold is not row 0 of lanePingPongHoldV_", s);
        }
    }

    // ── 5. Rows 1..15 are untouched by V1's walk ───────────────────────────────────────
    // Guard against "unifying" by aliasing every voice onto one row. The whole point of the
    // per-voice store is that each voice walks its own lane.
    {
        SequencerEngine eng; eng.reset();
        for (int v = 1; v < 16; ++v)
            for (int s = 0; s < dotModular::NUM_STRANDS; ++s) eng.laneTickV_[v][s] = 100 + v;
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) eng.laneTick_[s] = 7;
        for (int v = 1; v < 16; ++v)
            for (int s = 0; s < dotModular::NUM_STRANDS; ++s)
                CHECKF(eng.laneTickV_[v][s] == 100 + v,
                       "voice slot %d strand %d: V1's write leaked into another voice's row "
                       "(reads %d, expected %d)", v, s, eng.laneTickV_[v][s], 100 + v);
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
