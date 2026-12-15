// test_lane_seed_walk_period — a lane at or past the global length must still BOUNCE.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).
//
// THE BUG (Rodney, Rack, 2026-12-15): "pendulum/pingpong only work if the probability lane
// length is less than the voice lane length."
//
// laneSeed ends with
//
//     s.t0 = identity
//          ? ((passG || s.len < lenG) ? phase
//                                     : wrapMod(wG + advOff, lenG) + offG)
//          : frameValue;
//
// Two arms. SHORT lane (s.len < lenG) free-runs on `phase`, which PhaseHolder maintains modulo
// walkPeriod(d, len) -- the walk's OWN period. LONG lane (s.len >= lenG) takes the bounded global
// walk, whose coordinate is wrapped by lenG.
//
// That wrap is only safe for a walk whose period EQUALS its length:
//
//     Forward / Reverse   walkPeriod = L          -> congruent under the wrap, fine
//     Pendulum            walkPeriod = 2*(L-1)    -> STRICTLY LONGER than L
//     PingPong            walkPeriod = 2*L        -> STRICTLY LONGER than L
//
// Wrap a pendulum's input into [0, lenG) with lenG <= L and it can never traverse its own period:
// it only ever walks the outward leg and jumps back. The ruling the arm implements -- "a lane at
// its DEFAULT (length >= the global length, rotation 0) IS the global window" (2026-11-21) -- is
// right for Forward and Reverse, and nothing noticed that the bouncing directions are not
// periodic in their length.
//
// The evidence sits in laneSeed itself: both arms fetch the direction (dm at the Mono arm, dv at
// the Poly arm) and never use it. The missing term is exactly what the discarded variable holds.
//
// WHAT IS PINNED HERE is the pure arithmetic the seed feeds, through the real public statics --
// no engine instance, no Rack. Case A is the defect; B and C are the guards that the fix must not
// break Forward/Reverse or the short-lane arm.
#include <cstdio>
#include <cstdint>
#include <vector>

#include "dsp/engines/SequencerEngine.hpp"

using LaneDir = SequencerEngine::LaneDir;

static int failures = 0;
static int checks   = 0;

static void checkEq(long long got, long long want, const char* what) {
    ++checks;
    if (got != want) {
        ++failures;
        std::printf("  FAIL: %s (got %lld, want %lld)\n", what, got, want);
    }
}

