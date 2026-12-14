#pragma once
#include <cstdint>   // uint64_t (QMIX_STREAM_KEY) — keep this header self-contained
//
// NOTE (include direction): ui/SandsGrid.hpp includes THIS header and asserts
// POLY_LANES/MONO_LANES/EAST_LANES against POLY_LANE_COUNT/EDITOR_LANE_COUNT —
// the dependency is one-way (SandsGrid → LaneMapping). LaneMapping must NEVER
// include SandsGrid back: it goes circular and neither side's constants exist
// yet where the other needs them.
//
// LaneMapping.hpp — SINGLE SOURCE OF TRUTH for the probability-lane index.
//
// THERE IS ONE ORDER. It is the UI order — what the editor shows top to bottom,
// which is what the player reasons about:
//
//        0 MELODY  1 OCTAVE  2 QMIX  3 VARIATION  4 LEGATO  5 REST  6 ACCENT
//
//     Two groups, each contiguous: PITCH (melody, octave, q-mix) at 0..2 and RHYTHM
//     (variation, legato, rest, accent) at 3..6. The rhythm group runs in the order of
//     Monsoon's big white knobs left to right, so the editor reads top-to-bottom the
//     way the panel reads left-to-right (Rodney, 2026-12-09).
//
// Editor lane == engine strand == param lane == store index. Every bridge table
// that used to convert between orderings has been DELETED rather than left
// unused, because they were all identity after the renumber and a dead table is
// how two generations of an order come to coexist (see the notes below).
//
// The names live in SandsLaneNames::EDITOR / EDITOR_LONG at the bottom of this
// header; the count is EDITOR_LANE_COUNT == POLY_LANE_COUNT == 7. Every live
// store is seven wide and indexed by this lane directly: editor.globalLor,
// editor.globalSpread[7], editor.macroAtten[448] (v*28 + lane*4 + col),
// editor.eastOwns[112] (v*7 + lane), the engine's lorStore_, and the Philox
// strand slots.
//
// HISTORY, because this header used to describe FOUR competing orders and that
// text long outlived the code (corrected 2026-12-09). The retired orders were:
// a six-lane editor order from before q-mix (MEL/OCT/REST/ACC/VAR/LEG); an
// engine strand order (rhythm/variation/legato/accent/melody/octave); a mono
// param bank order (REST/MEL/OCT/LEG/ACC/VAR); and a four-wide poly order
// (REST/MEL/OCT/ACC). All four are gone from live code. If you meet one of them
// in a comment, in an enum, or in a ternary that maps "new lane -> old block",
// it is a remnant and it is wrong — see docs/design/LANE_INDEX_UNIFICATION.md
// for the ones known to remain and what is being done about them.
//
// To change the order, edit the tables here only. There are no hand-rolled
// per-file lane arrays left to keep in sync, and lint_no_lane_strand_table.py
// plus lint_poly_lane_coverage.py exist to keep it that way.

