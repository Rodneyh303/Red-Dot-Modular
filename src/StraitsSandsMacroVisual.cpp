#include <rack.hpp>
#include "Monsoon.hpp"
#include "ui/RedScrew.hpp"
#include "ui/StoreEditAction.hpp"
#include "ui/ConnectMark.hpp"
#include "ui/GoldPolyPort.hpp"
#include "ui/SvgPanelKit.hpp"
//#include "MonsoonStraitsSands.hpp"
#include "StraitsSandsMacroVisual.hpp"
#include "dsp/SandsTopology.hpp"           // step 4b: Macro lock predicate via the resolver
#include <algorithm>
#include <cassert>
#include <cstring>   // memcmp — the prob-CV out write-elimination bit-compare (perf fix)
#include "MonsoonSandsVisualExpander.hpp"  // complete mono type + SandsMonoVisualIds for the tab-1 mono mirror
#include "ui/SandsVisualEditorV4.hpp"
#include "ui/TabButton.hpp"
#include "ui/VisualExpanderHelpers.hpp"
#include "ui/ModArcOverlay.hpp"
#include "ui/OwnerCell.hpp"       // DirCell
#include "ui/WarpCurveButton.hpp" // CC_PROMPT_04: the CRV-column popup trigger
#include "ui/WarpCurvePopup.hpp"  // CC_PROMPT_04 STEP 3: the curve editor popup
#include "dsp/engines/SequencerEngine.hpp"  // LaneDir
#include "dsp/managers/SandsParameterManager.hpp"
#include "dsp/SandsProbView.hpp"   // the ONE view of the GENERATED probability — Macro's bars and prob-OUT read the same number through it
#include "dsp/VoiceResolver.hpp"   // activeVoiceCount + voice identity, single source of truth for the tab→voice mapping and uniform 16-voice addressing for prob-out
#include "dsp/LaneMapping.hpp"        // lane constants + strong types (identity — tables deleted Phase 3b)
#include "MonsoonProfile.hpp"   // CC_PROMPT_cpu_section_profile: Suspect-A counter + section timers (no-op flag-off)

using namespace rack;
using namespace redDot;
using namespace MonsoonIds;
using namespace StraitsMacroVisualIds;

#ifdef MONSOON_PROFILE
// CC_PROMPT_cpu_section_profile — DIAGNOSTIC SCAFFOLDING (never ships; delete together
// with the MONSOON_PROF_* call sites in StraitsSandsMacroVisual::process). TSC-tick
// accumulators for the Macro module's process sections; the control-rate log (~50000
// samples) converts to ns/sample. Aggregate across Macro instances — read RELATIVE shares.
static uint64_t monsoonProfAcc_lookup = 0;   // Monsoon lookup (div /8) + dir-mod edge scan — per sample
static uint64_t monsoonProfAcc_sweep = 0;    // spread publish + gate + resolver + 7-lane x nCh prob-CV sweep — PRIME SUSPECT A
static uint64_t monsoonProfAcc_total = 0;    // WHOLE-process (CC_PROMPT_TILT_AND_RAIL_FEELTEST: restored safely — see the guard in process())
static uint64_t monsoonProfWindow = 0;       // samples since the last log
// The sweep's OWN effectiveProbability calls (engine thread) — the shared accessor
// counter also tallies the bars' UI-thread refresh, so this split pins which consumer
// a calls/sample number belongs to (the meter only sees the engine side).
static uint64_t monsoonProfSweepCalls = 0;
// The restored gate's fire accounting (CC_PROMPT_restore_sweepsig_gate_START — the
// idle diagnostic): how many /32 ticks ran the resolve, and WHICH fingerprint field
// fired (sweepSigWhy's first-match order). Acceptance: idle ⇒ runs ≈ 0.
static uint64_t monsoonProfGateRuns = 0;
#endif

extern Plugin* pluginInstance;

// struct MacroInterpItem : MenuItem {
    

   
//     // void onAction(const event::Action&) override { mod->interpUseMono = !mod->interpUseMono; }
//     // void step() override {
//     //     rightText = mod->interpUseMono ? "Mono Draw ✓" : "Avg Poly ✓";
//     //     MenuItem::step();
//     // }
// };
//StraitsSandsMacroVisual* mod;

 // Spread mod-arcs (bipolar -1..1). Queued during construction, attached after
    // all controls (z-order). Effective spread = mod->spreadEffective[lane] (the
    // CV-modulated value); set = the SPREAD_* param. Both normalised (v+1)/2.
   

