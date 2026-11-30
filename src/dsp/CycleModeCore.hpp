// CycleModeCore — Rack-free law for UAS "Cycle: Phrase" (default) vs "Cycle: Custom"
// (CC_PROMPT_UAS_CYCLE_PHRASE_MODE.md, Rodney's rulings 2026-11-22).
//
// THE PROBLEM IT FIXES: the Macro voice range seeds L = kPatternLengthCap (32), so a
// 16-step pattern sat over a 32-step voice window and its 2nd lap used different random
// numbers — the pattern stopped repeating every lap. A surprising DEFAULT, and a change
// from pre-UAS behaviour.
//
// THE LAW (pure, so it is proven here once and the engine just CALLS it):
//   Cycle::Phrase (DEFAULT) — the voice cycle is LOCKED to the global phrase. The user can
//     set L or O: L = the transport pattern length (live), O = the transport OFFSET 1:1.
//     R is FREE (2026-11-29b): it is the user's phase/sync control - it rotates where in the
//     cycle the phrase starts, and under rotation-anchored lanes it chooses WHERE the lanes
//     sync to the voice (offset = R_lane - R_voice). Defaults 0, which reproduces the locked
//     behaviour exactly. The defining property is unchanged — at its first step the voice
//     reads the cell at the global offset — but it is now carried by O, not R.
//     (REVISED 2026-11-29, Rodney: "global transport should change what's read".) Two reasons
//     the offset moved from R to O:
//       a) ROTATION ALIGNMENT. R is now the control that chooses WHERE the probability lanes
//          sync to the voice (the lanes anchor on the voice's rotation cell, not its entry
//          edge). Pinning R to the transport offset made the global OFFSET knob silently drag
//          every lane against the voice. Locking Phrase's R at 0 keeps the sync point at the
//          window's left edge and leaves R free as the sync control in Custom mode.
//       b) WHAT THE OFFSET MEANS. O slides the read window over the ring, so the offset
//          selects a different slice of the 32 probability cells; the old R form rotated
//          WITHIN the same L cells. At L == ring the two are byte-identical (measured); they
//          diverge only for a pattern shorter than the ring, where sliding is the intended
//          reading of "the global transport changes what's read".
//   Cycle::Custom — today's behaviour: own L/O/R authorable (polymeter, longer-than-pattern
//     draw windows). Opt-in.
//
// NOTE FOR THE ENGINE WIRING (CC): this header encodes the INTENDED law from the rulings.
// What the engine reads TODAY at a given offset (prompt "facts to verify" #2) is still CC's
// to establish; if the current code disagrees with this oracle, REPORT the divergence —
// do not silently bend either side.
#pragma once
#include <algorithm>

