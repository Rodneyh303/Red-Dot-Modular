#pragma once
// ─────────────────────────────────────────────────────────────────────────────
// SandsTopology — the single authority for Sands ownership / lock / editable /
// write-guard decisions. See docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md.
//
// STATUS (corrected 2026-11-30): CONSUMED. This is the live authority, read at 13
// sites across Monsoon.hpp, both Sands visuals, SandsModifierResolver, SpreadResolver,
// PatternEngine, MonsoonSandsManager and MonsoonExpanderManager. The previous comment
// here still said "STEP 2 SKELETON ... NOT YET CONSUMED anywhere, behaviour-inert",
// which was true when written and has been false for some time; it misled a session
// into reporting the consolidation as barely started. If you change what this file is,
// change this line with it.
//
// NOT ANSWERED HERE: whose TIMELINE a lane reads. The four questions below are about
// values and editor permissions. Lane-level time ownership (varlegLocalEast_ is the one
// existing instance) has no home in this authority yet - see the 2026-11-30 review in
// docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md and DELEGATION_AND_TIME.md.
//
// ALSO NOT ANSWERED HERE: the VOICE LANE and the MASK. owner(voice, editorLane) ranges
// over the 7 PROBABILITY lanes only. There are three lane TYPES (addendum 2026-11-30 in
// the plan doc): probability lanes (LOR + probability + spread + per-step values, owned
// per (voice,lane) via eastOwns), the voice lane (LOR + direction + cycle mode, one per
// voice, owned via the engine's voiceLorLocalEast_) and the mask (pattern + kind, one per
// voice, owned via maskLocalEast_; it borrows timing and owns no L/O/R). Four delegation
// stores in two homes - this one reads eastOwns from Monsoon, the other three live in the
// engine and this authority has never seen them. Do NOT fix that by making the voice lane
// an eighth LaneId: it has no probability, mask, spread or per-step values, so every
// probability loop would need to skip it, which is the privileged lane again in a new
// place. The plan's addendum sets out the tagged-lane-set direction instead.
//
// DESIGN DECISIONS (settled — see plan §5):
//  1. API speaks EDITOR LANE only; all engine/PE/mono-param conversions are baked
//     inside. Callers never convert.
//  2. Per-consumer construction; must stay lightweight (no allocation). The single
//     -source guarantee is in this one build path, not one shared instance.
//  3. Config enumerates ALL reachable combinations (collapse only in derivations).
//  4. writesEngine + the strand-write ledger extend to poly arrays + spread (5b).
//  5. Patch-load: rebuilt each control block, so it reflects loaded params; a debug
//     check should confirm config/owner on the first block after load.
//
// Ownership param convention (from ui/OwnerCell.hpp):
//   value  > 0.5  ==  LOCAL owns  (Mono on V1 / East on its voice)  → OUTLINE cell
//   value <= 0.5  ==  MACRO owns  (delegated to the shared base)    → FILLED  cell
//
// Voice numbering (VoiceResolver): voice 0 == V1 == the mono slot. Poly voices are
// 1..N here (kept as the editor "voice index"; map to banks via VoiceResolver when
// touching engine poly arrays — done inside this resolver, not by callers).
// ─────────────────────────────────────────────────────────────────────────────

#include <array>
#include <cstdint>
#include "VoiceLaneTypes.hpp"   // Element — the 9 ownable things on a voice

namespace dotModular {

struct SandsTopology {
    // Who can be the producer/owner/editor of a lane's base value.
    // SANDS CONSOLIDATION Step 7: MONO removed (Mono visual module killed in Step 6).
    enum class Role : uint8_t { NONE = 0, EAST, MACRO };

    // The NAMED configuration. SANDS CONSOLIDATION Step 7: simplified to 2-module
    // (East+Macro) reality. Dead MONO configs removed (was 8, now 4).
    enum class Config : uint8_t {
        EMPTY = 0,        // no Sands visual present
        EAST,             // East only (+ poly base active)
        MACRO_SOLE,       // Macro only (+ base), NO East visual
        EAST_PLUS_MACRO,  // East + Macro (+ base)
    };

