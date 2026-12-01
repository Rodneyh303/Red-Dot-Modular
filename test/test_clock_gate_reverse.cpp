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

    // ── 4. GATE RETROGRADE: each gate edge reads one step BACKWARD ─────────────────────
    // Spec test 3. Gate mode is externally clocked, so reverse means the READ walks back
    // through the pattern while time still moves forward.
    //
    // p = +1 is the golden pin: StepAdvance::decide(1, u) is FORWARD for every u, so every
    // rise moves the playhead. Under reverse, StepAdvance::mirror turns that into BACKWARD
    // for every rise — which is what makes this comparison exact rather than statistical.
    {
        SequencerEngine fwd, rev;
        const PatternInput in = makeInput();
        for (SequencerEngine* e : { &fwd, &rev }) {
            e->reset(); e->numPolyVoices = 0; identityWindow(*e); populateV0(*e, in);
            e->voices[VoiceResolver::slot(1)].variationProb = 1.f;   // always advance
        }

        std::vector<int> fwdSteps, revSteps;
        for (int i = 0; i < 16; ++i) {
            fwd.executeModeB(/*gate1Rise=*/true, /*gate1High=*/true, 4.f, in, +1);
            fwdSteps.push_back(fwd.getRhythmStep());
        }
        for (int i = 0; i < 16; ++i) {
            rev.executeModeB(true, true, 4.f, in, -1);
            revSteps.push_back(rev.getRhythmStep());
        }

        int fwdMoved = 0, revBackward = 0;
        for (size_t i = 1; i < fwdSteps.size(); ++i)
            if (((fwdSteps[i] - fwdSteps[i-1]) + 16) % 16 == 1) ++fwdMoved;
        for (size_t i = 1; i < revSteps.size(); ++i)
            if (((revSteps[i-1] - revSteps[i]) + 16) % 16 == 1) ++revBackward;

        CHECKF(fwdMoved >= 14,
               "vacuous: the forward gate walk did not step forward (%d of 15) — p=1 should "
               "advance on every rise", fwdMoved);
        CHECKF(revBackward >= 14,
               "GATE retrograde: only %d of 15 rises stepped one cell BACKWARD — dir is not "
               "reaching advancePlayhead through the decision mirror", revBackward);
    }

    // ── 5. ONE REVERSE LAP, AND REVERSE IS THE FORWARD WALK MIRRORED ──────────────────
    // Spec test 3's remaining clause was "the boundary interrupt clears at the reverse wrap".
    // That is NOT observable from a Rack-free rig, and finding out why is worth recording:
    //
    //   - the interrupt clears gs.gateHeld BEFORE the step executes ("Applied before wasHeld
    //     capture"), and the step then re-arms it for the new note, so nothing is visible
    //     after executeModeB returns — measured FORWARD as well as reverse: both give zero
    //     observed clears, so there is no reverse asymmetry to catch here;
    //   - `wrapped`'s other consumers are the Phrase-quant direction commit and the
    //     module-layer draw roll, neither of which moves inside executeModeB (the draw
    //     counter stays put in both directions across two laps).
    //
    // atPhraseEdge() is (netSteps_ % len) == 0 — direction-agnostic by construction, and its
    // own comment records it as bit-identical on cold reverse. So the clause is a FEEL-TEST,
    // recorded as such in the spec rather than pinned by a test that cannot see it.
    //
    // What IS provable is the traversal: one reverse lap returns to the starting cell, and
    // the reverse walk visits the forward walk's cells in mirror order.
    {
        SequencerEngine fwd, rev;
        const PatternInput in = makeInput();
        for (SequencerEngine* e : { &fwd, &rev }) {
            e->reset(); e->numPolyVoices = 0; identityWindow(*e); populateV0(*e, in);
            e->voices[VoiceResolver::slot(1)].variationProb = 1.f;
        }
        std::vector<int> f, r;
        for (int i = 0; i < 17; ++i) { fwd.executeModeB(true, true, 4.f, in, +1); f.push_back(fwd.getRhythmStep()); }
        for (int i = 0; i < 17; ++i) { rev.executeModeB(true, true, 4.f, in, -1); r.push_back(rev.getRhythmStep()); }

        CHECKF(f.front() == f.back(),
               "a forward lap did not return to the starting cell (%d -> %d)", f.front(), f.back());
        CHECKF(r.front() == r.back(),
               "a reverse lap did not return to the starting cell (%d -> %d)", r.front(), r.back());
        // Cell k of the reverse walk is cell (16 - k) mod 16 of the forward walk: the same
        // ring traversed the other way from the same entry.
        int mirrored = 0;
        for (int k = 1; k < 16; ++k) if (r[k] == f[16 - k]) ++mirrored;
        CHECKF(mirrored == 15,
               "the reverse walk is not the forward walk mirrored (%d of 15 cells match) — "
               "reverse is visiting a different set of cells, not the same ring backward",
               mirrored);
    }

    // ── 6. GATE SUBDIVIDED reverse walks the SHARED playhead backward ─────────────────
    // Spec test 4. The ratchet and ghost streams do not carry their own direction — they
    // move the one playhead through the same decision. So mirroring the decision has to be
    // enough for them too; if it were not, the subgate stream would drift against the main
    // gate in reverse.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 0;
        const PatternInput in = makeInput();
        identityWindow(eng); populateV0(eng, in);
        eng.voices[VoiceResolver::slot(1)].variationProb = 1.f;

        std::vector<int> steps;
        for (int i = 0; i < 16; ++i) {
            eng.executeModeBSubdivided(/*mainGateRise=*/true, /*mainGateHigh=*/true,
                                       /*subGateRise=*/false, 4.f, in,
                                       /*ghostRise=*/false, /*ghostHigh=*/false, -1);
            steps.push_back(eng.getRhythmStep());
        }
        int backward = 0;
        for (size_t i = 1; i < steps.size(); ++i)
            if (((steps[i-1] - steps[i]) + 16) % 16 == 1) ++backward;
        CHECKF(backward >= 14,
               "GATE SUBDIVIDED retrograde: only %d of 15 main-gate rises stepped backward "
               "— the subdivided path is not mirroring its decision", backward);
    }

    // ── 7. GATE FORWARD IS UNTOUCHED ──────────────────────────────────────────────────
    // Spec test 5 for the gate half: a defaulted dir and an explicit +1 must agree, or
    // threading the parameter changed today's behaviour.
    {
        SequencerEngine a, b;
        const PatternInput in = makeInput();
        for (SequencerEngine* e : { &a, &b }) {
            e->reset(); e->numPolyVoices = 0; identityWindow(*e); populateV0(*e, in);
            e->voices[VoiceResolver::slot(1)].variationProb = 1.f;
        }
        for (int i = 0; i < 16; ++i) {
            a.executeModeB(true, true, 4.f, in);        // defaulted
            b.executeModeB(true, true, 4.f, in, +1);    // explicit
            CHECKF(a.getRhythmStep() == b.getRhythmStep(),
                   "gate rise %d: defaulted dir and explicit +1 disagree (%d vs %d)",
                   i, a.getRhythmStep(), b.getRhythmStep());
        }
    }

    // ── 8. THE PHRASE-BOUNDARY LATCH: armed now, flips at the wrap ─────────────────────
    // Rodney's cadence ruling: "the toggle changes direction at the END OF THE CURRENT
    // PHRASE, never mid-phrase". Reverse rides the CA1 LatchedControl skeleton for this —
    // one edge definition (ctx.wrapped), one commit site (the post-advance block in
    // advancePlayhead) — rather than a hand-rolled pending flag, which is the shape that
    // produced the double-commit and wrong-phase drift bugs CA1 was filed for.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 0;
        const PatternInput in = makeInput();
        identityWindow(eng); populateV0(eng, in);

        CHECK(!eng.reverseActive(), "reverse starts committed-off");
        CHECK(!eng.reversePending(), "nothing is pending before anything is armed");

        eng.armReverse(true);
        CHECK(!eng.reverseActive(),
              "arming reverse flipped it immediately — the flip must wait for the phrase "
              "wrap, or a mid-phrase jolt is exactly what the cadence ruling forbids");
        CHECK(eng.reversePending(),
              "the PENDING light would be dark with a flip armed — reversePending() must be "
              "true between the arm and the wrap");

        // armReverse stages a SPECIFIC value, so staging the same value twice is one flip.
        // (What a PRESS does is cycleReverse, which is the next leg — it cycles, it does not
        // re-stage the same value.)
        eng.armReverse(true);
        CHECK(eng.reversePending() && !eng.reverseActive(),
              "staging the same value twice changed the outcome — armReverse must be "
              "idempotent for a given value while pending");

        // Step short of a lap: still pending.
        for (int i = 0; i < 8; ++i) { const auto rm = stepTick(); eng.executeModeA(rm, 4.f, in); }
        CHECKF(!eng.reverseActive(),
               "reverse committed mid-phrase, after %d of 16 steps", 8);
        CHECK(eng.reversePending(), "the flip stopped being pending without committing");

        // Complete the lap: the wrap commits it.
        for (int i = 0; i < 9; ++i) { const auto rm = stepTick(); eng.executeModeA(rm, 4.f, in); }
        CHECK(eng.reverseActive(),
              "a full phrase did not commit the armed flip — the latch is not seeing the "
              "wrap edge at its commit site");
        CHECK(!eng.reversePending(),
              "the PENDING light stayed lit after the boundary consumed the flip — it must "
              "go dark on its own, with no separate clear to drift out of step");
    }

    // ── REVERSE IS A 2-STATE CYCLE: a second press CANCELS the pending flip ─────────────
    // Rodney's ruling, 2026-12-01. The family is the DirCell (four presses return to the
    // committed direction), not dice or TRUE-REV (one-shot events, where arming twice is one
    // event and there is nothing to return to). Reverse is a persistent direction, so pressing
    // twice means "I changed my mind".
    //
    // The cancel is not a separate mechanism: pending IS staged != committed, so cycling the
    // staged value back to the committed one leaves nothing pending and the light goes out.
    // Before this, the press computed its target from the COMMITTED state
    // (armReverse(!reverseActive())), so a second press re-staged the same target and the flip
    // could not be called off.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 0;
        const PatternInput in = makeInput();
        identityWindow(eng); populateV0(eng, in);
        const auto lap = [&]() { for (int i = 0; i < 17; ++i) { const auto rm = stepTick(); eng.executeModeA(rm, 4.f, in); } };

        CHECK(!eng.reverseActive() && !eng.reversePending(), "cycle: starts off and idle");

        eng.cycleReverse();
        CHECK(eng.reversePending() && !eng.reverseActive(), "cycle: one press arms the flip");

        eng.cycleReverse();
        CHECK(!eng.reversePending(),
              "cycle: a SECOND press left the flip armed — the whole point of the cycle is that "
              "it cancels, and the pending light must go dark with it");
        CHECK(!eng.reverseActive(), "cycle: and cancelling must not commit anything either");

        // Cancelled means cancelled: a full phrase must pass with nothing happening.
        lap();
        CHECK(!eng.reverseActive(),
              "cycle: the cancelled flip committed at the boundary anyway");
        CHECK(!eng.reversePending(), "cycle: and nothing was left pending behind it");

        // Third press re-arms, and this one is allowed to land.
        eng.cycleReverse();
        CHECK(eng.reversePending(), "cycle: a third press arms again");
        lap();
        CHECK(eng.reverseActive(), "cycle: the re-armed flip committed at the boundary");
        CHECK(!eng.reversePending(), "cycle: the light goes dark once consumed");

        // Now committed-ON, the cycle has to work the same way coming back.
        eng.cycleReverse();
        CHECK(eng.reversePending() && eng.reverseActive(),
              "cycle: from committed-ON, one press arms the flip back to forward and reverse "
              "stays active until the wrap");
        eng.cycleReverse();
        CHECK(!eng.reversePending(),
              "cycle: the second press must cancel from the ON side too, not just from OFF");
        CHECK(eng.reverseActive(), "cycle: and reverse stays ON, since the flip was called off");
        lap();
        CHECK(eng.reverseActive(), "cycle: still ON a phrase later — nothing was pending");

        // An ODD number of presses always leaves a flip armed, an EVEN number never does.
        // This is the property the cycle gives and the old committed-state read did not.
        for (int presses = 1; presses <= 9; ++presses) {
            SequencerEngine e2; e2.reset(); e2.numPolyVoices = 0;
            identityWindow(e2); populateV0(e2, in);
            for (int i = 0; i < presses; ++i) e2.cycleReverse();
            char m[96];
            std::snprintf(m, sizeof m, "cycle: %d press%s leaves pending == %s",
                          presses, presses == 1 ? "" : "es", (presses % 2) ? "true" : "false");
            CHECK(e2.reversePending() == (bool)(presses % 2), m);
        }
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
