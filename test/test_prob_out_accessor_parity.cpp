// test_prob_out_accessor_parity — CA6: every channel of a probability OUT must be produced
// by ONE law.
//
// THE DEFECT (CONCEPT_ODR_AUDIT.md CA6, confirmed in Rack by Rodney 2026-11-30): East's
// probability OUT shows neither spread nor warp on channel 0, and both on channels 1+.
// VoiceResolver::laneProbability — the accessor the OUT loop calls — dispatches to two
// different implementations by voice:
//
//     if (isMono(v)) return eng.masterLaneProbability(lane);     // -> MacroOwn lens
//     if (isPoly(v)) return eng.polyLaneProbability(lane, slot); // -> pe.warpRow(...)
//
// with different spread terms (macroOwnSpread[l] vs cachedPolySpread[v][l]) and different
// warp terms (warpDisplayMixMacroOwn, Macro's global cell, vs the real warp mirror).
// macroOwnSpread is written ONLY by publishGlobalProduce_, whose guard is
// `hasMacro && macroVis` — so with East alone it is never written and ch0's spread term is
// definitionally zero.
//
// WHAT THIS ASSERTS, AND WHY IT IS NOT THE EXISTING HARNESS'S ASSERTION.
// test_lane_voice_uniformity hunts this very class, loops all 16 voiceSlots x 7 lanes, names
// "V1 asymmetry" among the cells it exercises, and is GREEN with an empty manifest. It asserts
// per-CELL VALUE identity: write a distinct value into one cell, check the consumer reads it
// and no other cell moved. Every cell here is correct. What differs is which ACCESSOR the
// consumer calls.
//
// So this suite asserts ACCESSOR PARITY instead, and the formulation matters: NOT that ch0 and
// ch1 hold the same VALUE — they are different voices with different data, and they should
// differ — but that they RESPOND TO THE SAME INPUTS. Perturb East's spread: both move, or
// neither does. Perturb warp: the same. A channel that ignores an input every other channel
// honours is the defect, whatever its value.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "SpreadInterp.hpp"
#include <cstdio>
#include <cmath>

using dotModular::VoiceResolver;
using dotModular::LaneId;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

static bool moved(float a, float b) { return std::fabs(a - b) > 1e-6f; }

// The rig: the published-slewed snapshots effectiveProbability reads, plus the per-cell rows
// warpRow reads, seeded with per-voice-DISTINCT material so a spread amount has somewhere to
// interpolate toward. Deliberately avoids a fixture that is zero at (v=0, step=0) — the first
// attempt at this used (v*5 + s*3) % 16, which is exactly 0 there, and masterLaneStep() returns
// 0, so every ch0 read came back 0.00000 and looked like a different bug.
static void seed(SequencerEngine& eng, int lane) {
    for (int v = 0; v < 16; ++v)
        for (int s = 0; s < 32; ++s) {
            const float x = 0.25f + 0.01f * (float)(v * 7 + s);
            eng.pe.pubSlewedPolyRhythm[v][s] = x;
            eng.pe.polyRandom(VoiceResolver::slot(v + 1), LaneId{lane})[s] = x;
        }
    eng.pe.cachedSpreadInitialized = true;
}

// The accessor the OUT loop actually calls, per channel: ch index -> voice number.
static float outChannel(const SequencerEngine& eng, int ch, int lane) {
    dotModular::VoiceResolver resolver(eng);
    return resolver.laneProbability(ch + 1, lane);   // ch0 -> voice 1, ch1 -> voice 2
}

