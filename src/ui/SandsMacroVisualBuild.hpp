#pragma once
// SandsMacroVisualBuild.hpp — the ONE builder for the Macro visual's control families.
//
// CC_PROMPT_SANDS_STEP2_MACRO part 2b. The eleven bind-call-site families the Macro panel
// places — the 7 prob-out jacks, the 28 CV jacks + 28 attenuverters, the 7 spread trimpots,
// the 7 w-level knobs, the 7 direction cells + 7 direction gate-mod jacks, and the voice-range
// row (3 CV jacks + 3 attens + its DirCell + its gate-mod) — moved out of
// StraitsSandsMacroVisual.cpp's widget ctor VERBATIM. Nothing about what each control is or
// which store field it touches changed; the no-impact wiring golden
// (test/goldens/wiring_sands_macro.txt) pins that and must stay byte-identical.
//
// WHY A SHARED BUILDER (same reason as SandsDistributionBuild.hpp). The standalone and a fold
// band must place the SAME controls from ONE body, so a band can never re-derive a panel's
// placement. The builder is a free function over the kit: it calls the widget's OWN bind*
// after pointing the kit at a ControlSite. The standalone passes siteFromPanel
// (findNamed+centerOf verbatim — bit-identical placement); a band passes siteFromBand.
//
// W is the kit-composed ModuleWidget (StraitsSandsMacroVisualWidget for the standalone). It is
// templated so the builder reaches the widget's own members (leftAttenuverters,
// pendingSpreadArcs) and calls its kit bind* without naming a second type.
//
// macroRoleOf and resolveMon mirror buildSandsDistributionControls so a FoldBandDescriptor can
// hold either builder in its one `place` field (CC_PROMPT_SANDS_STEP2_MACRO §2b.3). The Macro
// host band is always the GLOBAL tier, so macroRoleOf is unused here; resolveMon is the
// injected "find the Monsoon", the way the standalone used storeResolver()/getMonsoon().

#include <rack.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <string>

// src/ui/ headers reach siblings plain and other dirs with ../ (the plugin build has no
// -Isrc; includes resolve relative to this file's directory), as SandsDistributionBuild.hpp does.
#include "ControlSite.hpp"
#include "StoreBound.hpp"            // bindStoreKnob (the de-param law)
#include "StoreEditAction.hpp"      // applyAndPushStoreEdit (the DirCell's undo + the editor gestures')
#include "Controls.hpp"             // Tag_Grey_Trim_Bar (the trimpot face)
#include "GoldPolyPort.hpp"         // redDot::GoldPolyPort (the themed poly port)
#include "FlatPort.hpp"             // redDot::FlatPJ301MPort — the framebuffer-free jack
#include "ModArcOverlay.hpp"        // redDot::ModArcOverlay (the spread mod-arcs below)
#include "../dsp/MacroTierSurface.hpp"  // redDot::MacroTierSurface (spreadEffective + CV jacks)
#include "SandsLaneGridBuild.hpp"   // buildSandsLaneGrid — the lane x col grid, shared with East
#include "OwnerCell.hpp"            // DirCell
#include "SandsVisualEditorV4.hpp"  // the lane editor this builds (CC_PROMPT_SANDS_STEP2_FIXUP §1)
#include "TabButton.hpp"            // TabButtonGroup (the voice tabs)
#include "ModuleLookup.hpp"         // redDot::lookupMonsoon (Monsoon resolution at the call site)
#include "../StraitsSandsMacroVisual.hpp"  // StraitsMacroVisualIds (cvId/dirModId/vlCvId/
                                           //   vlorDirModId, ED_LANE_H, PROB_OUT_START)
#include "../Monsoon.hpp"           // Monsoon + its global/voice-range accessors
#include "../dsp/LaneMapping.hpp"   // dotModular::SandsLaneNames::EDITOR

