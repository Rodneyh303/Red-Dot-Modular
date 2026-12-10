#pragma once
// SandsSendsBandGeometry — the Sends band's stations, Rack-free.
//
// Same shape and same reason as SandsMacroHostBandGeometry.hpp and SandsDistributionBandGeometry.hpp:
// a band is handed an x by the container and places by the ControlSite transform from it, because
// the container's panel has none of the standalone's named SVG anchors to look up. This header
// carries what the standalone SVG does NOT — the column groups (what shows and hides together),
// the band's right bound, its origin, and the name->group map the transform needs.
//
// WHY THIS FILE EXISTS, given the constants used to sit in SandsSendsBand.hpp: that header
// includes rack.hpp (through the old IFoldBand), so test/test_sands_band_ladder.cpp could not
// reach it. The ladder test covered the Macro and Distribution bands and silently skipped this
// one -- and this was the band still sitting on its own panel's ladder while the other two had
// moved to the shared one. The blind spot is why it went unnoticed, so the constants live
// somewhere a test can see them.
//
// THE NUMBERS COME FROM panel_src/gen_sands_macro_send.py (which writes
// res/panels/SandsMacroSend_{dark,light}.svg) FOR X, AND FROM ui/SandsGrid.hpp FOR Y. Both the
// generator and this header now read SandsGrid for the lane ladder (laneRowY(0)=25.5,
// LANE_H=13.0), so the standalone panel and the band read ONE ladder: the Sends taps line up
// with the Distribution band's knobs and the Macro editor's lanes when the three sit side by
// side. gen_sands_distribution.py moved to SandsGrid first; this panel joined it (the Sends
// subpanel's own 27.0/12.6 was retired at the same time). test/lint_sends_band_geometry.py
// checks the SVG against this header at 0 drift.
//
// VERTICAL IS NOT ORIGIN-RELATIVE. A band shifts horizontally only; y is panel mm throughout.

#include <string>
#include "ui/FoldColumnGroupCore.hpp"
#include "ui/SandsGrid.hpp"

