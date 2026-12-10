#pragma once

#include <string>
#include "ui/FoldColumnGroupCore.hpp"
#include "ui/SandsGrid.hpp"
// SandsDistributionBandGeometry — the Distribution panel's stations, ORIGIN-RELATIVE.
//
// WHY THIS EXISTS. SandsDistributionExpander places its controls by ANCHOR LOOKUP: it reads
// param_dexp / input_dexpmod / param_dfocus out of its own panel SVG. A band cannot do that.
// Hosted in a container, the panel on screen is the CONTAINER's SVG, which has none of those
// anchors, so a band has to place by mm arithmetic from the x the container gives it. That is
// the anchor-vs-mm split FOLD_CONTAINER_ARCHITECTURE describes, and this header is the mm
// half for Distribution.
//
// THE BUG THIS SHAPE AVOIDS. The Sends band first reported BAND_RIGHT_MM -- an ABSOLUTE right
// edge that already contains the band's left inset -- as its extent, and the container added
// basePx on top. 40 HP became 42 and the minimum rose with it, because the inset was counted
// twice. So: every station here is relative to ORIGIN_MM, the band's own leftmost content,
// and the extent is a WIDTH. station(first) == 0 is asserted below rather than assumed.
//
// Mirrored from panel_src/gen_sands_distribution.py. test/lint_dist_band_geometry.py reads
// both this header and res/panels/SandsDistribution_dark.svg and fails if the formulas here
// do not reproduce every authored anchor position, so these are checked against the art
// rather than against the generator's source or against themselves.