struct StraitsSandsMacroVisualWidget : ModuleWidget,
    dotModular::Compose<StraitsSandsMacroVisualWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {
    SandsVisualEditorV4*       visualEditor = nullptr;
    SandsParameterManager*     paramMgr     = nullptr;
    // UAS Stage-4 UI completion: the paint-stroke buffer (the before-state for the
    // stroke's ONE history action — see onMaskToggle/onMaskStrokeEnd). STEPS_32 Stage 2a:
    // the stroke plane is the DECIDED uint64 integer representation, ring-masked.
    struct { bool active = false; int kind = 0; uint64_t bits = dotModular::kMaskLenMask; } maskStroke_;
    // Stage 3: the voice-range strip's caption buffer (setRangeState stores the
    // pointer — it must outlive the call, so it lives here, not on the stack).
    char rangeLabel_[16] = "GLOBAL";
    TabButtonGroup*            tabGroup     = nullptr;
    int viewVoice = 0;   // which voice's resulting probabilities to DISPLAY (read-only)
    // SEND VOICE publish guard (CC_FIX_SEND_VOICE_FROM_MACRO): the tab index whose voice
    // was last published to the engine (setSendVoice) + Monsoon (macroViewVoice), and the
    // Monsoon it was published TO. -1/null = nothing published yet (the init block
    // publishes once, then step() publishes on every change — and on a HOST SWAP, where
    // the surviving strip must re-publish to the new host or its sends sit at the V1
    // default while the strip shows another tab). Macro owns the SENDS' voice — it NEVER
    // touches displayedVoice.
    int sentVoiceTab_ = -1;
    Monsoon* publishedMon_ = nullptr;
    // (lastSendVoice removed: the per-voice send sync dance is gone -- StoreKnobs read/write
    //  the live view voice directly, so there is no proxy to re-sync on voice change.)
    bool                       initialized  = false;
    // Light/dark panel swap: kit's loadPanel() owns the live SvgPanel; we keep
    // both backgrounds and swap via the panel child (same pattern as East).
    std::shared_ptr<rack::window::Svg> panelSvgDark, panelSvgLight;
    redDot::ConnectMark* connectMark = nullptr;
    int lastThemeLight = -1;

    // Widget*, not ParamWidget*: ModArcOverlay needs the widget only for GEOMETRY
    // (box.size + attachOverKnob, both Widget-level) and takes its VALUE from the
    // getSetNorm lambda. Typing this ParamWidget* was the last thing coupling the arcs to
    // the param system. See MVC_UNIFICATION step 1d.
    std::vector<std::pair<rack::widget::Widget*, int>> pendingSpreadArcs;
    // The store lives on MONSOON, resolved lazily (it may be attached after this widget is
    // built, or detached later). One resolver shared by every store-backed control here.
    std::function<Monsoon*()> storeResolver() {
        auto* self = this;
        return [self]() -> Monsoon* {
            return self->module ? redDot::lookupMonsoon(self->module) : nullptr; };
    }
 std::vector<rack::Widget*> leftAttenuverters;  // 12 CV-depth knobs; hidden on tab-1 when mono attached
    void flushSpreadArcs() {
        auto* mod = dynamic_cast<StraitsSandsMacroVisual*>(module);
        for (auto& pr : pendingSpreadArcs) {
            auto* knob = pr.first; int lane = pr.second;
            if (!knob) continue;
            auto* arc = new redDot::ModArcOverlay();
            arc->radius   = std::min(knob->box.size.x, knob->box.size.y) * 0.5f + mm2px(0.6f);
            arc->attachOverKnob(knob, mm2px(2.5f));
            StraitsSandsMacroVisual* mm = mod;
            // Read the SET value from the STORE via lane, not from a param by id. Correct
            // both before step 1d (Macro's step() mirrors param -> store, so this is the
            // same number) and after it (the store becomes authoritative). This removes the
            // arcs' dependence on paramId -- what made them a step-1d blocker.
            arc->getSetNorm = [mm, lane]() -> float {
                Monsoon* mon = mm ? redDot::lookupMonsoon(mm) : nullptr;
                if (!mon) return 0.5f;
                return rack::math::clamp((mon->getGlobalSpread(lane) + 1.f) * 0.5f, 0.f, 1.f);
            };
            arc->getModNorm = [mm, lane]() -> float {
                if (!mm || lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return 0.5f;
                return rack::math::clamp((mm->spreadEffective[lane] + 1.f) * 0.5f, 0.f, 1.f);
            };
            arc->isActive = [mm, lane]() -> bool {
                if (!mm || lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return false;
                Monsoon* mon = redDot::lookupMonsoon(mm);
                if (!mon || !mon->modVizMacro) return false;
                // Gate on the spread CV jack actually being connected — NOT a
                // set-vs-effective delta, which races during a manual knob turn
                // (control-rate spreadEffective lags the live param → red residue arc;
                // same desync as the Monsoon big-5 fix).
                return mm->inputs[macroCvId(lane, 3)].isConnected();
            };
            addChild(arc);
        }
        pendingSpreadArcs.clear();
    }

    explicit StraitsSandsMacroVisualWidget(StraitsSandsMacroVisual* mod) {
        setModule(mod);
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance,
                            "res/panels/StraitsSandsMacroVisual_48HP.svg"));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance,
                            "res/panels/StraitsSandsMacroVisual_48HP_light.svg"));
        // Kit owns the SvgPanel (created + setPanel'd here); widgets bind to the
        // named shapes baked into the SVG by panel_src/gen_macro_mono.py, so the
        // gen script is the single source of widget geometry (no rowY/columns here).
        loadPanel(asset::plugin(pluginInstance,
                            "res/panels/StraitsSandsMacroVisual_48HP.svg"));

        redDot::addRedScrews(this);

        // Visual editor + view tabs are custom widgets (not kit shapes) — placed
        // manually. Everything else (jacks, attens, spreads, sends, prob-outs)
        // binds to named SVG shapes so geometry lives only in the gen script.
        tabGroup = new TabButtonGroup(16, 1, 2, mm2px(ED_W), mm2px(10.f));   // V1 mono + V2..V16 poly
        tabGroup->box.pos = mm2px(Vec(ED_X, ED_Y - 12.f));
        addChild(tabGroup);

        visualEditor = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
        visualEditor->setLaneCount(dotModular::SandsGrid::POLY_LANES);   // 7 lanes — matches East exactly
        visualEditor->box.pos  = mm2px(Vec(ED_X, ED_Y));
        visualEditor->box.size = mm2px(Vec(ED_W, ED_H));
        // Lanes fill the box evenly (no padding) → align with painted lanes +
        // kit-bound jacks/prob-outs. MONO/POLY label suppressed; lane labels stay.
        visualEditor->layout.topPadding = 0.f;
        visualEditor->layout.botPadding = 0.f;
        visualEditor->showControlBar    = false;
        // ── UNIFIED ADDRESSING Stage 3: the voice-range strip (top of the grid) ──
        // ONE RANGE (the corrected model): the strip shows + drags the GLOBAL voice
        // LOR row (editor.voiceLorMacro — the row every follow-Macro voice reads
        // through, and the range the macro abs1 base gates against; no separate gate
        // range exists). East's strip shows this row blocked when a voice follows
        // Macro; the per-voice rows are authored on East's strip.
        visualEditor->layout.rangeLaneH = mm2px(Vec(0.f, dotModular::SandsGrid::RANGE_LANE_H)).y;
        visualEditor->onRangeEdit = [this](int L, int O, int R) {
            if (auto* m = getMonsoon()) {
                m->setVoiceLorMacro(0, (float)L);
                m->setVoiceLorMacro(1, (float)O);
                m->setVoiceLorMacro(2, (float)R);
            }
        };
        visualEditor->onRangeCommit = [this](const int before[3], const int after[3]) {
            auto* m = getMonsoon(); if (!m) return;
            const int b0=before[0],b1=before[1],b2=before[2];
            const int a0=after[0], a1=after[1], a2=after[2];
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Global voice range edit",
                [b0,b1,b2, a0,a1,a2](Monsoon& mm, bool redo) {
                    const int L = redo?a0:b0, O = redo?a1:b1, R = redo?a2:b2;
                    mm.setVoiceLorMacro(0, (float)L);
                    mm.setVoiceLorMacro(1, (float)O);
                    mm.setVoiceLorMacro(2, (float)R);
                },
                false, true);
        };
        visualEditor->onRangeRightClick = [this](rack::math::Vec) -> bool {
            return openVoiceRangeMenu();
        };
        // Stage 4 (the UI-completion fix): painting OVERRIDES the range-driven
        // default — the first toggle of a stroke on a Range/Cycle row transitions it
        // to Painted, the pattern seeded from the ENGINE's current effective global
        // mask (cycle -> all-on; range -> the window bits), then the cell applies
        // live. The whole stroke (kind + final bits) is ONE history action at the end.
        // The MACRO tier is the GLOBAL mask every follow-Macro voice reads through.
        maskStroke_.active = false;
        visualEditor->onMaskToggle = [this](int cell, bool play) {
            auto* m = getMonsoon(); if (!m) return;
            if (!maskStroke_.active) {                        // capture the stroke's BEFORE state
                maskStroke_.active = true;
                maskStroke_.kind   = (int)std::lround(m->getMaskMacroKind());
                maskStroke_.bits   = m->getMaskMacroPatternBits();   // the DECIDED uint64 (no float round-trip)
                if (maskStroke_.kind != 2) {                  // the transition: seed from the effective mask
                    maskStroke_.kind = 2;
                    maskStroke_.bits = m->engine.effectiveOutputMaskMacro();
                    m->setMaskMacroKind(2.f);
                    m->setMaskMacroPatternBits(maskStroke_.bits);
                }
            }
            m->setMaskMacroCell(cell, play);                  // apply live (the push lands next block)
        };
        visualEditor->onMaskStrokeEnd = [this]() {
            auto* m = getMonsoon(); if (!m) return;
            if (!maskStroke_.active) return;
            maskStroke_.active = false;
            const uint64_t afterBits = m->getMaskMacroPatternBits();   // the DECIDED uint64
            if ((int)std::lround(m->getMaskMacroKind()) == maskStroke_.kind && afterBits == maskStroke_.bits)
                return;   // nothing changed
            const int bKind = maskStroke_.kind; const uint64_t bBits = maskStroke_.bits;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Global mask paint",
                [bKind, bBits, afterBits](Monsoon& mm, bool redo) {
                    mm.setMaskMacroKind(redo ? 2.f : (float)bKind);
                    mm.setMaskMacroPatternBits(redo ? afterBits : bBits);
                },
                false, true);
        };
        addChild(visualEditor);

        // DRIVES the lane downstream (Mono or East). Ownership governs what reaches the ENGINE, not what
        // Macro may edit on its own panel. Previously this locked V1 lanes owner(0,l)==MONO, which (with
        // Gate A) was half the asymmetry: Mono owning a V1 lane blocked Macro's LOR there while spread
        // stayed editable, and East+Mono+Macro behaved differently again.
        //visualEditor->laneEditBlockedFn = [](int /*editorLane*/) -> bool { return false; };
        // NOT be gated by who DRIVES the lane downstream. Previously this locked V1 LOR whenever MONO
        // owned the lane (owner(0,l)==MONO), which produced the asymmetry: on the Macro V1 tab with Mono
        // owning a lane, its SPREAD was editable but its LOR was blocked — and East+Macro (East owns V1)
        // did NOT block, so the two combos behaved inconsistently. Macro's own global LOR is now always
        // editable (like its spread, like V2+); ownership governs what reaches the ENGINE, not what Macro
        // may edit on its own panel. Off the V1 tab this was already false.
        visualEditor->laneEditBlockedFn = [](int /*editorLane*/) -> bool { return false; };
        // Ghost echo needs TRUE lock-mode state -- independent of the edit-permission above (which is
        // deliberately false on Macro). Macro edits under lock still show the ghost echo.
        visualEditor->lockActiveFn = [this]() -> bool { auto* m = getMonsoon(); return m && m->engine.locked; };
        // LOR drag undo: Macro edits GLOBAL LOR (setGlobalLor, indexed by ENGINE lane). Only
        // lanes 0..3 map to a global engine lane (VAR/LEG have no global LOR). Push a Rack
        // history action; refresh the editor cache too (store->editor seed is event-driven).
        visualEditor->onLorCommit = [this](int lane, const int before[3], const int after[3]) {
            auto* m = getMonsoon(); if (!m) return;
            if (lane < 0 || lane > 4) return;   // only MEL/OCT/REST/ACC/QMIX have global LOR (5 poly lanes)
            const int bef0=before[0],bef1=before[1],bef2=before[2];
            const int aft0=after[0], aft1=after[1], aft2=after[2];
            auto* ed = visualEditor;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "LOR edit",
                [lane, bef0,bef1,bef2, aft0,aft1,aft2, ed](Monsoon& mm, bool redo) {
                    // Typed envelope: the undo/redo SELECTOR rides Rack history as a bool
                    // (was a 0.f/1.f float decoded with `dir > 0.5f` — envelope abuse).
                    const int L = redo?aft0:bef0, O = redo?aft1:bef1, R = redo?aft2:bef2;
                    mm.setGlobalLor(lane, 0, (float)L);
                    mm.setGlobalLor(lane, 1, (float)O);
                    mm.setGlobalLor(lane, 2, (float)R);
                    if (ed && lane >= 0 && lane < dotModular::SandsGrid::POLY_LANES) {
                        ed->currentState.lanes[lane].length   = std::max(1, L);
                        ed->currentState.lanes[lane].offset   = O;
                        ed->currentState.lanes[lane].rotation = R;
                    }
                },
                false, true);
        };

        Module* mod_ = module;
        auto themeOut = [mod_](redDot::GoldPolyPort* p) {
            p->lightTheme = [mod_]() { Monsoon* m = mod_ ? redDot::lookupMonsoon(mod_) : nullptr;
                                       return m && m->lightTheme; };
        };

        // ── CRITICAL lane-order note ──────────────────────────────────────────
        // The panel ROWS, anchors and store accessors (getGlobalSpread/Atten/Tap,
        // getMacroSend, cvId, PROB_OUT_REST) all use the ONE unified lane order
        // (MEL,OCT,QMIX,REST,ACC top→bottom) — editor lane == engine lane (lane-index
        // unification), so el passes through everywhere with NO conversion. (Historically
        // the two orders differed and passing el straight through was the "top row is
        // MELODY but the knob is labelled/modulates REST" bug.) Anchor stays <el>.
        // Canonical lane names for tooltips (top→bottom).
        static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;

        // 5 poly probability CV outs — jack on editor row el drives engine lane's prob out.
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el)
            bindOutput<redDot::GoldPolyPort>(
                "output_prob_" + std::to_string(el),
                StraitsMacroVisualIds::PROB_OUT_START + el,
                std::function<void(redDot::GoldPolyPort*)>(themeOut));

        // ── Left section: 5 poly lanes × (4 CV jacks + 4 attens + 1 spread) ──
        // Anchor row = editor lane el; store/id = the same lane (identity).
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            for (int c = 0; c < 4; ++c)
                bindInput<PJ301MPort>(
                    "input_cv_" + std::to_string(el) + "_" + std::to_string(c), cvId(el,c));
            // STORE-BACKED (MVC step 1d): global attenuverters (engine-indexed store).
            for (int c = 0; c < 4; ++c) {
                static const char* CN[4] = {"Length","Offset","Rotation","Spread"};
                const std::string albl = std::string(EDN[el]) + " " + CN[c] + " CV depth";
                auto* k = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                    "param_atten_" + std::to_string(el) + "_" + std::to_string(c), storeResolver(),
                    -1.f, 1.f, 0.f, albl,
                    [el, c](Monsoon& m)          { return m.getGlobalAtten(el, c); },
                    [el, c](Monsoon& m, float v) { m.setGlobalAtten(el, c, v); });
                if (k) leftAttenuverters.push_back(k);
            }
        }

        // Per-lane global SPREAD trimpots — anchor param_spr_<el>, store the same lane.
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            auto* sp = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                "param_spr_" + std::to_string(el), storeResolver(),
                -1.f, 1.f, 0.f, std::string(EDN[el]) + " spread",
                [el](Monsoon& m)          { return m.getGlobalSpread(el); },
                [el](Monsoon& m, float v) { m.setGlobalSpread(el, v); });
            if (sp) pendingSpreadArcs.push_back({sp, el});   // arc reads the lane's spread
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
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                "param_wlevel_" + std::to_string(el), storeResolver(),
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
        //    PER-VOICE SENDS → their own subpanel" + §"The MACRO SEND-KNOB subpanel
        //    ENCAPSULATES ALL Macro→East sends"): the 7x4 mix-in sends + the 7x2
        //    PRE/POST taps now live on the SandsMacroSendSubpanel (they bind the SAME
        //    editor.macroSend/macroTap stores — the move is a UI RELOCATION, zero
        //    engine change; the distribution-param send amounts were born there).
        //    The Macro panel is narrower for it — the spec's "Macro is already big".

        // ── Direction cells (param_dir_<lane>) — per-lane direction toggle (Fwd/Rev/Pend/PingPong).
        // Macro is the global editor → DirCell sets the MONO direction (laneDirPending_).
        // Kit markers use EDITOR lane order (row 0..3 = MEL/OCT/REST/ACC), matching East.
        // Locked when no Monsoon or when Mono is present (Mono is the authority).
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
            // cell on editor row el targets engine lane el directly. (Historically
            // the orders differed and passing el straight in made the MELODY-row cell
            // drive REST's direction.) Anchor stays param_dir_<el>.
            bindWidget<DirCell>(
                "param_dir_" + std::to_string(el),
                std::function<void(DirCell*)>([this, el](DirCell* w) {
                    w->laneCol = editorDirCol[el];
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, ED_LANE_H * 0.9f));
                    w->getStateFn = [this, el]() -> int {
                        auto* mm = getMonsoon();
                        return mm ? (int)std::lround(mm->getGlobalDir(el)) & 3 : 0;
                    };
                    w->setStateFn = [this, el](int v) {
                        if (auto* mm = getMonsoon()) mm->setGlobalDir(el, (float)(v & 3));
                    };
                    w->pushUndoFn = [this, el](int oldV, int newV) {
                        auto* mm = getMonsoon(); if (!mm) return;
                        redDot::applyAndPushStoreEdit<Monsoon>(mm, "direction",
                            [el](Monsoon& m, float val) { m.setGlobalDir(el, val); },
                            (float)(oldV & 3), (float)(newV & 3));
                    };
                    w->lockWhen = [this]() { return !getMonsoon(); };
                })
            );
        }

        // ── CC_PROMPT_04 STEP 2: warp curve-editor trigger buttons (param_warpedit_<el>).
        //    Macro's button is ALWAYS available — it edits Macro's own delegated-default
        //    curve for the lane (the curve every ceded voice tracks) — locked only with no
        //    Monsoon attached (the store lives on Monsoon; the DirCell lock precedent).
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            bindWidget<dotModular::WarpCurveButton>(
                "param_warpedit_" + std::to_string(el),
                std::function<void(dotModular::WarpCurveButton*)>([this, el](dotModular::WarpCurveButton* w) {
                    w->laneCol = editorDirCol[el];
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    w->box.size = mm2px(Vec(6.5f, ED_LANE_H * 0.9f));   // the cell-column rhythm
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    w->lockWhen = [this]() { return !getMonsoon(); };
                    w->onOpen   = [this, el]() { openWarpPopup(el); };
                })
            );
        }

        // Direction gate-mod jacks (input_dir_mod_<lane>) — mono, gate cycles Fwd→Rev→Pend→PingPong.
        {
            Module* mod_ = module;
            auto themeIn = [mod_](redDot::GoldPolyPort* p) {
                p->lightTheme = [mod_]() { Monsoon* m = mod_ ? redDot::lookupMonsoon(mod_) : nullptr;
                                           return m && m->lightTheme; };
            };
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                bindInput<redDot::GoldPolyPort>("input_dir_mod_" + std::to_string(lane),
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
                bindInput<PJ301MPort>(
                    "input_vlor_cv_" + std::to_string(item), vlCvId(item));
                redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                    "param_vlor_atten_" + std::to_string(item), storeResolver(),
                    -1.f, 1.f, 0.f, std::string("Voice range ") + vlorCN[item] + " CV depth",
                    [item](Monsoon& m)          { return m.getVoiceLorAttenMacro(item); },
                    [item](Monsoon& m, float v) { m.setVoiceLorAttenMacro(item, v); });
            }
            bindWidget<DirCell>(
                "param_vlor_dir",
                std::function<void(DirCell*)>([this, vlorCol](DirCell* w) {
                    w->laneCol = vlorCol;
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, dotModular::SandsGrid::RANGE_LANE_H * 0.9f));
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    w->getStateFn = [this]() -> int {
                        auto* mm = getMonsoon();
                        return mm ? (int)std::lround(mm->getVoiceLorMacroDir()) & 3 : 0;
                    };
                    w->setStateFn = [this](int v) {
                        if (auto* mm = getMonsoon()) mm->setVoiceLorMacroDir((float)(v & 3));
                    };
                    w->pushUndoFn = [this](int oldV, int newV) {
                        auto* mm = getMonsoon(); if (!mm) return;
                        redDot::applyAndPushStoreEdit<Monsoon>(mm, "voice-range direction (Macro)",
                            [](Monsoon& m, float val) { m.setVoiceLorMacroDir(val); },
                            (float)(oldV & 3), (float)(newV & 3));
                    };
                    w->lockWhen = [this]() { return !getMonsoon(); };
                })
            );
            bindInput<redDot::GoldPolyPort>("input_vlor_dir_mod",
                vlorDirModId(), std::function<void(redDot::GoldPolyPort*)>(themeIn));
        }

        paramMgr = new SandsParameterManager(nullptr, nullptr, 7, 0, true);   // monoContext: V1 interpolates from the MONO draw
        flushSpreadArcs();   // attach spread mod-arcs on top of the trimpots

        // dot.modular connect mark (brand mark; greyed when no Monsoon attached).
        {
            connectMark = redDot::makeConnectMark(module, mm2px(rack::math::Vec(W_MM * 0.5f, 124.f)), mm2px(8.f));
            addChild(connectMark);
        }
    }

    ~StraitsSandsMacroVisualWidget() override {
        // The scrim + popup are SCENE children while open, and their lambdas
        // capture this widget — detach + delete them now (immediate, not the
        // deferred requestDelete path) so they can never outlive the host.
        closeWarpPopup(/*immediate=*/true);
        delete paramMgr;
    }

    // ── the StraitsBase wheel (task 84): Macro OWNS its subpanels ────────────
    // StraitsLane models are base-spawned ONLY (unregistered — plugin.cpp);
    // the base spawns them docked and owns their IDs forever. The same wheel,
    // family-parameterised (ui/SandsSnap.hpp): the context menu spawns the
    // send subpanel and the Distribution expander DOCKED (linked from birth —
    // addModule runs updateExpanders), ADOPTS parked panels of those models
    // instead of duplicating them, and untoggle removes them from the dock.
    // The owned IDs live in the SAME runIds the snap cluster already walks.
    redDot::SandsSnapHostState* snapState() {
        auto* m = dynamic_cast<StraitsSandsMacroVisual*>(module);
        return m ? &m->snap : nullptr;
    }
    // Macro's seating family — the step() cluster's fam, verbatim (BOTH right-
    // side subpanels, the spec's "any order": the right chain is the order).
    // The PHASE DIST subpanel joins (CC_PROMPT_PHASE_DISTORTION_PANEL TASK 1:
    // the §14 store's authoring panel seats beside its family).
    static bool macroSeatingFamily(rack::Module* x) {
        return x && (x->model == modelSandsDistributionExpander
                  || x->model == modelSandsMacroSendSubpanel
                  || x->model == modelSandsPhaseDistSubpanel);
    }
    // The adopt-eligibility test: the candidate's LEFT neighbour must be loose —
    // null, or neither a Sands host visual nor a Sands subpanel (never steal
    // from another host's dock — East seats its own Distribution expander —
    // never break into a parked pair's middle; its loose head is the adoptable
    // one).
    static bool macroLooseLeft(rack::Module* l) {
        return !l || (l->model != modelStraitsEastSandsVisual
                   && l->model != modelStraitsSandsMacroVisual
                   && l->model != modelSandsDistributionExpander
                   && l->model != modelSandsMacroSendSubpanel
                   && l->model != modelSandsPhaseDistSubpanel);
    }
    bool hasSubpanel(Model* model) {
        auto* st = snapState();
        return st && redDot::sandsHasOwnedSubpanel(*st, macroSeatingFamily, model);
    }
    bool toggleSubpanel(Model* model) {
        auto* st = snapState();
        if (!st) return false;
        const bool acted = redDot::sandsToggleSubpanel(this, *st, macroSeatingFamily, macroLooseLeft, model);
        if (acted) st->needsResnap = true;   // the one-shot consumer re-seats the run
        return acted;
    }

    void appendContextMenu(Menu* menu) override {
        ModuleWidget::appendContextMenu(menu);
        auto* mod = dynamic_cast<StraitsSandsMacroVisual*>(module);
        if (!mod) return;
        // Spread interpolation target moved to the Monsoon module context menu.
        // ── the StraitsBase wheel (task 84): subpanel dock toggles ──
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Subpanels"));
        menu->addChild(createCheckMenuItem("SENDS", "",
            [this]() { return hasSubpanel(modelSandsMacroSendSubpanel); },
            [this]() { toggleSubpanel(modelSandsMacroSendSubpanel); }));
        menu->addChild(createCheckMenuItem("DISTRIBUTION", "",
            [this]() { return hasSubpanel(modelSandsDistributionExpander); },
            [this]() { toggleSubpanel(modelSandsDistributionExpander); }));
        menu->addChild(createCheckMenuItem("PHASE DIST", "",
            [this]() { return hasSubpanel(modelSandsPhaseDistSubpanel); },
            [this]() { toggleSubpanel(modelSandsPhaseDistSubpanel); }));
        // ── UNIFIED ADDRESSING Stage 2b: the MACRO (global) voice range ──────────
        // Macro's GLOBAL voice-range row (the L/O/R+dir every FOLLOWING voice reads —
        // the Macro tier of the global->voice map) is authored on the range surface
        // (Stage 3); the reset lives here today. The Monsoon EDITOR store is the
        // single authority; the engine picks it up next control block via
        // pushVoiceLorEditor. Resetting to identity (16/0/0/Forward) restores the
        // pass-through law by VALUE — the Stage-1/2a goldens' precondition.
        if (auto* mm = getMonsoon()) {
            menu->addChild(new MenuSeparator);
            menu->addChild(createMenuLabel("Voice range (global, unified addressing)"));
            {   // (bug 23) the menu text READS THE CAP (the identity sentinel is kPatternLengthCap)
                static char idLbl[64];
                std::snprintf(idLbl, sizeof idLbl, "Reset global range to identity (%d/0/0, fwd)", (int)dotModular::kPatternLengthCap);
                menu->addChild(createMenuItem(idLbl, "",
                    [mm]() { mm->resetVoiceLorMacro(); }));
            }
        }
    }

    // ── UNIFIED ADDRESSING Stage 3: the voice-range strip's context menu ────────
    // Right-click on the strip (top of the grid): the MACRO tier's DIRECTION (the
    // LaneDir order) + the identity reset. No delegation items here — this IS the
    // Macro tier; the per-voice follow/independent switch lives on East's strip.
    bool openVoiceRangeMenu() {
        auto* m = getMonsoon();
        if (!m) return false;
        struct RangeDirItem : MenuItem {
            StraitsSandsMacroVisualWidget* widget;
            int dir;
            void onAction(const event::Action& e) override {
                if (auto* mm = widget->getMonsoon()) mm->setVoiceLorMacroDir((float)dir);
            }
        };
        Menu* menu = createMenu();
        menu->addChild(createMenuLabel("Voice range (global, unified addressing)"));
        menu->addChild(new MenuSeparator);
        static const char* const dirNames[4] =
            { "Forward", "Reverse", "Pendulum", "PingPong" };
        const int curDir = (int)std::lround(m->getVoiceLorMacroDir()) & 3;
        for (int d = 0; d < 4; ++d) {
            auto* it = new RangeDirItem;
            it->text = dirNames[d];
            it->rightText = (curDir == d) ? "✓" : "";
            it->widget = this; it->dir = d;
            menu->addChild(it);
        }
        menu->addChild(new MenuSeparator);
        {   // (bug 23) the menu text READS THE CAP
            static char idLbl2[64];
            std::snprintf(idLbl2, sizeof idLbl2, "Reset global range to identity (%d/0/0, fwd)", (int)dotModular::kPatternLengthCap);
            menu->addChild(createMenuItem(idLbl2, "",
                [m]() { m->resetVoiceLorMacro(); }));
        }
        // ── Stage 4: the OUTPUT MASK (the MACRO tier — the GLOBAL mask every follow-
        // Macro voice reads through). The per-voice masks live on East's strip menu.
        {
            struct MaskBitsItem : MenuItem {
                StraitsSandsMacroVisualWidget* widget;
                uint64_t bits;   // the DECIDED uint64 (STEPS_32 Stage 2a)
                void onAction(const event::Action& e) override {
                    if (auto* mm = widget->getMonsoon()) {
                        const uint64_t oldB = mm->getMaskMacroPatternBits();
                        mm->setMaskMacroPatternBits(bits);
                        redDot::applyAndPushStoreEdit<Monsoon>(mm, "Global mask pattern",
                            [](Monsoon& m2, uint64_t b) { m2.setMaskMacroPatternBits(b); }, oldB, bits);
                    }
                }
            };
            menu->addChild(new MenuSeparator);
            menu->addChild(createMenuLabel("Output mask (global)"));
            // THE BASE MODE — ONE choice (Rodney: "a choice, not two separate items"),
            // a radio pair in a submenu (the East twin). (A4) Absolute-1's READ runs
            // the FULL PHRASE (the playheads march the whole phrase; the OUTPUT plays the LOR
            // window only); Cycle confines the read. The painted overlay is NOT a
            // base — it composes on either; returning to Cycle with a pattern painted
            // keeps the overlay (kind 2 = cycle + overlay).
            // CC_PROMPT_UAS_CYCLE_PHRASE_MODE (names: Rodney 2026-11-24) — ONE 3-way base-mode choice:
            //   Global   (default): the voice window follows the GLOBAL phrase — O=0, R=transport
            //            offset, L=transport length. A Cycle-type read whose window IS the phrase, so
            //            the pattern repeats every global lap (fixes the old 16-over-32 bug).
            //   Cycle:   the read cycles within the row's OWN authored LOR window (polymeter).
            //   Absolute: full-phrase read, plays the LOR only (abs1 — the existing base).
            // Global and Cycle share the mask kind (0, or 2 when a pattern is painted); they differ
            // ONLY by the phrase flag. Absolute is mask kind 1. The three are mutually exclusive;
            // this macro selector drives the Macro row + every voice together (the global default).
            menu->addChild(createSubmenuItem("Base mode", "",
                [m](Menu* sub) {
                    auto cycleKind = [m]() -> float {
                        return (m->getMaskMacroPatternBits() == dotModular::kMaskLenMask) ? 0.f : 2.f;
                    };
                    // (2026-11-29e, Rodney's ruling) MACRO SETS ONLY MACRO. This used to write
                    // every voice's mode as well, which silently destroyed the per-voice East
                    // choices - the same bug as a Macro LOR edit stomping East's rows would be.
                    // Macro's mode now reaches the voices that DELEGATE to it, through
                    // voiceCycleModeEffective_ (voiceLorLocalEast_ ? the voice's : Macro's), so
                    // "Macro means everything Macro, common to all voices" still holds for the
                    // delegated ones, and an East-owned voice keeps its own.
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
            // (follow-R retired 2026-11-21: the painted pattern is static in global-step space)
            menu->addChild(new MenuSeparator);
            auto* allOn = new MaskBitsItem;
            allOn->text = "Set mask all on";
            allOn->widget = this; allOn->bits = dotModular::kMaskLenMask;   // the RING's all-on (Stage 2a — was 65535.f)
            menu->addChild(allOn);
            auto* fromRange = new MaskBitsItem;
            fromRange->text = "Set mask from range";
            fromRange->widget = this;
            // the preset: the GLOBAL voice LOR window as the play set (the abs1 region — ONE range)
            fromRange->bits = SequencerEngine::windowMaskBits(
                std::max(1, (int)std::lround(m->getVoiceLorMacro(0))),
                (int)std::lround(m->getVoiceLorMacro(1)));
            menu->addChild(fromRange);
            menu->addChild(createMenuItem("Reset mask to cycle (all on)", "",
                [m]() { m->resetMaskMacro(); }));
        }
        return true;
    }

    Monsoon* getMonsoon() {
        return module ? redDot::lookupMonsoon(module) : nullptr;
    }

    // ── CC_PROMPT_04 STEP 3: the warp curve popup ──────────────────────────────────
    // Macro's popup edits globalWarpF[lane] — ITS OWN delegated-default curve (the curve
    // every ceded voice on that lane tracks; the button is always available). Closes on
    // tab switch or Monsoon detach. Placed over the LEFT cluster (3..83mm) so the lane's
    // bars + the w-level column stay visible; a module-sized scrim under it closes on any
    // click. Every edit path commits setGlobalWarpF + bumps requestWarpRebuildLane-
    // Delegating — the lane's bars across DELEGATING voices redistribute live (prompt-
    // 03's "Macro curve/w edit" dirty scope).
    // Z-ORDER (CC_PROMPT_04-FIX): the scrim + popup attach to APP->scene — the
    // createMenu/MenuOverlay host — NOT to this module widget. A module child draws
    // and receives events WITHIN the module's own layer: later-drawn module children,
    // adjacent modules and cables render on top of it (controls show through) and
    // higher layers intercept presses before the popup's knobs (can't grab / can't
    // drag). As the scene's LAST children they float above everything and own their
    // events; geometry is SCENE-space, converted from module-local via
    // getAbsoluteOffset (the box.pos chain through rack scroll + zoom).
    dotModular::WarpCurvePopup* warpPopup_ = nullptr;
    rack::widget::Widget*       warpScrim_  = nullptr;
    int warpPopupTab_ = -1;

    void openWarpPopup(int lane) {
        closeWarpPopup();
        Monsoon* m = getMonsoon();
        if (!m || lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return;
        const rack::math::Vec sceneOrigin = getAbsoluteOffset(rack::math::Vec(0.f, 0.f));
        auto* scrim = new dotModular::WarpPopupScrim();
        scrim->box.pos  = sceneOrigin;       // this module's rect, in SCENE coordinates
        scrim->box.size = box.size;
        scrim->onClick  = [this]() { closeWarpPopup(); };
        APP->scene->addChild(scrim);         // BEFORE the popup → popup on top (draw + events)
        auto* pop = new dotModular::WarpCurvePopup();
        pop->resolveMon  = [this]() { return getMonsoon(); };
        pop->slot        = dotModular::VoiceResolver::voiceSlot(viewVoice + 1);  // informational
        pop->lane        = lane;
        pop->macroGlobal = true;             // Macro authors the delegated default
        pop->laneName    = dotModular::SandsLaneNames::EDITOR[lane];
        pop->voiceName   = "MACRO";
        pop->isLight     = [this]() { auto* mm = getMonsoon(); return mm && mm->lightTheme; };
        pop->box.pos     = getAbsoluteOffset(mm2px(Vec(3.f, 16.f)));   // module-local → scene-space
        APP->scene->addChild(pop);
        pop->refresh();
        warpScrim_  = scrim;
        warpPopup_  = pop;
        warpPopupTab_ = tabGroup ? tabGroup->getSelectedTab() : -1;
    }
    // Detach from the SCENE — the owner while open, NOT this module widget. The
    // default path uses requestDelete (deferred to the scene's next step) because
    // closeWarpPopup runs inside event dispatch (the scrim's own onButton) and
    // inside step(): deleting a widget mid-dispatch invalidates the parent's child
    // iteration. immediate=true (host destruction) detaches + deletes NOW via the
    // widget's current parent.
    void closeWarpPopup(bool immediate = false) {
        if (warpScrim_) {
            if (immediate) {
                if (warpScrim_->parent) warpScrim_->parent->removeChild(warpScrim_);
                delete warpScrim_;
            } else {
                warpScrim_->requestDelete();
            }
            warpScrim_ = nullptr;
        }
        if (warpPopup_) {
            if (immediate) {
                if (warpPopup_->parent) warpPopup_->parent->removeChild(warpPopup_);
                delete warpPopup_;
            } else {
                warpPopup_->requestDelete();
            }
            warpPopup_ = nullptr;
        }
        warpPopupTab_ = -1;
    }

    // STEP 4b: ownership authority for the Macro widget's V1 view. Macro is present
    // (this widget IS Macro). SANDS CONSOLIDATION Step 7: monoV1Owner removed — V1
    // ownership now via eastV1Owner[] only. lockedOn(MACRO,0,l) == owner(0,l)!=MACRO,
    // i.e. "Mono owns it" — matching the old mv->ownerDispId(l) > 0.5 test.
    // NOTE: currently UNUSED — laneEditBlockedFn stopped gating V1 LOR on Mono ownership (Macro's own
    // global LOR is always editable, matching its spread). Kept because the tracked East-ownership
    // open question (SANDS_TOPOLOGY_RESOLVER_PLAN.md) may revive a per-lane V1 ownership predicate.
    //[[maybe_unused]] dotModular::SandsTopology buildV1Topo() {
    //[[maybe_unused]] 
    dotModular::SandsTopology buildV1Topo() {
        dotModular::SandsTopology::Inputs in;
        if (auto* mon = getMonsoon()) {
            mon->expanderManager.fillPresence(in, mon->engine.numPolyVoices);  // single authority
            // MVC step 1d: Mono's owner is STORE-BACKED (editor.monoOwner via getMonoOwner).
            // mon IS the Monsoon store owner; was mv->params[ownerDispId(l)].
            // SANDS CONSOLIDATION Step 7: monoV1Owner removed — V1 ownership via eastV1Owner only.
        }
        return dotModular::SandsTopology::build(in);
    }

    // LOR is STORE-BACKED (MVC step 1: LOR de-param). Macro's GLOBAL LOR lives in the store's
    // dedicated globalLor[12] array (lane*3 + c), NOT East's per-slot lorBase[336] -- Macro's
    // LOR is global, not per-voice. globalLor is the array the ENGINE already reads
    // (MonsoonSandsManager getGlobalLor) and that already persists (PersistenceManager
    // editorGlobalLor). The 12 globalDnaId params were a redundant mirror of it; removing them
    // leaves get/setGlobalLor as the single source. lane here is the ENGINE lane, matching
    // getGlobalLor's indexing.
    void saveLOR() {
        if (!module || !visualEditor) return;
        auto* mm = getMonsoon(); if (!mm) return;
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {   // l = engine lane
            const auto& lane = visualEditor->currentState.lanes[l];
            mm->setGlobalLor(l, 0, (float)lane.length);
            mm->setGlobalLor(l, 1, (float)lane.offset);
            mm->setGlobalLor(l, 2, (float)lane.rotation);
        }
    }
    void loadLOR() {
        if (!module || !visualEditor) return;
        auto* mm = getMonsoon(); if (!mm) return;
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {   // l = engine lane
            auto& lane = visualEditor->currentState.lanes[l];
            lane.length   = std::max(1,(int)std::round(mm->getGlobalLor(l, 0)));
            lane.offset   = (int)std::round(mm->getGlobalLor(l, 1));
            lane.rotation = (int)std::round(mm->getGlobalLor(l, 2));
        }
    }

    // (macroOwnProbability DELETED — CC_PROMPT_UI_TO_RESOLVER_SPEC step 2. The bars
    //  now call the ONE accessor directly — monsoon->engine.effectiveProbability(
    //  voice, lane, step, SequencerEngine::ProbLens::MacroOwn) — the same call the
    //  prob CV OUT makes through VoiceResolver::laneProbabilityAtStep. One producer,
    //  both consumers; the widget-level wrapper had nowhere left to add value.)

    // ── the resnap hardening, HOST side: this panel's own drag-end re-seats its
    // subpanel run (the subpanel's own drag-end flags via SandsSnapGuest; the
    // poll catches foreign inserts) ──
    void onDragEnd(const rack::event::DragEnd& e) override {
        ModuleWidget::onDragEnd(e);
        if (auto* m = dynamic_cast<StraitsSandsMacroVisual*>(module))
            m->snap.needsResnap = true;
    }

    void step() override {
        ModuleWidget::step();
        // (CC_PROMPT_CADENCE_C1B STAGE C) publish the Macro-strip gesture snapshot
        // (the zone→items law as East's): only the STRIP owner touches the Macro
        // row; lane gestures edit the live per-voice lane stores (nothing to suspend).
        if (auto* mm = dynamic_cast<StraitsSandsMacroVisual*>(module)) {
            const auto& ld = visualEditor ? visualEditor->lorDrag : redDot::SandsRangeGestureCore::LorDragState{};
            mm->lorGestureActive = ld.active && ld.owner == redDot::SandsRangeGestureCore::LorDragState::O_STRIP;
            // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY, FINAL MODEL) PER-ITEM suspend —
            // the ONE zone→items map (lorGestureItemsFor) mirroring the reducer's
            // per-zone writes: Z_WINDOW suspends OFFSET only, Z_START OFFSET+LENGTH,
            // Z_END LENGTH only, Z_ROTATION ROTATION only. Was the coarse blanket
            // ({zone != Z_ROTATION, ·, ·}) that froze offset+length for every drag.
            mm->lorGestureItems  = redDot::SandsRangeGestureCore::lorGestureItemsFor(
                mm->lorGestureActive, ld.zone);
        }
        kitStep();   // kit: dev-mode live-reload poll (no-op unless enabled)
        // ── the Sands subpanel snap cluster (ui/SandsSnap.hpp): 0.1 s adjacency
        // poll + the event fast path + the one-shot consumer. The family run is
        // BOTH right-side subpanels (the spec's "any order" — the right chain IS
        // the canonical order): the Distribution expander AND the Macro send
        // subpanel.
        if (auto* m = dynamic_cast<StraitsSandsMacroVisual*>(module)) {
            auto fam = [](rack::Module* x) {
                return x && (x->model == modelSandsDistributionExpander
                          || x->model == modelSandsMacroSendSubpanel);
            };
            auto take = [](rack::Module* x) -> bool {
                auto* g = dynamic_cast<redDot::SandsSnapGuest*>(x);
                return g && g->needsResnap.exchange(false, std::memory_order_relaxed);
            };
            redDot::sandsSnapStep(this, m->snap, fam, take);
        }
        if (!module || !paramMgr || !visualEditor) return;
        Monsoon* monsoon = getMonsoon();
        // CC_PROMPT_04: close the curve popup when its bound target goes away — tab
        // switch or Monsoon detach.
        if (warpPopup_ && (!monsoon || warpPopupTab_ < 0 ||
                           (tabGroup && tabGroup->getSelectedTab() != warpPopupTab_)))
            closeWarpPopup();
        if (!monsoon) { if (visualEditor) visualEditor->clearPlaySteps(); return; }

        // MVC step 1: the dual-write GLOBAL mirror is fully RETIRED. Every global-slice
        // group -- LOR, attenuverters, direction -- is store-backed now (editor.globalLor /
        // globalAtten / globalDir), so the engine reads the store directly and there is no
        // params->store mirror left to run here.

        int wantLight = monsoon->lightTheme ? 1 : 0;
        if (wantLight != lastThemeLight) {
            lastThemeLight = wantLight;
            // Kit's loadPanel() added the SvgPanel as a child; swap its background.
            for (Widget* child : children) {
                if (auto* sp = dynamic_cast<app::SvgPanel*>(child)) {
                    sp->setBackground(wantLight ? panelSvgLight : panelSvgDark);
                    break;
                }
            }
            if (visualEditor) visualEditor->setTheme(wantLight != 0);
        }

        PatternEngine*   pe = &monsoon->engine.pe;
        SequencerEngine* se = &monsoon->engine;

        // INERT until the Straits East CV expander is attached (defines poly voice
        // count; without it there are no poly lanes to show). Show the hint, skip
        // all data work.
        // INERT unless poly data exists (expander + >=1 poly voice; matches the
        // engine's polyBaseActive). See the East visual note re: >=1 vs >=2.
        // Macro's OWN global base (V1 + V2..V16 LOR/spread knobs) is always editable — it edits
        // Macro's own params, which exist regardless of any expander. East only supplies the poly
        // voice COUNT (tabGroup->setActiveCount below limits selectable tabs to it, so without East the
        // only tab is V1). So we no longer early-return / set inert when East is absent — that used to
        // kill ALL of Macro's editing, producing the asymmetry where Mono+Macro/no-East blocked Macro
        // LOR while spread (a separate control) stayed editable. inert stays false; editing is live.
        visualEditor->inert = false;

        if (paramMgr->patternEngine != pe) {
            paramMgr->patternEngine             = pe;
            paramMgr->sequencerEngine           = se;
            paramMgr->spreadMgr.patternEngine   = pe;
            paramMgr->spreadMgr.sequencerEngine = se;
        }

        auto* mod = static_cast<StraitsSandsMacroVisual*>(module);

        if (!initialized) {
            loadLOR();
            // Direction is store-backed, authoritative, and PERSISTED (editorGlobalDir).
            // It must NOT be seeded from the engine here: on patch load the store already
            // holds the saved value, but engine.laneDirPending_ is still at its Forward
            // default (the store drives the engine, not the reverse), so seeding would
            // clobber the loaded direction with 0. (This is exactly the "widget must NOT
            // overwrite FROM the engine" rule noted below -- the old seed was safe only
            // because it wrote a re-derivable display proxy, not the authoritative store.)
            // SEND VOICE reopen (CC_FIX_SEND_VOICE_FROM_MACRO): on construction/load the
            // strip re-selects the STORED Macro voice (Monsoon::macroViewVoice, voice
            // number 1..16) and publishes it as the sends' voice — one publish here, then
            // step()'s diff below keeps it true. Tabs are pristine on this first frame
            // (setActiveCount runs later in step), so selectTab cannot be refused; if the
            // stored voice exceeds the active poly count, setActiveCount falls back below
            // and the diff republishes the fallen-back tab.
            const int storedVoice = std::max(1, std::min(monsoon->macroViewVoice, 16));
            if (tabGroup) tabGroup->selectTab(storedVoice - 1);
            viewVoice     = storedVoice - 1;
            sentVoiceTab_ = viewVoice;
            publishedMon_ = monsoon;
            monsoon->macroViewVoice = storedVoice;
            monsoon->engine.pe.setSendVoice(dotModular::VoiceResolver::slot(storedVoice));
            initialized = true;
        }

        // ── Direction sync: Step 4 (lane_direction_homes.md) — NO sync needed.
        //    dirDispId IS the home. The DirCell writes it, the manager reads it and pushes
        //    to laneDirPending_. The widget must NOT overwrite dirDispId FROM the engine.
        //    (Macro only owns lanes 0..3 when Mono delegates them — the manager handles
        //    ownership by reading from the correct expander.)

        // Spread: processDNA has already applied CV offset to SPREAD_REST/MEL/OCT params.
        // Read effective values here for SpreadManager display.
        paramMgr->setSpreadAll(0, mod->spreadEffective[0]);
        paramMgr->setSpreadAll(1, mod->spreadEffective[1]);
        paramMgr->setSpreadAll(2, mod->spreadEffective[2]);
        paramMgr->setSpreadAll(3, mod->spreadEffective[3]);
        // (Spread target mode pulled from the engine by SpreadManager — no push needed.)

        // CV applied at control rate in Monsoon::process() — base + cv*atten*scale.

        // Which voice to DISPLAY (read-only view lens). Tab 0 = mono (V1, always
        // active); tabs 1..15 = poly voices V2..V16. Active = mono + active poly count.
        if (tabGroup) {
            tabGroup->setActiveCount(dotModular::VoiceResolver(monsoon->engine).activeVoiceCount());
            viewVoice = std::min(tabGroup->getSelectedTab(),
                                 monsoon->engine.numPolyVoices);   // 0..numPolyVoices
        }
        // SEND VOICE publish (CC_FIX_SEND_VOICE_FROM_MACRO): the MACRO strip owns the
        // sends' voice. On every tab change (and via the init block once on load) write
        // BOTH homes — the persisted Monsoon field (voice number 1..16, saved with the
        // patch) and the engine's sendVoice_ (what the send subpanel resolves live, the
        // same slot(V) mint East uses for displayedVoice). Macro NEVER writes
        // displayedVoice — that stays East's own selection.
        if (monsoon && (viewVoice != sentVoiceTab_ || monsoon != publishedMon_)) {
            sentVoiceTab_ = viewVoice;
            publishedMon_ = monsoon;
            monsoon->macroViewVoice = viewVoice + 1;
            monsoon->engine.pe.setSendVoice(dotModular::VoiceResolver::slot(viewVoice + 1));
        }
        // Voice NUMBER (1..16) for the displayed tab: tab 0 = V1 (mono), tab v = V(v+1).
        // CC_FIX_MACRO_NO_VOICE1_SPECIAL: the tab-kind flag and the poly-slot remap that
        // used to fork the three display paths below are GONE — every viewed voice
        // V1..V16 takes the ONE slot expression VoiceResolver::slot(viewVoice + 1);
        // slot(1) mints the mono slot (the compile-time-pinned equality), so the single
        // expression IS the poly expression applied to every voice. No V1 special case
        // may creep back in — that is the anti-pattern the doc names. (v1Editable
        // removed earlier — its only use, hiding Macro attens on V1, was dropped in P1.)

        // Mix-in sends: STORE-BACKED via the StoreKnobs above (they read/write
        // getMacroSend/setMacroSend for the live view voice directly). The old per-voice
        // load/store sync dance and its clobber guard are gone -- no display proxy to sync.

        saveLOR();
        // (syncPatternEngineToEditor DELETED — CC_PROMPT_UI_TO_RESOLVER_SPEC step 2: its
        //  probability writes were dead the same frame — the loop below overwrote all 7
        //  lanes from the ONE accessor — and its SpreadManager::getInterpolatedValue path
        //  was the last SpreadInterp-in-UI bar composition outside the accessor.)
        // ── The bars read the ONE accessor (CC_PROMPT_UI_TO_RESOLVER_SPEC step 2) ──
        // Every lane, every step, the DISPLAYED voice's slot — ONE expression for
        // V1..V16 (CC_FIX_MACRO_NO_VOICE1_SPECIAL: slot(viewVoice + 1), no mono arm;
        // on the V1 tab it mints the mono slot 0, bit-identical to the old branch) —
        // the SAME call the prob CV OUT makes through
        // VoiceResolver::laneProbabilityAtStep (MacroOwn lens: the published base draw +
        // Macro's OWN spread + the ONE warp composition; Macro never borrows East). One
        // producer, both consumers — bars and out can no longer diverge.
        {
            const auto barVoice = dotModular::VoiceResolver::slot(viewVoice + 1);
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
                for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                    visualEditor->currentState.lanes[lane].probabilities[s] =
                        dotModular::SandsProbView::forMacro(monsoon->engine)
                            .at(barVoice, dotModular::LaneId{lane}, s);
            }
        }

        // Surface Macro's OWN CV-applied L/O/R to the display window. Previously
        // this read the engine output (eng.polyLen[0] etc.), but when East owns a
        // lane the engine value is East's, so the Macro panel showed East's LOR —
        // a category error (the panel should represent the MACRO module's own
        // state, regardless of who owns the lane downstream). processDNA publishes
        // Macro's own base + CV-only delta per lane/item (0=LEN 1=OFF 2=ROT), which
        // is exactly Macro's own CV-applied value independent of ownership.
        // Display-only. (Lane base rings already come from Macro's own params via
        // loadLOR; this overlay now matches them.)
        auto& eng = monsoon->engine;
        // Per-lane direction cue: (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the derived
        // view's sign (the macro ROW's frame authority + the lane's latched walk law —
        // the holder is gone; the walk's own bounce sign IS Macro's direction law).
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            int vt, vs;
            eng.macroLaneDisplay(l, vt, vs);
            visualEditor->setLanePlayDir(l, eng.lastPlayDir * vs);
        }
        // TAB-1 MONO MIRROR: view tab 1 = voice 1 = the mono master strand when Sands
        // Mono is attached. Show mono's LORS read-only (consistent treatment with the
        // other voices' display), not Macro's global base. (Macro's left attenuverters
        // are hidden on tab 1 via gen panel / widget — Macro's global base doesn't reach
        // voice 1; only the mix-in sends could, under the deferred interp. Y.)
        // (tab1Mono removed — its only use, readOnly=tab1Mono, was replaced by the
        // per-lane laneEditBlockedFn set in the constructor.)
        // When V1 is editable (no Mono), Macro's global LOR knobs act as the V1 base.
        // The global base params are already wired to the engine for poly; for V1,
        // processDNA reads them via publishGlobal which writes all mono strands.
        // Macro V1 editing is locked PER-LANE via laneEditBlockedFn (set up in the
        // constructor): on the V1 tab with Mono attached, a lane is locked iff Mono owns
        // it; Macro-owned (delegated) lanes stay editable. This replaced the old blunt
        // readOnly = tab1Mono, which locked ALL of Macro's V1 whenever Mono was present
        // (so Macro-owned lanes couldn't be edited in Mono+Macro). readOnly stays false.
        visualEditor->readOnly = false;
        // P1 (G1 no-hide): Macro's left attenuverters are ALWAYS visible — they were
        // previously hidden on the V1 tab when Mono was attached. They stay shown now;
        // whether Macro displays its own base vs mirrors Mono on V1, and any locking,
        // is handled by the delegation P-items (P4/P5/P6), not by hiding.
        for (rack::Widget* w : leftAttenuverters) if (w) w->visible = true;
        {
            // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage A) the lane-RANGE display reads
            // the engine's LATCHED authority — effectiveLaneLor (base live + CV committed
            // at the voice-frame edge) through the macro-row LOR representative, the SAME
            // voice macroLaneDisplay uses — so the range, the playhead and the audio walk
            // one window. Was `macroBase + macroCVDelta` (the manager's applyMacroCV
            // recomputed it live every control block → the range glided at video rate).
            // The send/tap deltas (macroPreDelta/macroPostDelta) keep their own reads;
            // macroCVDelta remains the SEND source — only this RANGE display stopped
            // reading it. l = editor lane == strand index (the unified addressing).
            const int repVoice = eng.macroLaneRepVoice();
            for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
                int ownLen, ownOff, ownRot; SequencerEngine::LaneDir ownDir;
                eng.effectiveLaneLor(dotModular::VoiceResolver::slot(repVoice + 1),
                                     eng.strandLaneId(l), ownLen, ownOff, ownRot, ownDir);
                ownLen = std::max(1, ownLen);
                visualEditor->setLaneDisplayLOR(l, ownLen, ownOff, ownRot);
                // (Stage B, the FINAL MODEL) the lane's WIREFRAME row — base + PENDING
                // (the live-modulated window) through the SAME representative; drawn
                // only when the surface's modViz flag is on AND it diverges from the
                // committed window (no CV ⇒ no wireframe).
                {
                    int pl_, po_, pr_; SequencerEngine::LaneDir pd_;
                    eng.effectiveLanePreview(dotModular::VoiceResolver::slot(repVoice + 1),
                                             eng.strandLaneId(l), pl_, po_, pr_, pd_);
                    visualEditor->setLanePreviewLOR(l, pl_, po_, pr_);
                }
                // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the DERIVED VIEW replaces the
                // retired macroLaneTick_ holder: the macro ROW's frame authority mapped
                // through the lane's FULL latched LOR from the per-voice path — the same
                // law the holder maintained, computed on demand, O/R-correct.
                // MVC: hide the playhead when stopped (match Mono's started ? tick : -1), so
                // rotation CV only moves the chevron, not the playhead, when the seq is stopped.
                int vt, vs;
                eng.macroLaneDisplay(l, vt, vs);
                int ph = eng.started() ? vt : -1;
                // (fix/variation-scan-display) non-VAR lanes draw the SHARED window
                // playhead (per-voice tick + LOR → the ONE law). The VAR lane draws
                // THIS view-voice's SCANNED read index (engine stepAdvanceStrandIdx +
                // signed scan delta): the gate-mode chevron creeps ahead of the shared
                // playhead during a hold and rejoins on advance — in-window by
                // construction (getStrandIdx folds mod len), not the retired global scan.
                visualEditor->setLanePlayStep(
                    l, (l == SequencerEngine::EDITOR_LANE_VARIATION)
                            ? variationLanePlayheadForVoice(eng, dotModular::VoiceResolver::slot(viewVoice + 1))
                            : calcPlayhead(ph, ownLen, ownOff, ownRot));
            }
        }

        // ── UNIFIED ADDRESSING Stage 3: the voice-range strip (the MACRO tier) ──
        // The strip at the top of the grid shows + authors the GLOBAL voice range
        // row (macroVoiceLor_ — the row every follow-Macro voice reads through).
        // The animated read cell is the DISPLAYED VOICE's OWN read cell on EVERY
        // tab (CC_FIX_MACRO_NO_VOICE1_SPECIAL — V1 included: its cell is the same
        // slot-0 walk the engine runs for every follow-Macro voice, resolved
        // through the same ONE LOR authority; no mono arm). The engine caches each
        // read cell + walk sign per recompute. Never blocked: this is the tier's
        // own panel.
        {
            // ONE RANGE (the corrected model): the GLOBAL voice-LOR row (the row every
            // follower reads through — the same range the macro abs1 gates against).
            // CC_FIX_MACRO_STRIP_VOICE_PLAYHEAD amendment: the Macro strip shows the
            // macro range on EVERY tab — ONE range for all follow-Macro voices (L, O, R,
            // direction = macroVoiceLor_, exactly like the other Macro controls); an
            // East-local voice keeps its own range (voiceLorStore_) on EAST's strip.
            // (CC_PROMPT_CADENCE_C4) the display reads the EFFECTIVE accessor — the
            // C1b law (base live + CV committed at the phrase, suspended during a
            // gesture): what the strip shows is what the engine PLAYS. Was the raw
            // macroVoiceLor_ row (which smeared per-step under CV and ignored the
            // cadence). The direction stays live (C3's slice).
            int mL = 16, mO = 0, mR = 0;
            {
                int ml_, mo_, mr_; SequencerEngine::LaneDir md_;
                se->effectiveMacroRowLor(ml_, mo_, mr_, md_);
                mL = std::max(1, ml_); mO = mo_; mR = mr_;
            }
            // The read cell: the SHARED Macro frame's read cell + walk sign
            // (eng.macroFrameRead/macroFrameSign — the strip IS the Macro tier's
            // surface, one value for every tab). CC_FIX_MACRO_NO_VOICE1_SPECIAL removed
            // the V1 arm (no mono branch anywhere in the strip); the
            // CC_FIX_MACRO_STRIP_VOICE_PLAYHEAD amendment then moved the row playhead
            // off the displayed voice's OWN cell — reading it made the row track
            // whichever tab was selected (V1/V2/V3 diverged; global means
            // voice-independent). CC_FIX_MACRO_LANE_SEED Part 2 completes the law: the
            // frame is the MACRO ROW's walk (bounded by this mL/mO/mR), so the cell
            // runs INSIDE the authored window (L=8 @ O=16 walks [16,24), the same
            // frame value the Macro lanes' seed hangs under — one law, one walk).
            int rp = eng.started() ? eng.macroFrameRead() : -1;
            int sg = eng.macroFrameSign();
            visualEditor->setRangeState(mL, mO, mR, rp, sg, false, rangeLabel_);
            // (Stage B, the FINAL MODEL) the strip's WIREFRAME row — base + PENDING
            // (the live-modulated window), the twin of the committed feed above;
            // gated on the surface's existing modViz flag, drawn only when it
            // diverges from what plays. The drag-time wireframe call (track vs
            // freeze) stays the editor-side one-condition switch.
            {
                int pl_, po_, pr_; SequencerEngine::LaneDir pd_;
                se->effectiveMacroRowPreview(pl_, po_, pr_, pd_);
                visualEditor->setRangePreview(pl_, po_, pr_);
            }
            visualEditor->previewViz = monsoon->modVizMacro;
            // The mask surface reads the ENGINE's effective pattern (the UI-completion
            // unify — display-reads-engine, East's twin note): cycle = all-lit, range
            // = the window, painted = the ANCHORED working copy (rotates with R when
            // follow-R is on).
            visualEditor->setRangeMask(true, eng.effectiveOutputMaskMacro());
        }
    }

    // (the mix-in SEND grid labels MOVED with the strip — the send column headers
    // now draw on the SandsMacroSendSubpanel. The CRV header stays here.)
    void draw(const DrawArgs& args) override {
        ModuleWidget::draw(args);
        NVGcontext* vg = args.vg;

        // (P1/G1 no-hide: the old V1 atten-masking rectangle was removed — Macro's left
        // attenuverters are always visible, including on the V1 tab.)

        bool isLight = false;
        if (auto* mon = getMonsoon()) isLight = mon->lightTheme;

        auto font = APP->window->loadFont(rack::asset::system("res/fonts/DejaVuSans-Bold.ttf"));
        if (!font) font = APP->window->uiFont;
        if (!font) return;
        nvgFontFaceId(vg, font->handle);

        NVGcolor head = isLight ? nvgRGB(40,44,52) : nvgRGB(210,214,222);

        auto anchorMM = [&](const std::string& name, bool& ok) -> Vec {
            if (NSVGshape* s = findNamed(name)) { ok = true; return centerOf(s); }   // px
            ok = false; return Vec(0, 0);
        };

        // CC_PROMPT_04: the warp curve-editor ("CRV") column header, at the button column's X.
        nvgFontSize(vg, 6.0f);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgFillColor(vg, head);
        const float headerY = mm2px(ED_Y - 3.0f);   // 11mm — above lane 0 (14), below the tab band
        { bool ok = false; Vec cw = anchorMM("param_warpedit_0", ok);
          if (ok) nvgText(vg, cw.x, headerY, "CRV", nullptr); }
    }
};

