// test_clock_gate_reverse — reverse mode for the CLOCK and GATE timing origins.
// Spec: docs/design/CC_PROMPT_CLOCK_GATE_REVERSE.md
//
// STATE THIS SUITE WAS WRITTEN AGAINST (verified by reading, as the spec asks):
//   CLOCK origin — the ENGINE's executeModeA(rm, noteVal, in, int dir = +1) already accepts
//     dir, and advancePlayhead(dir) already walks the window backward. The controller's
//     ModeController::executeModeA() (MonsoonModeController.cpp:389) calls it WITHOUT dir,
//     so the clock origin is forward-only at the MODULE layer, not the engine layer.
//   PHASE origin — executeModeE (:373) passes `phaseReverse ? -1 : +1`. The working
//     reference; its plumbing is what clock and gate are meant to reuse.
//   GATE origin — executeModeB / executeModeBSubdivided take no dir at all.
//
// So this suite starts where the spec says to start: pinning the two axes that ALREADY work,
// because the whole feature design rests on them behaving exactly. Tests 1 and 2 are
// reference pins, not reproductions — they are expected to pass today, and if they did not,
// the design would need revisiting before any wiring.
//
// ON THE REVERSIBILITY CLAIM. The spec credits "the Gaussian-copula reversibility" for the
// retrace being exact. Reading the draw path, the mechanism is simpler and stronger than
// that: a draw's Philox base is (uint64_t)(rhythmDrawCtr) * DRAW_CHUNK + rhythmCursor++
// (PatternEngine.hpp:1159), so draw content is a pure function of a SIGNED, addressable
// counter — not a sequential state that has to be inverted. Stepping the counter back to k
// regenerates draw k because it IS draw k, whatever route was taken to get there. That is
// worth pinning explicitly, since it is the property the retrace depends on.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "engines/ClockEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <cstring>
#include <vector>

using dotModular::VoiceResolver;
using dotModular::LaneId;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)

static bool sameBits(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

// The module layer's harness, as test_gate_smoke models it.
static redDot::RateManager stepTick() {
    redDot::RateManager rm;
    rm.advance(redDot::Rate::Step, true);
    return rm;
}
static PatternInput makeInput() {
    PatternInput in;
    for (int i = 0; i < 12; ++i) in.semiWeights[i] = 1.f;
    in.noteVariationMask = 0b111;
    in.variationAmount   = 0.5f;
    in.octaveLo = 0; in.octaveHi = 0;
    return in;
}
static void populateV0(SequencerEngine& eng, const PatternInput& in) {
    const auto v1 = VoiceResolver::slot(1);
    eng.voices[v1].restProb      = 0.f;     // never rest: every step reads and plays
    eng.voices[v1].legatoProb    = 0.f;
    eng.voices[v1].accentProb    = 0.25f;
    eng.voices[v1].qmixLevel     = 0.f;
    eng.voices[v1].variationProb = in.variationAmount;
}

// A 16-step window on every strand, so the playhead walk is the plain ring and the read
// index is comparable between a forward and a reverse run.
static void identityWindow(SequencerEngine& eng) {
    for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
        eng.strandLenRef(s) = 16; eng.strandOffRef(s) = 0; eng.strandRotRef(s) = 0;
    }
    eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
}