namespace redDot {

// The mask-paint stroke's captured BEFORE state (kind + the decided uint64 bits), so the whole
// stroke commits as one undo action. One per editor, via a shared_ptr the gesture lambdas hold,
// so it dies with the editor and is never shared across modules.
struct MaskStroke { bool active = false; int kind = 0; uint64_t bits = 0; };

// The voice-range strip's right-click menu: the MACRO tier's direction order, the identity
// reset, and the GLOBAL output mask (base mode + the mask presets). Moved out of
// StraitsSandsMacroVisualWidget::openVoiceRangeMenu into the shared builder so the standalone AND
// every host band open the SAME strip menu from one place. Before this it was wired per-widget
// AFTER the builder, so the fold band never got it and a right-click on the band's editor fell
// through to the container menu -- the §1-class leak, an editor callback living outside the one
// builder. Everything the menu needs is a live Monsoon, so it takes the SAME resolveMon the other
// editor callbacks use; nothing here is widget-specific. (The East tier keeps its own menu until
// its retype folds onto this builder.)
inline bool openSandsMacroVoiceRangeMenu(const std::function<Monsoon*()>& resolveMon) {
    using namespace rack;
    using namespace rack::ui;
    Monsoon* m = resolveMon ? resolveMon() : nullptr;
    if (!m) return false;

    // The DIRECTION order (the LaneDir cycle), and the mask presets below, re-resolve the Monsoon
    // on action through the captured resolver rather than a widget back-pointer -- the one change
    // from the widget method this came from.
    struct RangeDirItem : MenuItem {
        std::function<Monsoon*()> resolve;
        int dir;
        void onAction(const event::Action& e) override {
            (void)e;
            if (Monsoon* mm = resolve ? resolve() : nullptr) mm->setVoiceLorMacroDir((float)dir);
        }
    };
    Menu* menu = createMenu();
    menu->addChild(createMenuLabel("Voice range (global, unified addressing)"));
    menu->addChild(new MenuSeparator);
    static const char* const dirNames[4] = { "Forward", "Reverse", "Pendulum", "PingPong" };
    const int curDir = (int)std::lround(m->getVoiceLorMacroDir()) & 3;
    for (int d = 0; d < 4; ++d) {
        auto* it = new RangeDirItem;
        it->text = dirNames[d];
        it->rightText = (curDir == d) ? "✓" : "";
        it->resolve = resolveMon; it->dir = d;
        menu->addChild(it);
    }
    menu->addChild(new MenuSeparator);
    {   // (bug 23) the menu text READS THE CAP
        static char idLbl2[64];
        std::snprintf(idLbl2, sizeof idLbl2, "Reset global range to identity (%d/0/0, fwd)",
                      (int)dotModular::kPatternLengthCap);
        menu->addChild(createMenuItem(idLbl2, "", [m]() { m->resetVoiceLorMacro(); }));
    }
    // ── the GLOBAL output mask (every follow-Macro voice reads it; the per-voice masks are East's)
    {
        struct MaskBitsItem : MenuItem {
            std::function<Monsoon*()> resolve;
            uint64_t bits;   // the DECIDED uint64 (STEPS_32 Stage 2a)
            void onAction(const event::Action& e) override {
                (void)e;
                if (Monsoon* mm = resolve ? resolve() : nullptr) {
                    const uint64_t oldB = mm->getMaskMacroPatternBits();
                    mm->setMaskMacroPatternBits(bits);
                    redDot::applyAndPushStoreEdit<Monsoon>(mm, "Global mask pattern",
                        [](Monsoon& m2, uint64_t b) { m2.setMaskMacroPatternBits(b); }, oldB, bits);
                }
            }
        };
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Output mask (global)"));
        menu->addChild(createSubmenuItem("Base mode", "",
            [m](Menu* sub) {
                auto cycleKind = [m]() -> float {
                    return (m->getMaskMacroPatternBits() == dotModular::kMaskLenMask) ? 0.f : 2.f;
                };
                auto setAll = [m](SequencerEngine::CycleMode mode, float kind) {
                    m->engine.setMacroCycleMode(mode);
                    const float oldK = m->getMaskMacroKind();
                    if (oldK != kind) {
                        m->setMaskMacroKind(kind);
                        redDot::applyAndPushStoreEdit<Monsoon>(m, "Global mask kind",
                            [](Monsoon& m2, float kk) { m2.setMaskMacroKind(kk); }, oldK, kind);
                    }
                };
                const int kind = (int)std::lround(m->getMaskMacroKind());
                sub->addChild(createCheckMenuItem("Global — window follows the global phrase", "",
                    [m, kind]() { return m->engine.macroCycleMode() == SequencerEngine::CycleMode::Phrase && kind != 1; },
                    [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Phrase, cycleKind()); }));
                sub->addChild(createCheckMenuItem("Cycle — read cycles within the LOR", "",
                    [m, kind]() { return m->engine.macroCycleMode() == SequencerEngine::CycleMode::Custom && kind != 1; },
                    [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Custom, cycleKind()); }));
                sub->addChild(createCheckMenuItem("Follow — as Global, but lanes free-run (polymeter)", "",
                    [m, kind]() { return m->engine.macroCycleMode() == SequencerEngine::CycleMode::Follow && kind != 1; },
                    [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Follow, cycleKind()); }));
                sub->addChild(createCheckMenuItem("Absolute — full-phrase read, plays the LOR only", "",
                    [kind]() { return kind == 1; },
                    [setAll]() { setAll(SequencerEngine::CycleMode::Custom, 1.f); }));
            }));
        menu->addChild(new MenuSeparator);
        auto* allOn = new MaskBitsItem;
        allOn->text = "Set mask all on";
        allOn->resolve = resolveMon; allOn->bits = dotModular::kMaskLenMask;
        menu->addChild(allOn);
        auto* fromRange = new MaskBitsItem;
        fromRange->text = "Set mask from range";
        fromRange->resolve = resolveMon;
        fromRange->bits = SequencerEngine::windowMaskBits(
            std::max(1, (int)std::lround(m->getVoiceLorMacro(0))),
            (int)std::lround(m->getVoiceLorMacro(1)));
        menu->addChild(fromRange);
        menu->addChild(createMenuItem("Reset mask to cycle (all on)", "",
            [m]() { m->resetMaskMacro(); }));
    }
    return true;
}