    // ── Inputs the builder needs (filled by the caller; keeps this header free of
    //    the heavy widget headers / include cycles). Pure data. ────────────────
    struct Inputs {
        // SANDS CONSOLIDATION Step 7: monoPresent + monoV1Owner removed (Mono killed Step 6).
        bool eastPresent  = false;   // cachedEastSandsVisual    != nullptr
        bool macroPresent = false;   // cachedMacroSandsVisual   != nullptr
        bool polyBaseActive = false; // cachedPolyVoiceExpander != null && numPolyVoices >= 1
        int  polyVoiceCount = 0;     // engine.numPolyVoices

        // Ownership params. EDITOR-lane indexed, 7 lanes (MEL/OCT/QMIX/REST/ACC/VAR/LEG).
        //   eastV1Owner[l]      : East's   ownerDispId(l)  > 0.5  (true = East local-owns)
        //   eastPolyOwner[v][l] : East's   ownerId(v,l)    > 0.5  (true = East local-owns; v = voiceSlot, [0]=V1 unused)
        // std::array since 2026-11-30 (Rodney): these were the two bare C arrays the
        // ARRAY_CONTAINER_AUDIT allowlist was carrying, and the only reason the new
        // singleton rows below looked like they should match them. Every use is a plain
        // subscript, so the change is mechanical — in.eastPolyOwner[v][l] reads the same.
        std::array<bool, 7> eastV1Owner = { true, true, true, true, true, true, true };
        std::array<std::array<bool, 7>, 16> eastPolyOwner = {};   // default false → Macro-owned until set; caller fills when East present

        // ── The two SINGLETON elements' ownership (voice lane, mask) ───────────────
        // The probability lanes' ownership lives in Monsoon (editor.eastOwns, 16x7).
        // These two live in the ENGINE instead — voiceLorLocalEast_[v] and
        // maskLocalEast_[v] — which is why this authority has never been able to answer
        // for them: four delegation stores in TWO homes, and it only ever read one.
        // Same polarity as eastOwns: true = East local-owns, false = delegated to Macro.
        //   voiceLaneEastOwns[v] : engine voiceLorLocalEast_[v]   (LOR + direction + cycle mode)
        //   maskEastOwns[v]      : engine maskLocalEast_[v]       (painted pattern + kind)
        // Both voiceSlot-indexed (0 = V1, 1..15 = V2..V16), like eastPolyOwner's writer.
        // Defaults mirror the engine's: false, i.e. follow Macro.
        std::array<bool, 16> voiceLaneEastOwns = {};
        std::array<bool, 16> maskEastOwns      = {};

        // The engine→Inputs fill for the two singletons, the twin of
        // fillOwnersFromStore. Plain data in (two 16-bool arrays, no engine type) so the
        // rig can pin the whole matrix without constructing a SequencerEngine. The
        // !macroPresent short-circuit matches fillOwnersFromStore exactly: with nothing
        // to delegate TO, East owns every element and the stores go unread.
        // The FLOAT-store overload — the shape the live stores actually have.
        // Monsoon keeps editor.voiceLorLocalEast[16] and editor.maskLocalEastMask[16] as
        // floats (0 = follow Macro), the same convention pushMaskEditor's localEast arg
        // uses, so production fills from these directly rather than building bool copies.
        // != 0.f is the engine's own test (SequencerEngine.cpp: `localEast[v] != 0.f`).
        // THE ONE singleton-ownership law (CA4). A singleton element — the voice lane or the
        // mask — is East-owned when East is there AND either no Macro is there to cede to,
        // or the store says East keeps its own row. The no-Macro term is the escape that
        // makes "ownership cannot be ceded to a module that is not present" true.
        //
        // This is a named function because the ENGINE has to resolve ownership the same way.
        // SequencerEngine::eastOwnsElement reads voiceLorLocalEast_ / maskLocalEast_ as a
        // raw flag and is never told whether a Macro is attached, so the flag it is PUSHED
        // must already be the resolved answer. Monsoon's push sites call this; before CA4
        // they passed the raw store and the engine disagreed with this authority in two
        // states (East alone with the default flag: the UI edited East's row while
        // effectiveVoiceLor read Macro's; Macro alone with the flag left set from a saved
        // patch: the reverse). Pinned by test_voice_lane_owner_agreement.
        static constexpr bool singletonEastOwns(bool storeFlag, bool eastPresent,
                                                bool macroPresent) {
            return eastPresent && (!macroPresent || storeFlag);
        }

