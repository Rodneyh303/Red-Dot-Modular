// test_topology_element_owner — SandsTopology answers OWNS and TIME for all NINE
// ownable elements, not just the 7 probability lanes.
//
// WHY. Before this, the authority read ONE of four delegation stores. Probability-lane
// ownership came from Monsoon's editor.eastOwns (16x7) through fillOwnersFromStore, while
// the voice lane (engine voiceLorLocalEast_) and the mask (engine maskLocalEast_) were
// read straight off the engine at the point of use. Two homes, so nothing could ask "who
// owns this?" uniformly — which is the structural reason varlegLocalEast_ and the voice
// lane survived four passes at unifying voices and lanes. See the 2026-11-30 addendum in
// docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md.
//
// The two laws this pins that are NOT just "more of the same":
//
//  1. The probability-lane path is UNCHANGED. owner(v, Element::probLane(l)) must equal
//     owner(v, l) for every one of the 16x7 cells, under every config and every owner
//     pattern. The Element overload is a widening of the question, not a new answer.
//
//  2. TIME is not OWNS. The mask owns no L/O/R — it borrows the voice lane's timing
//     through the single abs1 window read in outputMaskPasses. So a mask delegated to
//     Macro while the voice lane is East still walks EAST's timeline, and maskEastOwns
//     decides only its pattern and kind (Rodney's ruling, 2026-11-30). This is the case
//     that would silently go wrong if timeOwner were written as a copy of owner.
//
// Compile: header-only (no engine). Registered in test/run_all.sh.
#include "dsp/SandsTopology.hpp"
#include <cstdio>

using dotModular::SandsTopology;
using dotModular::Element;
using dotModular::LaneId;
using Role = SandsTopology::Role;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

// A rig at one of the four configs, with every probability cell East-owned unless the
// caller says otherwise, and the two singletons set explicitly.
static SandsTopology rig(bool east, bool macro, bool voiceLaneEast, bool maskEast,
                         bool probEast = true) {
    SandsTopology::Inputs in;
    in.eastPresent = east;
    in.macroPresent = macro;
    in.polyBaseActive = true;
    in.polyVoiceCount = 15;
    for (int l = 0; l < 7; ++l) {
        in.eastV1Owner[l] = probEast;
        for (int v = 1; v < 16; ++v) in.eastPolyOwner[v][l] = probEast;
    }
    bool vl[16], mk[16];
    for (int v = 0; v < 16; ++v) { vl[v] = voiceLaneEast; mk[v] = maskEast; }
    in.fillSingletonOwners(vl, mk, east, macro);
    return SandsTopology::build(in);
}

static const char* roleName(Role r) {
    switch (r) { case Role::NONE: return "NONE"; case Role::EAST: return "EAST"; default: return "MACRO"; }
}