namespace dotModular {

// Engine strand index (matches the readStrand() order in MonsoonSandsManager and
// the slot each engine.<strand>Len/Off/Rot occupies).
enum EngineStrand {
    // Renumbered to EDITOR order (MEL/OCT/QMIX/REST/ACC/VAR/LEG) with q-mix at index 2.
    // The switch(strand) accessors are keyed by NAME, so their behaviour is unchanged
    // by the renumber; editor lane == strand index (identity).
    // 2026-12-09 REORDER (Rodney): the rhythm group runs VAR/LEG/REST/ACC, so the lanes
    // read top-to-bottom in the same order as Monsoon's big white knobs left-to-right
    // (VARIATION, LEGATO, REST, ACCENT). Pitch group MEL/OCT/QMIX is unchanged at 0..2
    // and the rhythm group is still contiguous at 3..6, so nothing that reasons about
    // the two families by range is affected.
    STRAND_MELODY    = 0,
    STRAND_OCTAVE    = 1,
    STRAND_QMIX      = 2,   // Q-mix (quantizer mode: blend generated vs input melody)
    STRAND_VARIATION = 3,   // (was 5)
    STRAND_LEGATO    = 4,   // (was 6)
    STRAND_RHYTHM    = 5,   // REST (was 3)
    STRAND_ACCENT    = 6,   // (was 4)
    NUM_STRANDS      = 7,
};

// ERADICATION Phase 3b: MONO_LANE_TO_STRAND, MONO_PARAM_TO_EDITOR,
// EDITOR_TO_MONO_PARAM — ALL DELETED. They were identity ({0,1,2,3,4,5,6}).
// Editor lane == engine strand == param lane (lane-index unification).
// Call sites now use the lane index directly.

// ── OLD 4-wide poly bridge tables DELETED (q-mix regression, SANDS_LANE_INDEX_AUDIT) ──────────
// The pre-q-mix ENGINE_LANE_TO_EDITOR[4] = {2,0,1,3}, EDITOR_TO_ENGINE_LANE[4] = {1,2,0,3} and the
// SPREAD_LANE_TO_EDITOR alias to the former have been REMOVED. They had NO index for editor lane 2
// (q-mix), so any straggler using them made q-mix the one unselectable lane on East/Macro. Every live
// consumer now routes through the q-mix-aware *_QMIX tables below (verified: zero dotModular::-qualified
// reads of the bare names remain). Deleting them — not just leaving them unused — is the fix: the audit
// records this exact "two generations of the table coexist" class biting repeatedly. There is now ONE
// poly bridge (the _QMIX pair) and it is length-guarded by the static_asserts after it.

// ─────────────────────────────────────────────────────────────────────────────
// q-mix lane (ACTIVE — q-mix strand is now live) ───────────────────────────────
//
// q-mix is a FULL Sands lane: same LEN/OFF/ROT + spread + per-step editing + CV/attens +
// prob-out as MEL/OCT/REST/ACC. That parity is the ENTIRE POINT of adding it to the Sands
// editors. The ONE thing special about it: its values are drawn from q-mix's OWN Philox
// stream (STREAM_SOURCE_SELECT = 3, see dsp/PhiloxRng.hpp), not the shared rhythm/melody
// streams — so "which notes" (q-mix) decorrelates from "where they interleave" (melody).
//
// It inserts as editor lane 2 (after MEL/OCT), so every editor index at/after 2 shifts +1:
//     0 MEL  1 OCT  2 QMIX  3 REST  4 ACCENT  5 VARIATION  6 LEGATO
// q-mix is per-voice → it's a POLY lane too. Because it's a REAL lane with data, the DATA
// counts DO grow (SandsGrid MONO/EAST 6→7, POLY 4→5) — atomically with the engine
// q-mix strand + its param/per-voice arrays.
//
// Strand enum — editor-aligned (editor lane == strand index, identity). 2026-12-09: the rhythm
// four reordered to VAR/LEG/REST/ACC so the editor top-to-bottom matches Monsoon's big white
// knobs left-to-right. Pitch stays 0..2, rhythm stays contiguous 3..6:
//     STRAND_MELODY 0, OCTAVE 1, QMIX 2, VARIATION 3, LEGATO 4, RHYTHM 5, ACCENT 6; NUM 7
// STRAND_QMIX generates off STREAM_SOURCE_SELECT; every other strand off rhythm/melody.
constexpr int  QMIX_EDITOR_LANE = 2;    // q-mix's editor lane (and, editor-aligned, its strand)
constexpr int  POLY_NONE        = -1;   // (kept for legacy callers; no mono-only poly lane remains post-consolidation)
constexpr uint64_t QMIX_STREAM_KEY = 3; // == redDot::seed::STREAM_SOURCE_SELECT

// ERADICATION Phase 3b: ENGINE_LANE_TO_EDITOR_QMIX, EDITOR_TO_ENGINE_LANE_QMIX —
// DELETED. Identity since the lane-index unification (editor == engine == strand).
// Call sites now use the lane index directly.

// ─── LOR store-bank: the ONE canonical editor-lane → lorBase[] bank mapping ───
// The lorBase store (Monsoon.hpp editor.lorBase) is banked in EDITOR order — IDENTITY
// since the lane-index unification (editor == engine == strand):
//   MEL0 OCT1 QMIX2 VAR3 LEG4 REST5 ACC6.
// Historically VAR/LEG were appended past the poly lanes with hand-rolled literals
// (INVISIBLE to this header), which drifted when QMIX shifted the bank layout (VAR
// read QMIX's bank, LEG read VAR's) → the "editing QMIX also edits LEGATO / VAR-LEG
// edits don't take" bug class.
//
// ALL LOR-bank call sites (East lorBank(), Mono readStrand bLor, MonsoonExpanderManager
// poly VAR/LEG, save/load) MUST route through lorStoreBank() so a future lane-count
// change updates exactly one place and VAR/LEG can never drift again.
// THE lane count. This is the only literal in the tree; every other lane-count name is defined
// from it, so a change here moves all of them and none can be forgotten. Five names had the
// number written out separately -- POLY_LANE_COUNT, EDITOR_LANE_COUNT, SandsGrid's POLY_LANES,
// EAST_LANES and MONO_LANES, 244 uses between them -- each asserted against one neighbour but
// never against all, so a lane-count change could move some and leave others. The names are
// kept: they read correctly where they are used, and they fall together on their own when the
// Sands tiers merge into one module and there is only one family left to name.
// Rodney, 2026-12-14: "Yes collapse those too. DRY".
constexpr int POLY_LANE_COUNT = 7;   // MEL/OCT/QMIX/REST/ACC/VAR/LEG (SANDS CONSOLIDATION Step 1)
constexpr int EDITOR_LANE_COUNT = POLY_LANE_COUNT;  // all seven are poly now

// editorLane (0..6) → lorBase[] bank. Poly lanes map through the QMIX table; VAR/LEG map
// to themselves (banks 5/6), derived from POLY_LANE_COUNT so they track the poly count.
constexpr int lorStoreBank(int editorLane) {
    return editorLane;   // identity (lane-index unification: editor == engine == strand)
}
// varleg index (0=VAR,1=LEG) → lorBase[] bank. SANDS CONSOLIDATION Step 1: VAR/LEG are now
// regular poly lanes (editor 5/6), so route through lorStoreBank (the canonical table) rather
// than the old "POLY_LANE_COUNT + vl" append formula (which gave 7/8, not 5/6, post-widen).
constexpr int varlegStoreBank(int vl) { return lorStoreBank(3 + vl); }   // VAR 3, LEG 4 (were 5/6)

// Compile-time guards nailing the exact banks so any future renumber that forgets a call
// site trips here instead of in the field (the VAR/LEG banks that silently drifted for QMIX).
static_assert(lorStoreBank(0) == 0 && lorStoreBank(2) == 2 && lorStoreBank(3) == 3,
              "lorStoreBank is identity (lane-index unification: editor==engine)");
static_assert(lorStoreBank(3) == 3 && lorStoreBank(4) == 4, "VAR/LEG lorBase banks are 3/4");
static_assert(varlegStoreBank(0) == 3 && varlegStoreBank(1) == 4, "varleg banks: VAR3 LEG4");

// (laneSlot() REMOVED — it was the generators' ESLOT=[0,1,3,4...] preview-gap helper. q-mix is now
//  a plain lane at index 2 with full data + jacks, so there is no gap and no slot remap. Generators
//  index editor lanes 0..N directly.)

// ERADICATION Phase 3b: table static_asserts DELETED (tables deleted — identity).
// The identity invariant is now carried by lorStoreBank + toEngine/toEditor below.
static_assert((int)STRAND_QMIX == QMIX_EDITOR_LANE, "qmix is strand 2 (editor-aligned)");

// ─────────────────────────────────────────────────────────────────────────────
// STRONG LANE TYPES — make "editor lane vs engine lane" a COMPILE-TIME distinction.
//
// The recurring Sands bug ("the MELODY row modulates/labels REST") was ALWAYS the same
// shape: a lane index in EDITOR order (panel rows MEL,OCT,QMIX,REST,ACC) fed straight
// into an ENGINE-order store (REST,MEL,OCT,ACC,QMIX). Both were bare int, so the
// compiler couldn't see it and it only surfaced by hovering a knob in Rack.
//
// EditorLane / EngineLane are one-int strong typedefs:
//   • construct EXPLICITLY only (no int → EditorLane silently),
//   • do NOT convert to each other or to int implicitly (mixing them won't compile),
//   • expose .v to reach the raw index for the still-int-keyed store/port APIs,
//   • bridge ONLY through toEngine()/toEditor(), the single named conversion
//     (IDENTITY since the lane-index unification — the tables are deleted).
// Adoption is OPT-IN: existing int call sites keep compiling; UI code takes an
// EditorLane row and calls toEngine(row).v for the store. See test/test_lane_types.cpp.
struct EngineLane { int v; explicit constexpr EngineLane(int lane) : v(lane) {} };
struct EditorLane { int v; explicit constexpr EditorLane(int lane) : v(lane) {} };

// Editor row → engine lane. IDENTITY since the lane-index unification (editor ==
// engine == strand): all seven lanes map to themselves; out-of-range → POLY_NONE.
constexpr EngineLane toEngine(EditorLane el) {
    return EngineLane((el.v >= 0 && el.v < POLY_LANE_COUNT) ? el.v : POLY_NONE);
}
// Engine lane → editor row. IDENTITY (see toEngine).
constexpr EditorLane toEditor(EngineLane eng) {
    return EditorLane((eng.v >= 0 && eng.v < POLY_LANE_COUNT) ? eng.v : POLY_NONE);
}

// Lane-index unification: toEngine/toEditor are IDENTITY
static_assert(toEngine(EditorLane(0)).v == 0, "editor MELODY -> engine 0 (identity)");
static_assert(toEngine(EditorLane(2)).v == 2, "editor QMIX -> engine 2 (identity)");
static_assert(toEngine(EditorLane(3)).v == 3, "editor REST -> engine 3 (identity)");
static_assert(toEditor(toEngine(EditorLane(2))).v == 2, "editor->engine->editor round-trips (identity)");
static_assert(toEngine(EditorLane(5)).v == 5, "VAR identity");
static_assert(toEditor(toEngine(EditorLane(5))).v == 5, "VAR round-trips (identity)");
static_assert(toEditor(toEngine(EditorLane(6))).v == 6, "LEG round-trips (identity)");

// ─── NOTE: the poly engine order IS aligned to the editor order — DONE ───────
// The historical misalignment (poly engine 0 REST 1 MEL 2 OCT 3 ACC vs editor
// 0 MEL 1 OCT 2 QMIX 3 REST 4 ACC) was the sole reason the lane tables were
// non-identity and the source of the "MEL↔OCT↔REST circular permutation" bug
// class. The lane-index unification renumbered the PL_ enum to the editor/strand
// order, making EVERY lane mapping identity; the conversion tables were then
// deleted outright (Phase 3b) so a second generation can never coexist with the
// first. The RNG STREAM order (RHYTHM/MELODY/CA/SOURCE_SELECT) is a separate
// axis and does not follow lane order.

// ─────────────────────────────────────────────────────────────────────────────
// SandsLaneNames — the canonical lane-NAME tables. Phase 3b-3: absorbed from
// ui/SandsLaneNames.hpp (DELETED) so this header is the ONE lane descriptor —
// order, strong types, store banks AND names. Post-unification there is ONE
// order, hence ONE short + ONE long table; the old SPREAD / EDITOR_POLY
// aliases (identical content, separate names) are gone — index by the lane.
namespace SandsLaneNames {

    // SHORT names (jack labels, tooltips, config strings). Index == lane.
    // Sized by THIS header's own lane count — SandsGrid.hpp (which includes us)
    // asserts its MONO/POLY/EAST lane counts against EDITOR_LANE_COUNT, so the
    // tables and every consumer stay tied to one number at compile time.
    inline constexpr const char* EDITOR[EDITOR_LANE_COUNT] =
        { "MEL", "OCT", "QMIX", "VAR", "LEG", "REST", "ACC" };
    static_assert(sizeof(EDITOR) / sizeof(EDITOR[0]) == EDITOR_LANE_COUNT,
                  "EDITOR lane-name table length must equal EDITOR_LANE_COUNT");

    // LONG names (menus, editor row labels). Same order.
    inline constexpr const char* EDITOR_LONG[EDITOR_LANE_COUNT] =
        { "MELODY", "OCTAVE", "QMIX", "VARIATION", "LEGATO", "REST", "ACCENT" };
    static_assert(sizeof(EDITOR_LONG) / sizeof(EDITOR_LONG[0]) == EDITOR_LANE_COUNT,
                  "EDITOR_LONG lane-name table length must equal EDITOR_LANE_COUNT");

} // namespace SandsLaneNames

} // namespace dotModular