namespace redDot {
namespace sandsSends {

// ── columns, gen_sands_macro_send.py ──
constexpr float SEND_X0 = 20.f;    // the 4 mix-in send columns
constexpr float TAP_X0  = 58.f;    // the 2 PRE/POST tap columns
constexpr float DIST_X0 = 78.f;    // the 8 distribution-parameter send columns
constexpr float COL_DX  = 9.f;

// ── counts (SandsSendsBand static_asserts these against SandsMacroSendIds) ──
constexpr int LANES = dotModular::SandsGrid::POLY_LANES;   // 7
constexpr int NITEM = 4;
constexpr int NTAP  = 2;
constexpr int NPAR  = 8;

// ── rows: SandsGrid's ladder, the SAME one the generator now writes ──
// The generator reads SandsGrid for ROW_TOP/ROW_PITCH (it used to carry its own 27.0/12.6), so
// the SVG anchors the band reads through its ControlSite already sit on this ladder -- the band
// needs no vertical override, and the standalone panel sits on the same rows. Lane for lane this
// equals SandsGrid::laneRowY, asserted below.
constexpr float ROW_TOP   = dotModular::SandsGrid::laneRowY(0);   // 25.5
constexpr float ROW_PITCH = dotModular::SandsGrid::LANE_H;        // 13.0

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the chrome,
// so a band contributes only what it re-hosts. The container supplies the 20 mm back as basePx.
// The send knobs are Tag_Grey_Trim_Bar (res/controls/RDM_Grey_Trim_Bar.svg, viewBox
// -4.5..+4.5 = 9 mm square) and the builder centres each on its anchor. The FIRST send column
// sits exactly at SEND_X0 == ORIGIN_MM (asserted below), so that knob reaches KNOB_HALF_MM left
// of the band's origin -- onto whatever band tiles to its left. Same shape as the Distribution
// band's focus button, which got the container-owned overhang in CC_PROMPT_BAND_LEFT_OVERHANG;
// the Sends band is newer and never declared one, which is the overlap Rodney saw in Rack on
// 2026-12-10 (Macro host's prob-out jacks under the first send knobs). At 4.5 mm it is nearly
// twice the Distribution band's 2.7.
constexpr float KNOB_SIZE_MM  = 9.0f;
constexpr float KNOB_HALF_MM  = KNOB_SIZE_MM / 2.f;   // 4.5

constexpr float ORIGIN_MM     = SEND_X0;
constexpr float BAND_RIGHT_MM = DIST_X0 + (NPAR - 1) * COL_DX + 6.f;
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;

// ── COLUMN GROUPS: what shows and hides together ──────────────────────────────────────────
// Three blocks, which is how the panel already reads: the mix-in sends, the PRE/POST taps,
// and the eight distribution-parameter sends. 98 knobs and NO PORTS, so unlike the other
// three bands nothing here can drop a cable and no group is ever guarded.
//
// NO ALWAYS-ON GROUP, and that is the difference from the other bands. The Macro and East
// hosts keep their lane editor always shown because the Sends and Distribution knobs have
// nothing to read against without it, and the Distribution band keeps its curve editor's
// reserved span. Nothing on THIS band is structurally required by another, so all three
// groups are hideable -- which makes this the only band that can end up showing nothing while
// still enabled. That case is pinned in test_fold_column_groups rather than prevented: hiding
// all three is the same intent as hiding the band, and the band menu is right there.
//
// The ids PERSIST (the hidden set is saved state): never renumber, never reuse, append at end.
enum ColGroup : int {
    kColSends     = 0,   // 4 mix-in send columns, 28 knobs
    kColTaps      = 1,   // 2 PRE/POST tap columns, 14 knobs
    kColDistSends = 2,   // 8 distribution-parameter send columns, 56 knobs
    kColCount     = 3,
};
constexpr float COL_GROUP_X[kColCount] = { SEND_X0, TAP_X0, DIST_X0 };

// THE BOUND IS BAND_RIGHT_MM, as on the Distribution band and unlike the two hosts'.
// BAND_RIGHT_MM here is DIST_X0 + (NPAR-1)*COL_DX + 6: the last column PLUS its knob-radius
// margin, so it is a content edge rather than a column centre. No group comes out zero-width
// and the gaps sum exactly to BAND_WIDTH_MM.
constexpr float COL_BOUND_MM = BAND_RIGHT_MM;

constexpr float colMemberXRel(float authoredMemberX, int group) {
    return authoredMemberX - COL_GROUP_X[group];
}
constexpr float colGroupLastMemberRelMm(int g) {
    return g == kColSends     ? (float)(NITEM - 1) * COL_DX      // 27
         : g == kColTaps      ? (float)(NTAP  - 1) * COL_DX      // 9
         : g == kColDistSends ? (float)(NPAR  - 1) * COL_DX      // 63
         : 0.f;
}

// Which column group a panel ANCHOR belongs to (the siteFromBand groupOf, §3): prefix-matched on
// the standalone's own anchor names, so the band and the standalone read the SAME SVG by the SAME
// names. The Sends band places no editor, so there is no editor-group exception here. A name the
// band does not place returns -1 -> "not shown here".
inline int colGroupOfAnchor(const std::string& name) {
    if (name.rfind("param_msend_", 0) == 0) return kColSends;
    if (name.rfind("param_mtap_", 0)  == 0) return kColTaps;
    if (name.rfind("param_mdist_", 0) == 0) return kColDistSends;
    return -1;
}

// ── origin-relative stations: what place() adds to the x0 it is handed ──
constexpr float sendXRel(int item) { return (SEND_X0 - ORIGIN_MM) + (float)item * COL_DX; }
constexpr float tapXRel (int k)    { return (TAP_X0  - ORIGIN_MM) + (float)k    * COL_DX; }
constexpr float distXRel(int p)    { return (DIST_X0 - ORIGIN_MM) + (float)p    * COL_DX; }
constexpr float rowY    (int l)    { return ROW_TOP + (float)l * ROW_PITCH; }   // y is absolute

// ── the algebra, asserted rather than trusted ──
static_assert(sendXRel(0) == 0.f,
              "the leftmost station must sit at the band's origin -- otherwise the band's first "
              "knob is inset from the x the container hands it and every station is off by the "
              "same amount");
static_assert(ORIGIN_MM + BAND_WIDTH_MM == BAND_RIGHT_MM,
              "width must be the span between the stations, not a measured-once literal");
static_assert(sendXRel(NITEM - 1) < tapXRel(0),
              "the send columns must finish before the tap columns start");
static_assert(tapXRel(NTAP - 1) < distXRel(0),
              "the tap columns must finish before the distribution columns start");
static_assert(distXRel(NPAR - 1) + 6.f == BAND_WIDTH_MM,
              "the last distribution column plus its knob-radius margin IS the band's width");

// The ladder, stated as its own check: this is the property the band was failing, so it is
// asserted here rather than left to a lint that could not see the file it used to live in.
constexpr bool rowsFollowSandsGrid() {
    for (int l = 0; l < LANES; ++l)
        if (rowY(l) != dotModular::SandsGrid::laneRowY(l)) return false;
    return true;
}
static_assert(rowsFollowSandsGrid(),
              "the Sends band's knob rows must land on SandsGrid's ladder, lane for lane -- the "
              "band used to carry the subpanel's own 27.0/12.6, which put its taps up to 1.5 mm "
              "off the Distribution band's knobs sitting next to it");
static_assert(rowY(LANES - 1) < dotModular::SandsGrid::LANE_TOP
                                + dotModular::SandsGrid::polyBoxHeight(),
              "the last row must sit inside the editor's lane box");

// ── the column algebra, asserted ──
constexpr bool colGroupsAscending() {
    for (int i = 1; i < kColCount; ++i)
        if (!(COL_GROUP_X[i] > COL_GROUP_X[i - 1])) return false;
    return true;
}
static_assert(colGroupsAscending(),
              "column groups must be in ascending x -- FoldColumnGroupCore's widths are gaps "
              "to the NEXT group, so an unsorted table fails safe to the authored panel and "
              "silently disables show/hide");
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
              "the group gaps must sum to the band's width -- EXACTLY here, because the bound "
              "is a content edge and not a column centre");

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
static_assert(colGroupLastMemberRelMm(kColSends)     == 27.f
              && colGroupLastMemberRelMm(kColTaps)      == 9.f
              && colGroupLastMemberRelMm(kColDistSends) == 63.f,
              "4, 2 and 8 columns at 9 mm pitch");

}  // namespace sandsSends
}  // namespace redDot
