// StepAdvance.hpp
// ──────────────
// THE STEP-ADVANCE DECISION (CC_PROMPT_GATE_STEP_ADVANCE_SPEC, Stages 1-3) — pure, rack-free,
// testable in isolation like RhythmDecisionCore (the spec's §"RELATION TO THE RDM" law: keep it
// a clean function decideAdvance(p, u) so it is testable like the rhythm predicates).
//
// In GATE MODE (Mode B), Variation is repurposed to STEP-ADVANCE PROBABILITY: on a gate rise,
// p(advance the playhead) vs p(repeat the current step). Rest controls whether you HEAR a step;
// advance controls whether you VISIT one — a SEPARATE decision at the advance site, not one of
// the RDM's five rhythm predicates.
//
// THE MAPPING (the spec's concrete table):
//   p >= 0 : FORWARD  iff u < p,  else REPEAT        (p = +1 → always forward = today's identity)
//   p <  0 : BACKWARD iff u < -p, else REPEAT        (STAGE 2 — bipolar, SOURCED as of the
//                                                     consumption completion: the resolved value
//                                                     is the unclamped knob+CV2+Junction sum
//                                                     clamped [-1,+1], so a bipolar modulation
//                                                     source (LFO, random, envelope) into CV2
//                                                     reaches the negative half — the sequence
//                                                     WANDERS forward/backward/stutter)
//   p == 0 : always REPEAT (stutter).
//
// REPEAT semantics (Rodney, spec correction 91b100c — there is NO held-vs-redraw choice; it is a
// FALSE distinction): the random data is STEP-ADDRESSED (the Philox counter / strand index for
// that step). If the playhead does not advance, the step is unchanged → the SAME counter position
// → the SAME random data → the SAME result, BY CONSTRUCTION. "Repeat" = re-output the same step's
// data because you are reading the same address. The engine implements REPEAT by simply NOT
// calling advancePlayhead — no re-draw branch exists or may exist.
//
// ONE PLAYHEAD (the spec's constraint): main + subgates share ONE playhead; each gate rise that
// passes its level's check moves the shared playhead in the direction ITS threshold's sign gave
// (the last event that advanced sets the direction). Backward traversal is advancePlayhead's
// reverse machinery, which wraps past step 0 to step N-1 (the spec's wrap-at-boundary law). With
// no negative source patched the playhead only ever moves forward — the default is unchanged.

#pragma once

namespace dotModular {

struct StepAdvance {
    enum Decision : int { BACKWARD = -1, REPEAT = 0, FORWARD = 1 };

    // Pure decision from (resolved probability, uniform draw). u ∈ [0,1) (the house Philox
    // uniform). Deterministic, no state, no Rack types.
    static constexpr Decision decide(float p, float u) {
        if (p < 0.f) return (u < -p) ? BACKWARD : REPEAT;   // STAGE 2 (bipolar — sourced, reachable)
        return (u < p) ? FORWARD : REPEAT;                  // STAGE 1/3 unipolar advance
    }

    // REVERSE MODE composition — RESOLVED as MIRROR (Rodney 2026-12-01), not override.
    // Override would force BACKWARD regardless of p, which throws away the probabilistic
    // retrograde for as long as reverse is on: bipolar Variation would stop affecting direction
    // at all. It agrees with mirror only at p = +1 and deadens the knob everywhere else.
    //
    // REPEAT -> REPEAT is part of that ruling. A held step has no direction to mirror, so reverse
    // leaves it held; mapping REPEAT to BACKWARD would make reverse force motion where forward
    // play repeated, changing the RHYTHM of repeats and not just their direction.
    //
    // (CC_PROMPT_CLOCK_GATE_REVERSE.) Gate mode already had a
    // per-rise direction — decide()'s sign, the probabilistic retrograde — so a GLOBAL
    // reverse has to compose with it rather than replace it. The enum's values ARE the
    // direction signs (BACKWARD = -1, REPEAT = 0, FORWARD = +1), so the composition is a
    // multiply, and it is total: reverse turns FORWARD into BACKWARD and BACKWARD into
    // FORWARD, while REPEAT maps to itself because a held step has no direction to mirror.
    //
    // At p = +1 — the golden pin, where decide() returns FORWARD for every u — reverse makes
    // every gate rise step backward, which is the plain reading of the spec ("each external
    // gate edge advances the READ backward through the pattern, time still moving forward").
    // With a bipolar p the wander is preserved and mirrored, which is the only composition
    // that keeps "ONE PLAYHEAD: the direction is whatever THIS event's threshold sign gave"
    // true in both modes.
    //
    // Mirroring the DECISION (rather than the transport call) is what makes this one line:
    // the per-voice fold and advancePlayhead both key off the decision, so they inherit the
    // reversal without separately knowing about it.
    static constexpr Decision mirror(Decision d, int dir) {
        return (dir < 0) ? (Decision)(-(int)d) : d;
    }
};

// The composition must be total and involutive, or a reverse lap would not retrace.
static_assert(StepAdvance::mirror(StepAdvance::FORWARD,  -1) == StepAdvance::BACKWARD);
static_assert(StepAdvance::mirror(StepAdvance::BACKWARD, -1) == StepAdvance::FORWARD);
static_assert(StepAdvance::mirror(StepAdvance::REPEAT,   -1) == StepAdvance::REPEAT);
static_assert(StepAdvance::mirror(StepAdvance::FORWARD,  +1) == StepAdvance::FORWARD);
static_assert(StepAdvance::mirror(StepAdvance::mirror(StepAdvance::FORWARD, -1), -1)
                  == StepAdvance::FORWARD, "mirror twice is identity");

} // namespace dotModular
