#pragma once
// SandsMacroHostBandGeometry — the Macro host band's stations, origin-relative.
//
// Same shape as SandsDistributionBandGeometry.hpp and for the same reason: a band is handed an
// x by the container and must place by mm arithmetic from it, because the container's panel has
// none of the standalone's named SVG anchors to look up.
//
// The numbers come from panel_src/gen_macro_mono.py (the generator that writes
// res/panels/StraitsSandsMacroVisual_48HP.svg) and from ui/SandsGrid.hpp. Where the two could
// disagree, SandsGrid wins -- it is the stated authority for the lane ladder, existing because
// "nothing lined up when the modules sat side by side".
//
// VERTICAL IS NOT ORIGIN-RELATIVE. A band shifts horizontally only; y is panel mm throughout,
// the same convention SandsDistributionBand::place() uses (its `at` lambda adds x0Mm to x and
// passes y straight through).

#include "ui/SandsGrid.hpp"

namespace redDot {
namespace sandsMacroHost {

// ── the panel the band re-hosts ──
// gen_macro_mono.py: W_MM 259.08, H_MM 128.5. The file is named _48HP and is 51 HP wide.
constexpr float PANEL_W_MM = 259.08f;
constexpr float PANEL_H_MM = 128.5f;

// ── columns, gen_macro_mono.py line 45 ──
constexpr float JACK_X[4]  = { 6.f, 15.f, 24.f, 33.f };     // CV jacks
constexpr float ATTEN_X[4] = { 43.f, 52.f, 61.f, 70.f };    // attenuverters
constexpr float SPREAD_X   = 80.f;
constexpr float WLEVEL_X   = 88.f;
constexpr float ED_X       = dotModular::SandsGrid::ED_X;   // 97
constexpr float ED_W       = dotModular::SandsGrid::ED_W;   // 111
constexpr float OWNER_X    = 214.f;
constexpr float DIR_X      = 221.f;
constexpr float DIR_MOD_X  = 238.f;
constexpr float PROB_OUT_X = 248.f;

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the chrome,
// so a band contributes only what it re-hosts. Matches SandsMacroHostBand's declared bounds,
// which the width arithmetic has been using since the port reservation landed.
constexpr float ORIGIN_MM     = JACK_X[0];                    // 6
constexpr float BAND_RIGHT_MM = PROB_OUT_X;                   // 248
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;    // 242 = 47.64 HP

// ── origin-relative stations: what place() adds to the x0Px it is handed ──
constexpr float jackXRel(int col)  { return JACK_X[col]  - ORIGIN_MM; }
constexpr float attenXRel(int col) { return ATTEN_X[col] - ORIGIN_MM; }
constexpr float spreadXRel()       { return SPREAD_X   - ORIGIN_MM; }
constexpr float wlevelXRel()       { return WLEVEL_X   - ORIGIN_MM; }
constexpr float editorXRel()       { return ED_X       - ORIGIN_MM; }   // 91
constexpr float ownerXRel()        { return OWNER_X    - ORIGIN_MM; }
constexpr float dirXRel()          { return DIR_X      - ORIGIN_MM; }
constexpr float dirModXRel()       { return DIR_MOD_X  - ORIGIN_MM; }
constexpr float probOutXRel()      { return PROB_OUT_X - ORIGIN_MM; }

// ── rows (panel mm, not origin-relative) ──
// Straight from SandsGrid so the editor's lanes land on the same ladder every Sands panel uses.
constexpr float TAB_TOP     = dotModular::SandsGrid::TAB_TOP;        // 3
constexpr float TAB_ROW_H   = dotModular::SandsGrid::TAB_ROW_H;      // 5
constexpr float TAB_ROWS    = dotModular::SandsGrid::TAB_ROWS;       // 2
constexpr float TAB_BAND_H  = TAB_ROWS * TAB_ROW_H;                  // 10
constexpr float LANE_TOP    = dotModular::SandsGrid::LANE_TOP;       // 14  (editor box top)
constexpr float RANGE_H     = dotModular::SandsGrid::RANGE_LANE_H;   // 5   (the voice-LOR strip)
constexpr float LANE_H      = dotModular::SandsGrid::LANE_H;         // 13
constexpr int   LANES       = dotModular::SandsGrid::POLY_LANES;     // 7
constexpr float ED_H        = dotModular::SandsGrid::polyBoxHeight();// 96 = 5 + 7x13
constexpr float RANGE_ROW_Y = dotModular::SandsGrid::RANGE_ROW_Y;    // 16.5 (the LOR hardware row)

constexpr float editorTopY()        { return LANE_TOP; }                      // 14
constexpr float editorBottomY()     { return LANE_TOP + ED_H; }               // 110
constexpr float tabTopY()           { return TAB_TOP; }                       // 3
constexpr float laneTopY(int lane)  { return LANE_TOP + RANGE_H + (float)lane * LANE_H; }
constexpr float laneCentreY(int l)  { return laneTopY(l) + LANE_H * 0.5f; }

// ── the algebra, asserted rather than trusted ──
static_assert(jackXRel(0) == 0.f,
              "the leftmost station must sit at the band's origin -- otherwise the band's first "
              "control is inset from the x the container hands it and every station is off by "
              "the same amount");
static_assert(ORIGIN_MM + BAND_WIDTH_MM == BAND_RIGHT_MM,
              "width must be the span between the stations, not a measured-once literal");
static_assert(editorXRel() + ED_W == BAND_RIGHT_MM - ORIGIN_MM - (PROB_OUT_X - (ED_X + ED_W)),
              "the editor's right edge plus the right-hand column gap must reach the band's "
              "right edge");
static_assert(TAB_TOP + TAB_BAND_H <= LANE_TOP,
              "the voice-tab band must finish above the editor box, as SandsGrid requires");
static_assert(editorBottomY() <= PANEL_H_MM,
              "the editor must fit on the panel");
static_assert(laneTopY(0) == LANE_TOP + RANGE_H,
              "lane 0 starts BELOW the voice-LOR strip -- the strip is reserved at the top of "
              "the grid and the box grows down by it (SandsGrid::RANGE_LANE_H)");
static_assert(laneCentreY(LANES - 1) < editorBottomY(),
              "the last lane's centre must be inside the editor box");

// Same ladder as every other Sands band. The editor's lanes and the Distribution band's knob
// rows are the two things that have to be level with each other on screen.
constexpr bool lanesFollowSandsGrid() {
    for (int l = 0; l < LANES; ++l)
        if (laneCentreY(l) != dotModular::SandsGrid::laneRowY(l)) return false;
    return true;
}
static_assert(lanesFollowSandsGrid(),
              "the editor's lanes must land on SandsGrid's ladder");

// The LOR strip's own hardware row sits at the strip's vertical centre, in the same columns as
// every lane (SandsGrid's "(B) VOICE-LOR PARITY"). Its jacks are r 3.9 mm per gen_macro_mono.py,
// so they are TALLER than the 5 mm strip and overhang it by 1.4 mm either side. That is the
// current geometry, not a defect introduced here -- the generator's recess starts at
// VR_Y - 3.9 - 1.2 to contain them. Recorded so the next reader does not "fix" the overhang by
// shrinking the jack.
constexpr float LOR_JACK_R_MM = 3.9f;
static_assert(LOR_JACK_R_MM * 2.f > RANGE_H,
              "the LOR row's jacks are wider than the strip they sit in -- if this stops being "
              "true the generator's recess inset (VR_Y - 3.9 - 1.2) is stale");

}  // namespace sandsMacroHost
}  // namespace redDot