// (pubSlewedLane_ DELETED with the old change-fingerprint gate — CC_PROMPT_UI_TO_RESOLVER_SPEC
//  step 3: the step cache reads the ONE accessor directly; nothing walks the raw
//  pubSlewed twins here any more.)

// ── Module process(): 3 poly probability CV outs (ch1 reserved, voices ch2+) ──
void StraitsSandsMacroVisual::process(const ProcessArgs&) {
    using namespace StraitsMacroVisualIds;
#ifdef MONSOON_PROFILE
    // WHOLE-PROCESS avgNs, RESTORED SAFELY (CC_PROMPT_TILT_AND_RAIL_FEELTEST — Rodney noted
    // it went missing): rdtsc bracket around ALL of process(), RAII so the no-Monsoon early
    // return below is covered too; logged at the existing ~50k-sample window as process=.
    // This is the MonsoonProfile.hpp SAFE FORM (now() = one rdtsc, chrono ONLY inside the
    // window's calibrateNsPerTick) — NEVER the per-sample std::chrono pair that caused the
    // 124%. Flag-off builds compile this guard to NOTHING (zero cost, byte-identical).
    struct MonsoonProfTotal {
        uint64_t t0 = monsoonProfile::now();
        ~MonsoonProfTotal() { monsoonProfAcc_total += monsoonProfile::now() - t0; }
    } monsoonProfTotal;
#endif
    MONSOON_PROF_BEGIN(lookup);   // lookup: the adjacency memo + dir-mod edge scan
    // LOOKUP AUTHORITY (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START): findMonsoonEitherSide
    // ran behind a /8 divider — a chain walk every 8 samples even on a STATIC rack. It
    // is now the memoized lookupMonsoon: a hit costs one relaxed atomic load + two
    // compares; the WALK runs once per topology generation (onExpanderChange bumped
    // the epoch; the multi-hop fan-out is the epoch's whole point — see
    // ui/ModuleLookupCore.hpp).
    Monsoon* mon = redDot::lookupMonsoon(this);
    if (!mon) {
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            auto& out = outputs[PROB_OUT_START + l];
            out.setChannels(1);
            // WRITE-ELIMINATION (perf fix, same discipline as the sweep below): setVoltage
            // only on BIT-difference. The port's own voltages[] is the last-written cache
            // (Rack holds output values once set), so an identical write was a no-op store;
            // comparing the LIVE port (not a shadow cache) makes this immune to
            // setChannels' shrink-zeroing and cable events — a skipped write is provably
            // one that would not have changed a bit.
            const float zero = 0.f;
            if (std::memcmp(&out.voltages[0], &zero, sizeof(float)) != 0)
                out.setVoltage(0.f);
        }
        return;
    }
    // ── Gate edge detection for dir_mod inputs ────────────────────────────
    // Mono jacks (1 channel). Rising edge cycles Fwd→Rev→Pend→PingPong→Fwd.
    // Cycles the dirDispId display proxy param; the widget's step() syncs to engine.
    {
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            // dirModId(el) is the jack on editor row el; globalDir is lane-indexed and
            // editor row == engine lane (identity), so eng = el directly. (Historically
            // the orders differed and cycling el directly advanced REST's direction.)
            auto& in = inputs[dirModId(el)];
            if (!in.isConnected()) continue;
            bool high = in.getVoltage(0) > 1.f;
            if (high && !dirModPrev[el]) {
                if (auto* mm = redDot::lookupMonsoon(this)) {
                    int cur = (int)std::lround(mm->getGlobalDir(el));
                    mm->setGlobalDir(el, (float)((cur + 1) % 4));
                }
            }
            dirModPrev[el] = high;
        }
        // (B) VOICE-LOR PARITY: the voice row's direction gate-mod — the same mono-jack
        // law, cycling the GLOBAL voiceLorMacroDir (the row every follow-Macro voice
        // reads; the whole locked ensemble moves together).
        {
            auto& vin = inputs[vlorDirModId()];
            if (vin.isConnected()) {
                bool high = vin.getVoltage(0) > 1.f;
                if (high && !vlorDirModPrev) {
                    if (auto* mm = redDot::lookupMonsoon(this)) {
                        int cur = (int)std::lround(math::clamp(mm->getVoiceLorMacroDir(), 0.f, 3.f));
                        mm->setVoiceLorMacroDir((float)((cur + 1) % 4));
                    }
                }
                vlorDirModPrev = high;
            }
        }
    }
    MONSOON_PROF_END(lookup);
    MONSOON_PROF_BEGIN(sweep);   // sweep: the /32 fingerprint gate + the change-driven resolve + the 7-lane prob-CV out writes
    const float scaleV = (mon->probOutScale == 0) ? 1.f : (mon->probOutScale == 1) ? 5.f : 10.f;
    auto& eng = mon->engine;
    const int nV = eng.numPolyVoices;
    const int nCh = 1 + nV;
    // Channel count is set EVERY sample (polyphony takes effect at once), all 7 lanes.
    for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l)
        outputs[PROB_OUT_START + l].setChannels(nCh < 1 ? 1 : nCh);
    // ── THE SWEEP GATE (CC_PROMPT_cpu_section_profile Part 3 — RESTORED by
    //    CC_PROMPT_restore_sweepsig_gate_START) ─────────────────────────────────────
    // 70dd837 deleted this gate for a step-cache keyed on the step NUMBER — it fired
    // at every step edge but could SKIP nothing else, and Rodney's bisect put
    // Macro-only back at ~3% CPU (this gate's idle skip was the 0.4%). A /32 throttle
    // ALONE was tried and reverted (e0981d5): throttling frequency still resolves
    // UNCONDITIONALLY every tick ≈ 22.7 µs/tick ≈ 0.7 µs/sample ≈ 3.4%. The
    // SKIP-ON-UNCHANGED fingerprint is the mechanism: the resolve (VoiceResolver::
    // laneProbabilityAtStep → effectiveProbability, MacroOwn lens) is a PURE FUNCTION
    // of its inputs, so when they are bit-unchanged since the last run the recomputed
    // outs are bit-identical and the whole resolve is skipped — the rows hold the
    // exact bits the last run wrote. INPUT ENUMERATION + the deliberate drops live in
    // ui/SweepSigGate.hpp (the gate IS the tested logic — test_sweepsig_gate): the
    // per-lane masked steps, the pubSlewed cells at those steps (slots 0..nV — the
    // anchor's row-0 target included), the LIVE eng.macroOwnSpread store (the manager's
    // publishGlobal owns the publish — NOT restored here), the bank pointer + ONLY
    // Macro's GLOBAL warp cells (warpDisplayMixMacroOwn is delegated=TRUE pure
    // selection — the East-authorable own-slot stores and the delegation matrix are
    // NOT inputs of this lens, deliberately NOT fingerprinted), and nV. Scale and
    // channel-count changes do NOT re-resolve: the out-write epoch below re-walks the
    // SAME cached values at the new transform. Steady state: stopped+idle ≈ 0
    // resolves; playing ≈ step-rate (8-16 Hz × 22.7 µs ≈ 0.02%). Polyphony changes
    // land at the next tick (≤ 0.7 ms — the shipped pre-70dd837 behaviour).
    // RATE MANAGER (S5): the Control tier is fed by the probOutDiv edge (the wrapper
    // pattern — /32, same cadence + phase as before), and the sweep resolve is the
    // DECLARED producer: the SweepSig gate IS the fingerprint (a one-byte changed-flag
    // image — true resolves, false skips; the post-run re-snapshot re-evaluates the
    // gate AFTER the capture, so the shadow settles to "unchanged" until an input
    // really moves). The gate arithmetic (stepArr) runs in the fingerprint; the resolve
    // recomputes it identically (a pure expression — a few ns, bit-identical).
    rateManager.advance(redDot::Rate::Control, probOutDiv.process());
    rateManager.dispatch(redDot::Rate::Control);
    // The OUT reads the CACHED value. WRITE-ELIMINATION (the perf fix, KEPT — now
    // ROW-scoped, the FINISH2 CPU fix): setVoltage ONLY on bit-difference, and the
    // per-channel bit-diff WALK itself runs only when the gate re-resolved the row
    // (or the scale or the channel count changed) since the last walk. Steady state
    // per sample is one lane compare instead of (1+N) clamp+memcmp iterations — at 16
    // channels that walk was ~112 iterations/sample, the dominant per-sample cost on
    // this module's meter. A walk that DOES run keeps the LIVE-port compare (not a
    // shadow cache), so it re-heals any external port mutation: setChannels'
    // shrink-zeroing rides the nCh change, which forces the walk; cable events leave
    // held voltages intact. Steady state: zero walks, zero writes.
    for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
        StepProbRow& row = stepProb_[l];
        auto& out = outputs[PROB_OUT_START + l];
        if (!row.outFresh || scaleV != row.outScale || nCh != row.outCh) {
            for (int ch = 0; ch < nCh; ++ch) {
                const float v = rack::math::clamp(row.val[ch], 0.f, 1.f) * scaleV;
                if (std::memcmp(&out.voltages[ch], &v, sizeof(float)) != 0)
                    out.setVoltage(v, ch);
            }
            row.outFresh = true;
            row.outScale = scaleV;
            row.outCh = nCh;
        }
    }
    MONSOON_PROF_END(sweep);
