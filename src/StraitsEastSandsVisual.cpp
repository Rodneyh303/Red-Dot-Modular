#include <rack.hpp>
#include "ui/SandsGrid.hpp"
#include "ui/StoreEditAction.hpp"
#include "Monsoon.hpp"
#include "ui/RedScrew.hpp"
#include "StraitsEastSandsVisual.hpp"
#include "StraitsSandsMacroVisual.hpp"  // complete type + StraitsMacroVisualIds for the spread-arc Macro-CV gate
#include "MonsoonSandsVisualExpander.hpp"  // complete mono type + SandsMonoVisualIds for the tab-1 mono mirror
#include "ui/SandsVisualEditorV4.hpp"
#include "ui/TabButton.hpp"
#include "ui/VisualExpanderHelpers.hpp"
#include "ui/SvgPanelKit.hpp"
#include "ui/OwnerCell.hpp"
#include "ui/WarpCurveButton.hpp"   // CC_PROMPT_04: the CRV-column popup trigger
#include "ui/WarpCurvePopup.hpp"    // CC_PROMPT_04 STEP 3: the curve editor popup
#include "ui/DimmableTrimpot.hpp"
#include "ui/ModArcOverlay.hpp"
#include "ui/StoreBound.hpp"      // bindStoreKnob (de-param)
#include "ui/Controls.hpp"        // Tag_Grey_Trim_Bar
#include "dsp/SandsTopology.hpp"   // step 3c: East V1 write ownership via the resolver
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>   // snprintf — the Stage-3 range-strip caption
#include <limits>
#include "ui/ConnectMark.hpp"
#include "ui/GoldPolyPort.hpp"
#include "dsp/managers/SandsParameterManager.hpp"
#include "dsp/managers/SpreadManager.hpp"
#include "dsp/VoiceResolver.hpp"   //  activeVoiceCount + voice identity, single source of truth for the tab→voice mapping and uniform 16-voice addressing for prob-out
#include "dsp/LaneMapping.hpp"        // lane constants + strong types (identity — tables deleted Phase 3b)

using namespace rack;
using namespace redDot;
using namespace MonsoonIds;
using namespace StraitsEastVisualIds;

extern Plugin* pluginInstance;

// A Trimpot that dims to partial alpha (still interactive) when its predicate says it's
// currently inactive — for East's per-lane base-spread / CV-depth / Macro-send knobs,
// which have no effect while Macro owns the lane but stay editable so the user can
// pre-configure East's values before claiming. Full alpha once East owns the lane.
// (Same nvgGlobalAlpha technique as Monsoon's TrialButton.)
// DimmableTrimpot moved to ui/DimmableTrimpot.hpp (shared with the Mono/Sands visual).

struct StraitsEastSandsVisualWidget;  // fwd

// Owner claim latch that dims + swallows input when inert (no Macro attached — there's
// nothing to claim ownership FROM, it's all East). Predicate set by the widget.
// (OwnerCell moved to ui/OwnerCell.hpp — shared with Mono.)
struct DimmableLatch : rack::componentlibrary::VCVLightLatch<rack::componentlibrary::SmallSimpleLight<rack::componentlibrary::WhiteLight>> {
    std::function<bool()> inertWhen;
    std::function<bool()> hideWhen;   // fully hidden (not drawn, no input) — e.g. mono tab
    bool inert() const { return inertWhen && inertWhen(); }
    bool hidden() const { return hideWhen && hideWhen(); }
    void onButton(const event::Button& e) override {
        if (hidden() || inert()) { e.consume(this); return; }
        VCVLightLatch::onButton(e);
    }
    void onDragStart(const event::DragStart& e) override {
        if (hidden() || inert()) return;
        VCVLightLatch::onDragStart(e);
    }
    void draw(const DrawArgs& args) override {
        if (hidden()) return;            // V1/mono tab: nothing to opt into — don't show
        bool dim = inert();
        if (dim) nvgGlobalAlpha(args.vg, 0.4f);
        VCVLightLatch::draw(args);
        if (dim) nvgGlobalAlpha(args.vg, 1.0f);
    }
};

