#pragma once
// SandsDistributionBand — the Distribution panel as a fold band, expressed as ONE constexpr
// FoldBandDescriptor (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b §3). There is no
// SandsDistributionBand CLASS: the band is redDot::FoldBand holding this table. A reader
// looking for "what the Distribution band does" finds the table here and the behaviour in
// FoldBand + the shared builder — never a second placement implementation to drift.
//
// WHAT IS PLACED: the 56 store-backed distribution knobs, the 56 mod jacks, the 7 lane-focus
// dots — the standalone's three control families, through the SAME builder, at the §3-shifted
// origin — PLUS the permanent curve editor in the always-on kColEditor column
// (CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §1). The editor is constructed through the one
// shared builder (buildWarpCurveEditor) and fed through the one shared feed
// (feedDistributionEditor), both shared with the standalone so the band and the panel cannot show
// different things from the same engine — the feedMacroEditor drift lesson, applied up front.
//
// THE ROLE is the GROUP's, and it is declared HERE, in the descriptor. Global-on-Macro and
// per-voice-on-East is the distinction between the two groups, so the role is the identity of
// the group that hosts the band rather than something a container stores. The East group's
// table will be this one with macroRole false, a different band id and a different port base.
//
// Per-control coordinates come from the standalone SVG (the §3 point); only the column table and
// the bound come from SandsDistributionBandGeometry.hpp. The name->group map is that header's
// colGroupOfAnchor, the ONE copy test_sands_band_site also drives.

#include "ui/FoldBand.hpp"
#include "SandsDistributionBandGeometry.hpp"       // sandsDist:: column table + colGroupOfAnchor
#include "SandsDistributionExpander.hpp"           // SandsDistributionIds (captions, lane/param counts)
#include "ui/SandsDistributionBuild.hpp"           // buildSandsDistributionControls (the shared body)
#include "ui/WarpCurveEditorBuild.hpp"             // buildWarpCurveEditor (the ONE editor construction)
#include "ui/SandsEditorFeed.hpp"                  // feedDistributionEditor + openSandsDistKindMenu
#include "dsp/LaneMapping.hpp"                      // dotModular::SandsLaneNames::EDITOR

