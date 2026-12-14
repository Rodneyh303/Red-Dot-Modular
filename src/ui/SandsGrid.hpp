#pragma once
#include "../dsp/LaneMapping.hpp"   // POLY_LANE_COUNT / EDITOR_LANE_COUNT for the cross-header guard below
// ─────────────────────────────────────────────────────────────────────────────
// SandsGrid — the ONE lane grid shared by all three Sands visual expanders.
//
// Before this header there were THREE independent ladders:
//   Mono  : ROW_TOP=14, ROW_BOT=108, 6 lanes  → laneH 15.667, lane tops 14 / 29.67 / 45.33 / 61 …
//   East  : ED_Y=23 (=18+TAB_OFFSET), ED_H=48, 4 lanes → laneH 12, lane tops 23 / 35 / 47 / 59
//   Macro : identical to East
// East/Macro's 4 lanes are the SAME lanes as Mono's first 4 (MEL/OCT/REST/ACCENT), yet nothing
// lined up when the modules sat side by side.
//
// A common LANE_H = 13 mm (Option B) puts them on identical tops and clears the Marina Bay Sands
// art at the bottom. Q-mix is a PLAIN lane at index 2 — no special height, no gap:
//     lane tops 0..4 = 14, 27, 40, 53, 66  (all three)
//     Mono/East lanes 0..6 → 14 … 105       (7 × 13; ROW_BOT 105)
//     Macro      lanes 0..4 → 14 … 79        (5 × 13; ED_H 65)
//
// East/Macro's voice tabs (V1..V16, two rows) move ABOVE the grid, into 3..13 mm, so lane 0
// (MELODY) can start at 14 mm like Mono's. Their module logo therefore moves to the panel FOOTER.
//
// Mirror any change here in panel_src/gen_east_clean.py and panel_src/gen_macro_mono.py
// (both carry a RANGE_MM that must equal RANGE_LANE_H — the painted editor recess,
// lane dividers and every rowY()-anchored control shift down by it in lockstep).
// ─────────────────────────────────────────────────────────────────────────────
namespace dotModular {
namespace SandsGrid {

    static constexpr float LANE_TOP   = 14.f;   // top of lane 0 — identical on all three
    static constexpr float LANE_H     = 13.f;   // one lane height everywhere (Option B: 14→13)
    // q-mix is a full lane at index 2. Engine supports 7 strands (Phase 1 complete).
    // All three of these are dsp/LaneMapping.hpp's POLY_LANE_COUNT, the tree's one lane-count
    // literal, and are DEFINED from it so none can be forgotten in a lane-count change. The
    // include is one-way (SandsGrid -> LaneMapping), so this is the direction that works.
    static constexpr int   MONO_LANES = POLY_LANE_COUNT;  // MEL, OCT, QMIX, REST, ACCENT, VARIATION, LEGATO
    // SANDS CONSOLIDATION Step 1: VARIATION + LEGATO are now FULL poly lanes (no longer mono-only).
    // All three families (Mono/East/Macro) carry the full uniform 7-lane set.
    static constexpr int   POLY_LANES = POLY_LANE_COUNT;
    // EAST_LANES is POLY_LANES, and is DEFINED as it so the two cannot drift apart. It was a
    // second 7 written out longhand, left from when VARIATION and LEGATO were mono-only; the
    // Sands consolidation gave every family the same seven and nothing has distinguished them
    // since. The tree already carries the scars of them being separately spelled: a loop over
    // [POLY_LANES, EAST_LANES) that could never run an iteration, and a lane guard that was
    // always true (StraitsEastSandsVisual.cpp:1029 and :1421 record both).
    //
    // Nothing used to hold them equal. POLY_LANES was asserted against POLY_LANE_COUNT and
    // EAST_LANES against EDITOR_LANE_COUNT, two separate routes that both happened to reach 7 --
    // so adding a poly lane would have moved one and not the other, and East's direction
    // families would have quietly covered a different set from Macro's. Rodney, 2026-12-14:
    // "I dont think we need separate poly and east lane representation they should be the same."
    static constexpr int   EAST_LANES = POLY_LANES;

    // Voice-tab band, above the grid (East/Macro only). Two rows of 5mm: 3..13.
    static constexpr float TAB_TOP   = 3.f;
    static constexpr float TAB_ROW_H = 5.f;
    static constexpr float TAB_ROWS  = 2.f;
    static_assert(TAB_TOP + TAB_ROWS * TAB_ROW_H <= LANE_TOP,
                  "voice-tab band must finish above lane 0");

    // Editor column. CC_PROMPT_04 STEP 1: ED_X 88→97 — the w-level knob column takes the
    // old 88 slot LEFT of the grid on East+Macro (bars keep width; everything downstream
    // of the grid shifts +9 with it in the generators + widget headers).
    static constexpr float ED_X = 97.f;
    static constexpr float ED_W = 111.f;

