#pragma once
// SandsMacroHostBand — the Macro visual as a fold band, one constexpr FoldBandDescriptor
// (CC_PROMPT_SANDS_STEP2_MACRO Part Two). There is no SandsMacroHostBand CLASS: the band is
// redDot::FoldBand holding kSandsMacroHostDescriptor, the same shape SandsDistributionBand uses.
//
// WHAT IS PLACED: the eleven control families through the SHARED builder
// (buildSandsMacroControls, the one Part One extracted and the standalone also calls) — 28 CV
// jacks, 28 attenuverters, 7 spread trimpots, 7 warp knobs, 7 direction cells, 7 dir-mod jacks,
// 7 probability outs, and the voice-range strip's row. PLUS the live lane editor and its voice
// tabs, which the SAME shared builder now constructs (buildSandsMacroEditor — the ONE editor
// construction, CC_PROMPT_SANDS_STEP2_FIXUP §1; the standalone runs it too). They are not kit
// binds and stay out of the wiring golden. The builder stores them on host->bandEditor_/bandTabs_;
// feedSandsMacroBand (feedMacroEditor, ui/SandsEditorFeed.hpp) feeds them every frame. The feed was
// the piece the pre-restart band missed: it placed an editor and never fed it, so the grid drew
// blank. test/lint_band_editor_feed.py exists to catch exactly that.
//
// THE ROLE is the GROUP's and declared here: macroRole true, so this host writes the GLOBAL
// warp/direction rows. The builder ignores it (Macro is always the global tier); it is set for
// honesty and so the field is never a silent default.
//
// Per-control coordinates come from the standalone SVG; only the column table, the bound and the
// id→group / name→group maps come from SandsMacroHostBandGeometry.hpp.

#include <algorithm>
#include <string>

#include "ui/FoldBand.hpp"                 // FoldBandDescriptor, FoldBand, SandsBandHostWidget
#include "SandsMacroHostBandGeometry.hpp"  // sandsMacroHost:: column table + colGroupOfAnchor
#include "ui/SandsMacroVisualBuild.hpp"    // buildSandsMacroControls (the shared body)
#include "StraitsSandsMacroVisual.hpp"     // StraitsMacroVisualIds (ids, captions, ED_* geometry)
#include "ui/SandsEditorFeed.hpp"          // feedMacroEditor (the per-frame feed)
#include "ui/SandsVisualEditorV4.hpp"      // SandsVisualEditorV4 — the feed casts host->bandEditor_ to it
#include "ui/TabButton.hpp"                // TabButtonGroup — the feed casts host->bandTabs_ to it
#include "ui/ModuleLookup.hpp"             // redDot::lookupMonsoon
#include "Monsoon.hpp"                     // Monsoon + its voice-range / mask accessors
#include "dsp/LaneMapping.hpp"             // dotModular::SandsLaneNames::EDITOR

namespace redDot {

// The host band's declared span and the geometry header's must agree with the real id enum, so a
// jack added or removed on the standalone stops the build here rather than drifting the fold.
static_assert(sandsMacroHost::HOST_IN_COUNT  == StraitsMacroVisualIds::NUM_INPUTS,
              "the Macro host band's input count must equal the standalone's NUM_INPUTS");
static_assert(sandsMacroHost::HOST_OUT_COUNT == StraitsMacroVisualIds::NUM_OUTPUTS,
              "the Macro host band's output count must equal the standalone's NUM_OUTPUTS");

// ── naming the band's ports (the FoldBandDescriptor::configPorts hook) ──
// The host's 39 inputs and 7 outputs do NOT fit the regular lanes×npar grid FoldBand names by
// default, so this names them the way StraitsSandsMacroVisual's own ctor does, offset by the
// plan-assigned bases (both 0 today, since the host is first in the band list). Same wording as
// the standalone, so a tooltip reads the same whether the panel is folded or not.
inline void configSandsMacroPorts(rack::engine::Module* m, int inBase, int outBase) {
    using namespace StraitsMacroVisualIds;
    static const char* const* ln = dotModular::SandsLaneNames::EDITOR;
    static const char* const  cn[4]   = { "Len", "Off", "Rot", "Spr" };
    static const char* const  vcn[3]  = { "Length", "Offset", "Rotation" };
    for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
        for (int c = 0; c < 4; ++c)
            m->configInput(inBase + cvId(lane, c),
                           std::string(ln[lane]) + " " + cn[c] + " CV");
        m->configInput(inBase + dirModId(lane),
                       std::string(ln[lane]) + " direction gate-mod");
        m->configOutput(outBase + PROB_OUT_START + lane,
                        std::string("Probability ") + ln[lane] + " (poly: ch2+ voices)");
    }
    for (int item = 0; item < 3; ++item)
        m->configInput(inBase + vlCvId(item),
                       std::string("Voice range ") + vcn[item] + " CV (global)");
    m->configInput(inBase + vlorDirModId(), "Voice range direction gate-mod");
}

// The lane editor + voice tabs are NO LONGER built here. CC_PROMPT_SANDS_STEP2_FIXUP §1 moved the
// ONE construction into the shared builder (buildSandsMacroEditor in ui/SandsMacroVisualBuild.hpp),
// which the standalone and this band both run. The builder stores the editor + tabs on
// host->bandEditor_/bandTabs_ (W::attachMacroVisualEditor); FoldBand tracks them in placed_, and
// the feed below reads them. There is no placeEditor descriptor field any more.