struct StraitsEastSandsVisualWidget : ModuleWidget,
    dotModular::Compose<StraitsEastSandsVisualWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {
    SandsVisualEditorV4*            visualEditor = nullptr;
    TabButtonGroup*                 tabGroup     = nullptr;
    SandsParameterManager*          paramMgr     = nullptr;
    // (blend controls now dim/disable themselves via DimmableTrimpot/DimmableLatch
    //  predicates — no central visibility list needed.)
    int  selectedVoice = 0;
    // UAS Stage-4 UI completion: the paint-stroke buffer (the before-state for the
    // stroke's ONE history action — see onMaskToggle/onMaskStrokeEnd). STEPS_32 Stage 2a:
    // the stroke plane is the DECIDED uint64 integer representation, ring-masked.
    struct { bool active = false; int kind = 0; uint64_t bits = dotModular::kMaskLenMask; } maskStroke_;
    // Stage 3: the voice-range strip's caption buffer (setRangeState stores the
    // pointer — it must outlive the call, so it lives here, not on the stack).
    char rangeLabel_[16] = "V1";
    // V1 (East-alone) editor is seeded from Monsoon's eastV1Lor/Spread stores on the first
    // frame of each V1 entry, then mirrors live edits back. false = seed pending.
    bool v1Loaded_ = false;
    // East spread mod-arcs. Compared in the INTERP domain (0..1) to sidestep the
    // pre-existing display-trimpot bipolar (-1..1) vs interp (0..1) mismatch: set
    // = the viewed voice's interp param (pre-CV), effective = the published
    // polySpreadEffective[viewedVoice][lane] (post per-voice/lane CV + combineSpread).
    std::vector<std::pair<rack::widget::Widget*, int>> pendingSpreadArcs;
    void flushSpreadArcs() {
        auto* mod = dynamic_cast<StraitsEastSandsVisual*>(module);
        for (auto& pr : pendingSpreadArcs) {
            auto* knob = pr.first;
            const int el = pr.second;   // editor lane == engine lane (unified)
            const int lane = el;         // lane index for store/cvId/polySpreadEffective reads
            if (!knob) continue;
            auto* arc = new redDot::ModArcOverlay();
            arc->radius   = std::min(knob->box.size.x, knob->box.size.y) * 0.5f + mm2px(0.6f);
            arc->attachOverKnob(knob, mm2px(2.5f));
            arc->getSetNorm = [this, lane]() -> float {
                // MVC step 1d: SET = the store-backed knob's value = editor.spread[currentSlot()].
                // currentSlot() = 0 (V1) or polySlot, so one read covers both. (v+1)/2 normalise.
                Monsoon* mm = getMonsoon(); if (!mm) return 0.5f;
                float v = mm->getSpread(currentSlot(), lane);
                return rack::math::clamp((v + 1.f) * 0.5f, 0.f, 1.f);
            };
            arc->getModNorm = [mod, this, lane]() -> float {
                if (!mod) return 0.5f;
                int v = polyVoice();            // voiceSlot on poly tabs, -1 on mono/V1 — used ONLY for the v<0 mono test
                if (v < 0) {
                    // V1 / mono tab: MOD = the EFFECTIVE V1 spread on this lane, matching
                    // the manager's sprForLane: delegated → Macro base+CVdelta; owned →
                    // East knob + East V1 spread CV + Macro send blend. lane = spread index
                    // 0=REST,1=MEL,2=OCT,3=ACC,4=Q-MIX; CV jack cvId(lane,3).
                    if (lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return 0.5f;
                    Monsoon* mon = redDot::lookupMonsoon(mod);
                    auto* macroVis = mon ? mon->expanderManager.cachedMacroSandsVisual : nullptr;
                    bool delegated = macroVis && !eastOwnsLane(lane);   // MVC step 1d: store-backed
                    float sp;
                    if (delegated) {
                        sp = macroVis->macroBase[lane][3] + macroVis->macroCVDelta[lane][3];
                    } else {
                        // MVC de-param (NUM_PARAMS_MIGRATION): the spread base is STORE-BACKED
                        // (editor.spread[slot*7+lane]), NOT a param. mod->params is EMPTY on East
                        // post-migration, so the old mod->params[SPREAD_*] read was an out-of-bounds
                        // access on a zero-length vector → SIGSEGV. Read the store instead, matching
                        // getSetNorm above. V1/mono tab → currentSlot()==0.
                        sp = mon ? mon->getSpread(currentSlot(), lane) : 0.f;   // bipolar -1..1
                        if (mod->inputs[cvId(lane,3)].isConnected()) {
                            float att = (mon ? mon->getMacroAtten(dotModular::VoiceResolver::kMonoSlot, lane*4 + 3) : 0.f);
                            float cv  = mod->inputs[cvId(lane,3)].getVoltage(0) / 10.f;
                            sp += cv * att * 2.f;
                        }
                        if (macroVis) {
                            auto* mm = redDot::lookupMonsoon(macroVis);
                            float send = (mm ? mm->getMacroSend(dotModular::VoiceResolver::kMonoSlot, lane, 3) : 0.f);
                            // P9b: V1's own tap selects between the published endpoints.
                            const float tap = (mm ? mm->getMacroTap(dotModular::VoiceResolver::kMonoSlot, lane, 1) : 1.f);
                            sp += macroVis->tappedDelta(tap, lane, 3) * send;
                        }
                    }
                    return rack::math::clamp((rack::math::clamp(sp,-1.f,1.f) + 1.f) * 0.5f, 0.f, 1.f);
                }
                // polySpreadEffective is VOICESLOT-indexed (writer: ExpanderManager:240
                // `for v=1..effPolyVoices; polySpreadEffective[v]`, v = voiceSlot 1=V2..15=V16).
                // TRUTH (plans/V16_FLICKER_root_smell.md): polyVoice() above returns exactly
                // that voiceSlot for poly tabs (== currentSlot() there; the two differ ONLY on
                // the mono tab, where polyVoice() = -1 — what the v<0 test above uses). The
                // earlier comment claiming polyVoice() was 0-based-poly here was FALSE and
                // the swap was a no-op. currentSlot() kept for the explicit voiceSlot name.
                const int vs = currentSlot();   // voiceSlot: V2..V16 = 1..15
                if (vs < 0 || vs >= 16) return 0.5f;
                // polySpreadEffective is bipolar -1..1 → map to 0..1.
                float rawSpread = mod->polySpreadEffective[vs][lane];
                return rack::math::clamp((rawSpread + 1.f) * 0.5f, 0.f, 1.f);
            };
            arc->isActive = [mod, this, lane]() -> bool {
                if (!mod) return false;
                Monsoon* mon = redDot::lookupMonsoon(mod);
                if (!mon || !mon->modVizEast) return false;
                int v = currentSlot();   // Phase A: V1=0, V2+=1..15 (was polyVoice)
                if (onMonoTab()) {
                    // V1 / mono tab: active when REAL modulation enters V1's spread on this
                    // lane — East's own V1 spread CV, OR Macro modulation: delegated lane
                    // with Macro spread CV live, OR owned lane with a non-zero send AND
                    // Macro spread CV live (matches poly macroBlend; static blend excluded
                    // to avoid the manual-turn red-residue race).
                    if (lane < 0 || lane >= dotModular::SandsGrid::POLY_LANES) return false;
                    if (mod->inputs[cvId(lane,3)].isConnected()) return true;
                    auto* macroVis = mon->expanderManager.cachedMacroSandsVisual;
                    // MVC step 1d: delegated ⟺ !eastOwnsLane (store-backed). Helper covers
                    // delegated (CV live) + owned (mono-slot send + CV live). sendSlot = kMonoSlot.
                    bool delegated = macroVis && !eastOwnsLane(lane);
                    return StraitsMacroVisualIds::macroSpreadModulatesLane(
                        macroVis, lane, delegated, dotModular::VoiceResolver::kMonoSlot);
                }
                if (v >= 16) return false;   // Phase A: 16 voices (was 15)
                // Gate on a REAL modulation source (not a transient set-vs-effective
                // delta, which races during a manual knob turn — the control-rate
                // polySpreadEffective lags the live param for a frame and drew a red
                // residue arc; same desync class as the Monsoon big-5 fix). The spread
                // is genuinely modulated when its per-lane spread CV jack is connected,
                // or when Macro is blending into an East-owned lane.
                // SPR CV jack is col 3 in the lane's own row (mono-style 4+4+1 layout)
                bool cvConnected = mod->inputs[cvId(lane, 3)].isConnected();
                bool macroBlend = false;
                if (auto* macroVis = mon->expanderManager.cachedMacroSandsVisual) {
                    // East-owned lane receiving Macro's per-voice SEND. Helper consolidates
                    // the "non-zero send AND Macro spread CV live" test (static blend
                    // excluded — avoids the manual-turn red-residue race). Pass
                    // delegated=false so this stays the OWNED-blend case exactly as before;
                    // sendSlot = v (poly voice). (Delegated poly lanes show via getModNorm/
                    // polySpreadEffective, unchanged.)
                    // NOTE (step 5b): left on the direct persistent read deliberately.
                    // Migrating to buildTopo() here would switch this current-tab decision
                    // from persistent ownerId to the live-overlaid ownerDispId — a subtle
                    // BEHAVIOUR change (persistent-until-tab-exit vs live), not a pure
                    // refactor. Deferred until the live-vs-persistent semantics for the
                    // current tab are decided (same question as the deferred edit-lock one).
                    bool eastOwns = (mon ? mon->ownerIsEast(v, lane) : false);
                    if (eastOwns)
                        macroBlend = StraitsMacroVisualIds::macroSpreadModulatesLane(
                            macroVis, lane, /*delegated=*/false, /*sendSlot=*/v);
                }
                return cvConnected || macroBlend;
            };
            addChild(arc);
        }
        pendingSpreadArcs.clear();
    }
    bool initialized   = false;
    // Theme follow-Monsoon: cache both panel SVGs + the panel widget so step()
    // can swap when the connected host's lightTheme changes.
    std::shared_ptr<rack::window::Svg> panelSvgDark, panelSvgLight;
    redDot::ConnectMark* connectMark = nullptr;
    int lastThemeLight = -1;  // -1 = unset, forces first apply

    explicit StraitsEastSandsVisualWidget(StraitsEastSandsVisual* mod) {
        setModule(mod);
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance,
                            "res/panels/StraitsEastSandsVisual_48HP.svg"));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance,
                            "res/panels/StraitsEastSandsVisual_48HP_light.svg"));
        loadPanel(asset::plugin(pluginInstance,
                            "res/panels/StraitsEastSandsVisual_48HP.svg"));

        redDot::addRedScrews(this);

        // Voice tabs: V1 = mono master strand (index 0, mirrors Sands Mono), V2..V16 =
        // the 15 poly voices (indices 1..15 → poly bank slots 0..14). 16 total, two rows.
        tabGroup = new TabButtonGroup(16, 1, 2,
                                      mm2px(ED_W), mm2px(10.f));
        tabGroup->box.pos = mm2px(Vec(ED_X, ED_Y - 12.f));
        addChild(tabGroup);

        // Visual editor
        visualEditor = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
        // EAST_EXTRA_LANES.md stage 1: show all six lanes (VARIATION/LEGATO added), on the same
        // 14..98 band as Mono. Mode stays POLY (all mode==POLY logic unchanged); only the lane
        // count is overridden. Lanes 4/5 are LOCKED below — display-only, nothing reads them.
        visualEditor->setLaneCount(dotModular::SandsGrid::EAST_LANES);   // 7 (MEL/OCT/QMIX/REST/ACC/VAR/LEG)
        visualEditor->box.pos  = mm2px(Vec(ED_X, ED_Y));
        visualEditor->box.size = mm2px(Vec(ED_W, ED_H));
        // Lanes fill the box evenly (no internal padding) so the live lanes line
        // up with the painted recess lanes and the kit-bound jacks/prob-outs,
        // which all divide ED_H by laneCount. MONO/POLY label suppressed (would
        // land on lane 0); lane labels stay (panel doesn't draw them).
        visualEditor->layout.topPadding = 0.f;
        visualEditor->layout.botPadding = 0.f;
        visualEditor->showControlBar    = false;
        // P4 (G5): a lane is locked (inoperable, tracks Macro) when it's delegated to
        // Macro on a poly voice, OR when this is the V1 tab and Mono owns V1 (East
        // mirrors Mono, inoperable). editorLane → engine lane for the ownership check.
        visualEditor->laneEditBlockedFn = [this](int editorLane) -> bool {
            // (tab1MonoMirror removed — Mono killed Step 6, always false)
            // SANDS CONSOLIDATION Step 2b: VAR/LEG are now full poly lanes (POLY_LANES=7), so
            // the old >= POLY_LANES guard that locked them as mono-only is unreachable (there
            // are no editor lanes >= 7). All 7 lanes now use the same Macro-delegation lock.
            if (editorLane < 0 || editorLane >= dotModular::SandsGrid::EAST_LANES) return false;
            // STEP 4c: a lane delegated to Macro is inoperable on East (V1 + poly tabs).
            // Shared resolver-backed helper: owner(currentVoice, lane) == MACRO.
            return laneOwnedByMacroTopo(editorLane);
        };
        // Ghost echo needs TRUE lock-mode state (engine.locked), not the edit-permission above.
        visualEditor->lockActiveFn = [this]() -> bool { auto* m = getMonsoon(); return m && m->engine.locked; };
        // Right-click on a lane row opens the ownership context menu.
        visualEditor->onLaneRightClick = [this](int lane, rack::math::Vec pos) -> bool {
            if (!macroAttached()) return false;  // no menu when Macro absent
            // (V1 ownership menu unblocked — V1 now uses the same getMacroOwn path as V2+)
            openLaneOwnershipMenu(lane, pos);
            return true;
        };
        // LOR drag undo: push a Rack history action against the store for a completed drag.
        // slot = currentSlot() (V1 mono or poly voice), bank = lorBank(lane). Captures the
        // resolved slot at commit time. Refreshes the editor's cached currentState too (the
        // store->editor seed is event-driven, not per-frame). visualEditor capture is safe for
        // a store-edit action (widget persists across it).
        visualEditor->onLorCommit = [this](int lane, const int before[3], const int after[3]) {
            auto* m = getMonsoon(); if (!m) return;
            const int slot = currentSlot();
            const int bank = lorBank(lane);
            const int bef0=before[0],bef1=before[1],bef2=before[2];
            const int aft0=after[0], aft1=after[1], aft2=after[2];
            auto* ed = visualEditor;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "LOR edit",
                [slot, bank, lane, bef0,bef1,bef2, aft0,aft1,aft2, ed](Monsoon& mm, bool redo) {
                    // Typed envelope: the undo/redo SELECTOR rides Rack history as a bool
                    // (was a 0.f/1.f float decoded with `dir > 0.5f` — envelope abuse).
                    const int L = redo?aft0:bef0, O = redo?aft1:bef1, R = redo?aft2:bef2;
                    mm.setLorBase(slot, bank, 0, (float)L);
                    mm.setLorBase(slot, bank, 1, (float)O);
                    mm.setLorBase(slot, bank, 2, (float)R);
                    if (ed && lane >= 0 && lane < dotModular::SandsGrid::EAST_LANES) {
                        ed->currentState.lanes[lane].length   = std::max(1, L);
                        ed->currentState.lanes[lane].offset   = O;
                        ed->currentState.lanes[lane].rotation = R;
                    }
                },
                false, true);
        };
        // ── UNIFIED ADDRESSING Stage 3: the voice-range strip (top of the grid) ──
        // ONE RANGE (the corrected model — CC_DIRECTIVE_MASK_AND_VOICELOR): the strip
        // shows + drags the SELECTED voice's LOR row (the read-confining polymeter
        // window — the SAME range the abs1 base mode gates against; no separate gate
        // range exists). The gestures write the per-voice East row live; the release
        // pushes a Rack history action. A voice that FOLLOWS Macro shows the Macro
        // row blocked (edit the global row on the Macro panel's own strip).
        visualEditor->layout.rangeLaneH = mm2px(Vec(0.f, dotModular::SandsGrid::RANGE_LANE_H)).y;
        visualEditor->onRangeEdit = [this](int L, int O, int R) {
            auto* m = getMonsoon(); if (!m) return;
            const int v = selectedVoice;
            if (m->getVoiceLorLocalEast(v) == 0.f) return;   // follow-Macro: authored on Macro
            m->setVoiceLorEast(v, 0, (float)L);
            m->setVoiceLorEast(v, 1, (float)O);
            m->setVoiceLorEast(v, 2, (float)R);
        };
        visualEditor->onRangeCommit = [this](const int before[3], const int after[3]) {
            auto* m = getMonsoon(); if (!m) return;
            const int v = selectedVoice;
            if (m->getVoiceLorLocalEast(v) == 0.f) return;
            const int b0=before[0],b1=before[1],b2=before[2];
            const int a0=after[0], a1=after[1], a2=after[2];
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Voice range edit",
                [v, b0,b1,b2, a0,a1,a2](Monsoon& mm, bool redo) {
                    const int L = redo?a0:b0, O = redo?a1:b1, R = redo?a2:b2;
                    mm.setVoiceLorEast(v, 0, (float)L);
                    mm.setVoiceLorEast(v, 1, (float)O);
                    mm.setVoiceLorEast(v, 2, (float)R);
                },
                false, true);
        };
        visualEditor->onRangeRightClick = [this](rack::math::Vec) -> bool {
            return openVoiceRangeMenu();
        };
        // Stage 4 (the UI-completion fix): painting OVERRIDES the range-driven
        // default — the first toggle of a stroke on a Range/Cycle row transitions it
        // to Painted, the pattern seeded from the ENGINE's current effective mask
        // (cycle -> all-on; range -> the window bits), then the cell applies live.
        // The whole stroke (kind + final bits) is ONE history action at the end.
        // Only the voice's OWN East row paints here; a follow-Macro voice's mask is
        // the Macro tier (authored on Macro's strip).
        maskStroke_.active = false;
        visualEditor->onMaskToggle = [this](int cell, bool play) {
            auto* m = getMonsoon(); if (!m) return;
            const int v = selectedVoice;
            if (m->getMaskLocalEastMask(v) == 0.f) return;   // follow-Macro: paint on Macro's strip
            if (!maskStroke_.active) {                        // capture the stroke's BEFORE state
                maskStroke_.active = true;
                maskStroke_.kind   = (int)std::lround(m->getMaskEastKind(v));
                maskStroke_.bits   = m->getMaskEastPatternBits(v);   // the DECIDED uint64 (no float round-trip)
                if (maskStroke_.kind != 2) {                  // the transition: seed from the effective mask
                    maskStroke_.kind = 2;
                    maskStroke_.bits = m->engine.effectiveOutputMask(dotModular::VoiceResolver::slot(v + 1));
                    m->setMaskEastKind(v, 2.f);
                    m->setMaskEastPatternBits(v, maskStroke_.bits);
                }
            }
            m->setMaskEastCell(v, cell, play);                // apply live (the push lands next block)
        };
        visualEditor->onMaskStrokeEnd = [this]() {
            auto* m = getMonsoon(); if (!m) return;
            const int v = selectedVoice;
            if (!maskStroke_.active) return;
            maskStroke_.active = false;
            if (m->getMaskLocalEastMask(v) == 0.f) return;
            const uint64_t afterBits = m->getMaskEastPatternBits(v);   // the DECIDED uint64
            if ((int)std::lround(m->getMaskEastKind(v)) == maskStroke_.kind && afterBits == maskStroke_.bits)
                return;   // nothing changed
            const int bKind = maskStroke_.kind; const uint64_t bBits = maskStroke_.bits;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Mask paint",
                [v, bKind, bBits, afterBits](Monsoon& mm, bool redo) {
                    mm.setMaskEastKind(v, redo ? 2.f : (float)bKind);
                    mm.setMaskEastPatternBits(v, redo ? afterBits : bBits);
                },
                false, true);
        };
        addChild(visualEditor);

        // Phase 2: Now 5 poly probability CV outs (added q-mix) — bound via SVG panel kit (output_prob_<lane>).
        // Output IDs and panel rows share the ONE unified lane order (MEL=0, OCT=1, QMIX=2,
        // REST=3, ACC=4 — lane-index unification), so the jack at the MEL row drives
        // PROB_OUT_MEL, etc. (Historically the two orders differed and needed a conversion table.)
        {
            Module* mod = module;
            auto themeOut = [mod](redDot::GoldPolyPort* p) {
                p->lightTheme = [mod]() { Monsoon* m = mod ? redDot::lookupMonsoon(mod) : nullptr;
                                          return m && m->lightTheme; };
            };
            for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l)
                bindOutput<redDot::GoldPolyPort>("output_prob_" + std::to_string(l),
                    StraitsEastVisualIds::PROB_OUT_START + l,
                    std::function<void(redDot::GoldPolyPort*)>(themeOut));
        }
        // Direction gate-mod jacks (input_dir_mod_<lane>) — poly, gate cycles Fwd→Rev→Pend→PingPong.
        // Delegation gate-mod jacks (input_deleg_mod_<lane>) — poly, gate flips local/delegated.
        // All 6 lanes (MEL/OCT/REST/ACC/VAR/LEG).
        {
            Module* mod = module;
            auto themeIn = [mod](redDot::GoldPolyPort* p) {
                p->lightTheme = [mod]() { Monsoon* m = mod ? redDot::lookupMonsoon(mod) : nullptr;
                                           return m && m->lightTheme; };
            };
            for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
                bindInput<redDot::GoldPolyPort>("input_dir_mod_" + std::to_string(lane),
                    dirModId(lane), std::function<void(redDot::GoldPolyPort*)>(themeIn));
                bindInput<redDot::GoldPolyPort>("input_deleg_mod_" + std::to_string(lane),
                    delegModId(lane), std::function<void(redDot::GoldPolyPort*)>(themeIn));
            }
        }

        // ── (B) VOICE-LOR PARITY: the voice-row control line ────────────────────
        //    The strip's OWN row of panel hardware, next to the lane, the same
        //    columns/widgets as every lane: 3 L/O/R CV jacks + 3 per-voice attenuverters
        //    (the SELECTED tab's voice — currentSlot(), the spread/atten retarget law)
        //    + the SRC owner cell (voiceLorLocalEast) + the DIR cell (voiceLorEastDir)
        //    + the row's dir/deleg gate-mod jacks. NO spread/wlevel/CRV (the voice LOR
        //    has neither — the directive's cut). Hue-neutral silver: the voice frame
        //    spans all seven lane hues (the strip's palette law).
        {
            Module* mod = module;
            auto themeV = [mod](redDot::GoldPolyPort* p) {
                p->lightTheme = [mod]() { Monsoon* m = mod ? redDot::lookupMonsoon(mod) : nullptr;
                                          return m && m->lightTheme; };
            };
            const NVGcolor vlorCol = nvgRGB(0xd8, 0xd8, 0xdc);   // silver — the strip's edge family
            static const char* vlorCN[3] = {"Length", "Offset", "Rotation"};
            for (int item = 0; item < 3; ++item) {
                bindInput<redDot::GoldPolyPort>(
                    "input_vlor_cv_" + std::to_string(item), vlCvId(item),
                    std::function<void(redDot::GoldPolyPort*)>(themeV));
                redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                    "param_vlor_atten_" + std::to_string(item),
                    [this](){ return getMonsoon(); },
                    -1.f, 1.f, 0.f, std::string("Voice range ") + vlorCN[item] + " depth",
                    [this, item](Monsoon& m)          { return m.getVoiceLorAttenEast(currentSlot(), item); },
                    [this, item](Monsoon& m, float v) { m.setVoiceLorAttenEast(currentSlot(), item, v); });
            }
            // The SRC cell: FILLED = follow-Macro (the global row), OUTLINE = own East
            // row — the OwnerCell law. Locked with no Macro (nothing to delegate to;
            // the strip menu remains the escape, the lanes' owner-cell lock).
            bindWidget<OwnerCell>(
                "param_vlor_owner",
                [this, vlorCol](OwnerCell* w) {
                    w->laneCol = vlorCol;
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, dotModular::SandsGrid::RANGE_LANE_H * 0.9f));
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    w->getOwnsFn = [this]() {
                        Monsoon* m = getMonsoon(); if (!m) return true;
                        const int vi = currentSlot();
                        // (CC_PROMPT_16_TRIAGE bucket 3) qualified: the new namespace-scope
                        // kVoiceSlots (SequencerEngine.hpp) is ambiguous with this class's own
                        // alias inside the lambda — the resolver's constant is the authority.
                        return (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) ? (m->getVoiceLorLocalEast(vi) != 0.f) : true;
                    };
                    w->setOwnsFn = [this](bool b) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();
                        if (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) m->setVoiceLorLocalEast(vi, b ? 1.f : 0.f);
                    };
                    w->pushUndoFn = [this](bool oldB, bool newB) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();
                        redDot::applyAndPushStoreEdit<Monsoon>(m, "voice-range owner",
                            [vi](Monsoon& mm, bool val) { mm.setVoiceLorLocalEast(vi, val ? 1.f : 0.f); },
                            oldB, newB);
                    };
                    w->lockWhen = [this](){ return !macroAttached(); };
                }
            );
            // The DIR cell: the voice's OWN row direction, locked while following Macro
            // (the row — and its direction — is Macro's then; the strip's blocked law).
            bindWidget<DirCell>(
                "param_vlor_dir",
                [this, vlorCol](DirCell* w) {
                    w->laneCol = vlorCol;
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, dotModular::SandsGrid::RANGE_LANE_H * 0.9f));
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    w->getStateFn = [this]() {
                        Monsoon* m = getMonsoon(); if (!m) return 0;
                        const int vi = currentSlot();
                        return (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots)
                            ? (int)std::lround(m->getVoiceLorEastDir(vi)) & 3 : 0;
                    };
                    w->setStateFn = [this](int v) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();
                        if (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) m->setVoiceLorEastDir(vi, (float)(v & 3));
                    };
                    w->pushUndoFn = [this](int oldV, int newV) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();
                        redDot::applyAndPushStoreEdit<Monsoon>(m, "voice-range direction",
                            [vi](Monsoon& mm, float val) { mm.setVoiceLorEastDir(vi, val); },
                            (float)(oldV & 3), (float)(newV & 3));
                    };
                    w->lockWhen = [this]() {
                        Monsoon* m = getMonsoon();
                        return m && m->getVoiceLorLocalEast(currentSlot()) == 0.f;
                    };
                }
            );
            // The row's gate-mod jacks (poly, ch == voiceSlot; applyGateMods' voice section).
            bindInput<redDot::GoldPolyPort>("input_vlor_dir_mod",
                vlorDirModId(), std::function<void(redDot::GoldPolyPort*)>(themeV));
            bindInput<redDot::GoldPolyPort>("input_vlor_deleg_mod",
                vlorDelegModId(), std::function<void(redDot::GoldPolyPort*)>(themeV));
        }

        // ── lane-order note (mirrors Macro) ─────────────────────────────────
        // Panel ROWS + anchors are EDITOR order (top→bottom MEL,OCT,QMIX,REST,ACC) and the
        // store accessors (getMacroAtten(slot, PL_x*4+c), getSpread(slot, PL_x), cvId(PL_x, ..))
        // take the SAME order — editor lane == engine lane (lane-index unification), so el
        // passes through directly for the store, the CV jack id, and the label. (Historically
        // the two orders differed and passing el straight through was the "MELODY row is
        // REST's spread" bug.)
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            Module* mod = module;
            auto themeCfg = [mod](redDot::GoldPolyPort* p) {
                p->lightTheme = [mod]() { Monsoon* m = mod ? redDot::lookupMonsoon(mod) : nullptr;
                                           return m && m->lightTheme; };
            };
            for (int c = 0; c < 4; ++c)
                bindInput<redDot::GoldPolyPort>(
                    "input_cv_" + std::to_string(el) + "_" + std::to_string(c), cvId(el,c),
                    std::function<void(redDot::GoldPolyPort*)>(themeCfg));
            // CV-depth attenuverters: STORE-BACKED, engine-indexed store, editor-ordered label.
            static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;
            static const char* CN[4] = {"Len","Off","Rot","Spr"};
            for (int c = 0; c < 4; ++c) {
                redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                    "param_atten_" + std::to_string(el) + "_" + std::to_string(c),
                    [this](){ return getMonsoon(); },
                    -1.f, 1.f, 0.f, std::string(EDN[el])+" "+CN[c]+" depth",
                    [this, el, c](Monsoon& m)          { return m.getMacroAtten(currentSlot(), el*4 + c); },
                    [this, el, c](Monsoon& m, float v) { m.setMacroAtten(currentSlot(), el*4 + c, v); });
            }
        }

        // VARIATION / LEGATO poly CV + depth atten + spread base are now bound by the MAIN
        // loop above (el = 5/6 = VAR/LEG): input_cv_5/6_{0..3} (incl SPR) → cvId(5/6,c),
        // param_atten_5/6_{0..3} → getMacroAtten(slot, lane*4+c), param_spr_5/6 → getSpread.
        // The separate varleg CV/atten block is RETIRED (sands consolidation Step 3): one
        // CV/atten/spread system, one store (macroAtten), no dead second store.
        // Spread base: STORE-BACKED (MVC step 1d). editor.spread[currentSlot(), lane] (V1 → slot 0
        // = Mono's spread, locked; poly → polySlot). The per-frame push syncs editor.spread →
        // SpreadManager (the engine's poly spread source). lockWhen/displayValueFn carry over.
        // (sprPid removed: the spread base now binds by the DESCRIPTIVE anchor
        //  param_spr_<editorLane>, not the numeric SpreadParamId — the numeric name
        //  collided with the atten family. The param id is still SPREAD_R+lane implicitly
        //  via the store get/set below, keyed by editor lane.)
        // Spread base — anchor param_spr_<el>, store getSpread(slot, lane).
        static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            auto* k = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                "param_spr_" + std::to_string(el),
                [this](){ return getMonsoon(); },
                -1.f, 1.f, 0.f, std::string(EDN[el]) + " spread",
                [this, el](Monsoon& m)          { return m.getSpread(currentSlot(), el); },
                [this, el](Monsoon& m, float v) { m.setSpread(currentSlot(), el, v); });
            if (k) {
                k->lockWhen = [this, el]() { return laneOwnedByMacroTopo(el); };
                k->displayValueFn = [this, el]() { return spreadDisplayValue(el); };
                pendingSpreadArcs.push_back({k, el});   // arc stores the lane (identity)
            }
        }

        // ── CC_PROMPT_04 STEP 1: w-level knobs (param_wlevel_<el>) — the warp depth for
        //    (selected tab's voice, lane), store warpW[slot*7+lane] via get/setWarpW.
        //    Store-backed (StoreKnob), NOT host-exposed. East authors the voice's OWN
        //    value: a lane ceded to Macro locks + DISPLAYS the Macro-delegated default
        //    (getGlobalWarpW — the value in effect, engine-side) exactly like the spread
        //    base above; reclaiming reverts to the stored value. Present on EVERY lane
        //    incl booleans (inert there until their engine consumer warps — the -18b §3
        //    deferral; present-but-inert, not a bug). The setter bumps Monsoon's pending
        //    warp-rebuild scope; process() performs the scoped rebuildWarpMirrorVoiceLane
        //    on the audio thread (single writer of warped_ — the gate-mod pattern, inverted).
        for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
            auto* wk = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(this,
                "param_wlevel_" + std::to_string(el),
                [this](){ return getMonsoon(); },
                // THE BIDIRECTIONAL WARP (as amended): a SIGNED axis [−1,+1], 0 = no
                // warp — positive blends uniform↔the selected distribution (as always),
                // negative blends uniform↔its DUAL (the sign picks the reading).
                -1.f, 1.f, 0.f, std::string(EDN[el]) + " warp level",
                [this, el](Monsoon& m)          { return m.getWarpW(currentSlot(), el); },
                [this, el](Monsoon& m, float v) {
                    m.setWarpW(currentSlot(), el, v);
                    m.requestWarpRebuildVoiceLane(currentSlot(), el);
                });
            if (wk) {
                wk->lockWhen = [this, el]() { return laneOwnedByMacroTopo(el); };
                wk->displayValueFn = [this, el]() {
                    // Delegated ⟺ Macro owns the lane for the SELECTED tab's voice: show
                    // the default depth actually in effect. NaN = not delegated, show own.
                    if (!laneOwnedByMacroTopo(el)) return std::numeric_limits<float>::quiet_NaN();
                    Monsoon* m = getMonsoon();
                    return m ? m->getGlobalWarpW(el) : std::numeric_limits<float>::quiet_NaN();
                };
            }
        }

        // Macro/East blend controls (bound to the display proxies; copied to/from
        // the per-voice MACRO params on voice switch + each frame). Owner = a
        // latching on/off button (off=Macro owns base, on=East owns). With NO Macro
        // attached, ownership is meaningless (it's all East) — the owner button is
        // inert + dimmed and the sends are dimmed. With Macro attached, sends dim per
        // lane when Macro owns it. (Base-spread / CV-depth are East's own controls and
        // stay live solo — see laneOwnedByMacro above.)
        // Per-lane ownership cell (Option C, treatment A): a lane-step block right
        // of the editor — FILLED = global/Macro owns, OUTLINE = East/per-voice owns.
        // Click toggles. Inert+dimmed with no Macro; hidden on the V1 mono tab.
        // lane here is the EDITOR lane (0 MEL,1 OCT,2 QMIX,3 REST,4 ACC): the panel places
        // param_owner_<el> at editor row el (gen_east_clean.py), exactly like param_dir_<el>.
        // The macroOwn store is lane-indexed and editor == engine (identity), so the same
        // index feeds every get/setOwnerEast call. Colours are editor-ordered.
        for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
            // STORE-BACKED (MVC step 1d): OwnerCell reads/writes the boolean eastOwns store
            // via get/setOwnerEast (boolean model, Rodney 2026-10-22). V1+Mono (tab1MonoMirror)
            // is dead (Mono killed Step 6). Live slot
            // resolution: onMonoTab()/polyVoice() per tab. Was ownerDispId param.
            bindWidget<OwnerCell>(
                "param_owner_" + std::to_string(lane),
                [this, lane](OwnerCell* w) {
                    w->laneCol = sandsLaneColorEditor(lane);
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, ED_LANE_H * 0.9f));
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    // V1→voice-0: unified ownership via getOwnerEast at the voice's row.
                    // V1 = row 0 (kMonoMacroOwnRow); V2+ = poly bank rows 1..15.
                    // No separate mono call — same accessor, different index.
                    w->getOwnsFn = [this, lane]() {
                        Monsoon* m = getMonsoon(); if (!m) return true;
                        // (tab1MonoMirror removed — Mono killed Step 6)
                        int vi = currentSlot();   // Phase A: V1=0, V2+=1..15 (unified index)
                        return (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) ? m->ownerIsEast(vi, lane) : true;
                    };
                    w->setOwnsFn = [this, lane](bool b) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        int vi = currentSlot();   // Phase A: V1=0, V2+=1..15
                        if (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) m->setOwnerEast(vi, lane, b);
                    };
                    w->pushUndoFn = [this, lane](bool oldB, bool newB) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();   // Phase A: V1=0, V2+=1..15 (unified)
                        // Typed undo envelope: StoreEditAction carries V natively, so the
                        // owner bool rides Rack history as a BOOL — no float encode at the
                        // widget, no decode threshold in the setter. This was the last
                        // "> 0.5f" in the ownership pipeline (Rodney: "why float instead
                        // of bool for undo?" — there was no reason; deleted).
                        redDot::applyAndPushStoreEdit<Monsoon>(m, "lane owner",
                            [lane, vi](Monsoon& mm, bool val) {
                                mm.setOwnerEast(vi, lane, val);
                            },
                            oldB, newB);
                    };
                    // Locked when no Macro (nothing to delegate to) OR V1+Mono (Mono owns V1).
                    w->lockWhen = [this](){ return !macroAttached(); };
                }
            );
        }

        paramMgr = new SandsParameterManager(nullptr, nullptr, 15, 0);

        // SANDS CONSOLIDATION: the separate VAR/LEG delegation OwnerCells (param_owner_7/8)
        // are RETIRED. VAR/LEG are full poly lanes now — their ownership is handled by the
        // main OwnerCell loop above (param_owner_5/6, writing macroOwn). East owning a VAR/LEG
        // lane implies un-delegated (setVarlegLocalEast ORs in getMacroOwn), so the separate
        // varlegDeleg toggle is no longer needed as a UI control. Removing these bindings
        // also eliminates the "widget shape not found: param_owner_7/8" warnings (those anchor
        // names never existed on the SVG panel — they were a leftover from the pre-consolidation
        // era when VAR/LEG had their own delegation cells separate from the main owner column).
        // Direction cells (param_dir_<lane>) — per-lane direction toggle (Fwd/Rev/Pend/PingPong).
        // Locked when the lane is delegated (not locally owned): direction follows the delegated
        // owner and can't be overridden. SANDS CONSOLIDATION Step 2b: all 7 lanes (incl VAR/LEG)
        // use the same lock — delegated to Macro OR V1+Mono tab. The old VAR/LEG-specific lock
        // is gone (they're full poly lanes now).
        static const NVGcolor dirCol[dotModular::SandsGrid::EAST_LANES] = {
            nvgRGB(0xd4,0xaf,0x37), nvgRGB(0xb8,0x86,0x0b),  // MEL gold, OCT dark gold
            nvgRGB(0x80,0x60,0xc0),  // QMIX purple
            nvgRGB(0x50,0x50,0x50), nvgRGB(0xff,0x95,0x00),  // REST grey, ACC orange
            nvgRGB(0xff,0x6b,0x6b), nvgRGB(0x26,0xa6,0x9a)   // VAR red, LEG teal
        };
        for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
            // STORE-BACKED (MVC step 1d): DirCell reads/writes editor.laneDir via get/setLaneDir
            // (poly tab) or get/setMonoLaneDir (V1 tab) — the same store syncDirBank wrote, now
            // read live. Live slot resolution: onMonoTab()/polyVoice() evaluated per-call so a tab
            // switch re-targets the same cell (no proxy + flush). Was the dirDispId param (removed).
            bindWidget<DirCell>(
                "param_dir_" + std::to_string(lane),
                [this, lane](DirCell* w) {
                    w->laneCol = dirCol[lane];
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    const float stepW = (ED_W - 2.f*6.f) / (float)SandsVisualEditorV4::STEP_COUNT;   // STEPS_32 Stage 3: the cell width derives from the grid's column count (the parameterisation — 64 later is a constant change)
                    w->box.size = mm2px(Vec(stepW, ED_LANE_H * 0.9f));
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    // V1→voice-0: unified direction via getLaneDir at the voice's row.
                    w->getStateFn = [this, lane]() {
                        Monsoon* m = getMonsoon(); if (!m) return 0;
                        int vi = currentSlot();   // Phase A: V1=0, V2+=1..15
                        return (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) ? (int)std::lround(m->getLaneDir(vi, lane)) : 0;
                    };
                    w->setStateFn = [this, lane](int v) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        int vi = currentSlot();   // Phase A: V1=0, V2+=1..15
                        if (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) m->setLaneDir(vi, lane, (float)v);
                    };
                    // Undo hook: route a direction cycle through Rack history (Ctrl+Z). Captures
                    // the resolved store target at click time (mono vs poly, which voice/lane).
                    w->pushUndoFn = [this, lane](int oldV, int newV) {
                        Monsoon* m = getMonsoon(); if (!m) return;
                        const int vi = currentSlot();   // Phase A: V1=0, V2+=1..15 (unified)
                        redDot::applyAndPushStoreEdit<Monsoon>(m, "direction",
                            [lane, vi](Monsoon& mm, float val) {
                                mm.setLaneDir(vi, lane, val);
                            },
                            (float)oldV, (float)newV);
                    };
                    // Lanes 0..3 (MEL/OCT/REST/ACC): locked when Macro owns the lane
                    // (delegated) OR on the V1/mono tab with Mono attached (tab1MonoMirror).
                    // laneOwnedByMacroTopo takes a lane in the unified order (editor == engine),
                    // same as lane here — identity, no conversion.
                    // SANDS CONSOLIDATION Step 2b: all 7 lanes use the same DirCell lock (VAR/LEG
                    // are full poly lanes now — the old mono-only-specific else branch is dead code
                    // since POLY_LANES=7 means lane < POLY_LANES is always true for valid lanes).
                    w->lockWhen = [this, lane]() {
                        return laneOwnedByMacroTopo(lane);
                    };
                }
            );
        }

        // ── CC_PROMPT_04 STEP 2: warp curve-editor trigger buttons (param_warpedit_<el>).
        //    One per lane in the "CRV" column, right of the dir cell. Gating per the settled
        //    forks: available iff the lane is East's OWN for the CURRENTLY-SELECTED tab's
        //    voice — grey + inert while Macro owns it (laneOwnedByMacroTopo, the same
        //    predicate family as the spread knob / DirCell locks; with no Macro attached
        //    every lane is East's own and its own slot IS what plays, so the button stays
        //    live). The gate keys on the SELECTED tab's voice, not a fixed voice.
        for (int el = 0; el < dotModular::SandsGrid::EAST_LANES; ++el) {
            bindWidget<dotModular::WarpCurveButton>(
                "param_warpedit_" + std::to_string(el),
                [this, el](dotModular::WarpCurveButton* w) {
                    w->laneCol = dirCol[el];
                    Vec ctr = w->box.pos.plus(w->box.size.div(2.f));
                    w->box.size = mm2px(Vec(6.5f, ED_LANE_H * 0.9f));   // the cell-column rhythm
                    w->box.pos  = ctr.minus(w->box.size.div(2.f));
                    w->lockWhen = [this, el]() { return laneOwnedByMacroTopo(el); };
                    w->onOpen   = [this, el]() { openWarpPopup(el); };
                }
            );
        }
        flushSpreadArcs();

        // dot.modular connect mark (brand mark; greyed when no Monsoon attached).
        if (auto* s = findNamed("light_connect")) {
            connectMark = redDot::makeConnectMark(module, centerOf(s), mm2px(8.f));
            addChild(connectMark);
        }
    }

    ~StraitsEastSandsVisualWidget() override {
        // The scrim + popup are SCENE children while open, and their lambdas
        // capture this widget — detach + delete them now (immediate, not the
        // deferred requestDelete path) so they can never outlive the host.
        closeWarpPopup(/*immediate=*/true);
        delete paramMgr;
    }

    // ── the StraitsBase wheel (task 84): East OWNS its subpanel ──────────────
    // StraitsLane models are base-spawned ONLY (unregistered — plugin.cpp);
    // the base spawns them docked and owns their IDs forever. The same wheel,
    // family-parameterised (ui/SandsSnap.hpp): the context menu spawns the
    // Distribution expander DOCKED (linked from birth — addModule runs
    // updateExpanders), ADOPTS a parked panel of the model instead of
    // duplicating it, and untoggle removes it from the dock. The owned IDs
    // live in the SAME runIds the snap cluster already walks.
    redDot::SandsSnapHostState* snapState() {
        auto* m = dynamic_cast<StraitsEastSandsVisual*>(module);
        return m ? &m->snap : nullptr;
    }
    // East's seating family — the step() cluster's fam, verbatim.
    static bool eastSeatingFamily(rack::Module* x) {
        return x && x->model == modelSandsDistributionExpander;
    }
    // The adopt-eligibility test: the candidate's LEFT neighbour must be loose —
    // null, or neither a Sands host visual nor a Sands subpanel (never steal
    // from another host's dock, never break into a parked pair's middle — its
    // loose head is the adoptable one).
    static bool eastLooseLeft(rack::Module* l) {
        return !l || (l->model != modelStraitsEastSandsVisual
                   && l->model != modelStraitsSandsMacroVisual
                   && l->model != modelSandsDistributionExpander
                   && l->model != modelSandsMacroSendSubpanel);
    }
    bool hasSubpanel(Model* model) {
        auto* st = snapState();
        return st && redDot::sandsHasOwnedSubpanel(*st, eastSeatingFamily, model);
    }
    bool toggleSubpanel(Model* model) {
        auto* st = snapState();
        if (!st) return false;
        const bool acted = redDot::sandsToggleSubpanel(this, *st, eastSeatingFamily, eastLooseLeft, model);
        if (acted) st->needsResnap = true;   // the one-shot consumer re-seats the run
        return acted;
    }

    // ── UNIFIED ADDRESSING Stage 3: the voice-range strip's context menu ────────
    // Right-click on the strip (top of the grid): the SELECTED voice's range
    // delegation switch (the 2b menu, relocated to the surface it governs), the
    // row's DIRECTION (the LaneDir order — the same 4 states a lane's dir cell
    // cycles), and the identity reset. The store is the single authority; the
    // engine picks the row up on the next control block via pushVoiceLorEditor.
    bool openVoiceRangeMenu() {
        auto* m = getMonsoon();
        if (!m) return false;
        const int v = selectedVoice;
        struct RangeDirItem : MenuItem {
            StraitsEastSandsVisualWidget* widget;
            int v; int dir;
            void onAction(const event::Action& e) override {
                if (auto* mm = widget->getMonsoon()) mm->setVoiceLorEastDir(v, (float)dir);
            }
        };
        Menu* menu = createMenu();
        menu->addChild(createMenuLabel(
            std::string("Voice range (voice ") + std::to_string(v + 1) + ")"));
        menu->addChild(new MenuSeparator);
        const bool independent = (m->getVoiceLorLocalEast(v) != 0.f);
        menu->addChild(createCheckMenuItem("Follow Macro (global range)", "",
            [m, v]() { return m->getVoiceLorLocalEast(v) == 0.f; },
            [m, v]() { m->setVoiceLorLocalEast(v, 0.f); }));
        menu->addChild(createCheckMenuItem("Independent (East, this voice)", "",
            [m, v]() { return m->getVoiceLorLocalEast(v) != 0.f; },
            [m, v]() { m->setVoiceLorLocalEast(v, 1.f); }));
        menu->addChild(new MenuSeparator);
        static const char* const dirNames[4] =
            { "Forward", "Reverse", "Pendulum", "PingPong" };
        const int curDir = (int)std::lround(m->getVoiceLorEastDir(v)) & 3;
        for (int d = 0; d < 4; ++d) {
            auto* it = new RangeDirItem;
            it->text = dirNames[d];
            it->rightText = (independent && curDir == d) ? "✓" : "";
            it->widget = this; it->v = v; it->dir = d;
            menu->addChild(it);
        }
        // ── Stage 4: the OUTPUT MASK (the one output layer; the East row is the
        // per-voice mask). Authored here only when the voice is INDEPENDENT — a
        // follow-Macro voice reads the Macro tier's mask (the delegation discipline;
        // break free with the switch above). Painting: click the strip cells when the
        // kind is Painted (the strip renders lit=play / dim=mute).
        const bool maskIndependent = (m->getMaskLocalEastMask(v) != 0.f);
        // The mask-delegation switch is ALWAYS shown (it is how a follow-Macro-mask
        // voice claims its own mask); the row's own kind/pattern items need the claim.
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Output mask"));
        menu->addChild(createCheckMenuItem("Mask: follow Macro (global)", "",
            [m, v]() { return m->getMaskLocalEastMask(v) == 0.f; },
            [m, v]() { m->setMaskLocalEastMask(v, 0.f); }));
        menu->addChild(createCheckMenuItem("Mask: independent (this voice)", "",
            [m, v]() { return m->getMaskLocalEastMask(v) != 0.f; },
            [m, v]() { m->setMaskLocalEastMask(v, 1.f); }));
        if (maskIndependent) {
            struct MaskBitsItem : MenuItem {
                StraitsEastSandsVisualWidget* widget;
                int v; uint64_t bits;   // the DECIDED uint64 (STEPS_32 Stage 2a)
                void onAction(const event::Action& e) override {
                    if (auto* mm = widget->getMonsoon()) {
                        const int vi = v;   // the member, aliased for the setter lambda
                        const uint64_t oldB = mm->getMaskEastPatternBits(vi);
                        mm->setMaskEastPatternBits(vi, bits);
                        redDot::applyAndPushStoreEdit<Monsoon>(mm, "Mask pattern",
                            [vi](Monsoon& m2, uint64_t b) { m2.setMaskEastPatternBits(vi, b); }, oldB, bits);
                    }
                }
            };
            // THE BASE MODE — ONE choice (Rodney: "a choice, not two separate items"),
            // a radio pair in a submenu. (A4) Absolute-1's READ runs the FULL PHRASE
            // (the playhead marches the whole phrase; the OUTPUT plays the LOR window only);
            // Cycle confines the read to the LOR. The painted overlay is NOT a base —
            // it composes on either; returning to Cycle with a pattern painted keeps
            // the overlay (kind 2 = cycle + overlay).
            // CC_PROMPT_UAS_CYCLE_PHRASE_MODE — the per-voice 3-way base mode (the East twin of the
            // Sands Macro selector; names: Rodney 2026-11-24).
            //   Global:   this voice's window follows the GLOBAL phrase (L=transport length,
            //             O=transport offset; R stays the USER'S — freed 2026-11-29b, it sets the
            //             voice's phase and where the lanes sync) — takes effect when the voice
            //             is Independent (East).
            //   Cycle:    the read cycles within this voice's own authored LOR window.
            //   Absolute: full-phrase read / abs1 (mask kind 1).
            // Global and Cycle share the mask kind (0, or 2 when painted) and differ ONLY by the
            // per-voice phrase flag; Absolute is mask kind 1. Mutually exclusive, per voice.
            menu->addChild(createSubmenuItem("Base mode", "",
                [m, v](Menu* sub) {
                    auto cycleKind = [m, v]() -> float {
                        return (m->getMaskEastPatternBits(v) == dotModular::kMaskLenMask) ? 0.f : 2.f;
                    };
                    auto setAll = [m, v](SequencerEngine::CycleMode mode, float kind) {
                        m->engine.setVoiceCycleMode(v, mode);
                        const float oldK = m->getMaskEastKind(v);
                        if (oldK != kind) {
                            m->setMaskEastKind(v, kind);
                            redDot::applyAndPushStoreEdit<Monsoon>(m, "Mask kind",
                                [v](Monsoon& m2, float kk) { m2.setMaskEastKind(v, kk); }, oldK, kind);
                        }
                    };
                    const int kind = (int)std::lround(m->getMaskEastKind(v));
                    sub->addChild(createCheckMenuItem("Global — window follows the global phrase", "",
                        [m, v, kind]() { return m->engine.voiceCycleModeRaw(v) == SequencerEngine::CycleMode::Phrase && kind != 1; },
                        [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Phrase, cycleKind()); }));
                    sub->addChild(createCheckMenuItem("Cycle — read cycles within the LOR", "",
                        [m, v, kind]() { return m->engine.voiceCycleModeRaw(v) == SequencerEngine::CycleMode::Custom && kind != 1; },
                        [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Custom, cycleKind()); }));

                    sub->addChild(createCheckMenuItem("Follow — as Global, but lanes free-run (polymeter)", "",
                        [m, v, kind]() { return m->engine.voiceCycleModeRaw(v) == SequencerEngine::CycleMode::Follow && kind != 1; },
                        [setAll, cycleKind]() { setAll(SequencerEngine::CycleMode::Follow, cycleKind()); }));
                    sub->addChild(createCheckMenuItem("Absolute — full-phrase read, plays the LOR only", "",
                        [kind]() { return kind == 1; },
                        [setAll]() { setAll(SequencerEngine::CycleMode::Custom, 1.f); }));
                }));
            // (follow-R retired 2026-11-21: the painted pattern is static in global-step space)
            menu->addChild(new MenuSeparator);
            auto* allOn = new MaskBitsItem;
            allOn->text = "Set mask all on";
            allOn->widget = this; allOn->v = v; allOn->bits = dotModular::kMaskLenMask;   // the RING's all-on (Stage 2a — was 65535.f)
            menu->addChild(allOn);
            auto* fromRange = new MaskBitsItem;
            fromRange->text = "Set mask from range";
            // the preset: the voice LOR window as the play set (the abs1 region — ONE range)
            fromRange->widget = this;
            fromRange->v = v;
            fromRange->bits = SequencerEngine::windowMaskBits(
                std::max(1, (int)std::lround(m->getVoiceLorEast(v, 0))),
                (int)std::lround(m->getVoiceLorEast(v, 1)));
            menu->addChild(fromRange);
        }
        menu->addChild(new MenuSeparator);
        {   // (bug 23) the menu text READS THE CAP (the identity sentinel is kPatternLengthCap)
            static char idLbl[64];
            std::snprintf(idLbl, sizeof idLbl, "Reset range to identity (%d/0/0, fwd)", (int)dotModular::kPatternLengthCap);
            menu->addChild(createMenuItem(idLbl, "",
                [m, v]() { m->resetVoiceLorEast(v); }));
        }
        return true;
    }

    void appendContextMenu(Menu* menu) override {
        ModuleWidget::appendContextMenu(menu);
        auto* mod = dynamic_cast<StraitsEastSandsVisual*>(module);
        if (!mod) return;
        // Probability-out config lives on Monsoon (single source of truth).
        // ── the StraitsBase wheel (task 84): subpanel dock toggles ──
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Subpanels"));
        menu->addChild(createCheckMenuItem("DISTRIBUTION", "",
            [this]() { return hasSubpanel(modelSandsDistributionExpander); },
            [this]() { toggleSubpanel(modelSandsDistributionExpander); }));
        // ── UNIFIED ADDRESSING Stage 2b: the per-voice RANGE delegation ─────────
        // The voice-range rows (L/O/R + direction per voice — the global->voice map)
        // are authored on the range surface (Stage 3); the DELEGATION switch lives
        // here today, per SELECTED voice tab: follow the Macro global range (the
        // default, every voice in one ensemble frame) or break free with this
        // voice's own East row (soloists/canon voices — the spread two-module
        // model, one axis over). The Monsoon EDITOR store is the single authority
        // (get/setVoiceLorLocalEast); the engine picks the row up on the next
        // control block via pushVoiceLorEditor. selectedVoice is the tab index ==
        // the voiceSlot (0 = V1 mono) — the same indexing the store uses.
        if (auto* mm = getMonsoon()) {
            const int v = selectedVoice;
            menu->addChild(new MenuSeparator);
            menu->addChild(createMenuLabel(
                std::string("Voice range (voice ") + std::to_string(v + 1) + ")"));
            menu->addChild(createCheckMenuItem("Follow Macro (global range)", "",
                [mm, v]() { return mm->getVoiceLorLocalEast(v) == 0.f; },
                [mm, v]() { mm->setVoiceLorLocalEast(v, 0.f); }));
            menu->addChild(createCheckMenuItem("Independent (East, this voice)", "",
                [mm, v]() { return mm->getVoiceLorLocalEast(v) != 0.f; },
                [mm, v]() { mm->setVoiceLorLocalEast(v, 1.f); }));
            {   // (bug 23) the menu text READS THE CAP
                static char idLbl2[64];
                std::snprintf(idLbl2, sizeof idLbl2, "Reset range to identity (%d/0/0, fwd)", (int)dotModular::kPatternLengthCap);
                menu->addChild(createMenuItem(idLbl2, "",
                    [mm, v]() { mm->resetVoiceLorEast(v); }));
            }
        }
    }

    // Unified per-slot store <-> editor for LOR + spread. slot = voiceSlot (0 = V1/mono,
    // 1..15 = V2..V16). V1 and every poly voice run THIS code — the only difference is the slot
    // number. Owner/atten/send keep their own load/save (saveVoiceMacro); the mono-tab master
    // display is mirrorMonoExtraLanes, an engine->display path, not a store load (Stage 3).
    void saveSlot(int slot) {   // editor -> store
        if (!module || !visualEditor) return;
        auto* mm = getMonsoon(); if (!mm) return;
        for (int el=0; el<dotModular::SandsGrid::EAST_LANES; ++el) {
            const auto& lane = visualEditor->currentState.lanes[el];
            const int bank = lorBank(el);
            mm->setLorBase(slot, bank, 0, (float)lane.length);
            mm->setLorBase(slot, bank, 1, (float)lane.offset);
            mm->setLorBase(slot, bank, 2, (float)lane.rotation);
        }
        // (spread proxy→editor.spread flush DELETED — MVC step 1d: store-backed knob writes editor.spread directly.)
    }
    void loadSlot(int slot) {   // store -> editor
        if (!module || !visualEditor) return;
        auto* mm = getMonsoon(); if (!mm) return;
        for (int el=0; el<dotModular::SandsGrid::EAST_LANES; ++el) {
            auto& lane = visualEditor->currentState.lanes[el];
            const int bank = lorBank(el);
            lane.length   = std::max(1,(int)std::round(mm->getLorBase(slot, bank, 0)));
            lane.offset   = (int)std::round(mm->getLorBase(slot, bank, 1));
            lane.rotation = (int)std::round(mm->getLorBase(slot, bank, 2));
        }
        // (spread store→proxy load DELETED — MVC step 1d: store-backed knob reads editor.spread directly.)
    }
    // (saveVoiceMacro/loadVoiceMacro DELETED — MVC step 1d: all four groups (owner, varlegDeleg,
    //  atten, varlegAtten) are store-backed, so the per-voice proxy↔bank flush apparatus is dead.)
    // (mirrorMonoExtraLanes DELETED — CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage A item 4:
    //  its only loop ran `[POLY_LANES, EAST_LANES)` == `[7,7)` after the Sands consolidation
    //  (POLY_LANES == EAST_LANES == 7) — it never executed a single iteration. The VAR/LEG
    //  mono-tab display it once seeded is served by step()'s v1Editable branch, which
    //  refreshes ALL 7 editor lanes from the engine mono strands every frame (through the
    //  C4-effective reads), so no explicit load is needed — the caller's own comment says
    //  exactly that. Deleted, not re-bounded: there is no intended VAR/LEG path beyond 7
    //  lanes for the loop to reach.)

    void onVoiceTabChanged(int nv) {
        if (!paramMgr || !visualEditor) return;
        // Save the OUTGOING voice's edits.
        // Poly tabs always save. Mono tab saves when it is editable (no Mono attached).
        if (selectedVoice >= 1) {
            paramMgr->syncEditorToPatternEngine(polyVoice(), visualEditor->currentState);
            saveSlot(currentSlot());       // LOR + spread (poly slot; V1 handled in step)
        }
        // V1-editable: nothing to save here — East writes the engine MONO strands
        // directly each frame in step() (V1's true home), so there is no per-voice
        // bank to persist. (The old saveVoiceLOR(0) wrote voice-2's poly bank — wrong.)
        // BUT V1's per-lane OWNERSHIP does persist (monoOwnerId, the spare slot): push the
        // live owner-cell proxy into it when leaving the V1 tab.
        if (selectedVoice == 0) {
            // (V1 owner proxy→setMonoMacroOwn flush DELETED — MVC step 1d: store-backed OwnerCell writes it directly.)
        }
        selectedVoice = nv;
        // Load the INCOMING voice.
        if (selectedVoice >= 1) {
            // (Removed: paramMgr->syncPatternEngineToEditor(...) — master's cleanup/dead-poly-sync
            //  deleted the voice-indexed overload; its job is done by step()'s resolver fill on
            //  the next frame, which covers all four poly lanes. loadSlot carries LOR + spread.)
            loadSlot(currentSlot());       // LOR + spread (poly slot)
            // (DirCell poly display-seed DELETED — MVC step 1d: the store-backed DirCell reads
            // getLaneDir(polyVoice()) live, so a tab switch updates the cell on the next draw.)
        }
        // V1-editable: the editor is refreshed from the engine mono strands by the
        // v1Editable() display branch in step(); no explicit load needed. Owner cell
        // proxy is restored from the persistent mono owner store.
        if (selectedVoice == 0) {
            // (The mirrorMonoExtraLanes seed call DELETED with the function — the [7,7)
            //  loop never ran; step()'s v1Editable branch refreshes all 7 lanes from the
            //  engine mono strands every frame, which IS the seed this call once claimed
            //  to force. See the deletion note at the old function site.)
            // Force the v1Editable seed on the next frame: the editor currently still holds the
            // OUTGOING poly voice's LOR/spread, so we must restore V1's stores rather than mirror
            // that stale data into them.
            v1Loaded_ = false;
            // (V1 owner setMonoMacroOwn→proxy load DELETED — MVC step 1d: store-backed OwnerCell reads it directly.)
            // V1 is mono → VAR/LEG always follow mono; show the cells filled (and they lock).
            // (V1 varlegDeleg proxy mirror DELETED — MVC step 1d: store-backed OwnerCell shows follow-mono on V1.)
            // (V1 DirCell display-seed DELETED — MVC step 1d: the store-backed DirCell reads
            // getMonoLaneDir live on the V1 tab.)
        }
    }

    Monsoon* getMonsoon() const {
        return module ? redDot::lookupMonsoon(module) : nullptr;
    }

    // STEP 4c: full ownership authority for East. Populates V1 + all poly owners from the
    // PERSISTENT storage params (monoOwnerId / ownerId), engine-ordered → converted to
    // editor lane so topo speaks editor lane (decision 1). eastPresent=true (this IS East).
    dotModular::SandsTopology buildTopo() const {
        dotModular::SandsTopology::Inputs in;
        if (auto* m = getMonsoon()) {
            // Presence from the single authority (the expander-scan cache), NOT self-assertion.
            // A widget Monsoon hasn't cached is not topologically present — same rule everywhere.
            m->expanderManager.fillPresence(in, m->engine.numPolyVoices);
        }
        if (module) {
            Monsoon* mmT = getMonsoon();
            // Layer-2 (ZAI_PROMPT_delegation_decision.md §2C): the base fill routes through
            // the ONE store→topo helper (fillOwnersFromStore), same as both managers. The
            // old loop was a pure ownerIsEast read (no !macroPresent term), so with Macro
            // absent the ROW BITS now read all-East-owned where they used to echo the raw
            // store — provably outcome-identical: every consumer reaches these rows
            // through owner(), which consults them only under in.macroPresent, and with
            // Macro absent owner() answers EAST for all 112 cells under either fill (the
            // 3-case rule's case 1). Bit-identical in every Macro-attached state. The
            // live-proxy overlay below is UI-live semantics and stays exactly as is.
            if (mmT)
                in.fillOwnersFromStore(mmT->editor.eastOwns, /*eastPresent=*/true,
                                       /*macroPresent=*/in.macroPresent);
            // The CURRENT tab's owner cells live in the display proxy (ownerDispId) and are
            // only flushed to the persistent slot on tab-exit — so for the current voice,
            // read the LIVE proxy, else buildTopo would lag live edits (and the 4c cross-
            // check would fire spuriously). ownerDispId is engine-ordered.
            const int cv = currentVoice() - 1;   // voiceSlot: 0 = V1/mono, 1..15 = V2..V16
            for (int el = 0; el < dotModular::SandsGrid::POLY_LANES; ++el) {
                bool live = eastOwnsLane(el);   // MVC step 1d: store-backed (was ownerDispId proxy)
                // CC_PROMPT_07: cv IS the voiceSlot — the old [cv - 1] (a 0-based-poly
                // remnant) wrote the PREVIOUS voice's row, corrupting V2's owner in
                // this local lock topology whenever a later tab was viewed.
                if (cv == 0)                       in.eastV1Owner[el] = live;
                else if (cv >= 1 && cv <= 15)      in.eastPolyOwner[cv][el] = live;
            }
        }
        return dotModular::SandsTopology::build(in);
    }
    // Macro visual attached on the chain?
    bool macroAttached() {
        Monsoon* m = getMonsoon();
        return m && m->expanderManager.cachedMacroSandsVisual != nullptr;
    }

    // ── CC_PROMPT_04 STEP 3: the warp curve popup ──────────────────────────────────
    // Opened by the CRV-column buttons. East's popup binds the SELECTED TAB's voice slot
    // (captured at open); it closes on tab switch or Monsoon detach. Placed over the LEFT
    // control cluster (3..83mm) so the lane's probability BARS + the w-level column stay
    // visible while editing (the prompt's "don't occlude what you're previewing"); a
    // module-sized scrim under it closes on any click. Every edit path (kind pick, param
    // knob, drawn-point drag) commits setWarpF(slot,lane) + bumps Monsoon's scoped
    // rebuild request — the lane's bars redistribute live (the keystone).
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
        if (!m || lane < 0 || lane >= dotModular::SandsGrid::EAST_LANES) return;
        const rack::math::Vec sceneOrigin = getAbsoluteOffset(rack::math::Vec(0.f, 0.f));
        auto* scrim = new dotModular::WarpPopupScrim();
        scrim->box.pos  = sceneOrigin;       // this module's rect, in SCENE coordinates
        scrim->box.size = box.size;
        scrim->onClick  = [this]() { closeWarpPopup(); };
        APP->scene->addChild(scrim);         // BEFORE the popup → popup on top (draw + events)
        auto* pop = new dotModular::WarpCurvePopup();
        pop->resolveMon  = [this]() { return getMonsoon(); };
        pop->slot        = currentSlot();    // the SELECTED tab's voice (bound at open)
        pop->lane        = lane;
        pop->macroGlobal = false;            // East edits the voice's OWN curve slot
        pop->laneName    = dotModular::SandsLaneNames::EDITOR[lane];
        pop->voiceName   = "V" + std::to_string(currentVoice());
        pop->isLight     = [this]() { auto* mm = getMonsoon(); return mm && mm->lightTheme; };
        pop->box.pos     = getAbsoluteOffset(mm2px(Vec(3.f, 16.f)));   // module-local → scene-space
        APP->scene->addChild(pop);
        pop->refresh();
        warpScrim_  = scrim;
        warpPopup_  = pop;
        warpPopupTab_ = tabGroup ? tabGroup->getSelectedTab() : selectedVoice;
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
    // For East's OWN controls (base-spread, CV-depth): inert only when Macro is present
    // AND owns the lane (East base bypassed). Fully usable solo.
    // Topology-backed lane ownership for the CURRENT tab, used by laneEditBlockedFn and the
    // spread-arc lockWhen lambdas so all East lock predicates read one authority.
    // engLane in (unified lane order — identity, no conversion).
    bool laneOwnedByMacroTopo(int engLane) {
        // No Macro → nothing is Macro-owned → knob unlocked (East owns everything solo).
        // Without this, V1's owner defaults to MACRO in the topology (getMonoMacroOwn
        // returns false without Macro ever connected), locking the V1 spread knob —
        // input swallowed before setSpread → no write → no effect. Mirrors the
        // (ownerEast || !macroPresent) escape in combineSpread.
        Monsoon* m = getMonsoon();
        if (!m || !m->expanderManager.cachedMacroSandsVisual) return false;
        return buildTopo().owner(currentVoice() - 1, engLane) == dotModular::SandsTopology::Role::MACRO;
    }
    // DISPLAY value for a spread knob (engine lane). When the current voice's lane is ceded
    // to Macro, return Macro's BASE spread (macroBase[lane][3]) so the knob DISPLAYS it —
    // without writing SPREAD_* (the store). Else NaN = show the knob's own stored value.
    // Base only (no CV/modulation — that's a separate display concern). Same -1..1 units.
    float spreadDisplayValue(int engLane) {
        if (!laneOwnedByMacroTopo(engLane)) return std::numeric_limits<float>::quiet_NaN();
        auto* mon = getMonsoon();
        auto* macroVis = mon ? mon->expanderManager.cachedMacroSandsVisual : nullptr;
        if (!macroVis) return std::numeric_limits<float>::quiet_NaN();
        return macroVis->macroBase[engLane][3];
    }
    // MVC step 1d: the current tab's East-owns status for an ENGINE lane (0..3), mirroring the
    // store-backed OwnerCell's getOwnsFn. V1+Mono → Mono's owner (getMonoOwner, eng→editor);
    // V1 (East) → getMonoMacroOwn; poly → getMacroOwn(polyVoice). Used by the spread-arc isActive,
    // buildTopo's live-voice read, the lane-ownership menu, and the owner light.
    bool eastOwnsLane(int engLane) const {
        Monsoon* m = getMonsoon(); if (!m) return true;
        // (tab1MonoMirror removed — Mono killed Step 6)
        if (onMonoTab()) {
            // No Macro → East is the sole owner (including V1). Without this, V1's
            // getMonoMacroOwn returns false when Macro was never connected, so the V1
            // bar fill fell to engine.spreadE (stale/0) instead of the knob's getSpread.
            auto* macroVis = m ? m->expanderManager.cachedMacroSandsVisual : nullptr;
            if (!macroVis) return true;
            return m->ownerIsEast(Monsoon::kMonoMacroOwnRow, engLane);
        }
        int vi = currentSlot();   // voiceSlot: V2..V16 = 1..15 (== polyVoice() on poly tabs)
        return (vi >= 0 && vi < dotModular::VoiceResolver::kVoiceSlots) ? m->ownerIsEast(vi, engLane) : true;
    }
    // The voice NUMBER (1..16) for the selected tab: tab 0 = V1 (mono), tab v = V(v+1).
    // All mono/poly identity + bank mapping flows through VoiceResolver so there's one
    // source of truth (the resolver), not hand-rolled selectedVoice arithmetic scattered
    // here. The resolver methods are static/constexpr — no engine ref, no per-call cost.
    int currentVoice() const { return selectedVoice + 1; }
    // Unified store slot for the selected tab: 0 = V1/mono, 1..15 = V2..V16. Composes
    // currentVoice() with voiceSlot so V1 and poly index the same lorBase/spread store.
    int currentSlot() const { return dotModular::VoiceResolver::voiceSlot(currentVoice()); }

    // (tab1MonoMirror removed — Mono killed Step 6, cachedSandsVisualExpander always null)
    // Mono tab? = the selected voice is the mono master strand (resolver owns this).
    bool onMonoTab() const { return dotModular::VoiceResolver::isMono(currentVoice()); }
    // V1 editable: on mono tab AND Sands Mono is NOT attached. East acts as the
    // mono-lane editor for V1 in this case (combinations 3, 7: East without Mono).
    bool v1Editable() const {
        Monsoon* m = getMonsoon();
        if (!m) return false;
        // Only edit/write V1 if Monsoon's AUTHORITATIVE expander scan recognises THIS module as its
        // East visual. Otherwise Monsoon's topology classifies e.g. MACRO_SOLE (eastPresent=false)
        // and its own MACRO path writes the mono strand — while this widget, asserting eastPresent=
        // true from self-knowledge, would ALSO write it: two producers, one strand, per block (the
        // persistent StrandLedger MACRO-then-EAST conflict). Deferring to the authoritative cache
        // makes the two views agree by construction — exactly one writer.
        if (m->expanderManager.cachedEastSandsVisual != module) return false;
        return onMonoTab();   // Mono killed Step 6 — cachedSandsVisualExpander always null
    }
    // The selected tab's voiceSlot when it is a POLY tab (1..15 = V2..V16); -1 on the
    // mono tab. Same value as currentSlot() on poly tabs — the -1 IS the point (mono
    // guard). NOT a 0-based poly bank (dead convention). Use only when !onMonoTab().
    int  polyVoice() const { return dotModular::VoiceResolver::polyVoiceSlot(currentVoice()); }

    // lane is the EDITOR lane (onLaneRightClick passes the editor row: 0 MEL,1 OCT,2 QMIX,
    // 3 REST,4 ACC). laneNames[] is editor-ordered; the macroOwn store is lane-indexed and
    // editor == engine (identity), so the same index feeds get/setOwnerEast / eastOwnsLane.
    void openLaneOwnershipMenu(int lane, rack::math::Vec editorLocalPos) {
        if (!module) return;
        const int voice = currentSlot();   // Phase A: V1=0, V2+=1..15 (was polyVoice)
        const bool macroOwns = !eastOwnsLane(lane);   // MVC step 1d: store-backed
        // Canonical long names (unified order — lane is unified; length-asserted in LaneMapping).
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR_LONG;
        const char* ln = (lane >= 0 && lane < dotModular::SandsGrid::POLY_LANES) ? laneNames[lane] : "?";

        Menu* menu = createMenu();
        menu->addChild(createMenuLabel(
            std::string("Lane: ") + ln + "  (V" + std::to_string(voice + 1) + ")"));
        menu->addChild(new MenuSeparator);

        // Toggle ownership for this voice+lane
        struct OwnerItem : MenuItem {
            StraitsEastSandsVisualWidget* widget;
            int lane, voice;
            bool setToEast;   // true = set East owns; false = set Macro owns
            void onAction(const event::Action& e) override {
                // MVC step 1d: write the store directly (was proxy param + saveVoiceMacro flush,
                // both deleted). voice = currentSlot() (0..15, V1=0); lane = the unified lane.
                if (auto* m = widget->getMonsoon()) m->setOwnerEast(voice, lane, setToEast);
            }
        };

        auto* eastItem = new OwnerItem;
        eastItem->text = "East owns this lane";
        eastItem->rightText = (!macroOwns) ? "✓" : "";
        eastItem->widget = this; eastItem->lane = lane; eastItem->voice = voice;
        eastItem->setToEast = true;
        menu->addChild(eastItem);

        auto* macroItem = new OwnerItem;
        macroItem->text = "Macro owns this lane";
        macroItem->rightText = macroOwns ? "✓" : "";
        macroItem->widget = this; macroItem->lane = lane; macroItem->voice = voice;
        macroItem->setToEast = false;
        menu->addChild(macroItem);

        menu->addChild(new MenuSeparator);

        // Set all voices for this lane
        struct AllVoicesItem : MenuItem {
            StraitsEastSandsVisualWidget* widget;
            int lane;
            bool setToEast;
            void onAction(const event::Action& e) override {
                // Set display proxy and persist to all 15 poly voice slots
                // (owner proxy write DELETED — MVC step 1d: setOwnerEast below is the home.)
                if (auto* mmA = redDot::lookupMonsoon(widget->module))
                    for (int v = 1; v < 16; ++v) mmA->setOwnerEast(v, lane, setToEast);
            }
        };

        auto* allEast = new AllVoicesItem;
        allEast->text = "East owns — all voices";
        allEast->widget = this; allEast->lane = lane; allEast->setToEast = true;
        menu->addChild(allEast);

        auto* allMacro = new AllVoicesItem;
        allMacro->text = "Macro owns — all voices";
        allMacro->widget = this; allMacro->lane = lane; allMacro->setToEast = false;
        menu->addChild(allMacro);
    }

    // ── Apply gate-mod edges queued by the audio thread ─────────────────────────
    // The audio thread only counts edges; interpreting them lives here because this is
    // where the display-proxy <-> per-voice-store contract is owned, and where the selected
    // tab is known. Runs early in step() so a proxy write lands before the direction push
    // and any tab-exit flush later in the same frame.
    //
    // Channel n targets exactly what tab n shows (ch0 = V1/mono, ch n = poly bank n-1), so
    // "is this target on screen?" is just selectedVoice == ch. That matters because the
    // proxy holds ONLY the selected target's value: write it for anything else and the sync
    // smears that value onto whichever voice is open. So each edge writes the per-target
    // truth (engine for direction, the per-voice owner store for delegation) and touches the
    // proxy only when its target is displayed — for that one the proxy IS the live value.
    uint8_t dirModSeen[dotModular::SandsGrid::EAST_LANES][16]   = {};
    uint8_t delegModSeen[dotModular::SandsGrid::EAST_LANES][16] = {};
    // (B) VOICE-LOR PARITY: the voice row's own seen copies (ch == voiceSlot).
    uint8_t vlorDirModSeen[16]   = {};
    uint8_t vlorDelegModSeen[16] = {};
    bool    gateModSeenInit     = false;

    void applyGateMods() {
        auto* mod = static_cast<StraitsEastSandsVisual*>(module);
        Monsoon* m = getMonsoon();
        if (!mod || !m) return;
        SequencerEngine* se = &m->engine;
        // First pass after a (re)build: adopt the current counts rather than treating the
        // backlog as fresh edges, which would fire a spurious burst of cycles.
        if (!gateModSeenInit) {
            for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane)
                for (int ch = 0; ch < 16; ++ch) {
                    dirModSeen[lane][ch]   = mod->dirModEdges[lane][ch];
                    delegModSeen[lane][ch] = mod->delegModEdges[lane][ch];
                }
            for (int ch = 0; ch < 16; ++ch) {
                vlorDirModSeen[ch]   = mod->vlorDirModEdges[ch];
                vlorDelegModSeen[ch] = mod->vlorDelegModEdges[ch];
            }
            gateModSeenInit = true;
            return;
        }
        for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
            // ── Direction: cycle Fwd→Rev→Pend→PingPong→Fwd, once per queued edge ──
            // A 1-channel cable BROADCASTS to every target (VCV poly norm): a mono gate means
            // "apply this everywhere", not "apply it to V1" — which is all ch0 would mean under
            // the channel==tab convention. Poly cables stay per-channel.
            const bool dBcast = (mod->dirModChans[lane] == 1);
            for (int ch = 0; ch < 16; ++ch) {
                const int src = dBcast ? 0 : ch;                  // which counter to read
                uint8_t n = mod->dirModEdges[lane][src];
                uint8_t d = (uint8_t)(n - dirModSeen[lane][src]);  // unsigned diff: wrap-safe
                if (!d) continue;
                if (!dBcast || ch == 15) dirModSeen[lane][src] = n;   // broadcast: consume once, after all targets
                // Read the CURRENT value from the engine (the per-target truth), never from
                // the shared proxy — the proxy only ever holds the displayed target's value.
                int nxt;
                if (ch == 0) {
                    // V1/mono: write through the SAME authority the manager reads — Mono's
                    // cell, Macro's cell, or East's own V1 slot. Writing East's slot
                    // unconditionally was the bug: with Mono or Macro attached the manager
                    // pushes THEIR cell at control rate and never reads East's slot, so the
                    // mod silently did nothing on V1 (and lanes 0..3 were the visible case,
                    // because Macro owns exactly those).
                    auto auth = m->expanderManager.monoDirAuthority(lane);
                    if (!auth.valid()) continue;   // nobody owns this lane — nothing to cycle
                    // MVC step 1d: all authorities are field-backed now. macroGlobal → Macro's
                    // globalDir; else the mono-lane dir (Mono/East V1). Param-backed branch is dead.
                    int cur;
                    if (auth.macroGlobal)      cur = (int)std::lround(math::clamp(m->getGlobalDir(auth.eastMonoLane), 0.f, 3.f));
                    else if (auth.isField())   cur = (int)std::lround(math::clamp(m->getLaneDir(Monsoon::kMonoLaneDirRow, auth.eastMonoLane), 0.f, 3.f));
                    else                       cur = (int)std::lround(math::clamp(auth.mod->params[auth.paramId].getValue(), 0.f, 3.f));
                    nxt = (cur + d) % 4;
                    if (auth.macroGlobal)      m->setGlobalDir(auth.eastMonoLane, (float)nxt);
                    else if (auth.isField())   m->setLaneDir(Monsoon::kMonoLaneDirRow, auth.eastMonoLane, (float)nxt);
                    else                       auth.mod->params[auth.paramId].setValue((float)nxt);
                } else {
                    const int pv = ch - 1;
                    nxt = (((int)se->laneDirVPending_[pv][lane]) + d) % 4;
                    se->laneDirVPending_[pv][lane] = (SequencerEngine::LaneDir)nxt;
                }
                // Poly voices: persist to the target's BANK slot — syncDirBank() only ever
                // sees the proxy, i.e. the displayed voice, so a mod aimed at any other voice
                // would never reach the bank. ch0 is not here: its store was already written
                // through monoDirAuthority above (which IS East's monoDirId when East owns V1,
                // and Mono's/Macro's cell otherwise — writing monoDirId unconditionally would
                // just poke a store nobody reads).
                if (ch != 0) { if (auto* m = redDot::lookupMonsoon(mod)) m->setLaneDir(ch - 1, lane, (float)nxt); }
                // (dirDispId proxy write DELETED — MVC step 1d: the store-backed DirCell reads
                // getLaneDir live; the store write above is what the cell now displays.)
            }
            // ── Delegation: flip local/delegated in the voice's OWN owner store ──
            // lanes 0..4 -> ownerId(pv, engineLane) (V1 uses its own monoOwnerId slot);
            // lanes 5..6 -> varlegDelegId(pv, VAR|LEG), which is poly-only: mono's
            // VARIATION/LEGATO are mono strands East never owns, so ch0 is a no-op there.
            const int eng = (lane < dotModular::SandsGrid::POLY_LANES) ? lane : -1;
            const bool gBcast = (mod->delegModChans[lane] == 1);
            for (int ch = 0; ch < 16; ++ch) {
                const int src = gBcast ? 0 : ch;
                uint8_t n = mod->delegModEdges[lane][src];
                uint8_t d = (uint8_t)(n - delegModSeen[lane][src]);
                if (!d) continue;
                if (!gBcast || ch == 15) delegModSeen[lane][src] = n;
                if (!(d & 1)) continue;          // an even number of flips is a no-op
                if (lane >= dotModular::SandsGrid::POLY_LANES && ch == 0) continue;   // mono has no VAR/LEG delegation
                if (lane < dotModular::SandsGrid::POLY_LANES) {
                    // owner delegation (MACRO_OWN) lives in Monsoon::editor.eastOwns (boolean model)
                    if (auto* mm = redDot::lookupMonsoon(mod)) {
                        // Phase A: ch IS the new index (V1=0, V2=1..15). Was ch-1 (old poly bank index).
                        mm->setOwnerEast(ch, eng, !mm->ownerIsEast(ch, eng));
                        // (owner proxy write DELETED — MVC step 1d: setOwnerEast above is the home.)
                    }
                } else {
                    // VAR/LEG delegation migrated to Monsoon::editor.varlegDeleg (fields)
                    if (auto* mm = redDot::lookupMonsoon(mod)) {
                        const int vlLane = lane - 4;
                        const float nv = (mm->getVarlegDeleg(ch - 1, vlLane) > 0.5f) ? 0.f : 1.f;
                        mm->setVarlegDeleg(ch - 1, vlLane, nv);
                        // (varlegDeleg proxy write DELETED — MVC step 1d: setVarlegDeleg above is the home.)
                    }
                }
            }
        }

        // ── (B) VOICE-LOR PARITY: the voice row's gate-mods ─────────────────────
        // ch == voiceSlot (ch0 = V1 … ch15 = V16, the poly-CV convention). DIR cycles
        // the voice's CURRENT authority — a follow-Macro voice cycles the MACRO row's
        // direction (the whole locked ensemble moves together), a local-East voice its
        // own row. DELEG flips the voice's voiceLorLocalEast (the OwnerCell's store).
        // The broadcast rule: a 1-channel cable hits every voice.
        {
            const bool vdBcast = (mod->vlorDirModChans == 1);
            for (int ch = 0; ch < 16; ++ch) {
                const int src = vdBcast ? 0 : ch;
                uint8_t n = mod->vlorDirModEdges[src];
                uint8_t d = (uint8_t)(n - vlorDirModSeen[src]);
                if (!d) continue;
                if (!vdBcast || ch == 15) vlorDirModSeen[src] = n;
                const bool localEast = (m->getVoiceLorLocalEast(ch) != 0.f);
                const int cur = (int)std::lround(math::clamp(
                    localEast ? m->getVoiceLorEastDir(ch) : m->getVoiceLorMacroDir(), 0.f, 3.f));
                const int nxt = (cur + d) % 4;
                if (localEast) m->setVoiceLorEastDir(ch, (float)nxt);
                else           m->setVoiceLorMacroDir((float)nxt);
            }
            const bool vgBcast = (mod->vlorDelegModChans == 1);
            for (int ch = 0; ch < 16; ++ch) {
                const int src = vgBcast ? 0 : ch;
                uint8_t n = mod->vlorDelegModEdges[src];
                uint8_t d = (uint8_t)(n - vlorDelegModSeen[src]);
                if (!d) continue;
                if (!vgBcast || ch == 15) vlorDelegModSeen[src] = n;
                if (!(d & 1)) continue;          // an even number of flips is a no-op
                m->setVoiceLorLocalEast(ch, (m->getVoiceLorLocalEast(ch) > 0.5f) ? 0.f : 1.f);
            }
        }
    }

    // ── Step 2 (plans/lane_direction_homes.md): keep East's direction BANK correct ──────
    // DirCell is a ParamWidget bound to the shared proxy (a ParamWidget binds one paramId at
    // construction, so a per-voice control needs proxy + tab copy) and so cannot know which
    // voice it is editing. Persist any proxy change into the CURRENT voice's bank slot the
    // frame it happens — the continuous equivalent of the tab-exit flush. Writes only on
    // (syncDirBank + lastDirDisp + dirDispInit DELETED — MVC step 1d: the DirCell writes the
    // store directly via get/setLaneDir, so the proxy→bank flush + clobber-guard are dead.)

    // ── the resnap hardening, HOST side: this panel's own drag-end re-seats its
    // subpanel run (the subpanel's own drag-end flags via SandsSnapGuest; the
    // poll catches foreign inserts) ──
    void onDragEnd(const rack::event::DragEnd& e) override {
        ModuleWidget::onDragEnd(e);
        if (auto* m = dynamic_cast<StraitsEastSandsVisual*>(module))
            m->snap.needsResnap = true;
    }

    void step() override {
        ModuleWidget::step();
        kitStep();
        // ── the Sands subpanel snap cluster (ui/SandsSnap.hpp): 0.1 s adjacency
        // poll + the event fast path + the one-shot consumer (the per-voice
        // role's host side — the Distribution expander chains RIGHT of here).
        if (auto* m = dynamic_cast<StraitsEastSandsVisual*>(module)) {
            auto fam = [](rack::Module* x) { return x && x->model == modelSandsDistributionExpander; };
            auto take = [](rack::Module* x) -> bool {
                auto* g = dynamic_cast<redDot::SandsSnapGuest*>(x);
                return g && g->needsResnap.exchange(false, std::memory_order_relaxed);
            };
            redDot::sandsSnapStep(this, m->snap, fam, take);
        }
        if (!module || !paramMgr || !visualEditor) return;
        // (CC_PROMPT_CADENCE_C1B STAGE C) publish the gesture snapshot for the
        // manager's edit-suspend: the zone→items law — the WINDOW zones
        // (START/END/WINDOW) move len+off, the ROTATION band moves rot. The voice =
        // currentSlot() (the editor's own V1/poly selection).
        if (auto* em = dynamic_cast<StraitsEastSandsVisual*>(module)) {
            const auto& ld = visualEditor->lorDrag;
            em->lorGestureActive = ld.active;
            em->lorGestureOwner  = (int)ld.owner;
            em->lorGestureVoice  = currentSlot();
            em->lorGestureLane   = (ld.owner == SandsRangeGestureCore::LorDragState::O_LANE) ? ld.laneIdx : -1;
            // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY, FINAL MODEL) PER-ITEM suspend —
            // the ONE zone→items map (lorGestureItemsFor) mirroring the reducer's
            // per-zone writes (Z_WINDOW→offset, Z_START→offset+length, Z_END→length,
            // Z_ROTATION→rotation); was the coarse zone!=Z_ROTATION blanket. Only
            // the dimension under the finger stops; the others keep modulating live.
            em->lorGestureItems  = SandsRangeGestureCore::lorGestureItemsFor(ld.active, ld.zone);
        }
        Monsoon* monsoon = getMonsoon();
        // (Stage B, the FINAL MODEL) the wireframe overlay's master gate — the
        // surface's EXISTING modViz flag (no new menu item); set per frame so a
        // skipped strip branch can't leave it stale.
        if (visualEditor) visualEditor->previewViz = monsoon && monsoon->modVizEast;
        // CC_PROMPT_04: close the curve popup when its bound target goes away — tab
        // switch or Monsoon detach (the popup binds the tab's voice AT OPEN; its store
        // resolver would otherwise be dead).
        if (warpPopup_ && (!monsoon || warpPopupTab_ < 0 ||
                           (tabGroup && tabGroup->getSelectedTab() != warpPopupTab_)))
            closeWarpPopup();
        if (!monsoon) { if (visualEditor) visualEditor->clearPlaySteps(); return; }
        applyGateMods();

        // Follow the connected Monsoon's theme: swap panel SVG + editor colours
        // when it changes (and on first run). One toggle on Monsoon themes the
        // whole connected suite.
        int wantLight = monsoon->lightTheme ? 1 : 0;
        if (wantLight != lastThemeLight) {
            lastThemeLight = wantLight;
            for (Widget* child : children) {
                if (auto* sp = dynamic_cast<app::SvgPanel*>(child)) {
                    sp->setBackground(wantLight ? panelSvgLight : panelSvgDark);
                    break;
                }
            }
            if (visualEditor) visualEditor->setTheme(wantLight != 0);
        }

        // Blend controls dim themselves (self-contained, via DimmableTrimpot/
        // DimmableLatch predicates): the owner button + Macro-sends go dim+inert with
        // no Macro attached or (sends) when Macro owns the lane; base-spread / CV-depth
        // dim only when Macro owns the lane (they're East's own, live solo). No
        // per-frame visibility work needed here.

        // (mod unused after de-param — store-backed widgets read Monsoon directly via getMonsoon().)

        // INERT only on the POLY pages (V2+) when poly data does not exist. V1 (the mono
        // voice, tab 0) is East's own editable voice and needs NO Straits expander — the
        // "needs Straits" gate was vestigial from before Sands Mono was retired (Rodney,
        // 2026-11-22). Poly data needs the Straits East CV expander (it defines the poly
        // voice count) AND at least one poly voice (matches engine polyBaseActive =
        // cachedPolyVoiceExpander && numPolyVoices>=1). The tab test reads the tab group
        // directly (selectedVoice is only synced further down). setActiveCount runs BEFORE
        // the gate so V2+ grey out without Straits, and a stale poly selection falls back
        // to V1 (the message then shows only if a poly page is somehow still selected).
        const bool polyAvailable = monsoon->expanderManager.cachedPolyVoiceExpander != nullptr
                                   && monsoon->engine.numPolyVoices >= 1;
        const int  tabNow        = tabGroup ? tabGroup->getSelectedTab() : 0;
        if (tabGroup)
            tabGroup->setActiveCount(dotModular::VoiceResolver(monsoon->engine).activeVoiceCount());
        if (!polyAvailable && tabNow >= 1) {
            visualEditor->inert = true;
            visualEditor->inertMessage = "Attach Straits East expander";
            visualEditor->clearPlaySteps();
            return;
        }
        visualEditor->inert = false;
        PatternEngine*   pe = &monsoon->engine.pe;
        SequencerEngine* se = &monsoon->engine;
        if (paramMgr->patternEngine != pe) {
            paramMgr->patternEngine             = pe;
            paramMgr->sequencerEngine           = se;
            paramMgr->spreadMgr.patternEngine   = pe;
            paramMgr->spreadMgr.sequencerEngine = se;
        }

        // Grey out voice tabs beyond the active poly count (numPolyVoices).
        // Active tabs = mono (always, index 0) + the active poly voices. So tab i is
        // enabled for i <= numPolyVoices (i=0 mono; i=1..numPolyVoices poly).
        if (tabGroup) tabGroup->setActiveCount(dotModular::VoiceResolver(*se).activeVoiceCount());

        if (!initialized) {
            if (selectedVoice >= 1) {
                loadSlot(currentSlot());   // LOR + spread
            }
            initialized = true;
        }

        int newSel = tabGroup->getSelectedTab();
        if (newSel != selectedVoice) onVoiceTabChanged(newSel);
        // B3: set the displayed voice for the for-voice recompute in refreshVisualCache.
        // STRONG types: selectedVoice is the tab index = voiceSlot; the setter takes a
        // MINTED VoiceSlot (slot(V) takes the voice number = slot + 1), never a raw int.
        monsoon->engine.pe.setDisplayedVoice(dotModular::VoiceResolver::slot(selectedVoice + 1));

        // Per-frame write-back of display proxies → the selected voice's params, so edits
        // take effect immediately. Poly tabs only — the mono tab (index 0) is display-only
        // (its base lives on Sands Mono); writing it back would corrupt poly slot 0.
        if (selectedVoice >= 1) {
            // (per-frame saveVoiceMacro DELETED — MVC step 1d: store-backed knobs/cells write directly.)

            // DISPLAY/STORE/ENGINE separation (see DISPLAY_STORE_ENGINE_SEPARATION.md):
            //  - STORE:   SPREAD_* param → *InterpId + smgr. Always East's real value now —
            //             the knob no longer force-overwrites the param (a ceded lane's knob
            //             DISPLAYS Macro's base via DimmableTrimpot.displayValueFn instead).
            //  - ENGINE:  combineSpread arbitrates at playback (ceded → Macro base+CV, owned →
            //             East store), independent of this store. So writing East's value here
            //             for a ceded lane is harmless — the engine plays Macro regardless.
            //  - Result: cede shows/plays Macro, store keeps East → reclaim reverts. No guards.
            // MVC step 1d: sync editor.spread[polySlot] → SpreadManager (the engine's poly spread
            // source). Was params[SPREAD_*]; the store-backed knob writes editor.spread directly.
            auto& smgr = paramMgr->spreadMgr;
            const int ps = currentSlot();
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                smgr.setSpread(polyVoice(), lane, monsoon->getSpread(ps, lane));
        }
        // ── Direction sync: push the DirCell display proxy values into the engine's
        //    laneDirPending_ (mono tab) or laneDirVPending_ (poly tabs). The DirCell
        //    writes the display proxy (dirDispId); the engine reads laneDirPending_ /
        //    laneDirVPending_. This per-frame sync makes a click on the DirCell take
        //    effect immediately, exactly like saveVoiceMacro syncs owner cells.
        //
        //    ONLY laneDirPending_ / laneDirVPending_ is pushed here. The engine's
        //    advancePlayhead derives laneSign_ from laneDir_ for Forward/Reverse, and
        //    manages the sign internally for Pendulum/PingPong bounces (flipping
        //    laneSignPending_ at the LOR endpoint). If we also pushed laneSignPending_
        //    every frame, we would overwrite the bounce-induced sign flip with
        //    laneDirSign(Pendulum) = +1, undoing the bounce at the next promotion.
        if (onMonoTab()) {
            // V1 editable (no Mono attached): East IS the mono editor.
            // Step 4: NO sync needed. The DirCell writes dirDispId; syncDirBank()
            // persists it to monoDirId(lane); the manager reads monoDirId and pushes
            // to laneDirPending_. The widget must NOT overwrite dirDispId FROM engine.
            // (tab1MonoMirror branch removed — Mono killed Step 6)
        } else if (selectedVoice >= 1) {
            // Step 3 (plans/lane_direction_homes.md): the poly push is GONE. East's direction
            // BANK is the home now and MonsoonExpanderManager::sync() pushes it into the engine
            // module-side, exactly as it already does for LOR and delegation. syncDirBank()
            // persists a DirCell edit into this voice's bank slot; the engine is derived.
            //
            // Deleting this is the point of the step: an unconditional per-frame push made the
            // display proxy an AUTHORITY, which is what smeared one voice's direction onto
            // another and made gate-mods fight the frame loop. A view must not write its model
            // on a timer.
            // (Mono still pushes above until step 4 moves it to the Mono expander.)
        }
        // (Spread target mode is now pulled from the engine by SpreadManager —
        // Monsoon::process mirrors the menu setting onto engine.pe each frame. No
        // per-widget push needed.)

        // CV applied at control rate in Monsoon::process() — base + scaled offset, no mutation here.

        if (selectedVoice >= 1) {
            // Per-frame LOR + spread push so grid edits and spread-knob turns take effect
            // LIVE (spread esp. ACCENT previously only mutated on tab change). One call now.
            // (Removed: paramMgr->syncPatternEngineToEditor(...) — master's cleanup/dead-poly-sync
            //  deleted the voice-indexed overload; it wrote REST/MEL/OCT from PRE-spread interp
            //  values, missing ACCENT, and every lane is overwritten by the fill
            //  immediately below in this same block anyway.)
            saveSlot(currentSlot());
            // The editor's drag only edits the LOR WINDOW (length/offset/rotation), never
            // individual step probabilities — those are display-only. Show the SPREAD-APPLIED
            // probabilities for EVERY lane.
            //
            // CC_PROMPT_UI_TO_RESOLVER_SPEC step 2: the bars read the ONE accessor —
            // effectiveProbability(vs, lane, s, Owner lens). The hand-rolled pubSlewed
            // switch + polySpreadEffective + applyAnchorV1Only + warpDisplayMix sequence
            // (and its three V1 twins further down) is DELETED — the exact
            // SpreadInterp-in-UI duplication this spec removes. East and Macro still read
            // the IDENTICAL pre-spread source (both lenses compose the published base
            // inside the ONE accessor, torn-read safe); the spread differs per LENS
            // (East's combined vs Macro's own) — the one-way borrowing rule, unchanged.
            //
            // pubSlewedPoly* is VOICESLOT-indexed: writer PatternEngine.hpp:506
            // `for v=0..15; pubSlewedPolyMelody[v]=slewedMelody[v]`, and [0]=V1/mono
            // (the mono branch reads pubSlewedPolyMelody[0]). So the per-voice bar read
            // MUST use voiceSlot (V1=0, V2=1, ..., V16=15).
            // TRUTH (plans/V16_FLICKER_root_smell.md): polyVoice() ALWAYS returned
            // voiceSlot here (v-1: V16→15) — the aeb7a8b8 comment claiming it was
            // 0-based-poly and "one slot low" was FALSE, and the currentSlot() swap was
            // a no-op. The flicker is NOT an index error at this site. currentSlot()
            // kept for the explicit voiceSlot name.
            const int vs = currentSlot();   // voiceSlot: V1=0, V2..V16 = 1..15
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                    visualEditor->currentState.lanes[lane].probabilities[s] =
                        monsoon->engine.effectiveProbability(dotModular::VoiceResolver::slot(vs + 1), dotModular::LaneId{lane}, s,
                                                             SequencerEngine::ProbLens::Owner);
        }
        // ── Mono tab (V1) bar fill: same pattern but base from MONO slewed arrays
        //    and spread from V1 computation (store + East CV + Macro send), NOT
        //    polySpreadEffective (which is poly-indexed). Without this, V1 bars
        //    are never filled with spread-applied probabilities → spread knob
        //    has no visible effect on the mono tab.
        else {
            // (V1-OVERWRITE FIX, 2026-11-21, from Rodney's [LOR-DIAG] log) NO saveSlot here. This
            // else is the mono tab's bar fill and ran EVERY frame including the frame of a poly→V1
            // tab change, BEFORE the v1Editable() branch below has loaded slot 0 into the editor —
            // so it wrote the last-viewed poly voice's LOR into V1's slot (viewing alone overwrote
            // V1). V1's editor→store mirror is the v1Editable() branch's, which loads first
            // (v1Loaded_) and only then saves.
            // CC_PROMPT_UI_TO_RESOLVER_SPEC step 2: the V1 bars read the ONE accessor
            // (Owner lens, explicit voiceSlot 0) — the manager's resolver-resolved V1
            // spread (engine.spread[0][lane], published by sprForLane) + the ONE warp
            // composition over the published snapshots. The hand-rolled spread
            // expression (getSpread + East CV + Macro send blend) was a third
            // re-implementation of the delegation algebra — deleted with the pubSlewed
            // switch above it.
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                    visualEditor->currentState.lanes[lane].probabilities[s] =
                        monsoon->engine.effectiveProbability(
                            dotModular::VoiceResolver::mono(), dotModular::LaneId{lane}, s,
                            SequencerEngine::ProbLens::Owner);
        }

        // Surface the engine's CV-APPLIED L/O/R to the display window so the
        // highlighted range + offset/rotation markers track L/O/R CV modulation.
        // engine.polyLen/Off/Rot[voice][lane] (lane 0/1/2 = REST/MEL/OCT) hold the
        // post-CV values. With no CV these equal the edit values. Editing/drag use
        // the EDIT values, so this is display-only.
        auto& eng = monsoon->engine;
        // Per-lane direction cue: mono tab uses laneSign_, poly tabs use the per-voice
        // sign directly (absolute direction, not relative to mono).
        if (onMonoTab())
            for (int l = 0; l < dotModular::SandsGrid::EAST_LANES; ++l) visualEditor->setLanePlayDir(l, eng.lastPlayDir * eng.laneSign_[l]);
        else {
            int pv = polyVoice();
            for (int l = 0; l < dotModular::SandsGrid::EAST_LANES; ++l) {
                visualEditor->setLanePlayDir(l, eng.lastPlayDir * eng.polyLaneSign(pv, l));
            }
        }
        // TAB-1 MONO MIRROR: when Sands Mono is attached, voice 1 / tab 1 follows the
        // mono master strand — its LORS base belongs to Mono, not East. Show mono's
        // values read-only (consistent with the other lanes' display), and lock the
        // editor so the base can't be edited here (edit it on Sands Mono). The base-
        // spread knob locks via tab1MonoMirror() (see laneOwnedByMacro/lock predicates).
        // (Per-voice modulation folding onto voice 1 — interp. Y — is the deferred
        //  follow-up; this stage is the display/lock mirror only.)
        // (tab1Mono dead code: Mono killed Step 6, cachedSandsVisualExpander always null)
        bool tab1Mono = false;
        visualEditor->readOnly = false;   // V1 is always editable (no Mono to mirror)
        if (tab1Mono) {
            // Show Mono's base LOR for all 4 poly lanes (Mono params are editor-ordered:
            // MEL=0 OCT=1 REST=2 ACC=3 → editor lane == param index). V1 base belongs to
            // Mono and is inoperable on East (locked by laneEditBlockedFn / readOnly). The mod
            // arriving at East is shown by the V1 mod arcs (P6), not folded into this base.
            // Show the V1 LOR for all 4 poly lanes. Read the engine MONO STRAND (which
            // the manager has already written with Mono's base + East's V1 CV + Macro CV)
            // so East's V1 LOR display REFLECTS the incoming modulation — matching Mono's
            // CV-applied display. (Previously read Mono's static base params, so LOR mod
            // arriving via East showed on Mono but not here.) editor lane → engine strand.
            for (int l=0; l<dotModular::SandsGrid::POLY_LANES; ++l) {
                int mLen = monsoon->engine.strandLen(l);
                // (PHRASE FRAME SLIDE) draw the window where it is READ: the authored O plus the
                // Phrase-mode frame slide (0 in Custom), matching the effective resolvers.
                int mOff = (monsoon->engine.strandOff(l) + monsoon->engine.laneFrameSlide()) & 31;
                int mRot = monsoon->engine.strandRot(l);
                visualEditor->currentState.lanes[l].setDisplayLOR(std::max(1,mLen), mOff, mRot);
                int ph1130 = eng.started() ? eng.laneTick_[l] : -1;
                // (fix/variation-scan-display) non-VAR lanes draw the SHARED window playhead;
                // the VAR lane draws the engine SCANNED read index (stepAdvanceStrandIdx +
                // scan delta) — the gate-mode scan-ahead chevron, in-window by construction.
                visualEditor->setLanePlayStep(
                    l, (l == SequencerEngine::EDITOR_LANE_VARIATION)
                           ? variationLanePlayhead(eng)
                           : calcPlayhead(ph1130, std::max(1,mLen), mOff, mRot));
            }
            // Spread (combo 7): East's V1 spread knobs FOLLOW Mono's spread (inoperable,
            // locked). Mono's spread base is now STORE-BACKED (editor.spread[kMonoSlot,l],
            // MVC step 1d) — was params[sprId(l)], now read the store. l is engine/spread
            // order (REST=0,MEL=1,OCT=2,ACC=3); East's SPREAD_R/M/O/A match, so copy directly.
            // This makes the knob track Mono and gives the V1 spread arc a real base to deflect from.
            // (V1 SPREAD_*←getSpread mirror DELETED — MVC step 1d: store-backed knob reads editor.spread[0] directly.)
            // CV-DEPTH attenuators on V1: these are East's OWN modulation controls (the
            // user patches CV into East + sets depth to modulate V1). saveVoiceMacro only
            // ever writes POLY slots, so the mono slot (kMonoSlot=0) — which the V1 CV
            // mix-in in readStrand reads — stayed 0, making East V1 CV inaudible/invisible.
            // (V1 atten proxy→mono-slot mirror DELETED — MVC step 1d: store-backed knob writes macroAtten[0] directly.)
            // (V1 varleg atten proxy→mono-slot mirror DELETED — MVC step 1d: store-backed knob writes varlegAtten[0] directly.)
            // P8: East's owner cells on V1 are locked (East can't delegate V1) but should
            // SHOW the real V1 ownership, which Mono decides. Mono's owner is STORE-BACKED
            // (editor.monoOwner via getMonoOwner); mirror it into East's ownerDispId so the cell
            // draws filled/outline correctly. East ownerDispId is engine-lane indexed; Mono's
            // store is editor-lane indexed (el).
            // (V1+Mono owner mirror DELETED — MVC step 1d: the store-backed OwnerCell's getOwnsFn
            //  reads getMonoOwner directly for the V1+Mono case, so no proxy mirror is needed.)
            // Probabilities (CC_PROMPT_UI_TO_RESOLVER_SPEC step 2): the ONE accessor,
            // Owner lens, explicit voiceSlot 0 — the manager's resolver-resolved V1
            // spread + the ONE warp composition. (This block is currently dead —
            // tab1Mono is always false — but kept consistent with the live V1 branches
            // so a revival can't diverge.)
            {
                for (int el = 0; el < dotModular::SandsGrid::EAST_LANES; ++el)
                    for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                        visualEditor->currentState.lanes[el].probabilities[s] =
                            monsoon->engine.effectiveProbability(
                                dotModular::VoiceResolver::mono(), dotModular::LaneId{el}, s,
                                SequencerEngine::ProbLens::Owner);
            }
        } else if (v1Editable()) {
            // ── V1 (East-alone) persistence ──────────────────────────────────────────────
            // V1 has no per-voice bank (poly voices use lorIdEditor/interp params). Its
            // editable base LOR + spread live only in the editor/display, which
            // loadVoice*(polyVoice) overwrites on a tab switch — so without this, returning
            // to V1 would let the last-visited poly voice's data get written into V1's mono
            // strands (the every-frame writes below), losing V1. Seed the editor/display from
            // the dedicated Monsoon stores on the first frame of each V1 entry (v1Loaded_
            // latched in onVoiceTabChanged / initial), then mirror live edits back each frame
            // so the stores — and thus save/load and the next round-trip — stay current.
            if (getMonsoon()) {
                if (!v1Loaded_) {
                    // Seed editor/display from the unified store slot 0 — the SAME loadSlot()
                    // every poly voice uses, just slot 0. Safe even on a fresh patch: lorBase[0]
                    // is identity (len=16) and spread[0] is 0 (the editor's own defaults), so the
                    // seed is a no-op until V1 has been edited. (Owner/atten aren't in loadSlot;
                    // V1's atten displays are restored from the mono-slot store just below.)
                    loadSlot(dotModular::VoiceResolver::kMonoSlot);
                    // (V1 atten display-seed DELETED — MVC step 1d: store-backed knob reads macroAtten[0] directly.)
                    // (V1 varleg atten display-seed DELETED — MVC step 1d: store-backed knob reads varlegAtten[0] directly.)
                    v1Loaded_ = true;
                } else {
                    saveSlot(dotModular::VoiceResolver::kMonoSlot);   // mirror V1 edits → store slot 0
                }
            }
            // ─────────────────────────────────────────────────────────────────────────────
            // (no per-frame mirror here: East OWNS lanes 4/5 on V1 in this branch and writes them
            //  to the mono strands below. They are seeded once on tab entry — see onVoiceTabChanged.)
            // V1 editable (no Mono, combo 3/7-without-Mono): East IS the V1 editor.
            // Spread-follow is now handled by the knob's displayValueFn (see the SPREAD_*
            // binds + spreadDisplayValue): on a ceded V1 lane the knob DISPLAYS Macro's base
            // spread while SPREAD_* (the store) stays East's value — so reclaim reverts even
            // after Macro's global spread is moved. (On the V1 tab currentVoice()-1==0, so
            // spreadDisplayValue/laneOwnedByMacroTopo already evaluate owner(0,lane) = V1.)
            // The old force of SPREAD_* to macroBase here was the clobber that lost V1's
            // stored spread when Macro's knob moved during a cede — removed.

            // (V1 atten proxy→mono-slot mirror DELETED — MVC step 1d: store-backed knob writes macroAtten[0] directly.)
            // (V1 varleg atten proxy→mono-slot mirror DELETED — MVC step 1d: store-backed knob writes varlegAtten[0] directly.)
            // V1 LOR is now derived in the MANAGER (MonsoonSandsManager hasEastV1 block),
            // reading the Model (lorBase[kMonoSlot]) — same as poly. The direct mono-strand
            // write that used to live here was moved there in Stage 3b. The atten/varleg-depth
            // display->store mirror above stays (View->Model); the manager reads that store.
            // Display: reflect the engine's current mono strand LOR back to the editor.
            // Seven lanes (identity: editor lane == strand index); VAR/LEG are East-owned on V1 here.
            // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage A item 2) the display reads the
            // LATCHED authority — effectiveMonoLaneLor (base live + CV committed at the
            // phrase edge) — not the raw base store. C1b moved the CV into the separate
            // latched laneLorCv_, so the store read showed a FROZEN window under lane-LOR
            // CV (the East lane ranges "do not move at all" bug); what the panel shows is
            // what PLAYS, and the playhead uses the same trio (range == playhead).
            for (int el = 0; el < dotModular::SandsGrid::EAST_LANES; ++el) {
                int cvLen, cvOff, cvRot; SequencerEngine::LaneDir cvDir;
                eng.effectiveMonoLaneLor(el, cvLen, cvOff, cvRot, cvDir);
                cvLen = std::max(1, cvLen);
                visualEditor->setLaneDisplayLOR(el, cvLen, cvOff, cvRot);
                // (Stage B, the FINAL MODEL) the lane's WIREFRAME row — base + PENDING
                // (effectiveMonoLanePreview); drawn only under the modViz flag AND
                // when it diverges from the committed window (no CV ⇒ no wireframe).
                {
                    int pl_, po_, pr_; SequencerEngine::LaneDir pd_;
                    eng.effectiveMonoLanePreview(el, pl_, po_, pr_, pd_);
                    visualEditor->setLanePreviewLOR(el, pl_, po_, pr_);
                }
                int ph1222 = eng.started() ? eng.laneTick_[el] : -1;
                // (fix/variation-scan-display) non-VAR lanes draw the SHARED window playhead;
                // the VAR lane draws the engine SCANNED read index (stepAdvanceStrandIdx +
                // scan delta) — the gate-mode scan-ahead chevron, in-window by construction.
                visualEditor->setLanePlayStep(
                    el, (el == SequencerEngine::EDITOR_LANE_VARIATION)
                            ? variationLanePlayhead(eng)
                            : calcPlayhead(ph1222, cvLen, cvOff, cvRot));
            }
            // Probabilities (CC_PROMPT_UI_TO_RESOLVER_SPEC step 2): the ONE accessor,
            // Owner lens, explicit voiceSlot 0 — the manager's resolver-resolved V1
            // spread (engine.spread[0][lane], sprForLane's publish) + the ONE warp
            // composition over the published snapshots. The hand-rolled per-lane
            // ownership switch below (macroBase+macroCVDelta / getSpread+CV+send /
            // spreadE fallback) re-implemented sprForLane's delegation algebra a
            // THIRD time in the UI — deleted. The bars still animate under live CV:
            // the store IS the resolver's live output, republished every control block.
            {
                for (int el = 0; el < dotModular::SandsGrid::EAST_LANES; ++el)
                    for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                        visualEditor->currentState.lanes[el].probabilities[s] =
                            monsoon->engine.effectiveProbability(
                                dotModular::VoiceResolver::mono(), dotModular::LaneId{el}, s,
                                SequencerEngine::ProbLens::Owner);
            }
        } else if (selectedVoice >= 1) {
            const int pv = polyVoice();
            // l = the unified lane (editor == engine)
            // (CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage A item 3) the poly tab reads the
            // LATCHED authority — effectiveLaneLor (base live + CV committed at the voice
            // frame) — not the raw base store (polyLenE/polyOffE/polyRotE): the same
            // frozen-under-CV freeze the mono tab had. The playhead uses the same trio.
            for (int l=0; l<dotModular::SandsGrid::POLY_LANES; ++l) {
                int cvLen, cvOff, cvRot; SequencerEngine::LaneDir cvDir;
                eng.effectiveLaneLor(dotModular::VoiceResolver::slot(pv + 1), dotModular::LaneId{l},
                                     cvLen, cvOff, cvRot, cvDir);
                cvLen = std::max(1, cvLen);
                visualEditor->setLaneDisplayLOR(l, cvLen, cvOff, cvRot);
                // (Stage B, the FINAL MODEL) the poly lane's WIREFRAME row —
                // effectiveLanePreview (base + pending) for THIS voice's lane.
                {
                    int pl_, po_, pr_; SequencerEngine::LaneDir pd_;
                    eng.effectiveLanePreview(dotModular::VoiceResolver::slot(pv + 1),
                                             dotModular::LaneId{l}, pl_, po_, pr_, pd_);
                    visualEditor->setLanePreviewLOR(l, pl_, po_, pr_);
                }
                // Use the PER-VOICE tick (laneTickV_), not mono's laneTick_ — otherwise
                // the poly playhead always follows mono's direction, ignoring the DirCell.
                int ph1253 = eng.started() ? eng.laneTickV_[pv][l] : -1;
                // (fix/variation-scan-display) non-VAR lanes draw the SHARED window playhead,
                // per voice; the VAR lane draws THIS voice.s SCANNED read index
                // (stepAdvanceStrandIdx + scan delta) — scan-ahead, in-window by construction.
                visualEditor->setLanePlayStep(
                    l, (l == SequencerEngine::EDITOR_LANE_VARIATION)
                            ? variationLanePlayheadForVoice(eng, dotModular::VoiceResolver::slot(pv + 1))
                            : calcPlayhead(ph1253, cvLen, cvOff, cvRot));
            }
            // (The pre-consolidation "VARIATION (4) / LEGATO (5)" extra loop is DELETED:
            //  SANDS CONSOLIDATION made VAR/LEG full poly lanes — POLY_LANES == EAST_LANES
            //  == 7 — so that loop's range was empty (dead since), and the 7-lane loop
            //  above already covers VAR/LEG, including the per-voice VAR chevron.)
        }

        // ── UNIFIED ADDRESSING Stage 3: the voice-range strip (the selected voice) ──
        // The thin lane above lane 0 shows this voice's EFFECTIVE read window (the
        // delegation-resolved row — what the engine's map actually walks), the voice's
        // cached read cell animating with the playhead, and the frame's walk sign as
        // the leading-edge cue. A follow-Macro voice shows the Macro row BLOCKED
        // (the delegation discipline — the global row is authored on Macro's strip).
        // Data straight off the engine caches (recomputeVoiceDrivers_); the strip is
        // display + gesture reporting, the store stays the single authority.
        {
            const int v = selectedVoice;   // tab index == voiceSlot (0 = V1 mono)
            // ONE RANGE (the corrected model): the strip shows the voice's EFFECTIVE
            // LOR row (the polymeter window — the same range the abs1 base gates
            // against) and animates with the voice's OWN frame read cell + walk sign
            // (the per-voice DIRECTION — Reverse/Pendulum/PingPong show on the strip;
            // the earlier global-step/transport-sign display was the forward-only
            // bug). The painted overlay renders on top via setRangeMask below (the
            // composed gate: the base AND the pattern).
            int L, O, R; SequencerEngine::LaneDir vd;
            eng.displayVoiceWindow(v, L, O, R, vd);   // Follow draws the transport's window
            (void)vd;   // the direction CUE comes from the engine's walk-sign cache, not the row's setting
            const bool independent = (monsoon->getVoiceLorLocalEast(v) != 0.f);
            const auto vslot = dotModular::VoiceResolver::slot(v + 1);   // slot() is VOICE-NUMBER based
            const int rp = eng.started() ? eng.voiceReadPosition(vslot) : -1;
            const int sg = eng.voiceReadSign(vslot);
            snprintf(rangeLabel_, sizeof(rangeLabel_), "V%d", v + 1);
            visualEditor->setRangeState(std::max(1, L), O, R, rp, sg, !independent, rangeLabel_);
            // (Stage B, the FINAL MODEL) the strip's WIREFRAME row — base + PENDING
            // (effectiveVoicePreview), the twin of the committed feed above; gated on
            // the surface's existing modViz flag, drawn only when it diverges.
            {
                int pl_, po_, pr_; SequencerEngine::LaneDir pd_;
                eng.effectiveVoicePreview(v, pl_, po_, pr_, pd_);
                visualEditor->setRangePreview(pl_, po_, pr_);
            }
            visualEditor->previewViz = monsoon->modVizEast;
            // The mask surface reads the ENGINE's effective pattern (the UI-completion
            // unify — display-reads-engine): cycle = all-lit (visibly different from
            // Range), range = the window, painted = the ANCHORED working copy (which
            // ROTATES with R when follow-R is on — the visible effect). The window
            // edge markers (the LOR editing affordance) still draw alongside.
            visualEditor->setRangeMask(true,
                eng.effectiveOutputMask(dotModular::VoiceResolver::slot(v + 1)));
        }
    }

    // (The old BASE blend-group draw() override was removed: per-lane ownership
    //  now lives in the OwnerCell widgets at the SRC column, which draw themselves.
    //  There is no below-lanes BASE band any more, so no custom NanoVG painting is
    //  needed here — ModuleWidget::draw handles the panel + child widgets.)
};