#ifdef MONSOON_PROFILE
    // CC_PROMPT_cpu_section_profile — section log (every ~50000 samples, ~1 s @ 48k).
    // Suspect-A (the old 124%) RESOLVED by CC_PROMPT_UI_TO_RESOLVER_SPEC: the
    // effectiveProbability resolve is STEP-cached above. Expected reads:
    //   engine step-cache ≈ 0.00x calls/sample at idle; when playing ≈
    //   7×(1+N)/steps-per-second ÷ 48000 (a fraction of the old control-rate-throttle number);
    //   total= also counts the bars' UI-thread refresh (7 lanes × 16 steps per UI
    //   frame — NOT on the audio meter; step-cache= is the meter's number).
    if (++monsoonProfWindow >= 50000) {
        monsoonProfWindow = 0;
        const double npt = monsoonProfile::calibrateNsPerTick(monsoonProfile::now());
        // (process= below reads the accumulator BEFORE this call's RAII guard folds its
        // ticks in — one call of 50000 lags, a 0.002% bookkeeping detail, not a lie.)
        static uint64_t prevCalls = 0, prevSweep = 0;
        const uint64_t calls =
            monsoonProfile::effProbCalls.load(std::memory_order_relaxed);
        const uint64_t swp = monsoonProfSweepCalls;
        const double cps  = double(calls - prevCalls) / 50000.0;  // total calls/sample this window
        const double scps = double(swp - prevSweep) / 50000.0;    // engine-thread (step cache) share
        prevCalls = calls;
        prevSweep = swp;
        const double perStep = 7.0 * (1.0 + (double)nV);          // POLY_LANES x (1+N) per STEP
        if (npt > 0.0)
            INFO("[MONSOON PROFILE] Macro ns/sample: lookup=%.0f sweep=%.0f sum=%.0f process=%.0f "
                 "| effProbability calls/sample=%.3f (engine step-cache=%.3f, UI bars=%.3f) "
                 "(step-rate 7x(1+N)=%.1f per step, N=%d)",
                 monsoonProfAcc_lookup * npt / 50000.0, monsoonProfAcc_sweep * npt / 50000.0,
                 (monsoonProfAcc_lookup + monsoonProfAcc_sweep) * npt / 50000.0,
                 monsoonProfAcc_total * npt / 50000.0,
                 cps, scps, cps - scps, perStep, nV);
        else
            INFO("[MONSOON PROFILE] Macro: effProbability calls/sample=%.3f (engine step-cache=%.3f, "
                 "UI bars=%.3f) (step-rate 7x(1+N)=%.1f per step, N=%d); TSC calibrating",
                 cps, scps, cps - scps, perStep, nV);
        monsoonProfAcc_lookup = monsoonProfAcc_sweep = monsoonProfAcc_total = 0;
    }
