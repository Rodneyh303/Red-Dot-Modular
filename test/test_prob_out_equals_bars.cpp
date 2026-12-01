// test_prob_out_equals_bars — a probability OUT jack must carry the VALUE its own module's
// bars display for the same cell. Not "responds to the same inputs" — the same number.
//
// WHY THIS REPLACES THE PARITY FORMULATION (Rodney, 2026-12-01).
// test_prob_out_accessor_parity asserted that every channel of a port moves when an input
// moves. That caught CA6 (ch0 on Macro's lens, ignoring East's spread and warp), but it is
// too weak to catch the larger case sitting next to it: East's bars read
// effectiveProbability(Owner) while East's OUT read polyLaneProbability -> pe.warpRow for
// ch1..ch15 — the CONSUMPTION mirror. Both respond to spread and to warp, so response parity
// passes; the two just report different numbers, composed from different snapshots.
//
// The jack and the bars are the same question: the GENERATED probability after spread, warp,
// LOR, slew, scrub and Change Alley, plus their modulation. The threshold the engine later
// compares it against is consumption and is not this signal. So the pin is value equality.
//
// WHAT IS DELIBERATELY *NOT* ASSERTED: that Macro's value equals East's value. Under lane
// delegation they are legitimately different numbers for the same cell — that is what
// delegation means. Each view is checked against ITS OWN bars, and the two views are asserted
// to differ somewhere, or the equality checks would pass under either lens and discriminate
// nothing.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "SandsProbView.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <cmath>
#include <type_traits>

using dotModular::VoiceResolver;
using dotModular::LaneId;
using dotModular::SandsProbView;

static int failures = 0;
static int checks   = 0;
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

// Per-voice-distinct material in the published snapshots the composition reads, plus the
// per-cell rows, so a lens or a snapshot choice is observable rather than washed out.
static void seed(SequencerEngine& eng) {
    for (int v = 0; v < 16; ++v)
        for (int s = 0; s < 32; ++s) {
            const float x = 0.21f + 0.009f * (float)(v * 7 + s);
            eng.pe.pubSlewedPolyRhythm[v][s]    = x;
            eng.pe.pubSlewedPolyMelody[v][s]    = x * 0.93f;
            eng.pe.pubSlewedPolyOctave[v][s]    = x * 0.71f;
            eng.pe.pubSlewedPolyAccent[v][s]    = x * 1.07f;
            eng.pe.pubSlewedPolyQmix[v][s]      = x * 0.83f;
            eng.pe.pubSlewedPolyVariation[v][s] = x * 0.61f;
            eng.pe.pubSlewedPolyLegato[v][s]    = x * 0.52f;
            for (int l = 0; l < 7; ++l)
                eng.pe.polyRandom(VoiceResolver::slot(v + 1), LaneId{l})[s] = x * (0.9f + 0.01f * (float)l);
        }
    eng.pe.cachedSpreadInitialized = true;
}