        void fillSingletonOwnersFromStore(const float* voiceLorLocalEast16,
                                          const float* maskLocalEastMask16,
                                          bool eastPresent, bool macroPresent) {
            if (!eastPresent) return;   // rows stay defaulted — the MACRO_SOLE semantics
            for (int v = 0; v < 16; ++v) {
                voiceLaneEastOwns[v] = singletonEastOwns(
                    voiceLorLocalEast16 && voiceLorLocalEast16[v] != 0.f, eastPresent, macroPresent);
                maskEastOwns[v]      = singletonEastOwns(
                    maskLocalEastMask16 && maskLocalEastMask16[v] != 0.f, eastPresent, macroPresent);
            }
        }

        void fillSingletonOwners(const bool* voiceLaneLocalEast16,
                                 const bool* maskLocalEast16,
                                 bool eastPresent, bool macroPresent) {
            if (!eastPresent) return;   // rows stay defaulted — the MACRO_SOLE semantics
            for (int v = 0; v < 16; ++v) {
                voiceLaneEastOwns[v] = singletonEastOwns(
                    voiceLaneLocalEast16 && voiceLaneLocalEast16[v], eastPresent, macroPresent);
                maskEastOwns[v]      = singletonEastOwns(
                    maskLocalEast16 && maskLocalEast16[v], eastPresent, macroPresent);
            }
        }

        // ── fillOwners — THE one store→Inputs ownership fill (CC_PROMPT_07) ─────────
        // Root cause it kills: MonsoonSandsManager::processDNA built its topology from
        // fillPresence ONLY (presence flags), so owner() answered these rows at their
        // STRUCT DEFAULTS — eastV1Owner all-true (V1 never delegated) and eastPolyOwner
        // all-false (EVERY poly (voice,lane) Macro-owned). warpDelegated_ followed, and
        // Macro's global curve reached every V2+ cell regardless of the OwnerCells while
        // East's own-slot warp was bypassed (the Macro→East leak + V1-vs-V2+ asymmetry).
        // This is the ONE implementation both managers call; the STEP 5b hand-roll in
        // MonsoonExpanderManager migrated onto it so the two topologies can never drift.
        //   ownerIsEast(voiceSlot, editorLane) — the store read (Monsoon::ownerIsEast(v,l),
        //   the boolean eastOwns store — no threshold since the boolean-model migration),
        //   voiceSlot convention (VoiceResolver): 0 = V1, 1..15 = V2..V16.
        //   eastPresent=false ⇒ rows stay defaulted (V1 local / poly Macro-when-Macro-
        //   present — the MACRO_SOLE semantics; nothing to fill from).
        template <typename Pred>
        void fillOwners(bool eastPresent, Pred&& ownerIsEast) {
            if (!eastPresent) return;
            for (int l = 0; l < 7; ++l) {
                eastV1Owner[l] = ownerIsEast(0, l);
                for (int v = 1; v < 16; ++v)
                    eastPolyOwner[v][l] = ownerIsEast(v, l);
            }
        }