// Build the Macro visual's live lane editor + its voice tabs (CC_PROMPT_SANDS_STEP2_FIXUP §1).
// This is the ONE construction, shared by the standalone and every host band — before it the two
// built their own and had already drifted. The editor is a SURFACE: this wires its gesture
// callbacks (all through resolveMon); the per-frame PUSH is the caller's own step()/feed. The x
// arrives through the site (site.locateEditor), so the standalone places it at ED_X and a band at
// the laid-out editor column, from the same code. The built widgets are handed back via
// W::attachMacroVisualEditor so each caller keeps them where it needs: the band for its feed, the
// standalone for its members. If the editor column is hidden (no band does this today) nothing is
// built. EVERY editor callback is wired here, the right-click voice-range menu included
// (openSandsMacroVoiceRangeMenu above) -- it used to be set per-widget after the builder, so the
// fold band never got it; the one-builder rule is what lint_single_editor_construction.py pins.
template <class W>
void buildSandsMacroEditor(W* w, const ControlSite& site,
                           std::function<Monsoon*()> resolveMon) {
    using namespace rack;
    using namespace dotModular;
    using namespace StraitsMacroVisualIds;   // ED_X / ED_Y / ED_W / ED_H

    Px edPx, tabPx;
    if (!site.locateEditor || !site.locateEditor(ED_X, ED_Y, edPx)) return;
    site.locateEditor(ED_X, ED_Y - 12.f, tabPx);

    // ── voice tabs, two rows of 8 above the editor (V1 mono + V2..V16 poly) ──
    auto* tabs = new TabButtonGroup(16, 1, 2, mm2px(ED_W), mm2px(10.f));
    tabs->box.pos = math::Vec(tabPx.x, tabPx.y);
    // A press writes the store directly; the caller's step()/feed pulls it the other way for a
    // change that did not come from a press (a patch load, another panel).
    for (TabButton* t : tabs->tabs) {
        if (!t) continue;
        t->onPressed = [tabs, resolveMon](int voiceIdx) {
            tabs->selectTab(voiceIdx);
            // Monsoon::setMacroViewVoice, not the bare field: it publishes the engine's
            // sendVoice_ too, which is what every sends knob resolves its slot from. A fold
            // has no standalone step() to publish it afterwards.
            if (Monsoon* m = resolveMon()) m->setMacroViewVoice(voiceIdx + 1);
        };
    }
    w->addChild(tabs);

    // ── the editor ──
    auto* ed = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
    ed->setLaneCount(SandsGrid::POLY_LANES);   // 7 lanes — matches East and the standalone
    ed->box.pos  = math::Vec(edPx.x, edPx.y);
    ed->box.size = mm2px(math::Vec(ED_W, ED_H));
    ed->layout.topPadding = 0.f;
    ed->layout.botPadding = 0.f;
    ed->showControlBar    = false;
    ed->layout.rangeLaneH = mm2px(math::Vec(0.f, SandsGrid::RANGE_LANE_H)).y;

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

    // ── lane-length (LOR) drag → GLOBAL lane LOR, for the FULL lane complement; refresh the
    //    editor cache so the display tracks the committed value. ──
    // This guard read `lane > 4` with "only MEL/OCT/REST/ACC/QMIX (0..4) have a global LOR"
    // until 2026-12-08. That was false — the Macro panel carries input_cv_0..6 and Macro's
    // lane complement is identical to East's — and it silently dropped every VARIATION and
    // LEGATO window drag. Fixed on master in the standalone's inline copy (#484); this
    // builder was extracted from that same code BEFORE the fix landed, so it kept the broken
    // form, and resolving the master merge in the arc's favour would have reverted the fix.
    // The two lanes that keep being forgotten, one more time.
    // LIVE per-move write (the onRangeEdit twin): the store follows the hand so the drop has
    // nothing to catch up on. No history action here -- onLorCommit below pushes the one undo
    // entry on release. The band never had saveLOR's accidental live write, which is why it
    // flickered on drop long before the standalone did.
    ed->onLorEdit = [resolveMon](int lane, int L, int O, int R) {
        Monsoon* m = resolveMon(); if (!m) return;
        if (lane < 0 || lane >= SandsGrid::POLY_LANES) return;
        m->setGlobalLor(lane, 0, (float)std::max(1, L));
        m->setGlobalLor(lane, 1, (float)O);
        m->setGlobalLor(lane, 2, (float)R);
    };
    ed->onLorCommit = [resolveMon, ed](int lane, const int before[3], const int after[3]) {
        Monsoon* m = resolveMon(); if (!m) return;
        if (lane < 0 || lane >= SandsGrid::POLY_LANES) return;
        const int b0=before[0], b1=before[1], b2=before[2];
        const int a0=after[0],  a1=after[1],  a2=after[2];
        redDot::applyAndPushStoreEdit<Monsoon>(m, "LOR edit",
            [lane, b0,b1,b2, a0,a1,a2, ed](Monsoon& mm, bool redo) {
                const int L = redo?a0:b0, O = redo?a1:b1, R = redo?a2:b2;
                mm.setGlobalLor(lane, 0, (float)L);
                mm.setGlobalLor(lane, 1, (float)O);
                mm.setGlobalLor(lane, 2, (float)R);
                if (ed && lane >= 0 && lane < SandsGrid::POLY_LANES) {
                    ed->currentState.lanes[lane].length   = std::max(1, L);
                    ed->currentState.lanes[lane].offset   = O;
                    ed->currentState.lanes[lane].rotation = R;
                }
            },
            false, true);
    };

    // Macro's own rows are ALWAYS editable (ownership governs what reaches the engine, not what
    // Macro may edit on its own surface); the ghost echo needs the TRUE lock state, kept distinct.
    ed->laneEditBlockedFn = [](int) -> bool { return false; };
    ed->lockActiveFn = [resolveMon]() -> bool {
        Monsoon* m = resolveMon(); return m && m->engine.locked;
    };

    // ── mask painting: first toggle of a stroke transitions the row to Painted, seeded from the
    //    engine's effective GLOBAL mask; the whole stroke is ONE history action at the end. ──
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

    // ── the voice-range strip's right-click menu: the SAME shared form for the standalone and
    //    every host band. It was wired per-widget AFTER the builder, so the band never got it
    //    (right-click fell through to the container menu) -- the §1-class leak this closes. ──
    ed->onRangeRightClick = [resolveMon](rack::math::Vec) -> bool {
        return openSandsMacroVoiceRangeMenu(resolveMon);
    };

    w->addChild(ed);
    w->attachMacroVisualEditor(ed, tabs);
}