#endif
}

// ── RATE MANAGER (S5): the sweep producer halves ──────────────────────────────
size_t StraitsSandsMacroVisual::sweepFingerprint_(void* dst) {
    // The SweepSig gate AS the fingerprint: a one-byte changed-flag image. The gate
    // arithmetic is the SAME step expressions the resolve indexes with (the old block
    // computed them once; the fingerprint/produce split recomputes — a pure expression,
    // bit-identical). The post-run re-snapshot re-evaluates the gate AFTER the capture
    // (inside the produce), so the shadow settles to "unchanged" until an input moves.
    Monsoon* mon = redDot::lookupMonsoon(this);
    uint8_t changed = 0;
    if (mon) {
        auto& eng = mon->engine;
        const int nV = eng.numPolyVoices;
        std::array<int, dotModular::SandsGrid::POLY_LANES> stepArr{};
        // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage A) the sweep's step cells read the
        // latched authority through the macro-row LOR representative — the SAME window
        // the lanes' range display and the audio walk use. Was macroBase+macroCVDelta
        // (applyMacroCV's live compose → the fingerprint churned at video rate).
        const int repVoice = eng.macroLaneRepVoice();
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            int ownLen, ownOff, ownRot; SequencerEngine::LaneDir ownDir;
            eng.effectiveLaneLor(dotModular::VoiceResolver::slot(repVoice + 1),
                                 eng.strandLaneId(l), ownLen, ownOff, ownRot, ownDir);
            stepArr[l] = calcPlayhead(eng.playedColumn(), std::max(1, ownLen), ownOff, ownRot) & 0x0F;
        }
        const bool ch = sweepSigChanged(sweepSig_, eng, stepArr.data(), nV);
#ifdef MONSOON_PROFILE
        if (ch) {   // the idle diagnostic: name WHICH fingerprint field fired
            ++monsoonProfGateRuns;
        }
#endif
        changed = ch ? 1 : 0;
    }
    std::memcpy(dst, &changed, sizeof changed);
    return sizeof changed;
}