        // Layer-2 home of the store→topo fill (ZAI_PROMPT_delegation_decision.md): the ONE
        // derivation every consumer uses. Plain-data in — the 112-bool eastOwns store, no
        // Monsoon — so the rig can pin the whole owner-flip matrix (test_ownership_flip).
        // BOOLEAN MODEL (Rodney, 2026-10-22): the store IS the boolean. The old
        // `> 0.5f` threshold existed only because the store was float — it is GONE; this
        // is now pure boolean algebra. !macroPresent keeps the no-Macro short-circuit
        // (rule case 1: nothing to delegate to ⇒ East owns every cell, store unread).
        void fillOwnersFromStore(const bool* eastOwns112, bool eastPresent, bool macroPresent) {
            fillOwners(eastPresent, [eastOwns112, macroPresent](int v, int l) {
                return !macroPresent || eastOwns112[v * 7 + l];
            });
        }
    };

    Config config = Config::EMPTY;
    Inputs in;     // kept for the derivations + debug

    // ── Construction (lightweight, allocation-free) ──────────────────────────
    static SandsTopology build(const Inputs& i) {
        SandsTopology t;
        t.in = i;
        t.config = classify(i);
        return t;
    }

    static Config classify(const Inputs& i) {
        // SANDS CONSOLIDATION Step 7: simplified to 2-module (East+Macro) — was 8 cases, now 4.
        const bool e = i.eastPresent, x = i.macroPresent;
        if (!e && !x) return Config::EMPTY;
        if ( e && !x) return Config::EAST;
        if (!e &&  x) return Config::MACRO_SOLE;
        return Config::EAST_PLUS_MACRO;   // e && x
    }

    // ── OWNS(voice, editorLane) — the single source of ownership ──────────────
    // voice 0 = V1/mono slot. Editor order: 0 MEL, 1 OCT, 2 QMIX, 3 REST, 4 ACC, 5 VAR, 6 LEG.
    // SANDS CONSOLIDATION Step 7: Mono branch removed — V1 owned by East or Macro.
    static constexpr int kPolyLanes = 7;   // MEL/OCT/QMIX/REST/ACC/VAR/LEG
    Role owner(int voice, int editorLane) const {
        if (editorLane < 0 || editorLane > 6) return Role::NONE;

        // V1 / mono slot.
        if (voice == 0) {
            if (in.eastPresent) {
                // East is the V1 editor. Per-lane: East or delegated-to-Macro.
                if (in.macroPresent && !in.eastV1Owner[editorLane]) return Role::MACRO;
                return Role::EAST;
            }
            if (in.macroPresent) return Role::MACRO;   // MACRO_SOLE owns V1
            return Role::NONE;
        }

        // Poly voices (voice >= 1, voiceSlot). eastPolyOwner is voiceSlot-indexed
        // ([0]=V1 unused, [1]=V2, ..., [15]=V16) — matches the writer.
        if (in.eastPresent) {
            if (voice < 1 || voice >= 16) return Role::NONE;
            if (in.macroPresent && !in.eastPolyOwner[voice][editorLane]) return Role::MACRO;
            return Role::EAST;
        }
        if (in.macroPresent) return Role::MACRO;   // Macro drives all poly voices when sole poly editor
        return Role::NONE;
    }