template <class W>
void buildSandsMacroControls(W* w, const ControlSite& site,
                             std::function<bool()> macroRoleOf,
                             std::function<Monsoon*()> resolveMon) {
    using namespace rack;
    using namespace dotModular;              // SandsGrid, SandsLaneNames
    using namespace StraitsMacroVisualIds;   // cvId/dirModId/vlCvId/vlorDirModId, ED_LANE_H,
                                             //   PROB_OUT_START — the SAME names the .cpp used
                                             //   bare under its file-scope using namespace

    // Macro is ALWAYS the global tier, so the role is constant and unused here. The parameter
    // exists only so this builder has the SAME signature as buildSandsDistributionControls and
    // both fit FoldBandDescriptor::place (§2b.3).
    (void)macroRoleOf;

    // Point every bind* below at the site (the §2 seam). siteFromPanel wraps findNamed+centerOf,
    // so the standalone places bit-identically; a band's siteFromBand shifts the same names.
    w->kitBindSite(site);

    // Fill-from-empty: the standalone calls this once from its ctor, but a fold band re-runs it
    // on every re-layout, so clear the scratch first or a band would accumulate stale pointers
    // (to widgets deleted on the previous releasePlaced). Not a bind site — the wiring golden
    // does not see it.
    w->leftAttenuverters.clear();
    w->pendingSpreadArcs.clear();

    // The lane editor + voice tabs FIRST, so they draw under the jacks and cells placed below
    // (the standalone added them before its control run too). ONE construction, shared with the
    // standalone (CC_PROMPT_SANDS_STEP2_FIXUP §1).
    buildSandsMacroEditor(w, site, resolveMon);

    // One resolver for every control, the way the standalone used storeResolver()/getMonsoon():
    // injected (§2b.3), so this builder never walks a chain. Named getMonsoon so the relocated
    // DirCell lambdas read verbatim and the wiring golden's getMonsoon field is preserved.
    std::function<Monsoon*()> getMonsoon = resolveMon;

    // Canonical lane names for tooltips (top->bottom).
    static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;

    auto themeOut = [getMonsoon](redDot::GoldPolyPort* p) {
        p->lightTheme = [getMonsoon]() { Monsoon* m = getMonsoon();
                                         return m && m->lightTheme; };
    };

    // 5 poly probability CV outs — jack on editor row el drives engine lane's prob out.
    for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el)
        w->template bindOutput<redDot::GoldPolyPort>(
            "output_prob_" + std::to_string(el),
            StraitsMacroVisualIds::PROB_OUT_START + el,
            std::function<void(redDot::GoldPolyPort*)>(themeOut));

    // ── Left section: the FULL lane complement × (4 CV jacks + 4 attens + 1 spread) ──
    // Seven, not five: the panel carries input_cv_0..6 (28 jacks), param_atten (28),
    // param_spr (7), param_dir (7) and input_dir_mod (7). The loop below already ran
    // POLY_LANES; only this comment said otherwise.
    // Anchor row = editor lane el; store/id = the same lane (identity).
    // The lane x column grid -- 28 CV jacks and 28 attenuverters -- is ONE body, shared with
    // East, in ui/SandsLaneGridBuild.hpp. The anchors, loop bounds and id arithmetic live there
    // so the two fronts cannot drift; what stays here is what is genuinely Macro's: the GLOBAL
    // store plane, the flat port, the full-word column labels, and the leftAttenuverters list.
    //
    // FlatPJ301MPort, not PJ301MPort: 28 jacks, each of which would otherwise own a
    // FramebufferWidget. #508 put the Distribution band's 56 mod jacks on the flat port and
    // deliberately left every other jack on the stock one, so a patch holding both bands would
    // be its own A/B. Rodney ran that comparison on the fold, 2026-12-13: "distribution jacks
    // are drawn fast, folds macro jacks (lor, spread) are slow to draw like before." These are
    // those jacks. East is still on GoldPolyPort, which is why the port is a policy.
    {
        static const char* CN[4] = {"Length", "Offset", "Rotation", "Spread"};
        redDot::buildSandsLaneGrid<redDot::FlatPJ301MPort>(
            w, resolveMon, redDot::GlobalPlane{},
            [](int lane, int col) { return StraitsMacroVisualIds::cvId(lane, col); },
            EDN, CN, "CV depth",
            [](redDot::FlatPJ301MPort*) {},   // the flat port has no theme hook
            [](W* ww, redDot::StoreKnob<Monsoon>* k, int, int) {
                if (k) ww->leftAttenuverters.push_back(k);
            });
    }

    // Per-lane global SPREAD trimpots — anchor param_spr_<el>, store the same lane.
    for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
        auto* sp = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
            "param_spr_" + std::to_string(el), resolveMon,
            -1.f, 1.f, 0.f, std::string(EDN[el]) + " spread",
            [el](Monsoon& m)          { return m.getGlobalSpread(el); },
            [el](Monsoon& m, float v) { m.setGlobalSpread(el, v); });
        if (sp) w->pendingSpreadArcs.push_back({sp, el});   // arc reads the lane's spread
    }

    // ── CC_PROMPT_04 STEP 1: w-level knobs (param_wlevel_<el>) — Macro's
    //    Macro-delegated DEFAULT depth per lane (globalWarpW[lane]): the value every
    //    ceded (owner()==MACRO) voice on that lane tracks (WarpBank's delegated mix).
    //    Same delegation pattern as the spread base above (getGlobalSpread) — Macro
    //    authors the default, always editable (its globals exist regardless of East).
    //    The setter bumps Monsoon's pending warp-rebuild scope; process() performs
    //    rebuildWarpMirrorLaneDelegating (that lane across DELEGATING voices only) on
    //    the audio thread — prompt-03's "Macro curve/w edit" dirty scope.
    for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
        redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
            "param_wlevel_" + std::to_string(el), resolveMon,
            // THE BIDIRECTIONAL WARP (as amended): a SIGNED axis [−1,+1], 0 = no
            // warp — positive blends uniform↔the selected distribution (as always),
            // negative blends uniform↔its DUAL (the sign picks the reading).
            -1.f, 1.f, 0.f, std::string(EDN[el]) + " warp level (delegated default)",
            [el](Monsoon& m)          { return m.getGlobalWarpW(el); },
            [el](Monsoon& m, float v) {
                m.setGlobalWarpW(el, v);
                m.requestWarpRebuildLaneDelegating(el);
            });
    }

    // ── THE SEND STRIP MOVED (CC_PROMPT_SANDS_DISTRIBUTION_EXPANDER_SPEC §"MACRO
    //    PER-VOICE SENDS → their own subpanel"): the 7x4 mix-in sends + the 7x2
    //    PRE/POST taps now live on the SandsMacroSendSubpanel (they bind the SAME
    //    editor.macroSend/macroTap stores — a UI RELOCATION, zero engine change).

    // ── Direction cells (param_dir_<lane>) — per-lane direction toggle (Fwd/Rev/Pend/PingPong).
    // Macro is the global editor → DirCell sets the MONO direction (laneDirPending_).
    // Kit markers use EDITOR lane order (row 0..3 = MEL/OCT/REST/ACC), matching East.
    // Locked when no Monsoon.
    static const NVGcolor editorDirCol[dotModular::SandsGrid::POLY_LANES] = {
        nvgRGB(0xd4,0xaf,0x37), nvgRGB(0xb8,0x86,0x0b),  // MEL gold, OCT dark gold
        nvgRGB(0x80,0x60,0xc0),  // QMIX purple
        nvgRGB(0x50,0x50,0x50), nvgRGB(0xff,0x95,0x00),  // REST grey, ACC orange
        nvgRGB(0x20,0x80,0x20), nvgRGB(0x80,0x40,0x20)   // VAR green, LEG brown
    };
    for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
        // STORE-BACKED (MVC step 1: direction de-param). The DirCell reads/writes
        // editor.globalDir via get/setGlobalDir; the manager reads getGlobalDir(lane).
        // Editor row == engine lane (identity since lane-index unification), so the
        // cell on editor row el targets engine lane el directly. Anchor stays param_dir_<el>.
        // (The config lambda's widget was named `w` in the .cpp ctor; renamed `dc` here so it
        // does not shadow the builder's host `w`. A mechanical rename -- no mapping changed.)
        w->template bindWidget<DirCell>(
            "param_dir_" + std::to_string(el),
            std::function<void(DirCell*)>([getMonsoon, el](DirCell* dc) {
                dc->laneCol = editorDirCol[el];
                const float cellW = dotModular::SandsGrid::DIR_CELL_W_MM;   // the DirCell's OWN width, not the step pitch
                dc->box.size = mm2px(Vec(cellW, ED_LANE_H * 0.9f));
                dc->getStateFn = [getMonsoon, el]() -> int {
                    auto* mm = getMonsoon();
                    return mm ? (int)std::lround(mm->getGlobalDir(el)) & 3 : 0;
                };
                dc->setStateFn = [getMonsoon, el](int v) {
                    if (auto* mm = getMonsoon()) mm->setGlobalDir(el, (float)(v & 3));
                };
                dc->pushUndoFn = [getMonsoon, el](int oldV, int newV) {
                    auto* mm = getMonsoon(); if (!mm) return;
                    redDot::applyAndPushStoreEdit<Monsoon>(mm, "direction",
                        [el](Monsoon& m, float val) { m.setGlobalDir(el, val); },
                        (float)(oldV & 3), (float)(newV & 3));
                };
                dc->lockWhen = [getMonsoon]() { return !getMonsoon(); };
            })
        );
    }

    // Direction gate-mod jacks (input_dir_mod_<lane>) — mono, gate cycles Fwd→Rev→Pend→PingPong.
    {
        auto themeIn = [getMonsoon](redDot::GoldPolyPort* p) {
            p->lightTheme = [getMonsoon]() { Monsoon* m = getMonsoon();
                                             return m && m->lightTheme; };
        };
        for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
            w->template bindInput<redDot::GoldPolyPort>("input_dir_mod_" + std::to_string(lane),
                dirModId(lane), std::function<void(redDot::GoldPolyPort*)>(themeIn));

        // ── (B) VOICE-LOR PARITY: the Macro voice-row control line ─────────
        //    The GLOBAL voice range's own hardware, next to the lane: 3 MONO L/O/R
        //    CV jacks + 3 global attenuverters (the fold in Monsoon::process applies
        //    them to the one row every follow-Macro voice reads) + the DIR cell
        //    (voiceLorMacroDir) + the row's direction gate-mod. NO owner/deleg (the
        //    Macro tier IS the global; East's voice row carries those) and NO
        //    spread/warp. Silver — the strip's hue-neutral law.
        static const char* vlorCN[3] = {"Length", "Offset", "Rotation"};
        const NVGcolor vlorCol = nvgRGB(0xd8, 0xd8, 0xdc);
        for (int item = 0; item < 3; ++item) {
            w->template bindInput<redDot::FlatPJ301MPort>(   // see the note at input_cv_ above
                "input_vlor_cv_" + std::to_string(item), vlCvId(item));
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
                "param_vlor_atten_" + std::to_string(item), resolveMon,
                -1.f, 1.f, 0.f, std::string("Voice range ") + vlorCN[item] + " CV depth",
                [item](Monsoon& m)          { return m.getVoiceLorAttenMacro(item); },
                [item](Monsoon& m, float v) { m.setVoiceLorAttenMacro(item, v); });
        }
        w->template bindWidget<DirCell>(
            "param_vlor_dir",
            std::function<void(DirCell*)>([getMonsoon, vlorCol](DirCell* dc) {
                dc->laneCol = vlorCol;
                Vec ctr = dc->box.pos.plus(dc->box.size.div(2.f));
                const float cellW = dotModular::SandsGrid::DIR_CELL_W_MM;   // the DirCell's OWN width, not the step pitch
                dc->box.size = mm2px(Vec(cellW, dotModular::SandsGrid::RANGE_LANE_H * 0.9f));
                dc->box.pos  = ctr.minus(dc->box.size.div(2.f));
                dc->getStateFn = [getMonsoon]() -> int {
                    auto* mm = getMonsoon();
                    return mm ? (int)std::lround(mm->getVoiceLorMacroDir()) & 3 : 0;
                };
                dc->setStateFn = [getMonsoon](int v) {
                    if (auto* mm = getMonsoon()) mm->setVoiceLorMacroDir((float)(v & 3));
                };
                dc->pushUndoFn = [getMonsoon](int oldV, int newV) {
                    auto* mm = getMonsoon(); if (!mm) return;
                    redDot::applyAndPushStoreEdit<Monsoon>(mm, "voice-range direction (Macro)",
                        [](Monsoon& m, float val) { m.setVoiceLorMacroDir(val); },
                        (float)(oldV & 3), (float)(newV & 3));
                };
                dc->lockWhen = [getMonsoon]() { return !getMonsoon(); };
            })
        );
        w->template bindInput<redDot::GoldPolyPort>("input_vlor_dir_mod",
            vlorDirModId(), std::function<void(redDot::GoldPolyPort*)>(themeIn));
    }
}

