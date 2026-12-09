#pragma once
#include <rack.hpp>
#include <cmath>
#include <cassert>

// Spread contract assertion (SPREAD_TARGET_MODES.md POST-MORTEM): under follow-CA with a voice
// actually pinned, own (pre-remap) must differ from target (post-remap). OFF by default because
// there is a legitimate transient where they coincide for a block: a dice roll recomputes the
// slewed (target) buffers but does NOT re-run remapSlewedByPins (that is gated on PIN changes,
// not dice), so for one control cycle the freshly-recomputed target can momentarily equal the
// stale pre-remap own before the next remap re-applies the pin. That transient is not an output
// bug, but it WOULD trip a hot-path assert and crash Rack. So the contract is checked in TESTS
// (where the remap is driven deterministically), not on the live audio thread. Define
// REDDOT_SPREAD_CONTRACT_ASSERT=1 in a test to enable it.
#ifndef REDDOT_SPREAD_CONTRACT_ASSERT
#define REDDOT_SPREAD_CONTRACT_ASSERT 0
#endif
#if REDDOT_SPREAD_CONTRACT_ASSERT
#define REDDOT_SPREAD_ASSERT(cond, msg) assert((cond) && (msg))
#else
#define REDDOT_SPREAD_ASSERT(cond, msg) ((void)0)
#endif
#include "engines/PatternEngine.hpp"
#include "SandsModifierResolver.hpp"   // resolveFollowCaSpread — the ONE follow-CA/anchor decision (the fifth rider)

// ─────────────────────────────────────────────────────────────────────────────
// SpreadInterp — the SINGLE definition of spread interpolation, shared by the
// sequencer path (MonsoonSandsManager mono/macro + MonsoonExpanderManager East
// per-voice) and the visual display. Previously these were three
// independent implementations that disagreed (different target buffers, mono
// in/out of the average, and the mode toggle was ignored by the sequencer). This
// is now the one place the behaviour is defined.
//
// Canonical definition (agreed with project owner):
//   • Operates on the PRE-spread slewed draws (slewedRhythm / slewedPolyRhythm,
//     i.e. A + mix·(B−A)). Spread and mix are both affine, so applying spread to
//     the post-mix slewed draw is equivalent to mixing spread-applied A/B.
//   • Lane index here is the SPREAD lane: 0=REST(rhythm) 1=MELODY 2=OCTAVE.
//   • Target modes:
//   TARGET: always the mono (voice-1) slewed draw. A voice targeting itself is a
//   no-op, so the mono strand is a fixed anchor — the desired behaviour.
//   (The former AVERAGE_POLY target was REMOVED: the per-step mean of N iid uniform
//   draws concentrates at 0.5, so full spread collapsed every voice AND every step to
//   ~0.5 — mush. Full spread toward mono gives UNISON, a real musical destination.
//   Voice-1 primacy already holds elsewhere: VAR/LEG borrow mono. See §2a.)
//   • Bipolar spread: amount>0 → toward target; amount<0 → toward (1−target) by
//     |amount|; ==0 → unchanged. Result clamped 0..1.
// ─────────────────────────────────────────────────────────────────────────────

namespace redDot {

struct SpreadInterp {
    static float polySlewed(const PatternEngine& pe, int lane, int voice, int step) {
        // voice is voiceSlot (0=V1, 1=V2, ..., 15=V16). slewed*[voice] directly.
        switch (lane) {
            case PatternEngine::PL_MELODY:    return pe.slewedMelody[voice][step];
            case PatternEngine::PL_OCTAVE:    return pe.slewedOctave[voice][step];
            case PatternEngine::PL_QMIX:      return pe.slewedQmix[voice][step];
            case PatternEngine::PL_REST:      return pe.slewedRhythm[voice][step];
            case PatternEngine::PL_ACCENT:    return pe.slewedAccent[voice][step];
            case PatternEngine::PL_VARIATION: return pe.slewedVariation[voice][step];
            case PatternEngine::PL_LEGATO:    return pe.slewedLegato[voice][step];
            default:                          return pe.slewedRhythm[voice][step];   // invalid lane → rhythm fallback
        }
    }

    static float polySlewedPub(const PatternEngine& pe, int lane, int voice, int step) {
        // voice is voiceSlot (0=V1, 1=V2, ..., 15=V16).
        switch (lane) {
            case PatternEngine::PL_MELODY:    return pe.pubSlewedPolyMelody[voice][step];
            case PatternEngine::PL_OCTAVE:    return pe.pubSlewedPolyOctave[voice][step];
            case PatternEngine::PL_QMIX:      return pe.pubSlewedPolyQmix[voice][step];
            case PatternEngine::PL_REST:      return pe.pubSlewedPolyRhythm[voice][step];
            case PatternEngine::PL_ACCENT:    return pe.pubSlewedPolyAccent[voice][step];
            case PatternEngine::PL_VARIATION: return pe.pubSlewedPolyVariation[voice][step];
            case PatternEngine::PL_LEGATO:    return pe.pubSlewedPolyLegato[voice][step];
            default:                          return pe.pubSlewedPolyRhythm[voice][step];
        }
    }

    static float polyPreRemap(const PatternEngine& pe, int lane, int voice, int step) {
        // voice is voiceSlot (0=V1, 1=V2, ..., 15=V16).
        switch (lane) {
            case PatternEngine::PL_MELODY:    return pe.preRemapSlewedMelody[voice][step];
            case PatternEngine::PL_OCTAVE:    return pe.preRemapSlewedOctave[voice][step];
            case PatternEngine::PL_QMIX:      return pe.preRemapSlewedQmix[voice][step];
            case PatternEngine::PL_REST:      return pe.preRemapSlewedRhythm[voice][step];
            case PatternEngine::PL_ACCENT:    return pe.preRemapSlewedAccent[voice][step];
            case PatternEngine::PL_VARIATION: return pe.preRemapSlewedVariation[voice][step];
            case PatternEngine::PL_LEGATO:    return pe.preRemapSlewedLegato[voice][step];
            default:                          return pe.preRemapSlewedRhythm[voice][step];
        }
    }