static void checkTrue(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

// The index sequence a lane plays over `ticks` global steps, under a seed coordinate bounded by
// `wrapBy`. wrapBy == lenG is the shipped long-lane law; wrapBy == walkPeriod(d, lenG) is the fix.
static std::vector<int> walkSequence(LaneDir d, int len, int lenG, int wrapBy, int ticks) {
    std::vector<int> out;
    out.reserve((std::size_t)ticks);
    for (int wG = 0; wG < ticks; ++wG) {
        const int64_t t0 = SequencerEngine::wrapMod((int64_t)wG, wrapBy);   // + offG, 0 here
        const int64_t cur = SequencerEngine::walkFold(d, t0 + 1, len);
        out.push_back((int)(((cur % len) + len) % len));                    // laneRecomp's fold
    }
    (void)lenG;
    return out;
}

// Does the sequence ever step DOWN by exactly one? That is what bouncing looks like: the return
// leg walks back through adjacent cells. A wrap-around jump (15 -> 1) is not a bounce.
static bool hasAdjacentDescent(const std::vector<int>& v) {
    for (std::size_t i = 1; i < v.size(); ++i)
        if (v[i] == v[i - 1] - 1) return true;
    return false;
}

static int distinctCells(const std::vector<int>& v, int len) {
    std::vector<char> seen((std::size_t)len, 0);
    for (int x : v) if (x >= 0 && x < len) seen[(std::size_t)x] = 1;
    int n = 0;
    for (char c : seen) n += c ? 1 : 0;
    return n;
}

int main() {
    // ── Periods: the premise the whole test rests on ─────────────────────────────────────────
    checkEq(SequencerEngine::walkPeriod(LaneDir::Forward,  16), 16, "P1: Forward period == length");
    checkEq(SequencerEngine::walkPeriod(LaneDir::Reverse,  16), 16, "P2: Reverse period == length");
    checkEq(SequencerEngine::walkPeriod(LaneDir::Pendulum, 16), 30, "P3: Pendulum period == 2*(L-1)");
    checkEq(SequencerEngine::walkPeriod(LaneDir::PingPong, 16), 32, "P4: PingPong period == 2*L");
    checkTrue(SequencerEngine::walkPeriod(LaneDir::Pendulum, 16) > 16,
              "P5: a pendulum's period does NOT fit in its length");

    // ── A. THE DEFECT, driven through the code's own decision point ──────────────────────────
    // boundedWalkModulus IS laneSeed's `s.len >= lenG` bound. Calling it rather than modelling
    // the two laws is what makes this fail if the fix is reverted: with the old `lenG` bound the
    // sequence below does not bounce at all.
    for (auto d : {LaneDir::Pendulum, LaneDir::PingPong}) {
        const char* nm = (d == LaneDir::Pendulum) ? "pendulum" : "pingpong";
        const int bound = SequencerEngine::boundedWalkModulus(d, 16);
        const auto seq  = walkSequence(d, 16, 16, bound, 64);
        char msg[180];

        std::snprintf(msg, sizeof msg,
                      "A1[%s]: the bounded arm's modulus admits the walk's full period", nm);
        checkTrue(bound >= SequencerEngine::walkPeriod(d, 16), msg);

        std::snprintf(msg, sizeof msg, "A2[%s]: a lane AT the global length still BOUNCES", nm);
        checkTrue(hasAdjacentDescent(seq), msg);

        std::snprintf(msg, sizeof msg, "A3[%s]: and walks its whole window", nm);
        checkEq(distinctCells(seq, 16), 16, msg);

        // The old law, kept as the counter-example this test exists for: bounding by the LENGTH
        // truncates a bounce to its outward leg. Not an assertion about the code -- an assertion
        // about why the code must not do this.
        std::snprintf(msg, sizeof msg,
                      "A4[%s]: bounding by lenG would NOT bounce (the defect, documented)", nm);
        checkTrue(!hasAdjacentDescent(walkSequence(d, 16, 16, 16, 64)), msg);
    }

    // ── B. GUARD: Forward and Reverse must be unaffected by the fix ──────────────────────────
    // Their period equals their length, so the two bounds are congruent and the sequences must be
    // IDENTICAL -- this is what makes the fix safe to apply unconditionally.
    for (auto d : {LaneDir::Forward, LaneDir::Reverse}) {
        const char* nm = (d == LaneDir::Forward) ? "forward" : "reverse";
        for (int len : {4, 7, 16, 32}) {
            const auto shipped = walkSequence(d, len, len, len, 96);
            const auto fixed   = walkSequence(d, len, len,
                                              SequencerEngine::walkPeriod(d, len), 96);
            char msg[160];
            std::snprintf(msg, sizeof msg, "B[%s,L=%d]: the two bounds agree bit-for-bit", nm, len);
            checkTrue(shipped == fixed, msg);
        }
    }

    // ── C. GUARD: the SHORT-lane arm already works and must keep working ─────────────────────
    // A lane shorter than the global window free-runs on an unwrapped coordinate, which is why
    // bouncing works there today. Modelled as wrapBy = the walk's own period.
    for (auto d : {LaneDir::Pendulum, LaneDir::PingPong}) {
        const char* nm = (d == LaneDir::Pendulum) ? "pendulum" : "pingpong";
        const auto freeRun = walkSequence(d, 8, 16, SequencerEngine::walkPeriod(d, 8), 64);
        char msg[160];
        std::snprintf(msg, sizeof msg, "C1[%s]: short lane bounces (the arm that works today)", nm);
        checkTrue(hasAdjacentDescent(freeRun), msg);
        std::snprintf(msg, sizeof msg, "C2[%s]: short lane visits its whole window", nm);
        checkEq(distinctCells(freeRun, 8), 8, msg);
    }

    if (failures == 0) {
        std::printf("test_lane_seed_walk_period: %d checks passed / 0 failed\n", checks);
        return 0;
    }
    std::printf("test_lane_seed_walk_period: %d checks, %d failed\n", checks, failures);
    return 1;
}
