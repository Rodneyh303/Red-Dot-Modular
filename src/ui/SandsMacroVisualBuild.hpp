#pragma once
// SandsMacroVisualBuild.hpp — the ONE builder for the Macro visual's control families.
//
// CC_PROMPT_SANDS_STEP2_MACRO part 2b. The eleven bind-call-site families the Macro panel
// places — the 5 prob-out jacks, the 20 CV jacks + 20 attenuverters, the 5 spread trimpots,
// the 5 w-level knobs, the 5 direction cells + 5 direction gate-mod jacks, and the voice-range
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
#include <cmath>
#include <functional>
#include <string>

// src/ui/ headers reach siblings plain and other dirs with ../ (the plugin build has no
// -Isrc; includes resolve relative to this file's directory), as SandsDistributionBuild.hpp does.
#include "ControlSite.hpp"
#include "StoreBound.hpp"            // bindStoreKnob (the de-param law)
#include "StoreEditAction.hpp"      // applyAndPushStoreEdit (the DirCell's undo)
#include "Controls.hpp"             // Tag_Grey_Trim_Bar (the trimpot face)
#include "GoldPolyPort.hpp"         // redDot::GoldPolyPort (the themed poly port)
#include "FlatPort.hpp"             // redDot::FlatPJ301MPort — the framebuffer-free jack
#include "SandsLaneGridBuild.hpp"   // buildSandsLaneGrid — the lane x col grid, shared with East
#include "OwnerCell.hpp"            // DirCell
#include "ModuleLookup.hpp"         // redDot::lookupMonsoon (Monsoon resolution at the call site)
#include "../StraitsSandsMacroVisual.hpp"  // StraitsMacroVisualIds (cvId/dirModId/vlCvId/
                                           //   vlorDirModId, ED_LANE_H, PROB_OUT_START)
#include "../Monsoon.hpp"           // Monsoon + its global/voice-range accessors
#include "../dsp/LaneMapping.hpp"   // dotModular::SandsLaneNames::EDITOR

namespace redDot {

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
        redDot::buildSandsLaneGrid(
            w, resolveMon, redDot::GlobalPlane{},
            [](int lane, int col) { return StraitsMacroVisualIds::cvId(lane, col); },
            EDN, CN, "CV depth",
            [](W* ww, const std::string& anchor, int id) {
                ww->template bindInput<redDot::FlatPJ301MPort>(anchor, id);
            },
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

}  // namespace redDot