    // ── the step cell's width, in MILLIMETRES ──
    // THE ONE AUTHORITY for "how wide is one step cell on the panel". It was this
    // expression written out at six sites in StraitsSandsMacroVisual.cpp and
    // StraitsEastSandsVisual.cpp, byte-identical, each sizing a widget to one cell.
    // Doubling ED_W for a 64-step grid would have had to be right in all six.
    //
    // EDGE_MM is the grid's left/right inset. Note it is 6 MILLIMETRES here, while
    // SandsVisualEditorV4::Layout::padding is 6 PIXELS — the same numeral in different
    // units, 6 mm being 17.7 px. The two are NOT the same quantity and neither is wrong:
    // Layout works in the widget's own pixel box (boxSize comes from box.size), this
    // works in panel millimetres. They give slightly different cell widths (9.13 px here
    // vs 9.87 px there at 32 steps) and that is visible nowhere today, because every
    // caller of this uses it for box.size ONLY and positions from a panel anchor's
    // centre, and because editor_recess paints horizontal lane separators and no
    // vertical step columns, so nothing drawn marks where a column should begin.
    //
    // So: use this to SIZE something to a cell in panel mm. Do NOT tile from the grid's
    // origin with it -- the origin is Layout's, 6 px in, and you would be 11.7 px out.
    // Layout::stepWidthF() is the authority for anything inside the editor widget.
    // ── the control-column cell widths ──
    // NOT the step pitch. Four DirCells and two OwnerCells used to size themselves with
    // stepWidthMm(STEP_COUNT), which made them 3.09 mm -- about 9 px -- and tied them to the
    // grid's column count, so a 64-step grid would have halved them again to 1.5 mm. Neither
    // cell has anything to do with how many steps the pattern has.
    //
    // The owner cell is PAINTED by dotmod_design.owner_block at cell_w_mm = 6.0, so its widget
    // was covering half its own drawn cell. That one is a mismatch with the art, and
    // test/lint_editor_width_authority.py now checks it against the generator.
    //
    // The direction cell is painted by nothing -- the widget IS the visual -- so its width is
    // a free choice. 6.5 mm is Rodney's "about doubled" and is also exactly the width of the
    // CRV popup-trigger button that used to sit beside it, so the column keeps the rhythm it
    // already had after that button is retired.
    static constexpr float DIR_CELL_W_MM   = 6.5f;
    static constexpr float OWNER_CELL_W_MM = 6.0f;

    static constexpr float EDGE_MM = 6.f;
    static constexpr float stepWidthMm(int stepCount) {
        return (stepCount > 0) ? (ED_W - 2.f * EDGE_MM) / (float)stepCount : 0.f;
    }
    // Pins the collapse: this reproduces the expression the six call sites spelled out,
    // bit for bit, rather than approximately. Each assert was mutated and rejected (the
    // 32-step one with /31.f, which fails "32-step pitch unchanged").
    static_assert(stepWidthMm(32) == (ED_W - 2.f * 6.f) / 32.f, "32-step pitch unchanged");
    static_assert(stepWidthMm(64) == (ED_W - 2.f * 6.f) / 64.f, "64-step pitch");
    static_assert(stepWidthMm(0) == 0.f, "a zero step count must not divide by zero");
    static_assert(stepWidthMm(32) > stepWidthMm(64), "more steps means narrower cells");

    // UNIFIED ADDRESSING Stage 3 (CC_PROMPT_UNIFIED_ADDRESSING_SPEC.md): the thin
    // VOICE-RANGE strip — a constant-block lane reserved at the TOP of the Sands grid
    // (the frame the probability lanes nest within), on the East + Macro editors only.
    // It shows the selected voice's effective read window (flat lit = in-range, dim =
    // out-of-range), animates with the engine's per-voice read cell, and is the drag-
    // authoring surface for the voice-LOR rows. The probability lanes keep their full
    // 13 mm — the editor BOX grows DOWN by the strip height instead (the gen scripts'
    // ED_H +RANGE_MM, rowY() +RANGE_MM in lockstep), so lane 0 starts at LANE_TOP +
    // RANGE_LANE_H and the strip occupies [LANE_TOP, LANE_TOP+RANGE_LANE_H).
    static constexpr float RANGE_LANE_H = 5.f;

    // (B) VOICE-LOR PARITY: the voice-row CONTROL line — the strip's own row of panel
    // hardware (3 L/O/R CV jacks + 3 attens + the SRC/DIR cells + the gate-mod jacks)
    // sits at the strip's vertical centre, the same columns as every lane. The
    // generators' VR_Y mirrors THIS (the RANGE_MM lockstep); the cells size to
    // RANGE_LANE_H·0.9 the way a lane's cells size to LANE_H·0.9.
    static constexpr float RANGE_ROW_Y = LANE_TOP + RANGE_LANE_H * 0.5f;   // 16.5