namespace redDot { namespace cycle {

// (THREE-WAY, 2026-11-29d - Rodney's ruling) FOLLOW joins Phrase and Custom. The values of
// Phrase and Custom are UNCHANGED so saved patches keep loading as themselves.
//   Follow - the row has NO cycle of its own: the transport is the cycle. The row's L, O and R
//            are inert (R forced to 0), the lanes FREE-RUN against the transport, and nothing
//            re-anchors them between resets. This is the regime the CANONICAL_CLAIM A7 demo
//            needs ("length-7 melody vs length-5 rhythm in a 16 global; watch it phase and
//            realign"): a non-dividing lane keeps counting across the lap, so each lap enters
//            the lane at a different point. It was previously reachable only by leaving a row
//            at the magic values (cap, 0, 0, Forward) - a one-point hole in the parameter
//            space that made "32 steps, rotation at step 1" behave unlike 31 steps or
//            rotation at step 2. Now it is a MODE, so the values mean what they say.
//   Phrase - the transport is the cycle, but the row re-anchors every lap and the user owns
//            the phase through R. A non-dividing lane is cut off at the lap and restarted
//            (3-in-8 gives 3,3,2 - the tresillo).
//   Custom - an authored cycle. No sentinel: (32, rotation step 1) is a cycle like any other.
enum class CycleMode { Phrase = 0, Custom = 1, Follow = 2 };

// A resolved (or authored) voice-lane cycle window.
struct Cycle {
    int L = 1;   // window length in steps
    int O = 0;   // window start offset
    int R = 0;   // rotation (where the pattern wraps when the voice is at its first step)
};

// Engine bounds (mirror of PatternEngine's kMaxPatternSteps / usable minimum). Kept local so
// this header stays dependency-free; a static_assert at the call site can pin them together.
constexpr int kMinLen = 1;
constexpr int kMaxLen = 32;

inline int clampLen(int l) { return std::min(std::max(l, kMinLen), kMaxLen); }
// A window start is a position on the RING (not within the window); normalise to [0, kMaxLen).
inline int normOff(int o) {
    int m = o % kMaxLen;
    if (m < 0) m += kMaxLen;   // negative-safe (a negative transport offset still normalises)
    return m;
}
// A rotation is only meaningful modulo the window length; normalise to [0, L).
inline int normRot(int r, int l) {
    const int L = clampLen(l);
    int m = r % L;
    if (m < 0) m += L;      // negative-safe (a negative transport offset still normalises)
    return m;
}

// ── THE RESOLVE ──────────────────────────────────────────────────────────────
// The effective window for a row, given its mode, the live transport, and (Custom only)
// its authored values. Phrase IGNORES `authored` entirely — that is the point.
inline Cycle resolveCycle(CycleMode mode, int transportLen, int transportOff, const Cycle& authored) {
    Cycle out;
    if (mode == CycleMode::Follow) {
        // A Follow row contributes NOTHING: the transport is the cycle and the row's values
        // are inert. They are passed through unchanged rather than rewritten, because the
        // pass-through happens upstream (the engine skips the row's frame entirely for this
        // mode), and rewriting them here would change what display and tests read for no
        // gain. "Phrase with rotation zero, minus the per-lap re-anchor" describes the
        // BEHAVIOUR of a Follow row, not a rewrite of its stored window.
        // The transport IS the window: a Follow row reports what it reads, with R inert.
        // What makes it Follow rather than Phrase is upstream - the engine takes the
        // pass-through path for this mode, so the lanes hang off the raw tick and never
        // re-anchor at the lap.
        out.L = clampLen(transportLen);
        out.O = normOff(transportOff);
        out.R = 0;
    } else if (mode == CycleMode::Phrase) {
        out.L = clampLen(transportLen);          // follows the transport, live
        out.O = normOff(transportOff);            // the transport offset SLIDES the window, 1:1
        out.R = normRot(authored.R, out.L);       // FREED (2026-11-29b, Rodney): R is the USER'S
                                                  // phase/sync control even in Phrase - the
                                                  // transport owns the geometry (L, O), the user
                                                  // owns the phase. Defaults 0 = old behaviour.
    } else {
        out.L = clampLen(authored.L);
        out.O = authored.O;
        out.R = normRot(authored.R, out.L);
    }
    return out;
}

// ── THE IDENTITY PREDICATE ───────────────────────────────────────────────────
// Replaces the old `L==cap && O==0 && R==0 && Forward` sentinel (which is what made the
// cap a magic value). New law: identity == Phrase mode with no effective rotation, forward.
// Custom keeps the old-style test on its OWN authored values (a Custom row that happens to
// match the phrase is NOT the pass-through identity — the mode is the thing).
inline bool isIdentityCycle(CycleMode mode, const Cycle& resolved, bool forward) {
    // (REVISED 2026-11-29) Phrase now locks R at 0 and carries the transport offset in O, so
    // testing R alone would call EVERY forward Phrase row an identity - including an offset
    // row, which reads a shifted slice and is emphatically not a pass-through. Both must be 0.
    // (THREE-WAY 2026-11-29d) Follow is the pass-through mode by definition, so it is an
    // identity whatever the transport offset is - there is no row window to disagree with.
    if (mode == CycleMode::Follow) return forward;
    return mode == CycleMode::Phrase && resolved.O == 0 && resolved.R == 0 && forward;
}

// ── THE READ LAW (the rotate-WITHIN-the-phrase oracle) ───────────────────────
// Rodney's rationale, stated as arithmetic: "the voice at its first step reads the cell at
// the global offset; it wraps at the global length." So the cell read at step s is
// (s + R) mod L — the offset SLIPS THE PATTERN AROUND THE SAME PROBABILITIES (a rotation of
// the same L cells), it does NOT slide the window over a larger ring.
//
// SCOPE — FORWARD FOLD ONLY. This models the ROTATION law, not the direction fold. Lanes may
// run Reverse / Pendulum / PingPong in BOTH Phrase and Custom modes (pre-UAS lanes already had
// direction; UAS added the independent WINDOW, not direction), and the lane's direction also
// MULTIPLIES with the transport's. The engine's `walkFold` / `PositionResolver::WalkResolver`
// are the ONE authority for those folds — deliberately NOT duplicated here (duplicating a fold
// law is the concept-ODR the CA audit indicts). Do not use this as an oracle for non-Forward rows.
inline int readIndex(int step, int L, int R) {
    const int len = clampLen(L);
    int s = step % len;
    if (s < 0) s += len;
    return (s + normRot(R, len)) % len;
}

// ── MODE SWITCHING ───────────────────────────────────────────────────────────
// Phrase -> Custom must NOT jump: the row adopts what Phrase was producing as its authored
// values, so the sound is continuous across the switch.
// Custom -> Phrase DISCARDS the authored values (Phrase ignores them by definition). They are
// passed through unchanged in storage, but a later Phrase->Custom overwrites them with the
// phrase-effective — i.e. a Custom -> Phrase -> Custom round trip does NOT restore the
// original Custom window. That is the prompt's "discards"; if Rodney later wants
// preserve-and-restore instead, this is the ONE function to change.
inline Cycle authoredOnModeSwitch(CycleMode from, CycleMode to, const Cycle& resolved, const Cycle& authored) {
    if (from == CycleMode::Phrase && to == CycleMode::Custom) return resolved;  // adopt: no jump
    return authored;                                                            // Custom->Phrase: unused
}

}} // namespace redDot::cycle