void StraitsSandsMacroVisual::sweepProduce_() {
    Monsoon* mon = redDot::lookupMonsoon(this);
    if (!mon) return;
    auto& eng = mon->engine;
    const int nV = eng.numPolyVoices;
    const int nCh = 1 + nV;
    std::array<int, dotModular::SandsGrid::POLY_LANES> stepArr{};
    // (Stage A, the sweep twin) the latched authority through the LOR representative —
    // the capture and the fingerprint read the SAME window (one compose, both sites).
    const int repVoice = eng.macroLaneRepVoice();
    for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
        int ownLen, ownOff, ownRot; SequencerEngine::LaneDir ownDir;
        eng.effectiveLaneLor(dotModular::VoiceResolver::slot(repVoice + 1),
                             eng.strandLaneId(l), ownLen, ownOff, ownRot, ownDir);
        stepArr[l] = calcPlayhead(eng.playedColumn(), std::max(1, ownLen), ownOff, ownRot) & 0x0F;
    }
    // Capture the sig exactly as the resolve is about to consume it (the resolve is
    // read-only on every fingerprinted input, so the placement here is free).
    sweepSigCapture(sweepSig_, eng, stepArr.data(), nV);
    // ONE view for this module, built once: Macro reads its OWN resolved amounts. The lens
    // is not nameable at a call site, so Macro's bars and this out walk cannot diverge.
    const auto macroView = dotModular::SandsProbView::forMacro(eng);
    for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {   // 7 poly lanes (MEL/OCT/QMIX/REST/ACC/VAR/LEG)
        StepProbRow& row = stepProb_[l];
        row.valid = true;
        row.step = stepArr[l];
        row.nVoices = nV;
        row.outFresh = false;   // new values: the out walk must run once
        // Uniform addressing: VCV channel ch carries voice ch+1; ch0 → voice 1 (mono).
        // Every channel is Macro-OWN at Macro's global step — through macroView, the SAME
        // view the bars read, so there is no per-call lens to get wrong. East's spread on an East-owned lane cannot reach this out
        // (one-way borrowing); only the step latch + scale differ from the bars, by design.
        for (int ch = 0; ch < nCh; ++ch)
            // Macro's OUT samples every voice at Macro's own global LOR step (stepArr[l]),
            // through the SAME view its bars read — one lens for the module, by construction.
            row.val[ch] = macroView.at(dotModular::VoiceResolver::slot(ch + 1),
                                       dotModular::LaneId{l}, stepArr[l]);
#ifdef MONSOON_PROFILE
        monsoonProfSweepCalls += (uint64_t)nCh;   // this lane's resolve count
#endif
    }
}

Model* modelStraitsSandsMacroVisual =
    createModel<StraitsSandsMacroVisual, StraitsSandsMacroVisualWidget>(
        "StraitsSandsMacroVisual");