int main() {
    std::printf("test_clock_gate_reverse: the CLOCK and GATE origins' reverse axes\n");

    // ── 1. CLOCK RETROGRADE: the engine walks the window backward when told to ─────────
    // Spec test 1. The engine half of the clock origin already exists; this pins it as the
    // contract so the controller wiring has something to be checked against. A forward run
    // and a reverse run from the same window must visit the same cells in opposite order.
    {
        SequencerEngine fwd; fwd.numPolyVoices = 0;
        SequencerEngine rev; rev.numPolyVoices = 0;
        const PatternInput in = makeInput();
        for (SequencerEngine* e : { &fwd, &rev }) {
            e->reset(); identityWindow(*e); populateV0(*e, in);
        }

        std::vector<int> fwdSteps, revSteps;
        for (int i = 0; i < 16; ++i) {
            const auto rm = stepTick();
            fwd.executeModeA(rm, 4.f, in, +1);
            fwdSteps.push_back(fwd.getRhythmStep());
        }
        for (int i = 0; i < 16; ++i) {
            const auto rm = stepTick();
            rev.executeModeA(rm, 4.f, in, -1);
            revSteps.push_back(rev.getRhythmStep());
        }

        CHECKF(fwdSteps.size() == 16 && revSteps.size() == 16,
               "the runs did not both produce 16 reads (%zu, %zu)",
               fwdSteps.size(), revSteps.size());

        // The forward walk must actually move, or "reversed" means nothing.
        int fwdDistinct = 0;
        for (size_t i = 1; i < fwdSteps.size(); ++i) if (fwdSteps[i] != fwdSteps[i-1]) ++fwdDistinct;
        CHECKF(fwdDistinct >= 14, "vacuous: the forward playhead barely moved (%d changes in 16 "
               "reads) — the window is not being walked", fwdDistinct);

        // Reverse must walk the ring the other way: consecutive reads decrease mod 16.
        int revBackward = 0;
        for (size_t i = 1; i < revSteps.size(); ++i) {
            const int d = ((revSteps[i-1] - revSteps[i]) + 16) % 16;
            if (d == 1) ++revBackward;
        }
        CHECKF(revBackward >= 14,
               "reverse did not retrograde: only %d of 15 consecutive reads stepped one cell "
               "BACKWARD through the ring — dir=-1 is not reaching advancePlayhead",
               revBackward);

        // A full reverse lap returns the playhead to where it started (spec test 1's
        // closing clause). 16 more reverse steps on a 16-cell ring is exactly one lap.
        const int beforeLap = rev.getRhythmStep();
        for (int i = 0; i < 16; ++i) { const auto r2 = stepTick(); rev.executeModeA(r2, 4.f, in, -1); }
        CHECKF(rev.getRhythmStep() == beforeLap,
               "a full reverse lap did not return the playhead to its start (%d vs %d)",
               rev.getRhythmStep(), beforeLap);
    }

    // ── 2. THE DRAW AXIS IS COUNTER-ADDRESSED, so the retrace is exact ────────────────
    // Spec test 2, stated as the mechanism actually provides it. The draw counter is signed
    // and a draw's Philox base is derived from it, so stepping back to counter k regenerates
    // draw k bitwise. This is what makes "forward becomes last draw backwards next" exact
    // rather than approximate, and it is the property clock/gate reverse will inherit by
    // calling the same setReverseActive the phase origin calls.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 0;
        identityWindow(eng);
        eng.pe.seedRhythmPhilox(3.25f);
        eng.pe.recomputeEffectiveRhythm();

        float start[16];
        for (int i = 0; i < 16; ++i) start[i] = eng.pe.slewedRhythm[0][i];
        const int64_t startCtr = eng.pe.rhythmDrawCtr;

        // Forward k draws.
        const int k = 5;
        eng.pe.setReverseActive(false);
        for (int i = 0; i < k; ++i) eng.pe.advanceRhythmDraw(eng.pe.rhythmDrawDir());
        eng.pe.recomputeEffectiveRhythm();
        CHECKF(eng.pe.rhythmDrawCtr == startCtr + k,
               "forward %d draws left the counter at %lld, expected %lld",
               k, (long long)eng.pe.rhythmDrawCtr, (long long)(startCtr + k));

        int movedCells = 0;
        for (int i = 0; i < 16; ++i) if (!sameBits(start[i], eng.pe.slewedRhythm[0][i])) ++movedCells;
        CHECKF(movedCells > 0,
               "vacuous: %d draws forward changed no cell, so the retrace below proves nothing",
               k);

        // Reverse k draws: setReverseActive flips the direction the counter steps.
        eng.pe.setReverseActive(true);
        CHECKF(eng.pe.rhythmDrawDir() == -1,
               "setReverseActive(true) did not make the draw direction -1 (got %d)",
               eng.pe.rhythmDrawDir());
        for (int i = 0; i < k; ++i) eng.pe.advanceRhythmDraw(eng.pe.rhythmDrawDir());
        eng.pe.recomputeEffectiveRhythm();

        CHECKF(eng.pe.rhythmDrawCtr == startCtr,
               "the retrace did not return the counter (%lld vs %lld)",
               (long long)eng.pe.rhythmDrawCtr, (long long)startCtr);
        for (int i = 0; i < 16; ++i)
            CHECKF(sameBits(start[i], eng.pe.slewedRhythm[0][i]),
                   "step %d: the retraced draw is not bit-identical to the starting draw "
                   "(%.9g vs %.9g) — the draw axis is not addressable by its counter",
                   i, (double)eng.pe.slewedRhythm[0][i], (double)start[i]);
    }

    // ── 3. FORWARD IS UNTOUCHED: dir=+1 explicit == dir defaulted ────────────────────
    // Spec test 5's engine half. The default must not move: passing +1 and passing nothing
    // have to produce identical reads, or wiring the controller changes forward behaviour.
    {
        SequencerEngine a, b;
        const PatternInput in = makeInput();
        for (SequencerEngine* e : { &a, &b }) { e->reset(); e->numPolyVoices = 0; identityWindow(*e); populateV0(*e, in); }
        for (int i = 0; i < 16; ++i) {
            const auto r1 = stepTick(); a.executeModeA(r1, 4.f, in);        // defaulted
            const auto r2 = stepTick(); b.executeModeA(r2, 4.f, in, +1);    // explicit
            CHECKF(a.getRhythmStep() == b.getRhythmStep(),
                   "step %d: defaulted dir and explicit +1 disagree (%d vs %d)",
                   i, a.getRhythmStep(), b.getRhythmStep());
        }
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