// ── the spread mod-arcs, the SECOND half of placing the trimpots ──────────────────────────
// buildSandsMacroControls above fills host->pendingSpreadArcs as it places each spread trimpot.
// It cannot attach the arcs itself: an arc needs the laid-out knob's box.size for its radius, so
// the attach is a separate pass once the knobs exist. The standalone ran that pass in its own
// ctor and the fold band ran nothing, so the band placed the trimpots and left the queue full --
// Rodney, 2026-12-12: "folds has lost mod arcs on LOR display that macro has". SandsBandHost.hpp
// had even written the gap down: "the fold band places the controls but attaches no arcs".
//
// Same shape as refreshDistKindWindows and the P1/P2 freeze: a shared body only helps if every
// front calls it. test/lint_single_editor_construction.py now holds this name too.
//
// It takes the MacroTierSurface rather than a concrete module, which is what lets one body serve
// both fronts: spreadEffective and the Macro CV jacks are the SURFACE's, and since #509 the fold
// container is one. That also drops a raw `mm->inputs[macroCvId(lane,3)]` index in favour of the
// base's macroCvConnected, which null-checks the port -- the same unchecked-surface-access family
// as the East arc segfault of 2026-12-11.
template <typename HostT>
inline void flushSandsMacroSpreadArcs(HostT* w, redDot::MacroTierSurface* surface) {
    if (!w) return;
    for (auto& pr : w->pendingSpreadArcs) {
        auto* knob = pr.first;
        const int lane = pr.second;
        if (!knob) continue;
        auto* arc = new redDot::ModArcOverlay();
        arc->radius = std::min(knob->box.size.x, knob->box.size.y) * 0.5f + rack::mm2px(0.6f);
        arc->attachOverKnob(knob, rack::mm2px(2.5f));

        // Read the SET value from the STORE by lane, never from a param by id -- that is what
        // freed the arcs from the param system in MVC step 1d.
        arc->getSetNorm = [surface, lane]() -> float {
            Monsoon* mon = surface ? redDot::lookupMonsoon(surface->asModule()) : nullptr;
            if (!mon) return 0.5f;
            return rack::math::clamp((mon->getGlobalSpread(lane) + 1.f) * 0.5f, 0.f, 1.f);
        };
        arc->getModNorm = [surface, lane]() -> float {
            if (!surface || lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return 0.5f;
            return rack::math::clamp((surface->spreadEffective[lane] + 1.f) * 0.5f, 0.f, 1.f);
        };
        arc->isActive = [surface, lane]() -> bool {
            if (!surface || lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return false;
            Monsoon* mon = redDot::lookupMonsoon(surface->asModule());
            if (!mon || !mon->modVizMacro) return false;
            // Gate on the spread CV jack being CONNECTED, not on a set-vs-effective delta, which
            // races during a manual knob turn (control-rate spreadEffective lags the live value
            // and leaves a red residue arc -- the Monsoon big-5 desync).
            return surface->macroCvConnected(lane, 3);
        };
        w->addChild(arc);
    }
    w->pendingSpreadArcs.clear();
}

}  // namespace redDot