    // Phase 3: copula mix2 — the knob IS rho (correlation) directly, not a linear blend
    // coefficient. mix2 preserves the uniform marginal (the whole point of the rework) and
    // the 1-p mirror special case disappears (rho = -1 → exactly 1 - targetValue via mix2's
    // own special case).
    //
    // Self-target guard preserved: V1 (the anchor) targets itself — own == leader. Positive
    // spread toward yourself is a no-op (you're already there); mix2(own, own, rho>0) would
    // CHANGE the value (blending a value with itself in normal space concentrates it), which
    // is wrong. Negative self-target spread inverts toward (1 - own) — mix2 handles this
    // correctly (rho < 0 → toward complement).
    //
    // spreadAmount == 0 → return original exactly (bit-identity at spread 0).
    static float interpolate(float original, float targetValue, float spreadAmount) {
        // ONE definition: the primitive lives in the resolver (spreadMixEndpoints —
        // the fifth rider); this delegate keeps the SpreadInterp entry for the
        // existing callers. Bit-identical (same expression, moved verbatim).
        return redDot::spreadMixEndpoints(original, targetValue, spreadAmount);
    }

    // ANCHOR-V1-ONLY twin (caller supplies original; target = V1's pub draw).
    // CONTRACT (east-spread follow-CA C2 audit): this entry HARDCODES the anchor
    // composition — it ignores pe.spreadTargetMode, so on a FOLLOW-CA lane it
    // diverges from the audio path. Its callers are TEST-ONLY oracles (the uniformity,
    // voice-convention, ui-to-resolver and macro-own-output pins); SpreadManager::
    // getInterpolatedValue, once the only one, was deleted 2026-12-09 with that struct.
    // Production display reads
    // effectiveProbability, which resolves through redDot::resolveFollowCaSpread
    // (mode-aware) exactly like the audio path. (The old "macroOwnProbability"
    // caller was deleted — CC_PROMPT_UI_TO_RESOLVER_SPEC step 2.) Do NOT wire
    // this into anything that can display a follow-CA lane — that reintroduces
    // display != audio.
    static float applyAnchorV1Only(const PatternEngine& pe, int lane, int step,
                                   float original, float spreadAmount) {
        // Pub-snapshot target, not the live slewed* (the live read here was the V16
        // flicker — see the published-snapshot note on polySlewedPub). Voice 0 is V1,
        // the anchor every voice interpolates toward.
        return interpolate(original, polySlewedPub(pe, lane, 0, step), spreadAmount);
    }

    // Poly path — reads the mode from pe.spreadTargetMode[lane], so the caller
    // doesn't need a Monsoon pointer. Handles both original + target selection:
    //   Anchor V1:  own = polySlewed (voice's draw), target = polySlewed at voice 0
    //               (V1's draw).
    //   Follow CA:  own = polyPreRemap (voice's pre-remap draw), target = polySlewed
    //               (voice's post-remap = src[v]'s material, already in the poly buffer).
    // CA7: at voice 0 this IS what applyMono computed — every field below collapses
    // term-for-term, measured over both modes before applyMono was deleted.
    static float applyPoly(const PatternEngine& pe, int lane, int voice, int step, float spreadAmount) {
        const bool followCA = (pe.spreadTargetMode[lane] == 1);
        const float ownSlewed = polySlewed(pe, lane, voice, step);   // the voice's post-remap draw
        const float monoS    = polySlewed(pe, lane, 0, step);        // V1's draw (the anchor)
        const float own = followCA ? polyPreRemap(pe, lane, voice, step) : ownSlewed;
        // SPREAD CONTRACT: under follow-CA with the voice actually
        // pinned (src != voice), own (pre-remap) MUST differ from ownSlewed (post-remap =
        // the source's material, already in the poly buffer). The old local `t` is folded
        // in — in follow-CA mode t WAS polySlewed, so the comparison is unchanged.
        REDDOT_SPREAD_ASSERT(!(followCA && spreadAmount != 0.0f
                 && (int)pe.caSrcRow(voice, laneToStrand(lane)) != voice && own == ownSlewed),
               "follow-CA poly spread: own==target (pre-remap collapsed) — knob would be a silent no-op");
        // FOLLOW-CA (the fifth rider): the AUDIO view of the ONE decision (LIVE reads) —
        // each endpoint read exactly once; the initializers read like the spec.
        return redDot::resolveFollowCaSpread({
            .mode = pe.spreadTargetMode[lane],
            .ownAnchor = ownSlewed,
            .ownPreRemap = own,
            .targetV1 = monoS,
            .targetPostRemap = ownSlewed,
            .amount = spreadAmount });
    }

    // Spread lane (0=REST,1=MEL,2=OCT,3=ACC,4=QMIX) → engine strand, for the poly assertion's
    // src lookup (caSrcRow takes a strand, not a spread lane).
    // Lane-index unification: lane == strand (PL_* reordered to match STRAND_*).
    // laneToStrand is now IDENTITY — lane IS the strand index.
    static int laneToStrand(int lane) {
        return (lane >= 0 && lane < dotModular::NUM_STRANDS) ? lane : dotModular::STRAND_RHYTHM;
    }
};

} // namespace redDot
