#pragma once
// SandsMacroHostBand — the Macro visual as a fold band, one constexpr FoldBandDescriptor
// (CC_PROMPT_SANDS_STEP2_MACRO Part Two). There is no SandsMacroHostBand CLASS: the band is
// redDot::FoldBand holding kSandsMacroHostDescriptor, the same shape SandsDistributionBand uses.
//
// WHAT IS PLACED: the eleven control families through the SHARED builder
// (buildSandsMacroControls, the one Part One extracted and the standalone also calls) — 28 CV
// jacks, 28 attenuverters, 7 spread trimpots, 7 warp knobs, 7 direction cells, 7 dir-mod jacks,
// 7 probability outs, and the voice-range strip's row. PLUS the live lane editor and its voice
// tabs, which the builder does NOT place — the standalone makes those by hand too, so they are
// not kit binds and stay out of the wiring golden. They are built in placeSandsMacroEditor and
// fed every frame in feedSandsMacroBand (feedMacroEditor, ui/SandsEditorFeed.hpp). The feed was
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
#include <cmath>
#include <memory>
#include <string>

#include "ui/FoldBand.hpp"                 // FoldBandDescriptor, FoldBand, SandsBandHostWidget
#include "SandsMacroHostBandGeometry.hpp"  // sandsMacroHost:: column table + colGroupOfAnchor
#include "ui/SandsMacroVisualBuild.hpp"    // buildSandsMacroControls (the shared body)
#include "StraitsSandsMacroVisual.hpp"     // StraitsMacroVisualIds (ids, captions, ED_* geometry)
#include "ui/SandsEditorFeed.hpp"          // feedMacroEditor (the per-frame feed)
#include "ui/SandsVisualEditorV4.hpp"      // the editor widget this band hosts
#include "ui/TabButton.hpp"                // TabButtonGroup (the voice tabs)
#include "ui/StoreEditAction.hpp"          // applyAndPushStoreEdit (the editor gestures' undo)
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

// The mask-paint stroke's captured BEFORE state (kind + the decided uint64 bits), so the whole
// stroke commits as one undo action. One per editor, via a shared_ptr the gesture lambdas hold.
struct MaskStroke { bool active = false; int kind = 0; uint64_t bits = 0; };

