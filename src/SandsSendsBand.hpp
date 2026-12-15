#pragma once
// SandsSendsBand — the Sends panel as ONE constexpr FoldBandDescriptor, the same shape
// SandsDistributionBand and SandsMacroHostBand use (CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS
// §2). There is no SandsSendsBand CLASS: the band is redDot::FoldBand holding this table. A
// reader looking for "what the Sends band does" finds the table here and the behaviour in
// FoldBand + the shared builder — never a second placement implementation to drift.
//
// WHAT IS PLACED: the 98 store-backed send knobs — 28 mix-in sends, 14 PRE/POST taps, 56
// distribution-param sends — through the SAME builder the standalone subpanel runs
// (buildSandsSendsControls, ui/SandsSendsBuild.hpp), at the §3-shifted origin. NO JACKS: the
// Sends panel is store-backed knobs only, so this band declares 0 in / 0 out, configPorts stays
// null, and the frozen union (SandsMacroIds) hands it NO port id — kSendsInBase == kDistInBase.
//
// NO LIVE EDITOR and NO ROLE. Unlike the Distribution band there is no curve editor to feed, so
// feed is null; the StoreKnobs read the engine live every frame on their own. The sends always
// author the SEND VOICE's own row (never a global tier), so the macroRole below is set only for
// honesty — the builder ignores it.
//
// Per-control coordinates come from the standalone SVG (the §3 point); only the column table and
// the bound come from SandsSendsBandGeometry.hpp. The name->group map is that header's
// colGroupOfAnchor. The panel was regenerated on SandsGrid's lane ladder (gen_sands_macro_send.py,
// like gen_sands_distribution.py), so the SVG anchors the band reads already sit on the shared
// ladder — the Sends taps line up with the Distribution knobs with no vertical override.

#include "ui/FoldBand.hpp"                 // FoldBandDescriptor, FoldBand, SandsBandHostWidget
#include "SandsSendsBandGeometry.hpp"      // sandsSends:: column table + colGroupOfAnchor
#include "SandsMacroSendSubpanel.hpp"      // SandsMacroSendIds (counts + captions)
#include "ui/SandsSendsBuild.hpp"          // buildSandsSendsControls (the shared body)
#include "dsp/LaneMapping.hpp"             // dotModular::SandsLaneNames::EDITOR

namespace redDot {

// The band's declared counts and the geometry header's must agree with the subpanel's own ids, so
// a column added or removed on the standalone stops the build here rather than drifting the fold.
static_assert(sandsSends::LANES == SandsMacroSendIds::LANES,
              "the Sends band's lane count must equal the subpanel's LANES");
static_assert(sandsSends::NITEM == SandsMacroSendIds::SEND_ITEMS,
              "the Sends band's mix-in count must equal the subpanel's SEND_ITEMS");
static_assert(sandsSends::NTAP == SandsMacroSendIds::TAP_KINDS,
              "the Sends band's tap count must equal the subpanel's TAP_KINDS");
static_assert(sandsSends::NPAR == SandsMacroSendIds::DIST_PARAMS,
              "the Sends band's dist-send count must equal the subpanel's DIST_PARAMS");

// The three column groups' menu labels, in group-id order (sandsSends::ColGroup).
inline constexpr const char* kSendsColNames[sandsSends::kColCount] = {
    "Mix-in sends",        // kColSends
    "PRE/POST taps",       // kColTaps
    "Distribution sends",  // kColDistSends
};

// The Sends panel's table. constexpr so a panel is data, not a type. place() is the shared
// builder; feed is null (no live editor — the StoreKnobs poll the engine themselves); draw is
// null and drawClippedSvg false, so the band paints nothing and the container's procedural
// background is the only art, as on the Distribution band (the band art is still deferred).
inline constexpr FoldBandDescriptor kSandsSendsDescriptor{
    /*title*/        "SENDS",
    /*isJackPanel*/  false,   // 98 knobs, NO jacks — not an edge jack strip
    /*flexible*/     false,
    /*alwaysOn*/     false,   // the only band that can hide every group (nothing else needs it)
    /*edge*/         fold::BandEdge::Interior,
    /*rank*/         0,
    /*inCount*/      0,       // NO PORTS
    /*outCount*/     0,

    /*colCount*/     sandsSends::kColCount,
    /*colGroupX*/    sandsSends::COL_GROUP_X,
    /*colBoundMm*/   sandsSends::COL_BOUND_MM,
    /*originMm*/     sandsSends::ORIGIN_MM,
    /*editorGroup*/  -1,      // no always-on editor column on this band
    /*colNames*/     kSendsColNames,

    // No ports: modInCount 0 means FoldBand's default port loop and columnGroupPorts never run,
    // so inputColGroup is never called and paramCaptions is never read. lanes/npar are set to the
    // real grid for honesty though nothing reads them.
    /*modInCount*/   0,
    /*inputColGroup*/ nullptr,
    /*lanes*/        sandsSends::LANES,
    /*npar*/         sandsSends::NITEM + sandsSends::NTAP + sandsSends::NPAR,   // 14 columns/lane
    /*laneNames*/    dotModular::SandsLaneNames::EDITOR,
    /*paramCaptions*/ nullptr,

    /*svgPath*/      "res/panels/SandsMacroSend_dark.svg",
    /*svgPathLight*/ "res/panels/SandsMacroSend_light.svg",
    /*groupOf*/      &sandsSends::colGroupOfAnchor,

    // SandsFold is the MACRO group. The sends ignore the role (they always write the send voice's
    // own row), but the field has no default, so it is set rather than left silent.
    /*macroRole*/    true,

    /*place*/        &buildSandsSendsControls<SandsBandHostWidget>,
    /*feed*/         nullptr,   // no live editor to feed; the StoreKnobs read the engine each frame
    /*draw*/         nullptr,

    // No jacks, so no port naming; no band art yet, so the container's background is all there is.
    /*configPorts*/     nullptr,
    /*drawClippedSvg*/  false,

    // The first send knob is centred at ORIGIN_MM and is 9 mm wide, so it reaches 4.5 mm left of
    // the band's origin. The container tiles that much extra room on the left and starts the
    // content there, so the knobs clear the band to their left instead of sitting on its jacks.
    /*leftOverhangMm*/  sandsSends::KNOB_HALF_MM,
};

// GATE, same rule as the Distribution band's: the declared overhang must COVER how far the
// leftmost widget actually reaches left of the band's content origin, re-derived from the knob's
// own size and position rather than restating the initialiser. test_fold_band_overhang pins the
// container's arithmetic but takes the overhang as a PARAMETER, so it never reads this
// descriptor -- without this, setting the field back to 0 leaves the whole suite green.
static_assert(kSandsSendsDescriptor.leftOverhangMm
                  >= sandsSends::KNOB_HALF_MM - sandsSends::sendXRel(0),
              "the declared left overhang must cover how far the first send knob reaches left of "
              "the band's content origin, or it overlaps the band tiled to its left");

}  // namespace redDot