// ── Module process(): light latches + 3 poly probability CV outs (audio rate) ──
void StraitsEastSandsVisual::process(const ProcessArgs&) {
    using namespace StraitsEastVisualIds;
    // Phase 2: Now 5 poly lanes
    for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
        // MVC step 1d: module process has no tab context; light the V1 owner (the OwnerCell
        // widget draws the live per-voice state via getOwnsFn). The store owner resolves
        // via the lookupMonsoon memo (LOOKUP AUTHORITY).
        // lane is the EDITOR lane (ownerLightId is an editor-row light); the macroOwn store
        // is ENGINE-indexed, so convert editor→engine before getMonoMacroOwn.
        lights[ownerLightId(lane)].setBrightness(
            (redDot::lookupMonsoon(this) && redDot::lookupMonsoon(this)->ownerIsEast(Monsoon::kMonoMacroOwnRow, lane)) ? 1.f : 0.f);

    // LOOKUP AUTHORITY (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START): the host resolves
    // through the memoized lookupMonsoon — event-driven (onExpanderChange bumps the
    // topology epoch), zero walks on a static rack. Was: cachedMon_ refreshed on the
    // /8 divider (a walk every 8 samples even when idle). The divider keeps ONLY the
    // gate-mod edge-scan cadence (gates are ms — /8 catches every edge).
    // RATE MANAGER (S5): the /8 edge feeds the Sample TIER (the detector-producer's
    // cadence — /8 preserved exactly); dispatch happens below, after the host check,
    // so a detached East keeps its old frozen-while-detached behaviour.
    rateManager.advance(redDot::Rate::Sample, gateModDiv.process());
    Monsoon* mon = redDot::lookupMonsoon(this);
    if (!mon) {
        // Phase 2: Now 5 poly outputs
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            outputs[PROB_OUT_START + l].setChannels(1);
            outputs[PROB_OUT_START + l].setVoltage(0.f);
        }
        return;
    }
    // ── Gate-mod edge detection (audio thread) ────────────────────────────
    // The only audio-rate job here: spot rising edges and bump a counter. Every decision
    // about what an edge MEANS (which voice, per-voice store vs display proxy, whether that
    // target is on screen) belongs to the widget's step(), which already owns that sync and
    // is the only place that knows the selected tab — so nothing reads the tab at audio rate.
    // Scanned on a divider: gates are milliseconds (hundreds of samples), so /8 catches every
    // edge at an eighth of the cost. dir/deleg share the scan since they share the cadence.
    // RATE MANAGER (S5): dispatch the DETECTOR-PRODUCER (the old gateModScan_ block —
    // verbatim as the produce; the CV image fingerprint makes the skip exact: identical
    // voltages ⇒ no edge is possible).
    rateManager.dispatch(redDot::Rate::Sample);
    // RATE MANAGER (S5): the /32 prob-out recompute feeds the Control TIER (the
    // wrapper conversion — /32, same cadence + phase; a change-gated producer needs
    // an EAST-lens input enumeration, the SweepSigGate pattern — named follow-up).
    rateManager.advance(redDot::Rate::Control, probOutDiv.process());
    const float scaleV = (mon->probOutScale == 0) ? 1.f : (mon->probOutScale == 1) ? 5.f : 10.f;
    const bool sh = mon->probOutSampleHold;
    auto& eng = mon->engine;
    const int nV = eng.numPolyVoices;                  // 0..15 poly voices
    const int nCh = 1 + nV;                            // mono on ch1 + poly on ch2..1+nV
    // PERF (Rodney's audit, item 2 -- the heaviest per-sample work in the expanders):
    // recomputing every lane x voice probability EVERY SAMPLE is pointless. laneStep() +
    // laneProbability() x 4 lanes x up to 16 voices = up to 64 resolver calls per sample.
    // Probabilities change at STEP rate, so /16 is far finer than the signal warrants and
    // still gives ~3 kHz CV updates at 48 kHz.
    //
    // The output VOLTAGE is not gated -- Rack ports hold their last value, so channels are
    // still set every sample and the CV is continuous; only the COMPUTATION is throttled.
    // Channel count is likewise set every sample so polyphony changes take effect at once.
    const bool recompute = rateManager.ticked(redDot::Rate::Control);
    dotModular::VoiceResolver resolver(eng);
    // Phase 2: Now 5 poly outputs
    for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
        auto& out = outputs[PROB_OUT_START + l];
        out.setChannels(nCh < 1 ? 1 : nCh);
        // Uniform addressing: VCV channel ch (0-based) carries voice number ch+1.
        //   ch 0 → voice 1 (mono master strand) — previously hardcoded 0V; now its real draw.
        //   ch v → voice v+1 (poly) for v in 1..nV.
        // The resolver maps voice 1 → master accessors, voices 2..16 → poly bank (voice-2),
        // so this single loop replaces the old hand-split (0V stub + per-poly indexing).
        if (!recompute) continue;                      // ports hold their last voltage
        for (int ch = 0; ch < nCh; ++ch) {
            const int voice = ch + 1;                  // 1..16
            int step = resolver.laneStep(voice, l);
            float raw = resolver.laneProbability(voice, l);
            float val;
            if (sh) {
                if (step != probLastStep[l][ch]) { probHeld[l][ch] = raw; probLastStep[l][ch] = step; }
                val = probHeld[l][ch];
            } else val = raw;
            out.setVoltage(rack::math::clamp(val, 0.f, 1.f) * scaleV, ch);
        }
    }
}

Model* modelStraitsEastSandsVisual =
    createModel<StraitsEastSandsVisual,StraitsEastSandsVisualWidget>(
        "StraitsEastSandsVisual");
