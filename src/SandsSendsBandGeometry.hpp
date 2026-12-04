#pragma once
// SandsSendsBandGeometry — the Sends band's stations, Rack-free.
//
// Same shape and same reason as SandsMacroHostBandGeometry.hpp and SandsDistributionBandGeometry.hpp:
// a band is handed an x by the container and places by mm arithmetic from it, because the
// container's panel has none of the standalone's named SVG anchors to look up.
//
// WHY THIS FILE EXISTS AT ALL, given the constants used to sit in SandsSendsBand.hpp: that
// header includes rack.hpp (through IFoldBand), so test/test_sands_band_ladder.cpp could not
// reach it. The ladder test covered the Macro and Distribution bands and silently skipped this
// one -- and this was the band still sitting on its own panel's ladder while the other two had
// moved to the shared one. The blind spot is why it went unnoticed, so the constants move
// somewhere a test can see them.
//
// THE NUMBERS COME FROM panel_src/gen_sands_macro_send.py (which writes
// res/panels/SandsMacroSend_{dark,light}.svg) FOR X, AND FROM ui/SandsGrid.hpp FOR Y. Where the
// two disagree, SandsGrid wins: it is the stated authority for the lane ladder, and it exists
// because "nothing lined up when the modules sat side by side".
//
// VERTICAL IS NOT ORIGIN-RELATIVE. A band shifts horizontally only; y is panel mm throughout.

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

// ── rows: SandsGrid's ladder, NOT the subpanel's own ──
// The subpanel generator has ROW_TOP 27.0 / ROW_PITCH 12.6 and still does. The band follows the
// shared ladder instead, exactly as the Distribution band does, so the Sends taps line up with
// the Distribution knobs and with the Macro editor's lanes when the three sit side by side.
// test/lint_sends_band_geometry.py pins how far that leaves the band from its own panel art.
constexpr float ROW_TOP   = dotModular::SandsGrid::laneRowY(0);   // 25.5 (the panel has 27.0)
constexpr float ROW_PITCH = dotModular::SandsGrid::LANE_H;        // 13.0 (the panel has 12.6)

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the chrome,
// so a band contributes only what it re-hosts. The container supplies the 20 mm back as basePx.
constexpr float ORIGIN_MM     = SEND_X0;
constexpr float BAND_RIGHT_MM = DIST_X0 + (NPAR - 1) * COL_DX + 6.f;
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;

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

}  // namespace sandsSends
}  // namespace redDot
