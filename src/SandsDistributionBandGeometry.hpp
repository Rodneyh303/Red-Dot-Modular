#pragma once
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
constexpr float KNOB_X0    = 20.f;                // knob column cx = KNOB_X0 + col * KNOB_DX
constexpr float KNOB_DX    = 10.f;
constexpr float JACK_X0    = 100.f;               // mod-jack cx = JACK_X0 + col * JACK_DX
constexpr float JACK_DX    = 8.4f;
constexpr float EDITOR_X0  = 164.f;               // the curve editor the widget hosts itself
constexpr float EDITOR_X1  = PANEL_W_MM - 4.f;    // 260.16
constexpr float ROW_TOP    = 27.f;                // centre y of lane row 0
constexpr float ROW_PITCH  = 12.6f;

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the
// chrome, so a band contributes only what it re-hosts.
constexpr float ORIGIN_MM     = FOCUS_X;                      // 12.5
constexpr float BAND_RIGHT_MM = EDITOR_X1;                    // 260.16
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;    // 247.66 = 48.75 HP

// ── origin-relative stations: what place() adds to the x0Px it is handed ──
constexpr float focusXRel()         { return FOCUS_X - ORIGIN_MM; }
constexpr float knobXRel(int col)   { return KNOB_X0 + (float)col * KNOB_DX - ORIGIN_MM; }
constexpr float jackXRel(int col)   { return JACK_X0 + (float)col * JACK_DX - ORIGIN_MM; }
constexpr float editorX0Rel()       { return EDITOR_X0 - ORIGIN_MM; }
constexpr float editorWidthMm()     { return EDITOR_X1 - EDITOR_X0; }
constexpr float rowY(int lane)      { return ROW_TOP + (float)lane * ROW_PITCH; }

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

// The row grid covers the lanes without running into the footer at 113mm.
static_assert(rowY(0) == ROW_TOP && rowY(LANES - 1) < 113.f,
              "the lane rows must fit above the footer");

}  // namespace sandsDist
}  // namespace redDot
