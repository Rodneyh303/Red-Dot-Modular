// ScrubOffsetCore — Rack-free math for the +/-32 bidirectional draw-offset "jog wheel"
// (CC_PROMPT_SCRUB32_BIDIR_SLEW_PHRASE.md). The offset is in DRAWS, not steps: each unit
// is one full draw of the moving-average Gaussian copula, so +/-32 spans up to ~64
// phrases. This header holds ONLY the pure position arithmetic both the engine (the six
// scrub sites in PatternEngine) and the widget (ScrubKnobT) call, so the floor-vs-
// truncate rule that makes NEGATIVE offsets correct is proven once and shared.
//
// No rack:: and no engine includes — unit-tested headless (test_scrub_offset).
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace redDot { namespace scrub {

// The NOMINAL span: the jog range at the DEEPEST moving average, i.e. maxScrubForK(COPULA_K).
// It is not a reservation of its own — the pool below is what gets split. 2*SCRUB_K+1 positions.
constexpr int SCRUB_K          = 32;
constexpr int SCRUB_POSITIONS  = 2 * SCRUB_K + 1;   // 65
// THE MAXIMUM moving-average depth: the longest window a read can average over, and the
// compile-time size of every weight/tap array. ONE source for it — MovingAverageCopula::K
// mirrors this and PatternEngine static_asserts the two equal, and the DEPTH_*_PARAM range
// and the ParameterManager clamps read it rather than repeating the number. Raising the
// ceiling is this constant plus SCRUB_K, nothing else.
//
// 2026-12-01 (Rodney): 64 -> 96, with the margin gone, so the pool is 128 and both of these
// pairings are available: MA 64 with scrub +/-64, and MA 96 with scrub +/-32.
constexpr int COPULA_K         = 96;

// ── param <-> integer position: OFFSET-DIRECT (Rodney 2026-11-23) ──
// The param value IS the draw offset (16.0 = +16 draws; 16.25 = offset 16, frac 0.25) — NOT a
// normalised [-1,1]. Integers are exact in float at any magnitude we use (float32 is exact for
// integers to 2^24), so snap-on-integer and the canon's bitwise agreement no longer depend on the
// jog range being a power of two. (The old k/SCRUB_K normalisation was exact only because 32 is a
// power of two; with a K-dependent range, k/80 is NOT exact — 80 = 2^4*5.)
// The Rack param is CONFIGURED at the widest range any K can afford (kMaxScrubEver) purely as
// storage headroom, and clamped in software to maxScrubForK(K_active). That costs no knob travel
// because the jog is an ENDLESS RELATIVE encoder: it accumulates deltas and stops at the boundary,
// so there is no absolute rotation-to-position mapping to waste.
constexpr int kMinCopulaK  = 1;   // K=1 == no averaging (the raw draw); the absolute floor
// The widest range any depth can afford = maxScrubForK(kMinCopulaK). Written out here because
// maxScrubForK is defined further down; a static_assert below proves the two agree.
constexpr int kMaxScrubEver = COPULA_K + SCRUB_K - kMinCopulaK;   // = 127, the param bound

inline float positionToParam(int pos) {
    int p = std::min(std::max(pos, -kMaxScrubEver), kMaxScrubEver);
    return (float)p;                       // the param IS the offset
}
inline int paramToPositionInt(float v) {
    if (!std::isfinite(v)) return 0;
    int p = (int)std::lround(v);
    return std::min(std::max(p, -kMaxScrubEver), kMaxScrubEver);
}

// Snap a normalized param to the nearest integer position, output EXACT k/32. Idempotent;
// ties (x.5 positions) resolve away from zero via lround's round-half-away. Used in the
// widget's onDragEnd (snap-on-release mode) BEFORE the undo ParamChange is pushed.
inline float snapToIntegerPosition(float v) {
    return positionToParam(paramToPositionInt(v));
}

// ── continuous scrub position -> (integer draw offset, fraction) ──
// s is the continuous signed offset in [-SCRUB_K, SCRUB_K] (knob base + CV). The split
// MUST use floor, not truncation: for s = -3.25, floor gives f = -4, frac = 0.75 (frac
// always in [0,1)); truncation toward zero would give f = -3, frac = -0.25 — a negative
// fraction that corrupts the brownian-bridge blend. This is the whole reason the core
// exists.
struct Split { int f = 0; float frac = 0.f; };
// The limit-parameterised split (Part B depth work): the usable range moves with the
// stream's MA depth (maxScrubForK), so the clamp must take the ACTIVE limit — the old
// fixed +/-SCRUB_K clamp silently capped a K=16 stream's legal +/-80 offset at 32.
inline Split splitScrubAt(float s, int limit) {
    Split out;
    if (!std::isfinite(s)) return out;                         // {0, 0}
    if (limit < 0) limit = 0;
    if (limit > kMaxScrubEver) limit = kMaxScrubEver;
    float c = std::min(std::max(s, (float)-limit), (float)limit);
    float ff = std::floor(c);
    out.f    = (int)ff;
    out.frac = c - ff;                                         // in [0, 1)
    if (out.frac < 0.f) out.frac = 0.f;                        // guard fp edge at exact integers
    if (out.frac >= 1.f) out.frac = 0.f;                       // (c==integer): frac exactly 0
    return out;
}
inline Split splitScrub(float s) { return splitScrubAt(s, SCRUB_K); }   // the default +/-32 range

// Map a normalized mix/CV value [-1, 1] to a continuous scrub position. `range` is the CURRENT
// jog limit (maxScrubForK of the stream's K), NOT the configured param bound — full CV = full
// CURRENT travel. CV modulation is NEVER snapped to an integer (Rodney 2026-11-23): only hand
// control with the snap modifier quantises, so a canon is set by hand and CV is for morphing.
inline float scrubPositionFromMix(float mixNorm, int range = SCRUB_K) {
    float m = std::isfinite(mixNorm) ? std::min(std::max(mixNorm, -1.f), 1.f) : 0.f;
    return m * (float)std::max(0, range);
}

// ── the two bracketing draw indices for counter N and integer offset f ──
// The read blends the draw at N-f (the "hi" window, nearer the counter) with N-f-1 (the
// "lo" window, the bridge key) at frac. For f > 0 this reads BEHIND the counter; for
// f < 0 it reads AHEAD (N + |f|) — Philox makes future draw indices computable. The two
// indices always differ by exactly 1, in BOTH directions, which is what the OU bridge
// assumes.
inline int64_t drawIndexHi(int64_t N, int f) { return N - f; }
inline int64_t drawIndexLo(int64_t N, int f) { return N - f - 1; }   // the bridge key

// The prune half-span a draw cache must keep to cover any offset in [-SCRUB_K, SCRUB_K]
// plus the copula window and a margin (the symmetric BIDIRECTIONAL rule).
constexpr int cacheHalfSpan(int margin = 0) { return COPULA_K + SCRUB_K + std::max(0, margin); }

// ── THE CACHE BUDGET: moving-average depth TRADES AGAINST jog range ──────────
// (Rodney 2026-11-23.) The cache half-span is a FIXED allocation of draw entries, and it is
// spent on two things: the copula window (K draws) and the jog offset range (SCRUB each side).
// So when the user picks a SHORTER moving-average period, the freed entries become EXTRA JOG
// RANGE at no cache cost:
//     K + scrub <= kCacheHalfSpan
// The pool is COPULA_K + SCRUB_K = 128, and the detents split it:
//     K = 96 -> scrub +/-32    (the deepest average, the shortest reach)
//     K = 64 -> scrub +/-64
//     K = 32 -> scrub +/-96
//     K = 16 -> scrub +/-112
//     K =  1 -> scrub +/-127   (no averaging at all)
// A shorter average is less smoothing / less temporal correlation but a longer reach; a longer
// average is more correlated but a shorter reach. That is a real musical trade, not a limitation.
//
// THE MARGIN IS GONE (2026-12-01, Rodney). There used to be a +16 here, described as headroom
// for the frac offset. It never was: the frac offset is the -1 in the bridge key, which the
// K + scrub sum already pays for. Measured across every detent, both the r==0 and copula paths,
// and every legal offset, the deepest position a gather touches is K + maxScrubForK(K) behind
// the counter and maxScrubForK(K) ahead — so the 16 was 32 positions (~1.3 MiB per Monsoon) that
// no reader ever asked for. It also bought no range: maxScrubForK = halfSpan - K - margin and
// halfSpan = COPULA_K + SCRUB_K + margin, so the margin CANCELS and the jog range is identical
// with or without it. The one argument left for slack was that it absorbs an error in the reach
// formula above. It does the opposite: eviction is only ever a performance cost (a draw is a pure
// function of its position, so pruning is bit-identical), which means a short span REPORTS itself
// as churn. Slack suppresses the one symptom that would have found the mistake.
// The span now equals the reach exactly, asserted in PatternEngine.
constexpr int kCacheHalfSpan = COPULA_K + SCRUB_K;   // 128 — the fixed entry allocation

// The jog range available for a chosen moving-average period K (clamped non-negative).
// constexpr so the engine can static_assert its draw-cache prune span against the range this
// hands out, instead of rebuilding the span from a second copy of the numbers.
constexpr int maxScrubForK(int K, int margin = 0, int halfSpan = kCacheHalfSpan) {
    const int k = std::max(0, K);
    return std::max(0, halfSpan - k - std::max(0, margin));
}
// The inverse: the longest moving-average period that still affords a given jog range.
constexpr int maxKForScrub(int scrub, int margin = 0, int halfSpan = kCacheHalfSpan) {
    const int sc = std::max(0, scrub);
    return std::max(0, halfSpan - sc - std::max(0, margin));
}
// Does a (K, scrub) pair fit the allocation?
constexpr bool budgetFits(int K, int scrub, int margin = 0, int halfSpan = kCacheHalfSpan) {
    return std::max(0, K) + std::max(0, scrub) + std::max(0, margin) <= halfSpan;
}
// What the law actually DEMANDS of a draw cache, in positions each side of the counter.
// A gather at depth K and integer offset f reads [N-f-1-(K-1) .. N-f], so the farthest position
// from the counter is |f| + K when f > 0 (at f < 0 the far end is N+|f|, which is nearer). Feed it
// maxScrubForK(K) and you get the reach of the deepest LEGAL offset at that depth — which is
// halfSpan - margin at every K, since the range is exactly what the span leaves over.
// The engine static_asserts its prune span against this instead of rebuilding the span from its
// own copy of the numbers: that second copy went stale at ±6 and under-covered by 10 positions.
constexpr int worstGatherReach(int K, int margin = 0, int halfSpan = kCacheHalfSpan) {
    return std::max(0, K) + maxScrubForK(K, margin, halfSpan);
}
// When K changes the jog range changes with it: re-clamp a live offset into the new range
// (same shape as the viewport's re-clamp — keep the position where it is if it still fits).
constexpr int clampOffsetForK(int offset, int K, int margin = 0, int halfSpan = kCacheHalfSpan) {
    const int lim = maxScrubForK(K, margin, halfSpan);
    return std::min(std::max(offset, -lim), lim);
}

// PARAM-REPRESENTATION CONSEQUENCE (flag for the engine/widget wiring): positionToParam above
// normalises by the FIXED SCRUB_K (k/32 — exact because 32 is a power of two). Once the range is
// VARIABLE, k/range is exact only when `range` is a power of two (64 is, 80 is not). So a variable
// jog range argues for storing the param as the OFFSET DIRECTLY (range [-maxScrub, +maxScrub],
// integer values exactly representable) instead of a normalised [-1,1]. Then exactness no longer
// depends on the range. Decide this BEFORE wiring the param, not after.

// ── THE ENDLESS-ENCODER JOG LAW (Rodney 2026-11-23) ─────────────────────────
// The jog is an "infinite-like" rotary dial: spin LEFT always DECREASES the offset, spin RIGHT
// always INCREASES it, up to the boundaries, accumulating DELTAS (no absolute rotation-to-position
// mapping). `pixelsPerDraw` is the drag distance for one draw of travel (a FEEL constant Rodney
// tunes); `fineScale` is the held-modifier multiplier (< 1 = finer). `limit` is the CURRENT jog
// range, i.e. maxScrubForK(K_active) — NOT the configured param bound.
// Guarantees (pinned by test): strictly monotone in pixelDelta, clamped to +/-limit, and STICKY at
// a boundary (further motion in the same direction changes nothing).
inline float jogAccumulate(float current, float pixelDelta, float pixelsPerDraw,
                           float fineScale, int limit) {
    if (!std::isfinite(current)) current = 0.f;
    if (!std::isfinite(pixelDelta)) pixelDelta = 0.f;
    const float ppd   = (std::isfinite(pixelsPerDraw) && pixelsPerDraw > 0.f) ? pixelsPerDraw : 1.f;
    const float scale = (std::isfinite(fineScale) && fineScale > 0.f) ? fineScale : 1.f;
    const float lim   = (float)std::max(0, limit);
    const float moved = current + (pixelDelta / ppd) * scale;
    return std::min(std::max(moved, -lim), lim);     // clamp AFTER scaling, never before
}

// ── THE MA-DEPTH DETENT LAW ─────────────────────────────────────────────────
// The depth knob has a few detent positions (like Monsoon's note-length knob). Discrete stops are
// not just ergonomics: they make K EASY TO MATCH BY HAND across two Monsoons, which a canon needs
// (same reasoning as snapping the offset to integers). The DEFAULT set below follows the budget —
// each stop yields a clean jog range — but it is a parameter so Rodney can retune by feel:
//     K = 96 -> +/-32   K = 64 -> +/-64   K = 32 -> +/-96   K = 16 -> +/-112   K = 1 -> no averaging
// The top stop is COPULA_K itself, so the ceiling and the deepest detent cannot drift apart.
constexpr std::array<int, 5> kDepthDetents = {1, 16, 32, 64, COPULA_K};

// Nearest detent to a raw knob value. Ties resolve to the LARGER K (the more-averaged, shorter-reach
// side) so a tie never silently grants extra jog range.
template <std::size_t N>
constexpr int snapKToDetent(int k, const std::array<int, N>& detents) {
    int best = detents[0];
    int bestDist = std::abs(k - detents[0]);
    for (std::size_t i = 1; i < detents.size(); ++i) {
        const int d = std::abs(k - detents[i]);
        if (d < bestDist || (d == bestDist && detents[i] > best)) { best = detents[i]; bestDist = d; }
    }
    return best;
}
// Default-detent overload, so callers that want the standard stops need not name the array.
constexpr int snapKToDetent(int k) { return snapKToDetent(k, kDepthDetents); }

// A raw DEPTH_*_PARAM value -> the live K. This is the whole of what
// ParameterManager::get{Rhythm,Melody,Qmix}Depth does with the knob, kept here so a headless
// test drives the real composition instead of a copy of it: round, clamp into
// [kMinCopulaK, COPULA_K], then snap to a detent.
//
// The snap is what makes a depth setting reproducible. A continuous knob over 1..96 cannot be
// returned to by hand, and returning to a position is the reason the jog offsets snap to
// integers in the first place. It also keeps the jog range stepping in five learnable jumps:
// maxScrubForK() reads the live K, so a continuous depth re-clamps the scrub offset
// continuously and drags whatever draw you were sitting on.
inline int depthFromParam(float raw) {
    const int rounded = (int)std::lround(raw);
    const int bounded = std::max(kMinCopulaK, std::min(COPULA_K, rounded));
    return snapKToDetent(bounded);
}

// Does a given half-span cover the deepest gather at EVERY detent, where "deepest" means the
// range THE LIVE BUDGET actually hands out — maxScrubForK at kCacheHalfSpan, not at the span
// under test. Passing the span under test into the range calculation makes the comparison
// tautological (reach = halfSpan - K - margin + K = halfSpan, so it can never exceed it); the
// first version of this did exactly that and its own red/green pin caught it.
//
// Folded over the whole array rather than written out as a conjunction: the version before that
// was indexed 0..3 by hand and would have stopped checking the moment a fifth stop was added —
// the same shape of defect as a 7-lane axis walked by a 6-wide loop.
constexpr bool spanCoversAllDetents(int halfSpan) {
    for (std::size_t i = 0; i < kDepthDetents.size(); ++i) {
        const int K = kDepthDetents[i];
        if (halfSpan < K + maxScrubForK(K)) return false;   // maxScrubForK at the LIVE allocation
    }
    return true;
}

// ── THE IDENTITIES THAT KEEP THE POOL HONEST ────────────────────────────────
// kMaxScrubEver is written out above because maxScrubForK is defined after it. Prove it agrees.
static_assert(kMaxScrubEver == maxScrubForK(kMinCopulaK),
              "the param bound must be the range the SHALLOWEST depth affords, or the jog can be "
              "stored at an offset no depth can legally reach");
// SCRUB_K is the range at the DEEPEST average, not a reservation of its own. If that stops being
// true the name is lying about what it is.
static_assert(SCRUB_K == maxScrubForK(COPULA_K),
              "SCRUB_K must be the jog range at the deepest moving average (maxScrubForK(COPULA_K))");
// Every detent must spend the pool exactly: K + its range == the allocation, no slack, no overrun.
static_assert(budgetFits(COPULA_K, SCRUB_K),
              "the deepest depth paired with the nominal range must fit the pool");
// Rodney's two named pairings (2026-12-01). Pinned by name so a later pool change cannot quietly
// drop one: MA 64 with scrub +/-64, and MA 96 with scrub +/-32.
static_assert(maxScrubForK(64) == 64, "MA depth 64 must afford scrub +/-64");
static_assert(maxScrubForK(96) == 32, "MA depth 96 must afford scrub +/-32");

}} // namespace redDot::scrub
