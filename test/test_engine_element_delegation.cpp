// test_engine_element_delegation — the engine's element -> delegation-flag mapping, and its
// agreement with SandsTopology.
//
// WHAT THIS IS FOR. Ten sites in the engine used to read voiceLorLocalEast_ / maskLocalEast_
// raw, each repeating "take the East-tier value or the Macro-tier value for this voice":
// voiceCycleModeEffective_, effectiveVoiceLor, effectiveVoiceLorLive, effectiveVoicePreview,
// macroLaneRepVoice, voiceFrameReadsFullPhrase, voiceBaseIsRange, effectiveOverlayPattern,
// outputMaskPasses, effectiveOutputMask. They now all ask eastOwnsElement(v, Element), so ONE
// place maps an element to the flag that carries it.
//
// THE ASYMMETRY THIS PINS. The engine carries a flag for exactly TWO of the nine ownable
// elements — the voice lane and the mask. Probability lanes have none: their per-(voice,lane)
// ownership is resolved at the control tier and arrives as a resolved VALUE in
// lorStore_[v][lane]. So eastOwnsElement must answer FALSE for a probability lane, and in
// particular must NOT fall through to the voice lane's flag. Falling through would answer a
// different question while reading plausibly — which is precisely how the VAR/LEG position
// delegation survived four separate passes at unifying voices and lanes.
//
// THE AGREEMENT PIN. The engine does not DECIDE delegation; the managers resolve it and push
// it. So the engine's answer must match SandsTopology::owner(voice, Element) fed the same
// flags. If the two ever disagree, the engine and the panels are describing different
// ownership — the class of bug that made V1 uneditable under Mono+Macro.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "SandsTopology.hpp"
#include <cstdio>
#include <array>

using dotModular::VoiceResolver;
using dotModular::Element;
using dotModular::LaneId;
using dotModular::SandsTopology;
using Role = SandsTopology::Role;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

// Push the mask tier for every voice: localEast[v] decides mask ownership.
static void pushMask(SequencerEngine& eng, const bool* localEastPerVoice) {
    uint64_t macroBits[1] = { dotModular::kMaskLenMask };
    float macroKind = 0.f, macroFollowR = 0.f;
    uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
    for (int v = 0; v < 16; ++v) {
        eastBits[v] = dotModular::kMaskLenMask;
        eastKind[v] = 0.f; eastFollowR[v] = 0.f;
        localEast[v] = localEastPerVoice[v] ? 1.f : 0.f;
    }
    eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
}