    static constexpr float monoBottom() { return LANE_TOP + MONO_LANES * LANE_H; }  // 105 (7×13)
    static constexpr float polyBottom() { return LANE_TOP + POLY_LANES * LANE_H; }  // 79  (5×13)
    static constexpr float monoHeight() { return MONO_LANES * LANE_H; }             // 91  (7×13)
    static constexpr float polyHeight() { return POLY_LANES * LANE_H; }             // 65  (5×13)
    // The EDITOR BOX heights (strip + lanes). East/Macro size the editor widget and the
    // painted recess with these; the lane area itself is still mono/polyHeight().
    static constexpr float monoBoxHeight() { return RANGE_LANE_H + monoHeight(); }  // 96 (5+7×13)
    static constexpr float polyBoxHeight() { return RANGE_LANE_H + polyHeight(); }  // 96 (5+7×13)

    // Lane centre for either family — the single formula both used separately before.
    //
    // THIS WAS WRONG BY RANGE_LANE_H and had no callers, which is why nobody caught it.
    // It read `LANE_TOP + (lane + 0.5f) * LANE_H`, putting lane 0 at 20.5. But LANE_TOP is the
    // top of the editor BOX, and the box opens with the voice-LOR strip: the lane area starts
    // at LANE_TOP + RANGE_LANE_H, so lane 0's centre is 25.5. Both box heights above already
    // say so (`RANGE_LANE_H + mono/polyHeight()`); only this accessor disagreed.
    // Fixed rather than deleted, so the two band geometries have one place to ask.
    static constexpr float laneAreaTop() { return LANE_TOP + RANGE_LANE_H; }           // 19
    static constexpr float laneRowY(int lane) {
        return laneAreaTop() + ((float)lane + 0.5f) * LANE_H;                          // 25.5, 38.5, ...
    }
    static constexpr float laneCentre(int lane) { return laneRowY(lane); }

    // The lane area must end where the editor box does, or the last lane hangs out of it.
    static_assert(laneAreaTop() + POLY_LANES * LANE_H == LANE_TOP + polyBoxHeight(),
                  "lane area + the LOR strip must be exactly the editor box");
    static_assert(laneRowY(0) > LANE_TOP + RANGE_LANE_H &&
                  laneRowY(0) < LANE_TOP + RANGE_LANE_H + LANE_H,
                  "lane 0's centre sits inside lane 0, below the LOR strip");

    // NOTE: q-mix is a PLAIN lane at index 2 — it uses LANE_H like every other lane. There is
    // deliberately NO q-mix-specific height/helpers. Lane ORDER + the q-mix strand live in
    // dsp/LaneMapping.hpp (single source of truth); this header owns only GEOMETRY.

} // namespace SandsGrid

// Cross-header guard: dsp/LaneMapping.hpp keeps its own POLY_LANE_COUNT/EDITOR_LANE_COUNT
// (so it stays include-light and can host lorStoreBank/varlegStoreBank). They MUST equal the
// SandsGrid geometry counts, or the LOR-bank helpers would silently mis-map VAR/LEG again.
// Assert equality here (this header pulls in both) so a future lane-count change to one side
// that forgets the other trips at compile time.
static_assert(SandsGrid::POLY_LANES == POLY_LANE_COUNT,
              "SandsGrid::POLY_LANES must match dsp/LaneMapping.hpp POLY_LANE_COUNT (lorStoreBank)");
static_assert(SandsGrid::MONO_LANES == EDITOR_LANE_COUNT,
              "SandsGrid::MONO_LANES must match dsp/LaneMapping.hpp EDITOR_LANE_COUNT");
static_assert(SandsGrid::EAST_LANES == EDITOR_LANE_COUNT,
              "SandsGrid::EAST_LANES must match dsp/LaneMapping.hpp EDITOR_LANE_COUNT");
// EAST_LANES is now DEFINED as POLY_LANES, so this one is a tautology today. It is kept
// deliberately: it is the line that fails if someone un-aliases EAST_LANES to give East its own
// count, which is the change that would silently make a shared Macro/East builder wrong for one
// of them. Three spellings of 7 remain in SandsGrid (POLY_LANES, EAST_LANES, MONO_LANES) and two
// in LaneMapping (POLY_LANE_COUNT, EDITOR_LANE_COUNT); MONO was left alone here because only the
// poly/east pair was asked for, and because "mono" may yet mean something other than "all seven".
static_assert(SandsGrid::EAST_LANES == SandsGrid::POLY_LANES,
              "East and poly lanes are ONE count — see the note at EAST_LANES");

} // namespace dotModular
