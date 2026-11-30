// test_mono_is_voice_zero — CA7: the mono forms ARE the poly forms at voiceSlot 0.
//
// WHY THIS EXISTS (CONCEPT_ODR_AUDIT.md CA7, Rodney 2026-12-01): "why is mono still getting
// special treatment and own code paths?" Measured answer: in this chain it is not
// algorithmically special at all. Three STORES keep V1 in a parallel array (lane tick, lane
// direction, spread amount), and the mono-only FUNCTIONS above them exist only to serve that
// split. The functions are the same code twice.
//
// WHAT THIS SUITE IS FOR. It is the proof of safety for deleting them, not a bug reproduction:
// every assertion below is GREEN BEFORE the deletion. That is the point — it establishes by
// measurement, over every lane, step, spread amount and both spread target modes, that the
// mono form and the poly-at-slot-0 form return bit-identical values. The deletion that follows
// is then a substitution, not a behaviour change, and the full suite is what catches a slip.
//
// CA6 is why this is worth the trouble: the probability OUT's channel 0 read a different lens
// from channels 1+, which was possible only because V1's spread lives in a different store.
// Rodney's note: four earlier unification passes missed this class. It recurs because nothing
// asserts the identity.
//
// THE SURVIVING LAW (the legs that outlive the deletion): V1 is the spread ANCHOR. In
// anchor-V1 mode the own and target endpoints collapse onto the same value for voice 0, so
// spread cannot move V1 at any amount — in the audio law AND in the display accessor alike.
// That is not a defect (it was half of CA6's reported symptom and the half that was correct),
// and it must stay true: a change that makes V1's out follow spread while its audio does not
// would put the two into disagreement.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "SpreadInterp.hpp"
#include <cstdio>
#include <cmath>

using dotModular::VoiceResolver;
using dotModular::LaneId;
using SI = redDot::SpreadInterp;   // a struct of statics, not a namespace

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)

// Distinct material in EVERY row including row 0, and a pre-remap that differs from the
// post-remap draw, so follow-CA has separated endpoints and the comparison is not vacuous.
// A fixture where pre == post would make every follow-CA leg pass by collapsing.
static void seed(SequencerEngine& eng) {
    for (int v = 0; v < 16; ++v)
        for (int s = 0; s < 32; ++s) {
            const float x = 0.17f + 0.013f * (float)(v * 7 + s);
            eng.pe.slewedRhythm[v][s]    = x;          eng.pe.slewedMelody[v][s]    = x * 0.9f;
            eng.pe.slewedAccent[v][s]    = x * 1.1f;   eng.pe.slewedQmix[v][s]      = x * 0.8f;
            eng.pe.slewedOctave[v][s]    = x * 0.7f;   eng.pe.slewedVariation[v][s] = x * 0.6f;
            eng.pe.slewedLegato[v][s]    = x * 0.5f;

            eng.pe.pubSlewedPolyRhythm[v][s]    = x * 1.03f;
            eng.pe.pubSlewedPolyMelody[v][s]    = x * 0.93f;
            eng.pe.pubSlewedPolyAccent[v][s]    = x * 1.13f;
            eng.pe.pubSlewedPolyQmix[v][s]      = x * 0.83f;
            eng.pe.pubSlewedPolyOctave[v][s]    = x * 0.73f;
            eng.pe.pubSlewedPolyVariation[v][s] = x * 0.63f;
            eng.pe.pubSlewedPolyLegato[v][s]    = x * 0.53f;

            eng.pe.preRemapSlewedRhythm[v][s]    = 0.40f * x;
            eng.pe.preRemapSlewedMelody[v][s]    = 0.30f * x;
            eng.pe.preRemapSlewedAccent[v][s]    = 0.50f * x;
            eng.pe.preRemapSlewedQmix[v][s]      = 0.60f * x;
            eng.pe.preRemapSlewedOctave[v][s]    = 0.20f * x;
            eng.pe.preRemapSlewedVariation[v][s] = 0.10f * x;
            eng.pe.preRemapSlewedLegato[v][s]    = 0.35f * x;
        }
}