    // ── OWNS(voice, Element) — the SAME question over all NINE ownable things ──
    // The lane-indexed owner() above answers for the 7 probability lanes only. This one
    // answers for every element: those 7, plus the voice lane and the mask, which are
    // SINGLETONS per voice (one each) rather than members of a repeated set — see
    // Element in VoiceLaneTypes.hpp for why they are not an eighth and ninth LaneId.
    //
    // This is the step that puts all four delegation stores behind ONE authority. Before
    // it, probability-lane ownership came from Monsoon's eastOwns through this resolver
    // while the voice lane and mask were read straight off the engine's own flags at the
    // point of use, so nothing could ask "who owns this?" uniformly. The presence logic
    // is identical for all nine: no East means Macro owns if present and nothing owns
    // otherwise; with East, a cell is MACRO only when Macro is present AND the cell is
    // delegated.
    Role owner(int voice, dotModular::Element e) const {
        // DERIVED from the tier matrix: a per-(voice,lane) element routes to the
        // lane-indexed path above; the per-voice singletons fall through to the rows below.
        if (dotModular::ownershipTiersOf(e).perLane) return owner(voice, e.lane().l);
        if (voice < 0 || voice >= 16) return Role::NONE;
        const bool eastOwnsThis = e.isVoiceLane() ? in.voiceLaneEastOwns[voice]
                                                  : in.maskEastOwns[voice];
        if (in.eastPresent) {
            if (in.macroPresent && !eastOwnsThis) return Role::MACRO;
            return Role::EAST;
        }
        if (in.macroPresent) return Role::MACRO;
        return Role::NONE;
    }

    // ── Derived answers (PURE functions of config + owner) ────────────────────
    // EDITABLE(panel, voice, lane): may THIS panel's editor edit this cell?
    // A panel edits a cell iff it is the owner of that cell.
    bool editableOn(Role panel, int voice, int editorLane) const {
        return owner(voice, editorLane) == panel;
    }

    // LOCKED == the display-lock matrix == inverse of editable, PLUS the "nothing to
    // delegate to" case is still editable (handled by owner() returning the local
    // role when Macro absent). So locked iff this panel is NOT the owner but COULD
    // host this cell (i.e. the cell exists for that panel/voice).
    bool lockedOn(Role panel, int voice, int editorLane) const {
        Role o = owner(voice, editorLane);
        if (o == Role::NONE) return false;          // no cell here → not "locked", just absent
        return o != panel;                          // someone else owns it → locked on this panel
    }

    // WRITES_ENGINE(producer, voice, lane): may THIS producer write the engine
    // strand/poly value for this cell? Exactly one producer per cell — enforced at
    // runtime by SequencerEngine's strand-write ledger.
    bool writesEngine(Role producer, int voice, int editorLane) const {
        return owner(voice, editorLane) == producer;
    }

    // Convenience: the single producer for a cell (for ledger role tagging).
    Role engineWriter(int voice, int editorLane) const { return owner(voice, editorLane); }

    // The same three derived answers over Element. Written in terms of owner(voice,
    // Element) exactly as the lane-indexed ones are written in terms of owner(voice,
    // lane), so the voice lane and the mask cannot drift to a different rule.
    bool editableOn(Role panel, int voice, dotModular::Element e) const {
        return owner(voice, e) == panel;
    }
    bool lockedOn(Role panel, int voice, dotModular::Element e) const {
        Role o = owner(voice, e);
        if (o == Role::NONE) return false;   // no cell here → absent, not locked
        return o != panel;
    }
    bool writesEngine(Role producer, int voice, dotModular::Element e) const {
        return owner(voice, e) == producer;
    }
    Role engineWriter(int voice, dotModular::Element e) const { return owner(voice, e); }

    // ── TIME(voice, element) — whose TIMELINE this element walks ───────────────
    // The fifth question the plan doc's review block asks for. It is NOT the same
    // question as owner(): a delegated probability lane uses the timing of its owner
    // (Rodney's ruling — "lane uses timing of its owner"), but the MASK owns no L/O/R at
    // all. The mask borrows the VOICE LANE's timing through the one abs1 window read in
    // outputMaskPasses, so its time owner is whoever owns the voice lane, and
    // maskEastOwns decides only its pattern and kind (ruling, 2026-11-30).
    //
    // varlegLocalEast_ is the remaining instance that has no home here: it delegates
    // POSITION per (voice, lane) to the retired Mono tier. It retires onto this question
    // by migration rather than as a special fix — not done in this commit.
    Role timeOwner(int voice, dotModular::Element e) const {
        if (e.borrowsTiming()) return owner(voice, dotModular::Element::voiceLane());
        return owner(voice, e);
    }
};

} // namespace dotModular