// ── the live lane editor + voice tabs (the FoldBandDescriptor::placeEditor hook) ──
// Verbatim in behaviour from StraitsSandsMacroVisualWidget's ctor and the pre-restart band: the
// editor shows + drags the GLOBAL voice-range row (voiceLorMacro) and paints the GLOBAL output
// mask. The editor's x is the laid-out editor column (handed in), so hiding the groups to its
// left slides it into the space they gave back. Stored on the host for the feed; FoldBand tracks
// both widgets in placed_ and drops them on the next re-layout.
inline void placeSandsMacroEditor(SandsBandHostWidget* host, float editorX0Px,
                                  std::function<Monsoon*()> resolveMon) {
    using namespace StraitsMacroVisualIds;
    if (!host) return;

    // ── voice tabs, two rows of 8 above the editor ──
    auto* tabs = new TabButtonGroup(16, 1, 2, rack::mm2px(ED_W), rack::mm2px(10.f));
    tabs->box.pos = rack::math::Vec(editorX0Px, rack::mm2px(ED_Y - 12.f));
    // The standalone syncs the tab to macroViewVoice in its own step(); the band's feed pulls the
    // same way for changes that did not come from a press, so the press writes the store directly.
    for (TabButton* t : tabs->tabs) {
        if (!t) continue;
        t->onPressed = [tabs, resolveMon](int voiceIdx) {
            tabs->selectTab(voiceIdx);
            if (Monsoon* m = resolveMon()) m->macroViewVoice = voiceIdx + 1;
        };
    }
    host->addChild(tabs);
    host->bandTabs_ = tabs;

    // ── the editor ──
    auto* ed = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
    ed->setLaneCount(dotModular::SandsGrid::POLY_LANES);   // 7 lanes — matches East and the standalone
    ed->box.pos  = rack::math::Vec(editorX0Px, rack::mm2px(ED_Y));
    ed->box.size = rack::mm2px(rack::math::Vec(ED_W, ED_H));
    ed->layout.topPadding = 0.f;
    ed->layout.botPadding = 0.f;
    ed->showControlBar    = false;
    ed->layout.rangeLaneH = rack::mm2px(rack::math::Vec(0.f, dotModular::SandsGrid::RANGE_LANE_H)).y;

    // ── the voice-range strip: ONE range, the GLOBAL Macro row every follow-Macro voice reads ──
    ed->onRangeEdit = [resolveMon](int L, int O, int R) {
        if (Monsoon* m = resolveMon()) {
            m->setVoiceLorMacro(0, (float)L);
            m->setVoiceLorMacro(1, (float)O);
            m->setVoiceLorMacro(2, (float)R);
        }
    };
    ed->onRangeCommit = [resolveMon](const int before[3], const int after[3]) {
        Monsoon* m = resolveMon(); if (!m) return;
        const int b0=before[0], b1=before[1], b2=before[2];
        const int a0=after[0],  a1=after[1],  a2=after[2];
        redDot::applyAndPushStoreEdit<Monsoon>(m, "Global voice range edit",
            [b0,b1,b2,a0,a1,a2](Monsoon& mm, bool redo) {
                mm.setVoiceLorMacro(0, (float)(redo?a0:b0));
                mm.setVoiceLorMacro(1, (float)(redo?a1:b1));
                mm.setVoiceLorMacro(2, (float)(redo?a2:b2));
            },
            false, true);
    };

    // ── mask painting: first toggle of a stroke transitions the row to Painted, seeded from the
    // engine's current effective global mask; the whole stroke is ONE history action at the end.
    // The stroke's BEFORE state lives in a shared_ptr captured by both lambdas, so it is per-editor
    // (not a static shared across modules) and dies with the editor.
    auto mask = std::make_shared<MaskStroke>();
    ed->onMaskToggle = [resolveMon, mask](int cell, bool play) {
        Monsoon* m = resolveMon(); if (!m) return;
        if (!mask->active) {
            mask->active = true;
            mask->kind   = (int)std::lround(m->getMaskMacroKind());
            mask->bits   = m->getMaskMacroPatternBits();
            if (mask->kind != 2) {
                mask->kind = 2;
                mask->bits = m->engine.effectiveOutputMaskMacro();
                m->setMaskMacroKind(2.f);
                m->setMaskMacroPatternBits(mask->bits);
            }
        }
        m->setMaskMacroCell(cell, play);
    };
    ed->onMaskStrokeEnd = [resolveMon, mask]() {
        Monsoon* m = resolveMon(); if (!m) return;
        if (!mask->active) return;
        mask->active = false;
        const uint64_t afterBits = m->getMaskMacroPatternBits();
        if ((int)std::lround(m->getMaskMacroKind()) == mask->kind && afterBits == mask->bits)
            return;
        const int      bKind = mask->kind;
        const uint64_t bBits = mask->bits;
        redDot::applyAndPushStoreEdit<Monsoon>(m, "Global mask paint",
            [bKind, bBits, afterBits](Monsoon& mm, bool redo) {
                mm.setMaskMacroKind(redo ? 2.f : (float)bKind);
                mm.setMaskMacroPatternBits(redo ? afterBits : bBits);
            },
            false, true);
    };

    host->addChild(ed);
    host->bandEditor_ = ed;
}

// ── the per-frame feed (the FoldBandDescriptor::feed hook) ──
// The editor is a SURFACE: it holds no engine pointer and polls nothing. Without this it draws an
// empty grid with no playhead — the bug that caused the fold restart. GUARDED ON THE EDITOR, not
// on the tabs: a missing tab widget must not stop the lanes being fed (lint_band_editor_feed.py
// pins that). The feed and the standalone share feedMacroEditor, so the fold and the panel cannot
// come to show different things from the same engine.
inline void feedSandsMacroBand(SandsBandHostWidget* host, fold::ContainerModule* mod) {
    (void)mod;
    if (!host) return;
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

// The Macro host panel's table. place() is the shared builder; feed is feedSandsMacroBand (the
// live editor update); configPorts/placeEditor are this band's own hooks; drawClippedSvg paints
// the standalone panel's art per visible column group straight from the SVG.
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
    /*groupOf*/      &sandsMacroHost::colGroupOfAnchor,

    /*macroRole*/    true,    // Macro IS the global tier (the builder ignores it; set for honesty)

    /*place*/        &buildSandsMacroControls<SandsBandHostWidget>,
    /*feed*/         &feedSandsMacroBand,
    /*draw*/         nullptr,

    /*configPorts*/     &configSandsMacroPorts,
    /*placeEditor*/     &placeSandsMacroEditor,
    /*drawClippedSvg*/  true,
};

}  // namespace redDot