namespace redDot {
namespace sandsDist {

// ── the grid ──
constexpr int   LANES     = 7;      // one row per Sands strand
constexpr int   NPAR      = 8;      // p1, p2, tilt, level, mass, warp, gaploc, gapsize

// ── authored stations, in panel mm (gen_sands_distribution.py) ──
constexpr float PANEL_HP   = 52.f;
constexpr float PANEL_W_MM = PANEL_HP * 5.08f;    // 264.16
constexpr float FOCUS_X    = 12.5f;               // lane focus button cx
constexpr float FOCUS_SIZE_MM = 5.4f;             // the focus button's width/height (the builder's box.size)
constexpr float FOCUS_HALF_MM = FOCUS_SIZE_MM / 2.f;   // 2.7 — how far the button reaches left of FOCUS_X
constexpr float KNOB_X0    = 20.f;                // knob column cx = KNOB_X0 + col * KNOB_DX
constexpr float KNOB_DX    = 10.f;
constexpr float JACK_X0    = 100.f;               // mod-jack cx = JACK_X0 + col * JACK_DX
constexpr float JACK_DX    = 8.4f;
constexpr float EDITOR_X0  = 164.f;               // the curve editor the widget hosts itself
constexpr float EDITOR_X1  = PANEL_W_MM - 4.f;    // 260.16
// ── the lane ladder: SandsGrid's, not this panel's ──
// These were 27.0 and 12.6, taken from the SandsDistributionExpander's own 52 HP panel. That
// is right for the standalone and wrong in a container: the Macro host band's editor puts its
// seven lanes on SandsGrid's ladder, and side by side the two drifted by up to 1.5 mm across
// the lanes -- a knob row not quite level with the lane it belongs to. Which is the exact
// thing SandsGrid was written to stop ("nothing lined up when the modules sat side by side").
//
// So the band follows SandsGrid and the standalone expander keeps its own panel. A band is not
// its standalone: it is one column of a shared grid, and the grid wins.
constexpr float ROW_TOP    = dotModular::SandsGrid::laneRowY(0);   // 25.5 (was 27.0)
constexpr float ROW_PITCH  = dotModular::SandsGrid::LANE_H;        // 13.0 (was 12.6)

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the
// chrome, so a band contributes only what it re-hosts.
constexpr float ORIGIN_MM     = FOCUS_X;                      // 12.5
// The leftmost widget is the focus button, placed by its CENTRE at FOCUS_X == ORIGIN_MM. So its
// left edge sits FOCUS_HALF_MM (2.7) LEFT of the origin: content that pokes out of the band's
// declared span. ORIGIN_MM stays the authored anchor (lint_dist_band_geometry.py checks that),
// and the descriptor carries FOCUS_HALF_MM as the band's left overhang so the container tiles
// 2.7 mm of extra room on the left and starts the content that far in -- the focus button then
// clears the Macro host band's prob-out jacks to its left. See FoldBandDescriptor::leftOverhangMm.
constexpr float BAND_RIGHT_MM = EDITOR_X1;                    // 260.16
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;    // 247.66 = 48.75 HP

// ── origin-relative stations: what place() adds to the x0Px it is handed ──
constexpr float focusXRel()         { return FOCUS_X - ORIGIN_MM; }
constexpr float knobXRel(int col)   { return KNOB_X0 + (float)col * KNOB_DX - ORIGIN_MM; }
constexpr float jackXRel(int col)   { return JACK_X0 + (float)col * JACK_DX - ORIGIN_MM; }
constexpr float editorX0Rel()       { return EDITOR_X0 - ORIGIN_MM; }
constexpr float editorWidthMm()     { return EDITOR_X1 - EDITOR_X0; }
constexpr float rowY(int lane)      { return ROW_TOP + (float)lane * ROW_PITCH; }

// ── COLUMN GROUPS: what shows and hides together ──────────────────────────────────────────
// Rodney, 2026-12-04, naming this band specifically: "options to show/hide attenuverter
// columns and distribution related columns". The 56 mod jacks are 64 mm of panel -- about
// 12.6 HP -- and someone adjusting the eight parameter knobs is not patching all 56 at once.
//
// The ids PERSIST (the hidden set is saved state): never renumber, never reuse, append at end.
enum ColGroup : int {
    kColFocus    = 0,   // the 7 lane-focus dots
    kColKnobs    = 1,   // 8 parameter knob columns, 56 store-backed knobs
    kColModJacks = 2,   // 8 mod-jack columns, 56 inputs
    kColEditor   = 3,   // the curve editor's reserved span -- ALWAYS ON
    kColCount    = 4,
};
constexpr float COL_GROUP_X[kColCount] = { FOCUS_X, KNOB_X0, JACK_X0, EDITOR_X0 };

// THE BOUND IS BAND_RIGHT_MM HERE, unlike the Macro host band's.
// There the rightmost thing on the band is a jack COLUMN, so its centre-to-centre
// BAND_RIGHT_MM would have given the last group zero width and the bound had to reach past it.
// Here the rightmost thing is the editor, and EDITOR_X1 is PANEL_W_MM - 4: a real content
// edge, not a centre. So the band's own right edge is already the right bound.
constexpr float COL_BOUND_MM = BAND_RIGHT_MM;

// A column inside a group keeps its offset from the group's leftmost, so a group moves as one
// block and the authored spacing inside it survives.
constexpr float colMemberXRel(float authoredMemberX, int group) {
    return authoredMemberX - COL_GROUP_X[group];
}
constexpr float colGroupLastMemberRelMm(int g) {
    return g == kColKnobs    ? (float)(NPAR - 1) * KNOB_DX      // 70
         : g == kColModJacks ? (float)(NPAR - 1) * JACK_DX      // 58.8
         : 0.f;
}

// Which group owns which port, written ONE WAY ONLY (id -> group); the per-group lists are
// derived by scanning it, as on the Macro host band. All 56 mod inputs are the jack columns'.
constexpr int MOD_IN_COUNT = LANES * NPAR;                       // 56
constexpr int inputColGroup(int localIn) {
    return (localIn >= 0 && localIn < MOD_IN_COUNT) ? kColModJacks : -1;
}

// Which column group a panel ANCHOR belongs to (the siteFromBand groupOf, §3): prefix-matched
// on the standalone's own anchor names, so the band and the standalone read the SAME SVG by the
// SAME names. The builder places exactly these three families (param_dfocus_ / param_dexp_ /
// input_dexpmod_); kColEditor reserves span but has no builder-placed anchor, so nothing maps to
// it. A name the band does not place returns -1, which siteFromBand turns into "not shown here".
// ONE definition: the band's transform and test/test_sands_band_site both call this, so the
// name->group map cannot drift into a second copy.
inline int colGroupOfAnchor(const std::string& name) {
    if (name.rfind("param_dfocus_", 0) == 0)  return kColFocus;
    if (name.rfind("param_dexp_", 0) == 0)     return kColKnobs;
    if (name.rfind("input_dexpmod_", 0) == 0)  return kColModJacks;
    return -1;
}

// ── the column algebra, asserted ──
constexpr bool colGroupsAscending() {
    for (int i = 1; i < kColCount; ++i)
        if (!(COL_GROUP_X[i] > COL_GROUP_X[i - 1])) return false;
    return true;
}
static_assert(colGroupsAscending(),
              "column groups must be in ascending x -- FoldColumnGroupCore's widths are gaps to "
              "the NEXT group, so an unsorted table would fail safe to the authored panel and "
              "silently disable show/hide");
static_assert(COL_GROUP_X[0] == ORIGIN_MM,
              "the first group must start at the band's origin");
static_assert(COL_BOUND_MM > COL_GROUP_X[kColCount - 1],
              "the bound must be past the last group, not on it");

constexpr float colGapSum() {
    float s = 0.f;
    for (int i = 0; i + 1 < kColCount; ++i) s += COL_GROUP_X[i + 1] - COL_GROUP_X[i];
    return s + (COL_BOUND_MM - COL_GROUP_X[kColCount - 1]);
}
static_assert(colGapSum() == BAND_WIDTH_MM,
              "the group gaps must sum to the band's width -- here they sum EXACTLY to it, "
              "because the bound is a content edge rather than a column centre");

constexpr bool colMembersInsideTheirGroups() {
    for (int g = 0; g < kColCount; ++g) {
        const float span = (g + 1 < kColCount) ? COL_GROUP_X[g + 1] - COL_GROUP_X[g]
                                               : COL_BOUND_MM - COL_GROUP_X[g];
        if (colGroupLastMemberRelMm(g) >= span) return false;
    }
    return true;
}
static_assert(colMembersInsideTheirGroups(),
              "a group's rightmost column must sit inside its own span -- a column reaching "
              "past it lands on whatever slides left when the next group is hidden");
static_assert(inputColGroup(0) == kColModJacks
              && inputColGroup(MOD_IN_COUNT - 1) == kColModJacks
              && inputColGroup(MOD_IN_COUNT) == -1 && inputColGroup(-1) == -1,
              "every mod input belongs to the jack columns and nothing outside the band does");

// ── the algebra, asserted rather than trusted ──

// The band starts at its own origin. This is the one the Sends band got wrong.
static_assert(focusXRel() == 0.f, "the leftmost station must sit at the band's origin");

// The extent is a WIDTH, not an absolute edge. Both halves matter: the first catches
// handing BAND_RIGHT_MM to the container (the 42 HP defect), the second catches an origin
// that no longer matches the leftmost station.
static_assert(BAND_WIDTH_MM < BAND_RIGHT_MM, "the extent must be a width, not a right edge");
static_assert(ORIGIN_MM + BAND_WIDTH_MM == BAND_RIGHT_MM,
              "origin + width must land on the authored right edge");

// Every station lies inside the band, and the last one ends it.
static_assert(knobXRel(0) >= 0.f && jackXRel(0) > knobXRel(NPAR - 1),
              "the jack column must sit right of the last knob column");
static_assert(jackXRel(NPAR - 1) < editorX0Rel(),
              "the editor must sit right of the last mod jack");
static_assert(editorX0Rel() + editorWidthMm() == BAND_WIDTH_MM,
              "the editor's right edge is the band's right edge");

// Every row sits on SandsGrid's ladder, lane for lane. Asserting ROW_TOP and ROW_PITCH
// separately would not catch a lane count that disagrees, and the drift this replaces was
// exactly that shape: the ends nearly matched and the middle did not.
constexpr bool rowsFollowSandsGrid() {
    for (int l = 0; l < LANES; ++l)
        if (rowY(l) != dotModular::SandsGrid::laneRowY(l)) return false;
    return true;
}
static_assert(rowsFollowSandsGrid(),
              "the Distribution band's knob rows must land on SandsGrid's lane ladder -- in a "
              "container they sit beside the Macro host band's editor, and a knob row that is "
              "not level with its lane is the thing SandsGrid exists to prevent");

// The row grid covers the lanes without running into the footer at 113mm.
static_assert(rowY(0) == ROW_TOP && rowY(LANES - 1) < 113.f,
              "the lane rows must fit above the footer");

}  // namespace sandsDist
}  // namespace redDot