int main() {
    std::printf("test_topology_element_owner: OWNS and TIME over all 9 elements\n");
    char msg[220];

    // ── 1. The probability-lane path is byte-identical ───────────────────────────────────
    // Swept over both owner patterns and all four configs, every voice, every lane. If the
    // Element overload ever stops delegating to the lane-indexed owner(), this catches it.
    {
        bool allSame = true;
        for (int east = 0; east < 2; ++east)
        for (int macro = 0; macro < 2; ++macro)
        for (int probEast = 0; probEast < 2; ++probEast) {
            SandsTopology t = rig(east, macro, true, true, probEast);
            for (int v = 0; v < 16; ++v)
                for (int l = 0; l < 7; ++l)
                    if (t.owner(v, Element::probLane(LaneId(l))) != t.owner(v, l)) allSame = false;
        }
        CHECK(allSame, "owner(v, Element::probLane(l)) == owner(v, l) for all 16x7 under every config");
    }

    // ── 2. The two singletons follow the same presence logic ────────────────────────────
    {
        // EMPTY: nothing present, nothing owned.
        SandsTopology empty = rig(false, false, true, true);
        CHECK(empty.owner(3, Element::voiceLane()) == Role::NONE, "EMPTY: nobody owns the voice lane");
        CHECK(empty.owner(3, Element::mask())      == Role::NONE, "EMPTY: nobody owns the mask");

        // MACRO_SOLE: Macro owns both, whatever the stored flags said.
        SandsTopology macroSole = rig(false, true, true, true);
        CHECK(macroSole.owner(3, Element::voiceLane()) == Role::MACRO, "MACRO_SOLE: Macro owns the voice lane");
        CHECK(macroSole.owner(3, Element::mask())      == Role::MACRO, "MACRO_SOLE: Macro owns the mask");

        // EAST alone: East owns both — there is nothing to delegate TO. This is the
        // short-circuit that keeps a solo East panel editable (the combineSpread escape).
        SandsTopology eastOnly = rig(true, false, false, false);
        CHECK(eastOnly.owner(3, Element::voiceLane()) == Role::EAST,
              "EAST alone: East owns the voice lane even with the flag saying delegate (nothing to delegate to)");
        CHECK(eastOnly.owner(3, Element::mask()) == Role::EAST,
              "EAST alone: East owns the mask even with the flag saying delegate");
    }

    // ── 3. The two singletons delegate INDEPENDENTLY ────────────────────────────────────
    // They are separate stores and separate switches: the voice lane can be East-owned
    // while the mask is delegated, and the reverse.
    {
        SandsTopology a = rig(true, true, /*voiceLane=*/true,  /*mask=*/false);
        CHECK(a.owner(5, Element::voiceLane()) == Role::EAST,  "voice lane East while the mask is delegated");
        CHECK(a.owner(5, Element::mask())      == Role::MACRO, "mask delegated while the voice lane is East");

        SandsTopology b = rig(true, true, /*voiceLane=*/false, /*mask=*/true);
        CHECK(b.owner(5, Element::voiceLane()) == Role::MACRO, "voice lane delegated while the mask is East");
        CHECK(b.owner(5, Element::mask())      == Role::EAST,  "mask East while the voice lane is delegated");
    }

    // ── 4. TIME is not OWNS — the mask borrows the voice lane's timeline ────────────────
    // The case that matters: mask delegated to Macro, voice lane owned by East. The mask's
    // PATTERN is Macro's, but its TIMING is East's, because the only timing it reads is the
    // abs1 window off effectiveVoiceLor, which follows the voice lane's delegation.
    {
        SandsTopology t = rig(true, true, /*voiceLane=*/true, /*mask=*/false);
        CHECK(t.owner(5, Element::mask())     == Role::MACRO, "the delegated mask's PATTERN is Macro's");
        CHECK(t.timeOwner(5, Element::mask()) == Role::EAST,  "but its TIMING is East's — it borrows the voice lane's");
        CHECK(t.timeOwner(5, Element::mask()) == t.owner(5, Element::voiceLane()),
              "mask time owner IS the voice lane's owner, by construction");

        // And the reverse, so the pin is not accidentally satisfied by a constant.
        SandsTopology u = rig(true, true, /*voiceLane=*/false, /*mask=*/true);
        CHECK(u.owner(5, Element::mask())     == Role::EAST,  "the East-owned mask's PATTERN is East's");
        CHECK(u.timeOwner(5, Element::mask()) == Role::MACRO, "but its TIMING follows the DELEGATED voice lane");
    }

    // ── 5. TIME == OWNS for everything that owns its own timing ─────────────────────────
    // "A lane uses the timing of its owner" — so for the 7 probability lanes and the voice
    // lane the two questions coincide. Only the mask separates them.
    {
        bool coincide = true, maskIsTheOnlyOne = true;
        for (int east = 0; east < 2; ++east)
        for (int macro = 0; macro < 2; ++macro)
        for (int vlE = 0; vlE < 2; ++vlE)
        for (int mkE = 0; mkE < 2; ++mkE) {
            SandsTopology t = rig(east, macro, vlE, mkE);
            for (int v = 0; v < 16; ++v)
                for (const Element& e : dotModular::allElements()) {
                    const bool same = (t.timeOwner(v, e) == t.owner(v, e));
                    if (!e.borrowsTiming() && !same) coincide = false;
                    // The mask may coincide too (when both switches agree) — what must
                    // never happen is a NON-mask element differing.
                    if (!same && !e.isMask()) maskIsTheOnlyOne = false;
                }
        }
        CHECK(coincide, "TIME == OWNS for every element that owns its timing (the 7 lanes + the voice lane)");
        CHECK(maskIsTheOnlyOne, "the mask is the ONLY element whose TIME can differ from its OWNS");
    }

    // ── 6. Every element gets a real answer when both panels are present ────────────────
    // An ownership loop over allElements() must not find a hole: nine answers, none NONE.
    {
        SandsTopology t = rig(true, true, true, true);
        int answered = 0;
        for (const Element& e : dotModular::allElements())
            if (t.owner(7, e) != Role::NONE) ++answered;
        std::snprintf(msg, sizeof msg,
            "EAST_PLUS_MACRO: all 9 elements have an owner (got %d of %d)",
            answered, (int)dotModular::allElements().size());
        CHECK(answered == (int)dotModular::allElements().size(), msg);
    }

    // ── 7. The derived answers agree with owner() over Element ──────────────────────────
    // editableOn / lockedOn / writesEngine must stay functions of owner() for the two
    // singletons exactly as they are for the lanes — one rule, not a second one.
    {
        SandsTopology t = rig(true, true, /*voiceLane=*/true, /*mask=*/false);
        for (const Element& e : dotModular::allElements()) {
            const Role o = t.owner(9, e);
            CHECK(t.editableOn(o, 9, e), "the owner can edit its own element");
            CHECK(!t.lockedOn(o, 9, e),  "an element is not locked on the panel that owns it");
            CHECK(t.writesEngine(o, 9, e), "the owner is the engine writer for its element");
            const Role other = (o == Role::EAST) ? Role::MACRO : Role::EAST;
            CHECK(!t.editableOn(other, 9, e), "the non-owner cannot edit");
            CHECK(t.lockedOn(other, 9, e),    "the element is locked on the non-owner's panel");
            CHECK(t.engineWriter(9, e) == o,  "engineWriter agrees with owner");
        }
    }

    // ── 8. fillSingletonOwners is voiceSlot-indexed, per voice ──────────────────────────
    // Per-voice delegation has to actually vary per voice — a fill that broadcast one
    // value would pass every check above.
    {
        SandsTopology::Inputs in;
        in.eastPresent = true; in.macroPresent = true;
        bool vl[16] = {}, mk[16] = {};
        vl[0] = true; vl[15] = true;     // V1 and V16 keep their voice lane
        mk[3] = true;                     // only V4 keeps its mask
        in.fillSingletonOwners(vl, mk, true, true);
        SandsTopology t = SandsTopology::build(in);
        CHECK(t.owner(0,  Element::voiceLane()) == Role::EAST,  "V1 voice lane East (slot 0)");
        CHECK(t.owner(15, Element::voiceLane()) == Role::EAST,  "V16 voice lane East (slot 15)");
        CHECK(t.owner(7,  Element::voiceLane()) == Role::MACRO, "V8 voice lane delegated — the fill is per voice");
        CHECK(t.owner(3,  Element::mask())      == Role::EAST,  "V4 mask East (slot 3)");
        CHECK(t.owner(0,  Element::mask())      == Role::MACRO, "V1 mask delegated — masks vary independently of voice lanes");
    }

    // ── 9. Out-of-range voices answer NONE, not a stray read ────────────────────────────
    {
        SandsTopology t = rig(true, true, true, true);
        CHECK(t.owner(-1, Element::voiceLane()) == Role::NONE, "voice -1: NONE, no out-of-range read");
        CHECK(t.owner(16, Element::mask())      == Role::NONE, "voice 16: NONE, no out-of-range read");
        std::snprintf(msg, sizeof msg, "voice 99 reports NONE (got %s)", roleName(t.owner(99, Element::mask())));
        CHECK(t.owner(99, Element::mask()) == Role::NONE, msg);
    }

    // ── 10. The FLOAT-store overload (wired into production 2026-11-30) ─────────────────
    // The live stores are floats — Monsoon's editor.voiceLorLocalEast[16] and
    // editor.maskLocalEastMask[16], 0 = follow Macro — so production fills from
    // fillSingletonOwnersFromStore rather than building bool copies. It must agree with the
    // bool form exactly, and must use the engine's own test (`!= 0.f`), not a > 0.5
    // threshold: the engine does `localEast[v] != 0.f` when it pushes, so a stored 0.25 is
    // East-owned in the engine and has to be East-owned here too.
    {
        float vlF[16] = {}, mkF[16] = {};
        bool  vlB[16] = {}, mkB[16] = {};
        for (int v = 0; v < 16; ++v) {
            const bool vlOn = (v % 3) == 0, mkOn = (v % 4) == 1;
            // deliberately NOT 1.0f: 0.25 is non-zero but below any 0.5 threshold
            vlF[v] = vlOn ? 0.25f : 0.f;   vlB[v] = vlOn;
            mkF[v] = mkOn ? 1.0f  : 0.f;   mkB[v] = mkOn;
        }
        SandsTopology::Inputs inF; inF.eastPresent = true; inF.macroPresent = true;
        inF.fillSingletonOwnersFromStore(vlF, mkF, true, true);
        SandsTopology::Inputs inB; inB.eastPresent = true; inB.macroPresent = true;
        inB.fillSingletonOwners(vlB, mkB, true, true);
        SandsTopology tF = SandsTopology::build(inF), tB = SandsTopology::build(inB);
        bool agree = true, sawQuarter = false;
        for (int v = 0; v < 16; ++v) {
            if (tF.owner(v, Element::voiceLane()) != tB.owner(v, Element::voiceLane())) agree = false;
            if (tF.owner(v, Element::mask())      != tB.owner(v, Element::mask()))      agree = false;
            if (vlF[v] == 0.25f) { sawQuarter = true;
                if (tF.owner(v, Element::voiceLane()) != Role::EAST) agree = false; }
        }
        CHECK(agree, "the float overload agrees with the bool form for all 16 voices, both singletons");
        CHECK(sawQuarter, "a 0.25 store value was actually exercised (non-zero but under 0.5)");

        // The no-Macro short-circuit survives the overload: nothing to delegate to, East owns.
        SandsTopology::Inputs solo; solo.eastPresent = true; solo.macroPresent = false;
        float zeros[16] = {};
        solo.fillSingletonOwnersFromStore(zeros, zeros, true, false);
        SandsTopology tS = SandsTopology::build(solo);
        CHECK(tS.owner(4, Element::voiceLane()) == Role::EAST,
              "East alone: the float overload still short-circuits to East on an all-zero store");
        CHECK(tS.owner(4, Element::mask()) == Role::EAST,
              "East alone: same for the mask");
    }

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