int main() {
    std::printf("test_prob_out_accessor_parity: every channel of a prob OUT obeys ONE law (CA6)\n");
    const int L = SequencerEngine::PL_REST;
    char msg[260];

    // ── 1a. SPREAD, ANCHOR-V1 MODE: invariance is the LAW, not the defect ───────────────
    // Reproduce-first caught this and it is worth recording, because the obvious reading of
    // Rodney's scope trace ("ch0 shows no spread") is wrong for half of it. In anchor-V1 mode
    // spread interpolates each poly voice TOWARD V1, so V1 is the fixed point: the display
    // lens resolves interpolate(monoPub, monoPub, sp) and SpreadInterp::applyMono — the AUDIO
    // law — resolves interpolate(t, t, sp) with the same collapsed endpoints. Both are
    // spread-invariant at any amount. ch0 standing still here MATCHES the audio, so it is not
    // CA6, and a "fix" that made the out move would put the out and the audio into
    // disagreement. What this leg pins is that the two stay together.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seed(eng, L);
        eng.pe.spreadTargetMode[L] = 0;                  // anchor V1
        const int  st  = eng.masterLaneStep(L);
        const float ch0_before   = outChannel(eng, 0, L);
        const float audio_before = redDot::SpreadInterp::applyPoly(eng.pe, L, 0, st, 0.f);
        eng.pe.setPolySpread(0, L, 0.9f);
        const float ch0_after   = outChannel(eng, 0, L);
        const float audio_after = redDot::SpreadInterp::applyPoly(eng.pe, L, 0, st, 0.9f);

        std::snprintf(msg, sizeof msg,
            "ANCHOR-V1 SPREAD: the out (%.5f -> %.5f) and the audio law applyMono "
            "(%.5f -> %.5f) agree about V1 being the spread fixed point",
            ch0_before, ch0_after, audio_before, audio_after);
        CHECK(moved(ch0_before, ch0_after) == moved(audio_before, audio_after), msg);
        CHECK(!moved(audio_before, audio_after),
              "ANCHOR-V1 SPREAD precondition: applyMono really is invariant, so the line "
              "above is pinning agreement on invariance and not on movement");
    }

    // ── 1b. SPREAD, FOLLOW-CHANGE-ALLEY MODE: the case where V1's spread is LIVE ───────
    // "CA" here is CHANGE ALLEY, the module — not an abstract mode. spreadTargetMode == 1
    // means a Change Alley is driving the voice, which is an ordinary patch, not an edge
    // case. Under it the endpoints no longer collapse (own = the PRE-remap draw, target =
    // the POST-remap draw — resolveFollowCaSpread), so V1's spread amount does move V1's
    // value, in the audio and in the out alike. That makes the LENS observable: the Owner
    // lens takes its amount from spreadERef(0, lane) — what East authors — while MacroOwn
    // takes macroOwnSpread[lane], published only by Macro's publishGlobal. With East alone
    // that array is never written, so under MacroOwn ch0 cannot move no matter what East
    // does. This is the leg that fails on master.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seed(eng, L);
        eng.pe.spreadTargetMode[L] = 1;                  // follow CA
        // Separate the endpoints: pre-remap must differ from post-remap or the mix is a
        // self-target no-op again and the leg would pass vacuously.
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 32; ++s)
                eng.pe.preRemapSlewedRhythm[v][s] = 0.5f * eng.pe.pubSlewedPolyRhythm[v][s];

        const float ch0_before = outChannel(eng, 0, L);
        const float ch1_before = outChannel(eng, 1, L);

        for (int v = 0; v < 16; ++v) eng.pe.cachedPolySpread[v][L] = 0.9f;
        eng.pe.setPolySpread(0, L, 0.9f);                     // East's authored amount
        for (int v = 0; v < 16; ++v)
            eng.refreshPolyRandomCell(VoiceResolver::slot(v + 1), LaneId{L},
                                      eng.polyLaneStep(LaneId{L}, VoiceResolver::slot(v + 1)));
        const float ch0_after = outChannel(eng, 0, L);
        const float ch1_after = outChannel(eng, 1, L);

        const bool ch0Moved = moved(ch0_before, ch0_after);
        const bool ch1Moved = moved(ch1_before, ch1_after);
        std::snprintf(msg, sizeof msg,
            "FOLLOW-CA SPREAD PARITY: East spread 0 -> 0.9 moves ch0 (%d: %.5f -> %.5f) and "
            "ch1 (%d: %.5f -> %.5f) ALIKE — a channel ignoring an input the others honour is CA6",
            (int)ch0Moved, ch0_before, ch0_after, (int)ch1Moved, ch1_before, ch1_after);
        CHECK(ch0Moved == ch1Moved, msg);
        CHECK(ch0Moved, "FOLLOW-CA SPREAD: ch0 responds to EAST's authored spread — under the "
                        "MacroOwn lens its amount is macroOwnSpread, which East cannot write");
        CHECK(ch1Moved, "FOLLOW-CA SPREAD precondition: ch1 DOES respond to spread");
    }

    // ── 2. WARP PARITY ──────────────────────────────────────────────────────────────────
    // Same shape for warp. A bank is wired (production always wires one — Monsoon.cpp:883),
    // then one lane's curve is given a non-identity mix and the mirror rebuilt.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seed(eng, L);
        dotModular::WarpBank bank;
        eng.pe.setWarpBank(&bank);
        const float ch0_before = outChannel(eng, 0, L);
        const float ch1_before = outChannel(eng, 1, L);

        // Perturb ONLY the per-(voice,lane) slots — what an East user can actually author.
        // The global/delegated tier (globalWarpF/globalWarpW) is Macro's, editable from the
        // Macro panel, so it stays identity in the East-alone case this models. Setting BOTH
        // tiers is what made the first version of this leg pass spuriously: ch0 reads the
        // delegated tier, so seeding that tier handed it the answer.
        //
        // Depth alone is not enough either: a default bank is all-identity and
        // warpedValue == u for ANY w (test_warp_f_bank's S4 contract), so the MEMBER changes.
        using Idx = dotModular::WarpBank;
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l) {
                bank.warpF[Idx::index(v, l)] = dotModular::TriangularWarp{0.3};
                bank.warpW[Idx::index(v, l)] = 1.f;
            }
        eng.pe.rebuildWarpMirrorAll();
        const float ch0_after = outChannel(eng, 0, L);
        const float ch1_after = outChannel(eng, 1, L);

        const bool ch0Moved = moved(ch0_before, ch0_after);
        const bool ch1Moved = moved(ch1_before, ch1_after);
        std::snprintf(msg, sizeof msg,
            "WARP PARITY: a non-identity warp moves ch0 (%d: %.5f -> %.5f) and ch1 "
            "(%d: %.5f -> %.5f) ALIKE",
            (int)ch0Moved, ch0_before, ch0_after, (int)ch1Moved, ch1_before, ch1_after);
        CHECK(ch0Moved == ch1Moved, msg);
        CHECK(ch1Moved, "WARP PARITY precondition: ch1 DOES respond to warp");
    }

    // ── 3. The channels are allowed — expected — to DIFFER in value ──────────────────────
    // Guard against "fixing" parity by making every channel read the same voice. The whole
    // point of a poly prob OUT is that channel v carries voice v+1's own draw.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
        seed(eng, L);
        int distinct = 0;
        float seen[5] = {};
        for (int ch = 0; ch < 5; ++ch) {
            seen[ch] = outChannel(eng, ch, L);
            bool isNew = true;
            for (int j = 0; j < ch; ++j) if (!moved(seen[j], seen[ch])) isNew = false;
            if (isNew) ++distinct;
        }
        std::snprintf(msg, sizeof msg,
            "the channels still carry DIFFERENT voices' draws (%d distinct of 5) — parity is "
            "about responding to the same inputs, NOT about collapsing to one value",
            distinct);
        CHECK(distinct >= 4, msg);
    }

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