int main() {
    std::printf("test_prob_out_equals_bars: an OUT jack carries the value its own bars show\n");

    SequencerEngine eng; eng.reset();
    eng.numPolyVoices = 8;
    eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
    seed(eng);

    // Two tiers with DIFFERENT amounts, so the lens is observable. East authors the owner
    // tier; Macro's publishGlobal authors macroOwnSpread. Negative on one side because the
    // V1 anchor no-op holds only at spread >= 0.
    for (int l = 0; l < 7; ++l) {
        eng.pe.setPolySpread(0, l, -0.18f - 0.04f * (float)l);
        eng.macroOwnSpread[l]  =  0.52f - 0.03f * (float)l;
        for (int v = 0; v < 16; ++v) eng.pe.cachedPolySpread[v][l] = -0.18f - 0.04f * (float)l;
    }

    const auto macro = SandsProbView::forMacro(eng);
    const auto east  = SandsProbView::forEast(eng);

    // ── 0. (retired) THE DEFECT, MEASURED ──────────────────────────────────────────────
    // Before the rewiring this leg compared East's production out path
    // (VoiceResolver::laneProbability, which sent ch1..ch15 to polyLaneProbability ->
    // pe.warpRow, the CONSUMPTION mirror) against East's bars. It failed on 105 of 112
    // cells — exactly 15 voices x 7 lanes, V1's seven agreeing because CA6's fix had
    // already moved ch0 onto the Owner lens. Both consumers now read SandsProbView, so
    // there is no second path left to compare; legs 1-3 are the standing guard.

    // ── 1. EAST: the OUT value IS the bars value, at the step the OUT sampled ───────────
    // East's OUT reports the cell each voice is on (sampleNow). East's bars render every
    // step of the row through at(). At the OUT's step the two must be the same number.
    // Before this change ch1..ch15 came from pe.warpRow and this leg failed on them.
    {
        int compared = 0;
        for (int voice = 1; voice <= 16; ++voice)
            for (int l = 0; l < 7; ++l) {
                const auto s = east.sampleNow(voice, LaneId{l});
                if (s.step < 0) continue;
                const float bars = east.at(VoiceResolver::slot(voice), LaneId{l}, s.step);
                CHECKF(s.value == bars,
                       "EAST: out != bars (voice=%d lane=%d step=%d: out %.9g vs bars %.9g) "
                       "— the jack and the strip beside it disagree about one cell",
                       voice, l, s.step, (double)s.value, (double)bars);
                ++compared;
            }
        CHECKF(compared == 16 * 7, "vacuous: compared %d cells, expected 112", compared);
    }

    // ── 2. MACRO: the same, under Macro's own view ──────────────────────────────────────
    {
        int compared = 0;
        for (int voice = 1; voice <= 16; ++voice)
            for (int l = 0; l < 7; ++l) {
                const auto s = macro.sampleNow(voice, LaneId{l});
                if (s.step < 0) continue;
                const float bars = macro.at(VoiceResolver::slot(voice), LaneId{l}, s.step);
                CHECKF(s.value == bars,
                       "MACRO: out != bars (voice=%d lane=%d step=%d: out %.9g vs bars %.9g)",
                       voice, l, s.step, (double)s.value, (double)bars);
                ++compared;
            }
        CHECKF(compared == 16 * 7, "vacuous: compared %d cells, expected 112", compared);
    }

    // ── 3. EVERY CHANNEL OF A PORT OBEYS ONE LAW (the CA6 shape, as value equality) ─────
    // The CA6 defect was ch0 alone on a different lens. Asserted here as: every channel's
    // OUT value equals what the SAME view computes for it. A channel on a foreign lens
    // fails this even if it happens to respond to the same inputs.
    {
        for (int l = 0; l < 7; ++l)
            for (int ch = 0; ch < 16; ++ch) {
                const int voice = ch + 1;
                const auto s = east.sampleNow(voice, LaneId{l});
                if (s.step < 0) continue;
                const float direct = eng.effectiveProbability(
                    VoiceResolver::slot(voice), LaneId{l}, s.step,
                    SequencerEngine::ProbLens::Owner);
                CHECKF(s.value == direct,
                       "EAST ch%d lane %d left its own view (%.9g vs %.9g) — one channel of "
                       "one port on another law is CA6",
                       ch, l, (double)s.value, (double)direct);
            }
    }

    // ── 4. THE DISCRIMINATOR: the two views must differ somewhere ──────────────────────
    // With the tiers seeded differently, Macro's view and East's view of the same cell are
    // different numbers. If they ever collapse, legs 1-3 would pass under either lens and
    // this suite would be measuring nothing.
    {
        int differ = 0, total = 0;
        for (int voice = 1; voice <= 16; ++voice)
            for (int l = 0; l < 7; ++l)
                for (int step = 0; step < 16; ++step) {
                    const float m = macro.at(VoiceResolver::slot(voice), LaneId{l}, step);
                    const float e = east.at(VoiceResolver::slot(voice), LaneId{l}, step);
                    if (std::fabs(m - e) > 1e-7f) ++differ;
                    ++total;
                }
        CHECKF(differ > 0,
               "vacuous: Macro's view and East's view agree on all %d cells — the two tiers "
               "collapsed, so the equality legs above cannot tell the lenses apart", total);
        // And they must NOT differ everywhere for a trivial reason like one view being all
        // zeros: assert both views produce some non-zero spread of values.
        float mn = 2.f, mx = -1.f;
        for (int voice = 1; voice <= 16; ++voice)
            for (int l = 0; l < 7; ++l) {
                const float e = east.at(VoiceResolver::slot(voice), LaneId{l}, 3);
                if (e < mn) mn = e;
                if (e > mx) mx = e;
            }
        CHECKF(mx - mn > 1e-6f,
               "vacuous: East's view is flat across every voice and lane (%.9g) — the fixture "
               "gives the composition nothing to distinguish", (double)mn);
    }

    // ── 5. THE LENS IS NOT NAMEABLE AT A CALL SITE ─────────────────────────────────────
    // Structural, not behavioural: SandsProbView's constructor is private, so the only ways
    // to obtain one are forMacro/forEast. A consumer cannot pick a lens, which is what made
    // CA6 expressible. static_assert rather than a runtime check.
    static_assert(!std::is_constructible<SandsProbView, const SequencerEngine&,
                                         SequencerEngine::ProbLens>::value,
                  "SandsProbView must be mint-only: a call site that can name a lens can name "
                  "the wrong one, which is CA6");
    CHECK(macro.lens() == SequencerEngine::ProbLens::MacroOwn, "forMacro is the MacroOwn view");
    CHECK(east.lens()  == SequencerEngine::ProbLens::Owner,    "forEast is the Owner view");

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
