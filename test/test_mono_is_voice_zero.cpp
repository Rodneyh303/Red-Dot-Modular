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

    // ── 1. THE LANE MAP AT THE MONO ROW ────────────────────────────────────────────────
    // What legs 1 and 2 of this suite asserted before the deletion (CA7 step 1, commit
    // c6bbc4e7, 4488 checks green): monoSlewed / monoSlewedPub / monoPreRemap each equalled
    // the poly form at voice 0 over 7 lanes x 32 steps, and applyMono equalled
    // applyPoly(voice 0) over both spread modes, 7 lanes, 32 steps and 7 amounts. Those
    // functions are gone now, so the comparison has nothing left to compare; the proof is in
    // that commit and in this file's history.
    //
    // What survives is the claim the deletion depends on going forward: the poly accessors at
    // voice 0 read row 0 of the right per-lane array. If a lane were ever mapped to the wrong
    // array, V1's value would silently come from another lane — the failure the deleted twins
    // could also have had, now checked once instead of twice.
    {
        struct Row { int lane; const float* live; const float* pub; const float* pre; };
        const Row rows[7] = {
            { SequencerEngine::PL_REST,      eng.pe.slewedRhythm[0].data(),    eng.pe.pubSlewedPolyRhythm[0].data(),    eng.pe.preRemapSlewedRhythm[0].data() },
            { SequencerEngine::PL_MELODY,    eng.pe.slewedMelody[0].data(),    eng.pe.pubSlewedPolyMelody[0].data(),    eng.pe.preRemapSlewedMelody[0].data() },
            { SequencerEngine::PL_OCTAVE,    eng.pe.slewedOctave[0].data(),    eng.pe.pubSlewedPolyOctave[0].data(),    eng.pe.preRemapSlewedOctave[0].data() },
            { SequencerEngine::PL_ACCENT,    eng.pe.slewedAccent[0].data(),    eng.pe.pubSlewedPolyAccent[0].data(),    eng.pe.preRemapSlewedAccent[0].data() },
            { SequencerEngine::PL_QMIX,      eng.pe.slewedQmix[0].data(),      eng.pe.pubSlewedPolyQmix[0].data(),      eng.pe.preRemapSlewedQmix[0].data() },
            { SequencerEngine::PL_VARIATION, eng.pe.slewedVariation[0].data(), eng.pe.pubSlewedPolyVariation[0].data(), eng.pe.preRemapSlewedVariation[0].data() },
            { SequencerEngine::PL_LEGATO,    eng.pe.slewedLegato[0].data(),    eng.pe.pubSlewedPolyLegato[0].data(),    eng.pe.preRemapSlewedLegato[0].data() },
        };
        for (int r = 0; r < 7; ++r)
            for (int st = 0; st < 32; ++st) {
                CHECKF(SI::polySlewed(eng.pe, rows[r].lane, 0, st) == rows[r].live[st],
                       "polySlewed(voice 0) is not row 0 of its lane's live array "
                       "(lane=%d step=%d)", rows[r].lane, st);
                CHECKF(SI::polySlewedPub(eng.pe, rows[r].lane, 0, st) == rows[r].pub[st],
                       "polySlewedPub(voice 0) is not row 0 of its lane's published array "
                       "(lane=%d step=%d)", rows[r].lane, st);
                CHECKF(SI::polyPreRemap(eng.pe, rows[r].lane, 0, st) == rows[r].pre[st],
                       "polyPreRemap(voice 0) is not row 0 of its lane's pre-remap array "
                       "(lane=%d step=%d)", rows[r].lane, st);
            }
        // The fixture must distinguish the three arrays and the rows, or the checks above
        // would pass whichever array a lane was wired to.
        CHECK(SI::polySlewed(eng.pe, 0, 0, 5) != SI::polySlewed(eng.pe, 0, 1, 5),
              "vacuous: rows 0 and 1 hold the same material");
        CHECK(SI::polySlewed(eng.pe, 0, 0, 5) != SI::polySlewedPub(eng.pe, 0, 0, 5),
              "vacuous: the live and published arrays hold the same values");
        CHECK(SI::polySlewed(eng.pe, 0, 0, 5) != SI::polyPreRemap(eng.pe, 0, 0, 5),
              "vacuous: pre-remap equals post-remap, so follow-CA collapses");
        CHECK(SI::polySlewed(eng.pe, SequencerEngine::PL_REST, 0, 5) !=
                  SI::polySlewed(eng.pe, SequencerEngine::PL_MELODY, 0, 5),
              "vacuous: two lanes hold the same material, so a wrong lane map would pass");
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