namespace redDot {

// The four column groups' menu labels, in group-id order (sandsDist::ColGroup).
inline constexpr const char* kDistColNames[sandsDist::kColCount] = {
    "Lane focus",        // kColFocus
    "Parameter knobs",   // kColKnobs
    "Mod jacks",         // kColModJacks
    "Curve editor",      // kColEditor — always on, reserves its span
};

// The Distribution band's place: the shared control grid PLUS the permanent curve editor. The
// standalone builds its editor in its OWN ctor (not inside buildSandsDistributionControls), so the
// band cannot take it from that builder without the standalone getting a second editor. So the
// band's place is this thin wrapper — the controls, then the ONE-construction editor
// (buildWarpCurveEditor) at the always-on editor column, wired to the SHARED feed and kind menu
// (CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §1). The editor's x arrives through the site, like
// every control, so a container lays it out at the editor column.
template <class W>
inline void buildSandsDistributionBand(W* w, const ControlSite& site,
                                       std::function<bool()> macroRoleOf,
                                       std::function<Monsoon*()> resolveMon) {
    buildSandsDistributionControls(w, site, macroRoleOf, resolveMon);

    Px edPx;
    if (site.locateEditor && site.locateEditor(sandsDist::EDITOR_X0, 20.0f, edPx)) {
        // A fresh editor each re-layout, so reset the host's view state or the feed's change-
        // detector (last*) would skip the new, empty editor and it would draw nothing.
        w->bandDistViews_ = DistEditorViews{};
        auto* ed = redDot::buildWarpCurveEditor(
            w, rack::math::Vec(edPx.x, edPx.y), rack::mm2px(rack::math::Vec(96.16f, 90.0f)));
        ed->isLight    = [w]() { return w->themeLight_; };
        ed->onKindMenu = [resolveMon, macroRoleOf, w]() {
            redDot::openSandsDistKindMenu(resolveMon, macroRoleOf, w->editorLane_,
                                          std::function<void()>());   // per-frame feed catches it
        };
        w->attachDistEditor(ed, macroRoleOf);
    }
}

// The band's per-frame feed (FoldBandDescriptor::feed): push the focused lane's distribution into
// the curve editor through the SHARED feed, so the band shows exactly what the standalone does.
// role travels on the host (distRoleOf_, captured at place time by attachDistEditor).
inline void feedSandsDistributionBand(SandsBandHostWidget* host, fold::ContainerModule* mod) {
    (void)mod;
    if (!host || !host->bandDistEditor_) return;
    auto resolveMon = [host]() -> Monsoon* { return redDot::lookupMonsoon(host->module); };
    // P1/P2's per-kind window FIRST, then the editor. Same order as the standalone's step(): the
    // windows gate what those two knobs can hold, and the editor draws what they hold.
    redDot::refreshDistKindWindows(host, resolveMon, host->distRoleOf_);
    redDot::feedDistributionEditor(
        host->bandDistEditor_, host->bandDistViews_,
        resolveMon,
        host->distRoleOf_,
        host->editorLane_);
}

// The Distribution panel's table. constexpr so a panel is data, not a type. place() is the band
// wrapper above (shared controls + the curve editor); feed is the band's per-frame editor push
// (the curve editor now ships — CC_PROMPT_FOLD_STEP4 §1; the band art is still deferred).
inline constexpr FoldBandDescriptor kSandsDistributionDescriptor{
    /*title*/        "DISTRIBUTION",
    /*isJackPanel*/  false,   // a 48.75 HP knob band with a jack column inside, not an edge strip
    /*flexible*/     false,
    /*alwaysOn*/     false,
    /*edge*/         fold::BandEdge::Interior,
    /*rank*/         0,
    /*inCount*/      sandsDist::MOD_IN_COUNT,   // 56 mod jacks
    /*outCount*/     0,

    /*colCount*/     sandsDist::kColCount,
    /*colGroupX*/    sandsDist::COL_GROUP_X,
    /*colBoundMm*/   sandsDist::COL_BOUND_MM,
    /*originMm*/     sandsDist::ORIGIN_MM,
    /*editorGroup*/  sandsDist::kColEditor,
    /*colNames*/     kDistColNames,

    /*modInCount*/   sandsDist::MOD_IN_COUNT,
    /*inputColGroup*/ &sandsDist::inputColGroup,
    /*lanes*/        sandsDist::LANES,
    /*npar*/         sandsDist::NPAR,
    /*laneNames*/    dotModular::SandsLaneNames::EDITOR,
    /*paramCaptions*/ SandsDistributionIds::PARAM_CAPTIONS,

    /*svgPath*/      "res/panels/SandsDistribution_dark.svg",
    /*svgPathLight*/ "res/panels/SandsDistribution_light.svg",
    /*groupOf*/      &sandsDist::colGroupOfAnchor,

    // SandsFold is the MACRO group, so this band writes the global warp row. The East group's
    // descriptor, when it arrives, says false here — and because there is no default anywhere,
    // omitting it is a compile error rather than a silent global write.
    /*macroRole*/    true,

    /*place*/        &buildSandsDistributionBand<SandsBandHostWidget>,
    /*feed*/         &feedSandsDistributionBand,
    /*draw*/         nullptr,

    // Part Two's extra fields. Distribution keeps the defaults: its 56 mod inputs ARE the
    // regular lanes×npar grid, so configPorts is null and FoldBand names them; and its band
    // paints nothing — the container's procedural background is the only art, as on this arc
    // since step 1b. It hosts no live editor (the curve editor ships separately), and there is
    // no placeEditor field any more (CC_PROMPT_SANDS_STEP2_FIXUP §1).
    /*configPorts*/     nullptr,
    /*drawClippedSvg*/  false,

    // The focus button is centred at ORIGIN_MM, so it reaches FOCUS_HALF_MM (2.7) left of the
    // band's origin. The container tiles that much extra room on the left and starts the content
    // there, so the button clears the Macro host band's prob-out jacks instead of overlapping
    // them (CC_PROMPT_BAND_LEFT_OVERHANG).
    /*leftOverhangMm*/  sandsDist::FOCUS_HALF_MM,
};

// GATE (added on review, 2026-12-09): the declared overhang must COVER how far the leftmost
// widget actually reaches left of the band's content origin. test_fold_band_overhang pins the
// container's arithmetic -- that an overhang of FOCUS_HALF_MM moves the clearance by exactly
// that, and that 0 overlaps by exactly 2.7 mm -- but it passes the overhang in as a PARAMETER,
// so it never reads this descriptor. Setting the field back to 0 left the whole suite green.
// This is the rule, not a restatement of the initialiser: it re-derives the requirement from
// the button's own size and position, so moving FOCUS_X or resizing the button re-checks it.
static_assert(kSandsDistributionDescriptor.leftOverhangMm
                  >= sandsDist::FOCUS_HALF_MM - sandsDist::focusXRel(),
              "the declared left overhang must cover how far the focus button reaches left of "
              "the band's content origin, or it overlaps the band tiled to its left");

}  // namespace redDot