int main() {
    std::printf("test_engine_element_delegation: one element -> flag mapping, agreeing with topology\n");
    char msg[220];

    // Two deliberately DIFFERENT patterns, so no check can pass by the two flags coinciding.
    bool voiceLaneEast[16] = {}, maskEast[16] = {};
    for (int v = 0; v < 16; ++v) {
        voiceLaneEast[v] = (v % 3) == 0;   // 0,3,6,9,12,15
        maskEast[v]      = (v % 4) == 1;   // 1,5,9,13
    }

    SequencerEngine eng; eng.reset(); eng.numPolyVoices = 15;
    for (int v = 0; v < 16; ++v)
        eng.setVoiceLorLocalEast(VoiceResolver::slot(v + 1), voiceLaneEast[v]);
    pushMask(eng, maskEast);

    // ── 1. Each singleton reports its OWN flag ──────────────────────────────────────────
    {
        bool vlOK = true, mkOK = true, independent = false;
        for (int v = 0; v < 16; ++v) {
            if (eng.eastOwnsElement(v, Element::voiceLane()) != voiceLaneEast[v]) vlOK = false;
            if (eng.eastOwnsElement(v, Element::mask())      != maskEast[v])      mkOK = false;
            if (voiceLaneEast[v] != maskEast[v]) independent = true;
        }
        CHECK(vlOK, "the voice lane reports voiceLorLocalEast_ for every voice");
        CHECK(mkOK, "the mask reports maskLocalEast_ for every voice");
        CHECK(independent, "the two patterns differ somewhere, so neither check can pass by coincidence");
    }

    // ── 2. A probability lane has NO engine flag, and does NOT fall through ─────────────
    // The discriminating leg. With the voice lane East-owned, a fall-through implementation
    // (`return voiceLorLocalEast_[v]`) would answer TRUE here and look entirely reasonable.
    {
        bool allFalse = true, anyVoiceLaneEast = false;
        for (int v = 0; v < 16; ++v) {
            if (voiceLaneEast[v]) anyVoiceLaneEast = true;
            for (const LaneId& lane : dotModular::allLanes())
                if (eng.eastOwnsElement(v, Element::probLane(lane))) allFalse = false;
        }
        CHECK(allFalse, "every probability lane answers FALSE — the engine holds no per-lane flag");
        CHECK(anyVoiceLaneEast,
              "at least one voice IS East-owned, so a fall-through to the voice lane's flag "
              "would have answered TRUE above and been caught");
    }

    // ── 3. Out-of-range voices answer false, not a stray read ───────────────────────────
    {
        CHECK(!eng.eastOwnsElement(-1, Element::voiceLane()), "voice -1: false");
        CHECK(!eng.eastOwnsElement(16, Element::mask()),      "voice 16: false");
        CHECK(!eng.eastOwnsElement(999, Element::voiceLane()), "voice 999: false");
    }

    // ── 4. voiceLorFollowsMacro is the negation, routed through the same predicate ───────
    {
        bool ok = true;
        for (int v = 0; v < 16; ++v)
            if (eng.voiceLorFollowsMacro(VoiceResolver::slot(v + 1)) != !voiceLaneEast[v]) ok = false;
        CHECK(ok, "voiceLorFollowsMacro is exactly !eastOwnsElement(v, voiceLane())");
    }

    // ── 5. THE AGREEMENT PIN: the engine's view == SandsTopology's ──────────────────────
    // Feed topology the same flags through its own fill, with both panels present (so
    // delegation is actually reachable — with no Macro, topology short-circuits to East).
    {
        SandsTopology::Inputs in;
        in.eastPresent = true; in.macroPresent = true;
        in.polyBaseActive = true; in.polyVoiceCount = 15;
        in.fillSingletonOwners(voiceLaneEast, maskEast, true, true);
        SandsTopology topo = SandsTopology::build(in);

        bool agreeVL = true, agreeMK = true;
        for (int v = 0; v < 16; ++v) {
            const bool engVL  = eng.eastOwnsElement(v, Element::voiceLane());
            const bool topoVL = (topo.owner(v, Element::voiceLane()) == Role::EAST);
            if (engVL != topoVL) agreeVL = false;
            const bool engMK  = eng.eastOwnsElement(v, Element::mask());
            const bool topoMK = (topo.owner(v, Element::mask()) == Role::EAST);
            if (engMK != topoMK) agreeMK = false;
        }
        CHECK(agreeVL, "voice lane: the engine's flag and SandsTopology::owner agree for all 16 voices");
        CHECK(agreeMK, "mask: the engine's flag and SandsTopology::owner agree for all 16 voices");

        // And the mask's TIME follows the voice lane, not the mask's own flag — the ruling
        // from 2026-11-30. Checked where the two flags DISAGREE, or it proves nothing.
        int disagreeing = 0, timeOK = 0;
        for (int v = 0; v < 16; ++v) {
            if (voiceLaneEast[v] == maskEast[v]) continue;
            ++disagreeing;
            const bool engVL = eng.eastOwnsElement(v, Element::voiceLane());
            if ((topo.timeOwner(v, Element::mask()) == Role::EAST) == engVL) ++timeOK;
        }
        std::snprintf(msg, sizeof msg,
            "mask TIME follows the voice lane's owner at all %d voices where the two flags disagree (%d ok)",
            disagreeing, timeOK);
        CHECK(disagreeing > 0 && timeOK == disagreeing, msg);
    }

    // ── 6. Flipping a flag moves the answer (the mapping is live, not a snapshot) ───────
    {
        const int v = 4;
        const bool before = eng.eastOwnsElement(v, Element::voiceLane());
        eng.setVoiceLorLocalEast(VoiceResolver::slot(v + 1), !before);
        CHECK(eng.eastOwnsElement(v, Element::voiceLane()) == !before,
              "flipping voiceLorLocalEast_ flips the voice lane's answer");
        CHECK(eng.eastOwnsElement(v, Element::mask()) == maskEast[v],
              "and does NOT move the mask's answer — the two elements are independent");
        eng.setVoiceLorLocalEast(VoiceResolver::slot(v + 1), before);
    }

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