int main() {
    std::printf("test_mono_is_voice_zero: the mono forms ARE the poly forms at voiceSlot 0 (CA7)\n");
    static_assert(SequencerEngine::PL_LANES == 7, "this suite walks all 7 lanes by index");

    SequencerEngine eng; eng.reset();
    seed(eng);

    // ── 1. THE THREE ACCESSOR TWINS ────────────────────────────────────────────────────
    // monoSlewed/monoSlewedPub/monoPreRemap each return `…*[0][step]`; the poly form returns
    // `…*[voice][step]`. Same arrays, voice pinned to 0. Asserted over every lane and step
    // rather than argued from the switch bodies.
    {
        int compared = 0;
        for (int l = 0; l < 7; ++l)
            for (int s = 0; s < 32; ++s) {
                CHECKF(SI::monoSlewed(eng.pe, l, s) == SI::polySlewed(eng.pe, l, 0, s),
                       "monoSlewed != polySlewed(voice 0) (lane=%d step=%d: %.9g vs %.9g)",
                       l, s, (double)SI::monoSlewed(eng.pe, l, s),
                       (double)SI::polySlewed(eng.pe, l, 0, s));
                CHECKF(SI::monoSlewedPub(eng.pe, l, s) == SI::polySlewedPub(eng.pe, l, 0, s),
                       "monoSlewedPub != polySlewedPub(voice 0) (lane=%d step=%d: %.9g vs %.9g)",
                       l, s, (double)SI::monoSlewedPub(eng.pe, l, s),
                       (double)SI::polySlewedPub(eng.pe, l, 0, s));
                CHECKF(SI::monoPreRemap(eng.pe, l, s) == SI::polyPreRemap(eng.pe, l, 0, s),
                       "monoPreRemap != polyPreRemap(voice 0) (lane=%d step=%d: %.9g vs %.9g)",
                       l, s, (double)SI::monoPreRemap(eng.pe, l, s),
                       (double)SI::polyPreRemap(eng.pe, l, 0, s));
                ++compared;
            }
        CHECKF(compared == 7 * 32, "vacuous: walked %d cells, expected 224", compared);
        // The twins must not be trivially equal because the fixture is flat: row 0 has to
        // differ from row 1, or every identity above would hold for the wrong reason.
        CHECK(SI::polySlewed(eng.pe, 0, 0, 5) != SI::polySlewed(eng.pe, 0, 1, 5),
              "vacuous: the fixture gives rows 0 and 1 the same material, so the twins would "
              "agree whatever they indexed");
        CHECK(SI::monoSlewed(eng.pe, 0, 5) != SI::monoSlewedPub(eng.pe, 0, 5),
              "vacuous: the live and published arrays hold the same values, so a form reading "
              "the wrong one would still pass");
        CHECK(SI::monoSlewed(eng.pe, 0, 5) != SI::monoPreRemap(eng.pe, 0, 5),
              "vacuous: pre-remap equals post-remap, so follow-CA legs below would collapse");
    }

    // ── 2. THE AUDIO LAW: applyMono IS applyPoly at voice 0 ────────────────────────────
    // By substitution all four resolveFollowCaSpread fields collapse term-for-term
    // (ownSlewed → monoSlewed, monoS → the same, targetPostRemap → the same). Measured here
    // over both modes and the full amount range, negatives included: the V1 anchor no-op
    // holds only at spread >= 0, so a negative amount exercises the branch a positive one
    // cannot reach.
    {
        const float amts[7] = { -1.f, -0.8f, -0.15f, 0.f, 0.15f, 0.8f, 1.f };
        int compared = 0, moved = 0;
        for (int mode = 0; mode < 2; ++mode) {
            for (int l = 0; l < 7; ++l) eng.pe.spreadTargetMode[l] = mode;
            for (int l = 0; l < 7; ++l)
                for (int s = 0; s < 32; ++s)
                    for (int a = 0; a < 7; ++a) {
                        const float m = SI::applyMono(eng.pe, l, s, amts[a]);
                        const float p = SI::applyPoly(eng.pe, l, 0, s, amts[a]);
                        CHECKF(m == p,
                               "applyMono != applyPoly(voice 0) (mode=%d lane=%d step=%d "
                               "amount=%.2f: %.9g vs %.9g)",
                               mode, l, s, (double)amts[a], (double)m, (double)p);
                        if (std::fabs(m - SI::applyMono(eng.pe, l, s, 0.f)) > 1e-6f) ++moved;
                        ++compared;
                    }
        }
        CHECKF(compared == 2 * 7 * 32 * 7, "vacuous: walked %d combinations, expected 3136",
               compared);
        // At least some amount must actually change the result, or the identity above is
        // comparing two functions that both ignore their spread argument.
        CHECKF(moved > 0, "vacuous: no (mode, lane, step, amount) moved the value away from "
               "its spread-0 result (%d of %d) — the identity proves nothing", moved, compared);
    }

    // ── 3. THE RESOLVER BRANCH: both arms mint the same slot for V1 ────────────────────
    // VoiceResolver.hpp already carries static_assert(mono() == slot(1)); this asserts the
    // consequence at the function the OUT and the bars call, so the branch can go.
    {
        for (int l = 0; l < 7; ++l) eng.pe.spreadTargetMode[l] = 0;
        VoiceResolver resolver(eng);
        int compared = 0;
        for (int l = 0; l < 7; ++l)
            for (int s = 0; s < 16; ++s) {
                const float viaMono = eng.effectiveProbability(
                    VoiceResolver::mono(), LaneId(l), s, SequencerEngine::ProbLens::MacroOwn);
                const float viaSlot = eng.effectiveProbability(
                    VoiceResolver::slot(1), LaneId(l), s, SequencerEngine::ProbLens::MacroOwn);
                CHECKF(viaMono == viaSlot,
                       "effectiveProbability disagrees between mono() and slot(1) (lane=%d "
                       "step=%d: %.9g vs %.9g) — the isMono branch is not a no-op",
                       l, s, (double)viaMono, (double)viaSlot);
                CHECKF(resolver.laneProbabilityAtStep(1, l, s) == viaMono,
                       "laneProbabilityAtStep(V1) left the mono-arm value (lane=%d step=%d)",
                       l, s);
                ++compared;
            }
        CHECKF(compared == 7 * 16, "vacuous: walked %d cells, expected 112", compared);
    }

    // ── 4. THE SURVIVING LAW: V1 is the spread anchor, in the audio AND the accessor ────
    // This leg outlives the deletion. In anchor-V1 mode voice 0's own and target endpoints
    // are the same value, so no amount can move it. Half of CA6's reported symptom was this,
    // and it was correct: the out stands still because the audio does.
    {
        for (int l = 0; l < 7; ++l) eng.pe.spreadTargetMode[l] = 0;
        const float amts[4] = { 0.f, 0.25f, 0.6f, 1.f };
        for (int l = 0; l < 7; ++l)
            for (int s = 0; s < 16; ++s) {
                const float at0 = SI::applyPoly(eng.pe, l, 0, s, 0.f);
                for (int a = 0; a < 4; ++a)
                    CHECKF(SI::applyPoly(eng.pe, l, 0, s, amts[a]) == at0,
                           "V1 moved under spread in ANCHOR-V1 mode (lane=%d step=%d "
                           "amount=%.2f: %.9g vs %.9g) — V1 is the interpolation target, so "
                           "its own endpoints collapse and no amount may move it",
                           l, s, (double)amts[a],
                           (double)SI::applyPoly(eng.pe, l, 0, s, amts[a]), (double)at0);
                // And a poly voice at the same amount MUST move, or the leg above is pinning
                // a dead spread path rather than the anchor property.
                if (s == 0 && l == 0)
                    CHECK(SI::applyPoly(eng.pe, l, 3, s, 0.9f) !=
                              SI::applyPoly(eng.pe, l, 3, s, 0.f),
                          "vacuous: V2+ does not move under spread either, so the anchor leg "
                          "says nothing about V1 specifically");
            }
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