// ── the per-frame feed (the FoldBandDescriptor::feed hook) ──
// The editor is a SURFACE: it holds no engine pointer and polls nothing. Without this it draws an
// empty grid with no playhead — the bug that caused the fold restart. GUARDED ON THE EDITOR, not
// on the tabs: a missing tab widget must not stop the lanes being fed (lint_band_editor_feed.py
// pins that). The feed and the standalone share feedMacroEditor, so the fold and the panel cannot
// come to show different things from the same engine.
inline void feedSandsMacroBand(SandsBandHostWidget* host, fold::ContainerModule* mod) {
    if (!host) return;

    // Attach any spread mod-arcs the builder queued while placing the trimpots. This is the
    // feed's job rather than the place hook's for two reasons: an arc's radius comes from the
    // laid-out knob's box.size, so it needs a pass AFTER placement, and /*place*/ is
    // buildSandsMacroControls itself with no module argument -- while the feed is handed the
    // container, which since #509 IS the MacroTierSurface the arcs read.
    //
    // Draining the queue makes this self-limiting: it costs one loop on the first frame after a
    // place, and nothing thereafter. A reflow re-places and re-queues, so the new knobs get new
    // arcs. Deliberately ABOVE the `!ed` return below -- the arcs are over trimpots, not over the
    // lane editor, and must not be skipped on a frame where the editor is not up yet.
    redDot::flushSandsMacroSpreadArcs(host, dynamic_cast<redDot::MacroTierSurface*>(mod));

    auto* ed = dynamic_cast<SandsVisualEditorV4*>(host->bandEditor_);
    if (!ed) return;
    Monsoon* m = redDot::lookupMonsoon(host->module);

    // The tab follows the store when something other than a press moved it (a patch load, another
    // panel). The press path writes the store directly, so this only pulls.
    if (auto* tabs = dynamic_cast<TabButtonGroup*>(host->bandTabs_)) {
        if (m) {
            const int stored = std::max(1, std::min(m->macroViewVoice, 16));
            if (tabs->selectedIdx != stored - 1) tabs->selectTab(stored - 1);
        }
    }

    const int viewVoice = m ? std::max(0, std::min(m->macroViewVoice - 1, 15)) : 0;
    redDot::feedMacroEditor(ed, m, viewVoice);
}

// The eight column groups' menu labels, in group-id order (sandsMacroHost::ColGroup).
inline constexpr const char* kMacroColNames[sandsMacroHost::kColCount] = {
    "CV jacks",          // kColJacks
    "Attenuverters",     // kColAtten
    "Spread",            // kColSpread
    "Warp level",        // kColWarp
    "Lane editor",       // kColEditor — always on
    "Direction",         // kColDir
    "Direction mod",     // kColDirMod
    "Probability outs",  // kColProbOut
};

// The Macro host panel's table. place() is the shared builder (which also builds the lane editor
// + voice tabs now); feed is feedSandsMacroBand (the live editor update); configPorts is this
// band's own port-naming hook; drawClippedSvg paints the standalone panel's art per visible
// column group straight from the SVG.
inline constexpr FoldBandDescriptor kSandsMacroHostDescriptor{
    /*title*/        "MACRO",
    /*isJackPanel*/  true,    // the group's host jack+editor panel: pinned to the left edge
    /*flexible*/     false,
    /*alwaysOn*/     true,    // carries the lane editor the Distribution/Sends knobs read against
    /*edge*/         fold::BandEdge::Left,
    /*rank*/         0,
    /*inCount*/      sandsMacroHost::HOST_IN_COUNT,    // 39
    /*outCount*/     sandsMacroHost::HOST_OUT_COUNT,   // 7

    /*colCount*/     sandsMacroHost::kColCount,
    /*colGroupX*/    sandsMacroHost::COL_GROUP_X,
    /*colBoundMm*/   sandsMacroHost::COL_BOUND_MM,
    /*originMm*/     sandsMacroHost::ORIGIN_MM,
    /*editorGroup*/  sandsMacroHost::kColEditor,
    /*colNames*/     kMacroColNames,

    /*modInCount*/   sandsMacroHost::HOST_IN_COUNT,
    /*inputColGroup*/ &sandsMacroHost::inputColGroup,
    // lanes/npar/laneNames/paramCaptions drive FoldBand's DEFAULT port-naming loop, which
    // configPorts below replaces — so they are unused here. laneNames stays meaningful; the
    // caption table is the default loop's, which never runs.
    /*lanes*/        sandsMacroHost::LANES,
    /*npar*/         4,
    /*laneNames*/    dotModular::SandsLaneNames::EDITOR,
    /*paramCaptions*/ nullptr,

    /*svgPath*/      "res/panels/StraitsSandsMacroVisual_48HP.svg",
    /*svgPathLight*/ "res/panels/StraitsSandsMacroVisual_48HP_light.svg",
    /*groupOf*/      &sandsMacroHost::colGroupOfAnchor,

    /*macroRole*/    true,    // Macro IS the global tier (the builder ignores it; set for honesty)

    /*place*/        &buildSandsMacroControls<SandsBandHostWidget>,
    /*feed*/         &feedSandsMacroBand,
    /*draw*/         nullptr,

    /*configPorts*/     &configSandsMacroPorts,
    /*drawClippedSvg*/  true,
};

}  // namespace redDot
