// StraitsBase — the ONE base surface: frame + IO + voice count, the lane run's
// owner, AND (CC_PROMPT_SUBGATE_MERGE_ONTO_STRAITS_BASE) the subgate consumer
// group's GLOBAL tier — the 8 global knobs + their mod jacks, the source
// switches, and the subgate-panel wheel. The retired StraitsSubgateBase's
// module logic, menu, and wheel are folded HERE (one base owns poly/outputs/
// snapping/voice-select; the subgate tier joins it); the per-voice panels
// (StraitsSubgatePanel.cpp) attach to THIS base, docking after the lane run.
// Lane expanders are base-spawned; the base owns persistence for both lists.
//
// See docs/design/STRAITS_CAUSEWAY_LANE_EXTENSIONS.md REFINED MODEL + METHOD:REFACTOR.
#include <rack.hpp>
#include "Monsoon.hpp"
#include "MonsoonStraitsExpander.hpp"
#include "ui/ModuleLookup.hpp"   // THE module-lookup authority: lookupMonsoon — memoized, event-driven (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "ui/SvgPanelKit.hpp"
#include "ui/ConnectMark.hpp"
#include "ui/Controls.hpp"
#include <algorithm>   // std::sort
#include <atomic>      // std::atomic — the resnap fast-path flags cross engine → UI threads
#include <array>       // the per-voice publish change-gate
#include <cmath>       // std::fabs — the subgate delta publish gates
#include "dsp/SubgateModRouteCore.hpp"   // mono -> global row, poly -> channel == voice
#include "StraitsLaneExpander.hpp"
#include "StraitsSubgatePanel.hpp"  // SUBGATE MERGE: the subgate panel module + ids (the base module is retired)
#include "StraitsQmixOctPanel.hpp"  // QMIX_OCTAVE Stage 3: the qmix-octave per-voice panel + ids
#include "ui/StraitsSeamFiller.hpp"
#include "ui/StoreBound.hpp"        // bindStoreKnob — the de-param law (the subgate globals)
#include "ui/StraitsSubgateArt.hpp" // addSubgateCaption + subgateTint — the merged panel's lettering

using namespace rack;

// Helper: is this module a compatible StraitsR panel (for seam detection)?
// SUBGATE MERGE: the subgate per-voice panels joined the chain family — they
// dock after the lane run, so the base's right neighbour can be one.
static bool isStraitsRPanel(rack::Module* m) {
    if (!m) return false;
    return m->model == modelStraitsBase
        || m->model == modelStraitsLaneQMIX
        || m->model == modelStraitsLaneREST
        || m->model == modelStraitsLaneACCENT
        || m->model == modelStraitsLaneVARIATION
        || m->model == modelStraitsLaneLEGATO
        || m->model == modelStraitsSubgatePanelRatchetRest
        || m->model == modelStraitsSubgatePanelRatchetLegato
        || m->model == modelStraitsSubgatePanelRatchetAccent
        || m->model == modelStraitsSubgatePanelRatchetAdvance
        || m->model == modelStraitsSubgatePanelGhostRest
        || m->model == modelStraitsSubgatePanelGhostLegato
        || m->model == modelStraitsSubgatePanelGhostAccent
        || m->model == modelStraitsSubgatePanelGhostAdvance;
}
using namespace MonsoonIds;
using namespace StraitsIds;
namespace SKns = dotModular::SubgateKnobs;   // SUBGATE MERGE — the globals' tier constants

// ── StraitsBaseModule — subclass with lane persistence ───────────────────────
// Adds dataToJson/dataFromJson to save/restore the list of attached lane
// expanders. Since lane expanders are unregistered, Rack won't auto-restore
// them — the base re-spawns them on load.
struct StraitsBaseModule : MonsoonStraitsExpander {
    // Lane keys to spawn on next step (set by dataFromJson or context menu).
    // e.g. "qmix", "rest", "accent". Processed in the widget's step().
    std::vector<std::string> pendingLanes;
    std::vector<int64_t> orderedLaneIds_;  // owned lane module IDs, in dock order
    bool needsResnap = false;   // set by onDragEnd, cleared by step() (one-shot)
    bool initialized = false;   // false until the widget's first step runs
    // SUBGATE MERGE (CC_PROMPT_SUBGATE_MERGE_ONTO_STRAITS_BASE): the subgate
    // panel list (the straitLanes shape) + the global-delta publish shadow.
    std::vector<std::string> pendingSubgates_;   // panel slugs to spawn on the widget's first step (restore)
    std::vector<int64_t> orderedSubgateIds_;     // owned subgate panel IDs, in dock order
    // QMIX_OCTAVE Stage 3 (CC_PROMPT_QMIX_OCTAVE): the qmix-octave per-voice
    // panel — the SAME shape, docked AFTER the subgate panels (the run's last
    // tier: lanes → subgate panels → qmix-oct panel). ONE panel type; the list
    // shape keeps the subgate wheel's restore/adopt order guarantees verbatim.
    std::vector<std::string> pendingQmixOct_;    // panel slugs to spawn on the widget's first step (restore)
    std::vector<int64_t> orderedQmixOctIds_;     // owned qmix-oct panel IDs, in dock order
    float lastGlob_[SKns::LEVELS][SKns::DECS] = {};   // change-gated publishing; audio thread only
    // The per-voice gate. 128 cells, but they are only COMPARED each block; a write
    // happens when a channel's voltage actually moves, same as the global row. Without
    // a gate this would push 128 stores per block to publish nothing.
    std::array<std::array<std::array<float, SKns::DECS>, SKns::LEVELS>,
               SKns::VOICES> lastOwn_{};
    // RESNAP FAST PATH (CC_PROMPT_STRAITS_RESNAP_HARDENING): set by onExpanderChange —
    // Rack's own adjacency-change signal (the head-adjacent insertion event no drag-end
    // covers). Only marks DIRTY; the exact chainIntact() evaluation runs UI-side in the
    // widget's step (orderedLaneIds_ is UI-thread data). Relaxed atomic (the
    // topologyEpoch house pattern) — the writer may be the engine thread.
    std::atomic<bool> topologyDirty{false};

    // SUBGATE MERGE: the 8 global mod inputs live in the SHARED StraitsIds
    // namespace (StraitsIds::SG_MOD_0) — Rack's config() may be called ONCE per
    // module (the re-call from the first attempt ASSERTED — Rodney's Rack run
    // caught it). The parent's single config() already sized them; this ctor
    // only adds the tooltips (the Causeway mod path's labels — the captions are
    // the one authority shared with the retired base's strips).
    StraitsBaseModule() {
        for (int l = 0; l < SKns::LEVELS; ++l)
            for (int d = 0; d < SKns::DECS; ++d)
                configInput(StraitsIds::SG_MOD_0 + SKns::lvlDec(l, d),
                    std::string(SKns::LEVEL_CAPTIONS[l]) + " " + SKns::DEC_CAPTIONS[d]
                    + " mod (±10V → ±1 threshold)");
    }

    // THE one process (the merge's poly/output clause): the parent's is empty —
    // Monsoon writes the poly-cable outputs via the cached pointer — so this
    // override carries the subgate GLOBAL-delta publish + heartbeat slot 0 (the
    // retired base's process, verbatim: change-gated, publish-overwrites; the
    // heartbeat vouches for liveness and MONSOON's watchdog drops the plane if
    // it freezes — publisher gone).
    void process(const ProcessArgs& args) override {
        MonsoonStraitsExpander::process(args);
        Monsoon* m = redDot::lookupMonsoon(this);
        if (!m) return;   // isolated: heartbeat freezes → the watchdog drops what we last published
        // Each of the 8 jacks is read TWO WAYS (SubgateModRouteCore): a 1-channel
        // cable drives the GLOBAL row exactly as before, a poly cable drives channel
        // == voice into the PER-VOICE plane. That plane (ownDelta) was already built,
        // resolved by subgateDisplayThreshold and watchdogged, but setSubgateOwnDelta
        // had ZERO callers — the per-voice subgate knobs live on spawned panels, and a
        // spawned panel owns no ports, so nothing could feed it. These jacks already
        // existed; only the reading was mono.
        //
        // Publishing BOTH planes every block, not just the live one, is deliberate:
        // subgateDisplayThreshold ADDS globalDelta + ownDelta, so a stale cell in the
        // plane the cable is no longer driving would latch modulation the player
        // removed. The core guarantees the two are never both live (pinned by S6 of
        // test_subgate_mod_route), so this never doubles.
        namespace SM = dotModular::subgateMod;
        for (int l = 0; l < SKns::LEVELS; ++l)
            for (int d = 0; d < SKns::DECS; ++d) {
                const int id = SG_MOD_0 + SKns::lvlDec(l, d);
                auto& in = inputs[id];
                const SM::Route r =
                    SM::routeSubgateMod(in.isConnected(), in.getChannels(), in.voltages);

                if (std::fabs(r.global - lastGlob_[l][d]) > 1e-6f) {
                    m->setSubgateGlobalDelta(l, d, r.global);
                    lastGlob_[l][d] = r.global;
                }
                for (int v = 0; v < SKns::VOICES; ++v) {
                    const float own = r.own[(std::size_t)v];
                    if (std::fabs(own - lastOwn_[(std::size_t)v][(std::size_t)l][(std::size_t)d]) > 1e-6f) {
                        m->setSubgateOwnDelta(v, l, d, own);
                        lastOwn_[(std::size_t)v][(std::size_t)l][(std::size_t)d] = own;
                    }
                }
            }
        // BOTH heartbeats. This module is now the publisher for both subgate planes.
        // Only [0] was bumped before, and NOTHING anywhere bumped [1] — so the moment
        // ownDelta carried a value, Monsoon's watchdog would have seen a frozen
        // per-voice heartbeat with deltas live and cleared the plane within 0.5s.
        // Found by reading the watchdog rather than by the modulation mysteriously
        // dying twice a second.
        ++m->editor.subgate.publishSeq[0];
        ++m->editor.subgate.publishSeq[1];
    }

    json_t* dataToJson() override {
        json_t* rootJ = MonsoonStraitsExpander::dataToJson();
        if (!rootJ) rootJ = json_object();
        // Save the list of attached lane keys (walk rightExpander chain).
        json_t* lanesJ = json_array();
        // Save by owned ID list (not live chain) — robust to transient detachment
        for (int64_t id : orderedLaneIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
                if (lane && lane->desc)
                    json_array_append_new(lanesJ, json_string(lane->desc->slug));
            }
        }
        json_object_set_new(rootJ, "straitLanes", lanesJ);
        // SUBGATE MERGE: the owned subgate panel list (the same shape; the
        // retired base's "subgatePanels" key, so its saves restore here).
        json_t* sgJ = json_array();
        for (int64_t id : orderedSubgateIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(m);
                if (panel)
                    json_array_append_new(sgJ,
                        json_string(StraitsSubgateIds::panelSlug(panel->level, panel->dec)));
            }
        }
        json_object_set_new(rootJ, "subgatePanels", sgJ);
        // QMIX_OCTAVE Stage 3: the owned qmix-oct panel list (the same shape;
        // the "subgatePanels" key's sibling).
        json_t* qoJ = json_array();
        for (int64_t id : orderedQmixOctIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* panel = dynamic_cast<StraitsQmixOctPanelModule*>(m);
                if (panel)
                    json_array_append_new(qoJ, json_string(StraitsQmixOctIds::panelSlug()));
            }
        }
        json_object_set_new(rootJ, "qmixOctPanels", qoJ);
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        MonsoonStraitsExpander::dataFromJson(rootJ);
        json_t* lanesJ = json_object_get(rootJ, "straitLanes");
        if (lanesJ) {
            size_t i; json_t* v;
            json_array_foreach(lanesJ, i, v) {
                const char* s = json_string_value(v);
                if (s) pendingLanes.push_back(s);
            }
        }
        // SUBGATE MERGE: the subgate panel slugs (spawned on the widget's first
        // step; legacy per-LEVEL slugs parse false and skip gracefully).
        json_t* sgJ = json_object_get(rootJ, "subgatePanels");
        if (sgJ) {
            size_t i; json_t* v;
            json_array_foreach(sgJ, i, v) {
                const char* s = json_string_value(v);
                if (s) pendingSubgates_.push_back(s);
            }
        }
        // QMIX_OCTAVE Stage 3: the qmix-oct panel slugs (spawned on the
        // widget's first step, after the subgate pendings — the dock order).
        json_t* qoJ = json_object_get(rootJ, "qmixOctPanels");
        if (qoJ) {
            size_t i; json_t* v;
            json_array_foreach(qoJ, i, v) {
                const char* s = json_string_value(v);
                if (s) pendingQmixOct_.push_back(s);
            }
        }
    }

    // RESNAP FAST PATH: Rack fires this after an expander is added/removed/changed on
    // either side of us. Chains the base-class epoch bump (the lookup authority).
    void onExpanderChange(const ExpanderChangeEvent& e) override {
        MonsoonStraitsExpander::onExpanderChange(e);
        topologyDirty.store(true, std::memory_order_relaxed);
    }
};

struct StraitsBaseWidget : ModuleWidget,
    dotModular::Compose<StraitsBaseWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {
    std::shared_ptr<rack::window::Svg> panelSvgDark, panelSvgLight;
    bool themeLight_ = false;
    int activeVoices_ = -1;
    bool voiceCountSynced_ = false;
    redDot::ConnectMark* connectMark = nullptr;
    int lastThemeLight = -1;
    bool lanesSpawned_ = false;   // false until auto-spawn/pending-spawn runs
    Vec lastBasePos_;             // detect base movement for one-shot re-snap
    double lastAdjacencyCheck_ = -1.0;   // periodic chain-poll cadence (system::getTime)
    redDot::StraitsSeamFiller* leftFiller = nullptr;
    redDot::StraitsSeamFiller* rightFiller = nullptr;

    StraitsBaseWidget(StraitsBaseModule* mod) {
        setModule(mod);
        const char* darkPath  = "res/panels/StraitsBase_panel_dark.svg";
        const char* lightPath = "res/panels/StraitsBase_panel_light.svg";
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance, darkPath));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance, lightPath));
        loadPanel(asset::plugin(pluginInstance, darkPath));

        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // ── Seam fillers (runtime draw-over for seamless abutment) ──
        float rulePx = 1.2f * 75.f / 25.4f;
        leftFiller = new redDot::StraitsSeamFiller();
        leftFiller->isLeft = true;
        leftFiller->box.pos = Vec(-2, 0);
        leftFiller->box.size.y = box.size.y;
        leftFiller->ruleHeightPx = rulePx;
        addChild(leftFiller);
        rightFiller = new redDot::StraitsSeamFiller();
        rightFiller->isLeft = false;
        rightFiller->box.pos = Vec(box.size.x - 2, 0);
        rightFiller->box.size.y = box.size.y;
        rightFiller->ruleHeightPx = rulePx;
        addChild(rightFiller);

        // ── IO bindings (COPIED from MonsoonStraitsExpanderWidget, unchanged) ──
        bindOutput<PJ301MPort>("output_polygate",     POLY_GATE_OUT);
        bindOutput<PJ301MPort>("output_polystepgate", POLY_STEP_GATE_OUT);
        bindOutput<PJ301MPort>("output_polyslegato",  POLY_STEP_LEGATO_GATE_OUT);
        bindOutput<PJ301MPort>("output_polycv",       POLY_CV_OUT);
        bindOutput<PJ301MPort>("output_polyaccent",   POLY_ACCENT_OUT);
        bindInput<PJ301MPort>("input_quantcv", StraitsIds::QUANT_CV_INPUT);

        // Voice-count knob (COPIED from MonsoonStraitsExpanderWidget)
        bindParam<redDot::Themed_Trim_Slot>("param_voicecount", StraitsIds::VOICE_COUNT_PARAM,
            std::function<void(redDot::Themed_Trim_Slot*)>([this](redDot::Themed_Trim_Slot* k){
                k->lightWhen = [this](){ return themeLight_; };
            }));

        // ── QMIX_OCTAVE Stage 2 (CC_PROMPT_QMIX_OCTAVE): the GLOBAL Qmix-octave knob ──
        // Store-backed (the de-param law — no Rack param; the bank lives in Monsoon's
        // editor.qmixOctave). The octave axis's cross-voice threshold: with the
        // follow-degree source switch at its default this knob is INERT (the octave
        // threshold IS the voice's degree qmix level — today's behaviour); flipping the
        // switch (the context menu) hands the octave axis to THIS knob. Default 0.5
        // (mid — the crossfade midpoint; inert until the switch flips). No mod jack
        // (adjudication 4: the spec asks a knob; modulation is Causeway and not in
        // scope). Caption drawn below, the qmix violet (it IS a qmix read).
        {
            auto resolveMon = [this]() -> Monsoon* { return redDot::lookupMonsoon(module); };
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                this, "param_qoct_g",
                resolveMon, 0.f, 1.f, dotModular::QmixOctave::kDefaultThreshold,
                "Q-MIX OCT (global octave threshold)",
                [](Monsoon& m) { return m.getQmixOctGlobal(); },
                [](Monsoon& m, float x) { m.setQmixOctGlobal(x); });
        }

        // ── SUBGATE MERGE: the 8 GLOBAL store knobs + their mod jacks ──────────
        // (the retired StraitsSubgateBaseWidget's binds — the Causeway mod coverage
        // law: each knob ships with its jack, born together). BIPOLAR SCOPE (the
        // CC_PROMPT_STEP_ADVANCE_FREEZE_AND_BIPOLAR update): the ADVANCE columns are
        // ALWAYS bipolar — single-use (step-advance only; no clock/phase meaning to
        // protect): [-1,+1] centered at 0 (hold; + = forward advance prob, -
        // = backward). REST/LEGATO/ACCENT stay [0,1].
        {
            auto resolveMon = [this]() -> Monsoon* { return redDot::lookupMonsoon(module); };
            for (int l = 0; l < SKns::LEVELS; ++l)
                for (int d = 0; d < SKns::DECS; ++d) {
                    const bool isAdv = (d == SKns::ADVANCE);
                    const std::string cap = std::string(SKns::LEVEL_CAPTIONS[l]) + " " + SKns::DEC_CAPTIONS[d];
                    redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                        this, "param_sbg_" + std::to_string(l) + "_" + std::to_string(d),
                        resolveMon, isAdv ? -1.f : 0.f, isAdv ? +1.f : 1.f,
                        isAdv ? 0.f : SKns::kDefaultThreshold,
                        "Subgate " + cap + (isAdv ? " (global, bipolar)" : " (global)"),
                        [l, d](Monsoon& m) { return m.getSubgateGlobal(l, d); },
                        [l, d](Monsoon& m, float x) { m.setSubgateGlobal(l, d, x); });
                    bindInput<PJ301MPort>("mod_sbg_" + std::to_string(l) + "_" + std::to_string(d),
                                          StraitsIds::SG_MOD_0 + SKns::lvlDec(l, d));
                }
        }

        if (auto* s = findNamed("light_connect")) {
            connectMark = redDot::makeConnectMark(module, centerOf(s), mm2px(8.f));
            addChild(connectMark);
        }

        // ── SUBGATE MERGE lettering (the Cantonment idiom; coordinates match
        // gen_straits_base.py's merged layout: W=81.28, MARGIN_L=17, COL_PITCH
        // 14.82, knob rows 30/48, mod rows 63/77, voice 91, IO 111.1). The
        // "MOD" label moves to the GUTTER (the centre band now carries the
        // voice knob); "VOICES" labels it from below.
        {
            constexpr float Wmm = 81.28f, MARGIN_L = 17.0f, COL_PITCH = 59.28f / 4.f;
            auto ink = [this]() { return themeLight_ ? nvgRGB(0x30, 0x34, 0x3a) : nvgRGB(0xc8, 0xcd, 0xd4); };
            redDot::addSubgateCaption(this, "SUBGATE", Wmm * 0.5f, 16.5f, 9.f, ink);
            for (int d = 0; d < SKns::DECS; ++d)
                redDot::addSubgateCaption(this, SKns::DEC_CAPTIONS[d], MARGIN_L + COL_PITCH * (d + 0.5f), 21.0f, 6.f, ink);
            for (int l = 0; l < SKns::LEVELS; ++l)
                redDot::addSubgateCaption(this, SKns::LEVEL_CAPTIONS[l], 8.8f, 30.f + 18.f * l, 7.f,
                                  [l]() { return redDot::subgateTint(l); });
            redDot::addSubgateCaption(this, "MOD", 8.8f, 70.f, 6.f, ink);
            redDot::addSubgateCaption(this, "VOICES", Wmm * 0.5f, 101.f, 6.f, ink);
            // QMIX_OCTAVE Stage 2: the global knob's caption (the qmix violet — it IS a
            // qmix read), under the knob, the VOICES caption's row.
            constexpr float QOCT_X_MM = 17.0f + (59.28f / 4.f) * 0.5f;   // gen_straits_base.py QOCT_X
            redDot::addSubgateCaption(this, "Q-MIX OCT (global)", QOCT_X_MM, 101.f, 5.5f,
                              []() { return nvgRGB(0x80, 0x60, 0xc0); });
        }
    }

    Monsoon* mon() { return module ? redDot::lookupMonsoon(module) : nullptr; }

    // ── Context menu: lane presence checkboxes ───────────────────────────────
    // Lanes are UNIQUE (at most one each). Checkboxes toggle presence.
    // VARIATION/LEGATO shown but disabled (no engine params yet).
    bool hasLane(const std::string& slug) {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return false;
        for (int64_t id : baseMod->orderedLaneIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
                if (lane && lane->desc && lane->desc->slug == slug) return true;
            }
        }
        return false;
    }
    void removeLane(const std::string& slug) {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return;
        for (size_t i = 0; i < baseMod->orderedLaneIds_.size(); ++i) {
            int64_t id = baseMod->orderedLaneIds_[i];
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
                if (lane && lane->desc && lane->desc->slug == slug) {
                    ModuleWidget* lw = APP->scene->rack->getModule(id);
                    if (lw) APP->scene->rack->removeModule(lw);
                    APP->engine->removeModule(m);
                    baseMod->orderedLaneIds_.erase(baseMod->orderedLaneIds_.begin() + i);
                    resnapRun();   // close the gap — reposition the remaining run
                    return;
                }
            }
        }
    }
    void toggleLane(const std::string& slug) {
        if (hasLane(slug)) removeLane(slug);
        else spawnLane(slug);
    }
    void appendContextMenu(Menu* menu) override {
        ModuleWidget::appendContextMenu(menu);
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Lanes"));
        menu->addChild(createCheckMenuItem("REST", "",
            [this]() { return hasLane("StraitsLaneREST"); },
            [this]() { toggleLane("StraitsLaneREST"); }));
        menu->addChild(createCheckMenuItem("ACCENT", "",
            [this]() { return hasLane("StraitsLaneACCENT"); },
            [this]() { toggleLane("StraitsLaneACCENT"); }));
        menu->addChild(createCheckMenuItem("Q-MIX", "",
            [this]() { return hasLane("StraitsLaneQMIX"); },
            [this]() { toggleLane("StraitsLaneQMIX"); }));
        menu->addChild(createCheckMenuItem("VARIATION", "",
            [this]() { return hasLane("StraitsLaneVARIATION"); },
            [this]() { toggleLane("StraitsLaneVARIATION"); }));
        menu->addChild(createCheckMenuItem("LEGATO", "",
            [this]() { return hasLane("StraitsLaneLEGATO"); },
            [this]() { toggleLane("StraitsLaneLEGATO"); }));

        // ── SUBGATE MERGE: the source switches + the per-voice panels + clear ──
        // (the retired StraitsSubgateBaseWidget's menu, verbatim.)
        Monsoon* mm = mon();
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Subgate source (when no own subpanel)"));
        if (mm) {
            // The per-decision SWITCH (the spec's set-and-forget routing choice):
            // tier 2a global vs tier 2b follow-main. Default FOLLOW MAIN (the
            // least-surprising default — the subgate inherits the main lane until
            // the user opts to a global subgate value or attaches a subpanel).
            // Attached always wins (tier 1) — no switch needed.
            for (int l = 0; l < SKns::LEVELS; ++l) {
                menu->addChild(createMenuLabel(SKns::LEVEL_CAPTIONS[l]));
                for (int d = 0; d < SKns::DECS; ++d) {
                    const std::string cap = std::string(SKns::DEC_CAPTIONS[d]);
                    menu->addChild(createCheckMenuItem(cap + " — follow main", "",
                        [this, l, d]() { Monsoon* m2 = mon(); return m2 ? m2->isSubgateFollowMain(l, d) : true; },
                        [this, l, d]() { if (auto* m2 = mon()) m2->setSubgateFollowMain(l, d, true); }));
                    menu->addChild(createCheckMenuItem(cap + " — global knob", "",
                        [this, l, d]() { Monsoon* m2 = mon(); return m2 ? !m2->isSubgateFollowMain(l, d) : false; },
                        [this, l, d]() { if (auto* m2 = mon()) m2->setSubgateFollowMain(l, d, false); }));
                }
            }
        } else {
            menu->addChild(createMenuLabel("(no Monsoon attached)"));
        }

        // ── QMIX_OCTAVE Stage 2 (CC_PROMPT_QMIX_OCTAVE): the octave axis's source
        // switch (the subgate per-decision switch idiom — the routing choice is a menu
        // check item, not a panel control). Rodney's option list, verbatim mapping:
        // "follow main qmix poly voice subpanel for both pitch and octave" = FOLLOW
        // DEGREE (default — the octave threshold IS the voice's degree qmix level, so
        // the two decisions are the same comparison: today's behaviour, bit-identical);
        // "global knob on straits for octave" = the GLOBAL tier (the Q-MIX OCT knob on
        // this panel). "own sub panel" is tier 1 — the Stage 3 subpanel, which wins
        // outright when attached (no switch needed).
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Q-MIX OCT source (when no own subpanel)"));
        if (mm) {
            menu->addChild(createCheckMenuItem("follow degree q-mix", "",
                [this]() { Monsoon* m2 = mon(); return m2 ? m2->isQmixOctFollowDegree() : true; },
                [this]() { if (auto* m2 = mon()) m2->setQmixOctFollowDegree(true); }));
            menu->addChild(createCheckMenuItem("global knob (Q-MIX OCT)", "",
                [this]() { Monsoon* m2 = mon(); return m2 ? !m2->isQmixOctFollowDegree() : false; },
                [this]() { if (auto* m2 = mon()) m2->setQmixOctFollowDegree(false); }));
        } else {
            menu->addChild(createMenuLabel("(no Monsoon attached)"));
        }
        menu->addChild(new MenuSeparator);
        menu->addChild(createMenuLabel("Subgate per-voice panels"));
        for (int l = 0; l < SKns::LEVELS; ++l) {
            menu->addChild(createMenuLabel(SKns::LEVEL_CAPTIONS[l]));
            for (int d = 0; d < SKns::DECS; ++d) {
                menu->addChild(createCheckMenuItem(
                    std::string("   ") + SKns::DEC_CAPTIONS[d] + " panel", "",
                    [this, l, d]() { return hasSubgatePanel(l, d); },
                    [this, l, d]() { toggleSubgatePanel(l, d); }));
            }
        }
        // QMIX_OCTAVE Stage 3 (CC_PROMPT_QMIX_OCTAVE): the per-voice tier for
        // the octave axis — "an optional per voice subpanel, qmix octave"
        // (Rodney). Check item = spawn/remove (the subgate panels' toggle
        // idiom); ONE panel of 16 knobs, docked after the subgate panels.
        menu->addChild(createCheckMenuItem("Q-MIX OCTAVE per-voice panel", "",
            [this]() { return hasQmixOctPanel(); },
            [this]() { toggleQmixOctPanel(); }));
        menu->addChild(new MenuSeparator);
        // The menu's un-claim path (the touch-is-claim law's complement). QMIX_OCTAVE
        // Stage 3: ALL per-voice claims on this base's family — the subgate cells AND
        // the qmix-octave cells (the item's semantic is "clear per-voice overrides",
        // not "clear subgate overrides").
        menu->addChild(createMenuItem("Clear per-voice overrides", "",
            [this]() { if (auto* m2 = mon()) { m2->clearSubgateOwnAll(); m2->clearQmixOctOwnAll(); } }));
    }

    // ── Spawn a lane expander module and dock it right ───────────────────────
    void spawnLane(const std::string& slug) {
        if (!module) return;
        // Find the Model for this slug
        Model* model = nullptr;
        if (slug == "StraitsLaneQMIX") model = modelStraitsLaneQMIX;
        else if (slug == "StraitsLaneREST") model = modelStraitsLaneREST;
        else if (slug == "StraitsLaneACCENT") model = modelStraitsLaneACCENT;
        else if (slug == "StraitsLaneVARIATION") model = modelStraitsLaneVARIATION;
        else if (slug == "StraitsLaneLEGATO") model = modelStraitsLaneLEGATO;
        if (!model) return;

        // Create the module
        engine::Module* laneMod = model->createModule();
        APP->engine->addModule(laneMod);

        // Record the lane's module ID for force-follow (walk by ID, not live chain)
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module))
            baseMod->orderedLaneIds_.push_back(laneMod->id);

        // Create the widget
        ModuleWidget* laneW = model->createModuleWidget(laneMod);

        // Position: right of the rightmost owned lane (or base if none)
        float rightX = box.getTopRight().x;
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module)) {
            for (int64_t id : baseMod->orderedLaneIds_) {
                if (id == laneMod->id) continue;  // skip self (just added)
                ModuleWidget* lw = APP->scene->rack->getModule(id);
                if (lw) rightX = std::max(rightX, lw->box.getTopRight().x);
            }
        }
        laneW->box.pos = Vec(rightX, box.pos.y);

        // Add to rack
        APP->scene->rack->addModule(laneW);
    }

    // ── SUBGATE MERGE: the subgate-panel wheel (the retired StraitsSubgateBase's,
    // family-parameterised to the merged base — the StraitsLane law) ────────────
    static Model* subgatePanelModel(int level, int dec) {
        switch (SKns::lvlDec(level, dec)) {
            case SKns::lvlDec(SKns::RATCHET, SKns::REST): return modelStraitsSubgatePanelRatchetRest;
            case SKns::lvlDec(SKns::RATCHET, SKns::LEGATO): return modelStraitsSubgatePanelRatchetLegato;
            case SKns::lvlDec(SKns::RATCHET, SKns::ADVANCE): return modelStraitsSubgatePanelRatchetAdvance;
            case SKns::lvlDec(SKns::RATCHET, SKns::ACCENT): return modelStraitsSubgatePanelRatchetAccent;
            case SKns::lvlDec(SKns::GHOST, SKns::REST): return modelStraitsSubgatePanelGhostRest;
            case SKns::lvlDec(SKns::GHOST, SKns::LEGATO): return modelStraitsSubgatePanelGhostLegato;
            case SKns::lvlDec(SKns::GHOST, SKns::ADVANCE): return modelStraitsSubgatePanelGhostAdvance;
            case SKns::lvlDec(SKns::GHOST, SKns::ACCENT): return modelStraitsSubgatePanelGhostAccent;
        }
        return nullptr;
    }
    static bool sameSubgatePanel(StraitsSubgatePanelModule* p, int level, int dec) {
        return p && p->level == level && p->dec == dec;
    }
    bool hasSubgatePanel(int level, int dec) {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return false;
        for (int64_t id : baseMod->orderedSubgateIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(m);
                if (sameSubgatePanel(panel, level, dec)) return true;
            }
        }
        return false;
    }
    void spawnSubgatePanel(int level, int dec) {
        if (!module) return;
        Model* model = subgatePanelModel(level, dec);
        if (!model) return;
        // spawnLane's verbatim order: engine module FIRST, ID pushed, widget
        // created, box.pos set BEFORE the rack addModule → addModule preserves
        // pos + runs updateExpanders → LINKED FROM BIRTH.
        engine::Module* panelMod = model->createModule();
        APP->engine->addModule(panelMod);
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module))
            baseMod->orderedSubgateIds_.push_back(panelMod->id);
        ModuleWidget* panelW = model->createModuleWidget(panelMod);
        // Position: the END of the whole run — right of the rightmost owned lane
        // OR panel (the dock order: lanes first, then subgate panels; a later
        // resnapRun restores lanes → subgate → qmix-oct order, so targeting the
        // run's end keeps the spawned panel inside the contiguous run).
        float rightX = box.getTopRight().x;
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module)) {
            for (int64_t id : baseMod->orderedLaneIds_) {
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
            for (int64_t id : baseMod->orderedSubgateIds_) {
                if (id == panelMod->id) continue;   // skip self (just added)
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
            for (int64_t id : baseMod->orderedQmixOctIds_) {
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
        }
        panelW->box.pos = Vec(rightX, box.pos.y);
        APP->scene->rack->addModule(panelW);
    }
    void removeSubgatePanel(int level, int dec) {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return;
        for (size_t i = 0; i < baseMod->orderedSubgateIds_.size(); ++i) {
            int64_t id = baseMod->orderedSubgateIds_[i];
            rack::Module* m = APP->engine->getModule(id);
            if (m) {
                auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(m);
                if (sameSubgatePanel(panel, level, dec)) {
                    ModuleWidget* pw = APP->scene->rack->getModule(id);
                    if (pw) APP->scene->rack->removeModule(pw);
                    APP->engine->removeModule(m);
                    baseMod->orderedSubgateIds_.erase(baseMod->orderedSubgateIds_.begin() + i);
                    resnapRun();   // close the gap
                    return;
                }
            }
        }
    }
    void toggleSubgatePanel(int level, int dec) {
        if (hasSubgatePanel(level, dec)) removeSubgatePanel(level, dec);
        else spawnSubgatePanel(level, dec);
    }

    // ── QMIX_OCTAVE Stage 3 (CC_PROMPT_QMIX_OCTAVE): the qmix-oct panel's
    // wheel — the subgate wheel's shape verbatim for ONE panel type. Dock
    // order: lanes → subgate panels → THIS (the run's last tier): its spawn
    // positions right of EVERYTHING (lanes + subgate panels + prior qmix-oct
    // panels), the resnap + chain checks walk its list after the subgate list.
    bool hasQmixOctPanel() {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return false;
        for (int64_t id : baseMod->orderedQmixOctIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (m && dynamic_cast<StraitsQmixOctPanelModule*>(m)) return true;
        }
        return false;
    }
    void spawnQmixOctPanel() {
        if (!module) return;
        // spawnLane's verbatim order: engine module FIRST, ID pushed, widget
        // created, box.pos set BEFORE the rack addModule → addModule preserves
        // pos + runs updateExpanders → LINKED FROM BIRTH.
        engine::Module* panelMod = modelStraitsQmixOctPanel->createModule();
        APP->engine->addModule(panelMod);
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module))
            baseMod->orderedQmixOctIds_.push_back(panelMod->id);
        ModuleWidget* panelW = modelStraitsQmixOctPanel->createModuleWidget(panelMod);
        // Position: the END of the whole run — right of the rightmost owned
        // lane OR subgate panel OR qmix-oct panel (the dock order law).
        float rightX = box.getTopRight().x;
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module)) {
            for (int64_t id : baseMod->orderedLaneIds_) {
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
            for (int64_t id : baseMod->orderedSubgateIds_) {
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
            for (int64_t id : baseMod->orderedQmixOctIds_) {
                if (id == panelMod->id) continue;   // skip self (just added)
                ModuleWidget* w = APP->scene->rack->getModule(id);
                if (w) rightX = std::max(rightX, w->box.getTopRight().x);
            }
        }
        panelW->box.pos = Vec(rightX, box.pos.y);
        APP->scene->rack->addModule(panelW);
    }
    void removeQmixOctPanel() {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return;
        for (size_t i = 0; i < baseMod->orderedQmixOctIds_.size(); ++i) {
            int64_t id = baseMod->orderedQmixOctIds_[i];
            rack::Module* m = APP->engine->getModule(id);
            if (m && dynamic_cast<StraitsQmixOctPanelModule*>(m)) {
                ModuleWidget* pw = APP->scene->rack->getModule(id);
                if (pw) APP->scene->rack->removeModule(pw);
                APP->engine->removeModule(m);
                baseMod->orderedQmixOctIds_.erase(baseMod->orderedQmixOctIds_.begin() + i);
                resnapRun();   // close the gap
                return;
            }
        }
    }
    void toggleQmixOctPanel() {
        if (hasQmixOctPanel()) removeQmixOctPanel();
        else spawnQmixOctPanel();
    }

    void step() override {
        // ── step() logic COPIED from MonsoonStraitsExpanderWidget, plus lane sync ──
        if (module) {
            Monsoon* mm = redDot::lookupMonsoon(module);
            themeLight_ = (mm && mm->lightTheme);
            // ── Seam filler: toggle based on neighbour detection ──
            NVGcolor bg = themeLight_ ? nvgRGB(0xdc, 0xdc, 0xdc) : nvgRGB(0x14, 0x17, 0x1b);
            if (leftFiller)  { leftFiller->active = isStraitsRPanel(module->leftExpander.module);  leftFiller->bgColour = bg; }
            if (rightFiller) { rightFiller->active = isStraitsRPanel(module->rightExpander.module); rightFiller->bgColour = bg; }
            if (mm) {
                if (!voiceCountSynced_) {
                    float knob = (float)(mm->engine.numPolyVoices + 1);
                    module->params[StraitsIds::VOICE_COUNT_PARAM].setValue(knob);
                    voiceCountSynced_ = true;
                }
                int want = (int)module->params[StraitsIds::VOICE_COUNT_PARAM].getValue() - 1;
                if (want < 0) want = 0; else if (want > 15) want = 15;
                mm->engine.numPolyVoices = want;
                activeVoices_ = want;
            } else {
                activeVoices_ = -1;
                voiceCountSynced_ = false;
            }

            // ── Lane expander param sync ────────────────────────────────────────
            // Walk the right-neighbour chain and sync each lane expander's params
            // into the base's params. The engine reads from the base (as
            // cachedPolyVoiceExpander), so lane knob edits reach the engine here.
            rack::Module* right = module->rightExpander.module;
            while (right) {
                auto* lane = dynamic_cast<StraitsLaneExpander*>(right);
                if (!lane || !lane->desc) break;
                // RIGHT-SIZE remap (CC_PROMPT_LANE_EXPANDER_RIGHTSIZE): READ the
                // lane's LOCAL ids, WRITE the base's MonsoonIds slots — the engine's
                // read target is the base (unchanged), so the values arrive
                // bit-identically; only the lane-side addressing moved.
                module->params[lane->desc->baseMonoParamId].setValue(
                    right->params[StraitsLaneIds::MONO_MIRROR_PARAM].getValue());
                for (int i = 0; i < StraitsIds::POLY_VOICES; i++) {
                    module->params[lane->desc->basePolyParamIdBase + i].setValue(
                        right->params[StraitsLaneIds::POLY_PARAM_1 + i].getValue());
                }
                right = right->rightExpander.module;
            }

            // ── Adopt restored lanes + auto-spawn QMIX ───────────────────────────
            // Rack restores lane expanders natively (registered + hidden). The base
            // adopts them by walking the rightExpander chain and recording their IDs.
            // If no lanes are found (first creation), auto-spawn QMIX (default-attached).
            if (!lanesSpawned_) {
                auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
                if (baseMod) {
                    // Adopt lanes restored by Rack (walk rightExpander chain)
                    rack::Module* right = module->rightExpander.module;
                    while (right) {
                        auto* lane = dynamic_cast<StraitsLaneExpander*>(right);
                        if (!lane || !lane->desc) break;
                        baseMod->orderedLaneIds_.push_back(right->id);
                        right = right->rightExpander.module;
                    }
                    // Auto-spawn QMIX if no lanes attached (first creation, no save)
                    if (baseMod->orderedLaneIds_.empty())
                        spawnLane("StraitsLaneQMIX");
                    // SUBGATE MERGE: adopt the subgate panels (the run continues
                    // right of the lanes — the SAME walk cursor), then spawn any
                    // pending restore slugs (legacy per-LEVEL slugs parse false
                    // and skip). No auto-spawn: the per-voice tier is OPT-IN.
                    while (right) {
                        auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(right);
                        if (!panel) break;
                        baseMod->orderedSubgateIds_.push_back(right->id);
                        right = right->rightExpander.module;
                    }
                    for (const std::string& slug : baseMod->pendingSubgates_) {
                        int l, d;
                        if (!StraitsSubgateIds::parsePanelSlug(slug, l, d)) continue;
                        if (!hasSubgatePanel(l, d)) spawnSubgatePanel(l, d);
                    }
                    baseMod->pendingSubgates_.clear();
                    // QMIX_OCTAVE Stage 3: adopt the qmix-oct panel(s) — the
                    // cursor CONTINUES from where the subgate walk stopped (the
                    // dock order: lanes → subgate panels → qmix-oct panel),
                    // then spawn any pending restore slugs.
                    while (right) {
                        auto* qoPanel = dynamic_cast<StraitsQmixOctPanelModule*>(right);
                        if (!qoPanel) break;
                        baseMod->orderedQmixOctIds_.push_back(right->id);
                        right = right->rightExpander.module;
                    }
                    for (const std::string& slug : baseMod->pendingQmixOct_) {
                        if (!StraitsQmixOctIds::parsePanelSlug(slug)) continue;
                        if (!hasQmixOctPanel()) spawnQmixOctPanel();
                    }
                    baseMod->pendingQmixOct_.clear();
                }
                lanesSpawned_ = true;
            }

            // ── Resnap triggers (CC_PROMPT_STRAITS_RESNAP_HARDENING) ──────────────
            // FAST PATH — event-driven (~1 frame): the base's onExpanderChange sets
            // topologyDirty on ANY adjacency change around the base (head-adjacent
            // insertions/removals/moves), and the LANES' hooks flag their own
            // left-link violations (mid-chain insertions the base cannot see).
            // Consumed here, UI-side, where orderedLaneIds_ lives: run the EXACT
            // chainIntact() and set the existing needsResnap on a real break.
            // BACKSTOP — a 0.1s poll (Rodney's ruling): heals anything the events
            // might miss within ~100ms; ten ≤5-pointer walks per second — negligible.
            // BOTH defer while ANY drag is in progress (getDraggedWidget covers
            // module drags — the only position changes; knob drags set it too,
            // harmlessly): mid-drag topology flips stay flagged, consumption lands
            // the frame after release — never fight the drag. Both skip until
            // lanesSpawned_ (never race Rack's restore placement / first-frame
            // adoption). They only SET the existing flag; the one-shot block below
            // consumes it.
            if (lanesSpawned_) {
                auto* trigBase = dynamic_cast<StraitsBaseModule*>(module);
                if (trigBase) {
                    const bool eventDirty = trigBase->topologyDirty.load(std::memory_order_relaxed);
                    const double now = system::getTime();
                    const bool pollDue = lastAdjacencyCheck_ < 0.0 || now - lastAdjacencyCheck_ >= 0.1;
                    if ((eventDirty || pollDue) && !APP->event->getDraggedWidget()) {
                        if (eventDirty) trigBase->topologyDirty.store(false, std::memory_order_relaxed);
                        if (pollDue) lastAdjacencyCheck_ = now;
                        // The exact chain check (BOTH runs) + the panels' own
                        // left-link flags (mid-chain insertions the base cannot see).
                        bool broken = !chainIntact(trigBase);
                        if (!broken) {
                            for (int64_t pid : trigBase->orderedSubgateIds_) {
                                rack::Module* pm = APP->engine->getModule(pid);
                                if (pm) {
                                    auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(pm);
                                    if (panel && panel->needsResnap.load(std::memory_order_relaxed)) { broken = true; break; }
                                }
                            }
                        }
                        if (!broken) {
                            for (int64_t pid : trigBase->orderedQmixOctIds_) {
                                rack::Module* pm = APP->engine->getModule(pid);
                                if (pm) {
                                    auto* panel = dynamic_cast<StraitsQmixOctPanelModule*>(pm);
                                    if (panel && panel->needsResnap.load(std::memory_order_relaxed)) { broken = true; break; }
                                }
                            }
                        }
                        if (broken)
                            trigBase->needsResnap = true;
                    }
                }
            }

            // ── One-shot re-snap: fires ONLY when a needsResnap flag is set
            // by onDragEnd (base's own or a lane's). NOT per-frame — zero
            // box.pos writes in step() during drags → no flicker, no fighting.
            {
                auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
                bool needSnap = baseMod && baseMod->needsResnap;
                // Also check each owned lane's needsResnap flag
                if (baseMod && !needSnap) {
                    for (int64_t laneId : baseMod->orderedLaneIds_) {
                        rack::Module* m = APP->engine->getModule(laneId);
                        if (m) {
                            auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
                            if (lane && lane->needsResnap) { needSnap = true; break; }
                        }
                    }
                }
                // Drag guard (the fast path's safety): topology events fire MID-DRAG
                // too — a module dragged through the chain flips expanders
                // continuously — so defer consumption to the frame after release;
                // consuming here would fight the user's drag.
                if (needSnap && !APP->event->getDraggedWidget()) {
                    if (baseMod) baseMod->needsResnap = false;
                    // Clear lane + subgate-panel flags
                    for (int64_t laneId : baseMod->orderedLaneIds_) {
                        rack::Module* m = APP->engine->getModule(laneId);
                        if (m) {
                            auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
                            if (lane) lane->needsResnap = false;
                        }
                    }
                    for (int64_t pid : baseMod->orderedSubgateIds_) {
                        rack::Module* pm = APP->engine->getModule(pid);
                        if (pm) {
                            auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(pm);
                            if (panel) panel->needsResnap.store(false, std::memory_order_relaxed);
                        }
                    }
                    for (int64_t pid : baseMod->orderedQmixOctIds_) {
                        rack::Module* pm = APP->engine->getModule(pid);
                        if (pm) {
                            auto* panel = dynamic_cast<StraitsQmixOctPanelModule*>(pm);
                            if (panel) panel->needsResnap.store(false, std::memory_order_relaxed);
                        }
                    }
                    resnapRun();
                }
            }
        }
        ModuleWidget::step();
        kitStep();
        if (!module) return;
        Monsoon* m = redDot::lookupMonsoon(module);
        int wantLight = (m && m->lightTheme) ? 1 : 0;
        if (wantLight != lastThemeLight) {
            lastThemeLight = wantLight;
            for (Widget* child : children) {
                if (auto* sp = dynamic_cast<app::SvgPanel*>(child)) {
                    sp->setBackground(wantLight ? panelSvgLight : panelSvgDark);
                    break;
                }
            }
        }
    }

    // ── Re-snap helper: the ONE run — lanes then subgate panels ────────────────
    // Uses setModulePosForce (Rack's placement-with-shoving) instead of raw
    // box.pos — pushes other modules aside, no overlap. SUBGATE MERGE: lanes in
    // arcLane order, THEN the subgate panels in level-major/decision-major order
    // (RATCHET REST/LEGATO/ADVANCE/ACCENT, then GHOST), positioned sequentially
    // from the base's right edge — the dock order: base → lanes → panels.
    void resnapRun() {
        auto* baseMod = dynamic_cast<StraitsBaseModule*>(module);
        if (!baseMod) return;
        std::sort(baseMod->orderedLaneIds_.begin(), baseMod->orderedLaneIds_.end(),
            [&](int64_t a, int64_t b) {
                auto* ma = dynamic_cast<StraitsLaneExpander*>(APP->engine->getModule(a));
                auto* mb = dynamic_cast<StraitsLaneExpander*>(APP->engine->getModule(b));
                int oa = (ma && ma->desc) ? ma->desc->arcLane : 99;
                int ob = (mb && mb->desc) ? mb->desc->arcLane : 99;
                return oa < ob;
            });
        std::sort(baseMod->orderedSubgateIds_.begin(), baseMod->orderedSubgateIds_.end(),
            [&](int64_t a, int64_t b) {
                auto* ma = dynamic_cast<StraitsSubgatePanelModule*>(APP->engine->getModule(a));
                auto* mb = dynamic_cast<StraitsSubgatePanelModule*>(APP->engine->getModule(b));
                int oa = ma ? SKns::lvlDec(ma->level, ma->dec) : SKns::kLvlDecSortsLast;
                int ob = mb ? SKns::lvlDec(mb->level, mb->dec) : SKns::kLvlDecSortsLast;
                return oa < ob;
            });
        float expectedX = box.getTopRight().x;
        for (int64_t laneId : baseMod->orderedLaneIds_) {
            ModuleWidget* lw = APP->scene->rack->getModule(laneId);
            if (!lw) continue;
            // Use Rack's placement API (shoves neighbours, no overlap)
            APP->scene->rack->setModulePosForce(lw, Vec(expectedX, box.pos.y));
            expectedX = lw->box.getTopRight().x;
        }
        for (int64_t panelId : baseMod->orderedSubgateIds_) {
            ModuleWidget* pw = APP->scene->rack->getModule(panelId);
            if (!pw) continue;
            APP->scene->rack->setModulePosForce(pw, Vec(expectedX, box.pos.y));
            expectedX = pw->box.getTopRight().x;
        }
        // QMIX_OCTAVE Stage 3: the qmix-oct panels dock AFTER the subgate
        // panels (the dock order: base → lanes → subgate panels → qmix-oct).
        for (int64_t panelId : baseMod->orderedQmixOctIds_) {
            ModuleWidget* pw = APP->scene->rack->getModule(panelId);
            if (!pw) continue;
            APP->scene->rack->setModulePosForce(pw, Vec(expectedX, box.pos.y));
            expectedX = pw->box.getTopRight().x;
        }
    }

    // ── Periodic-poll predicate: is the lane chain intact? ────────────────────
    // Exact + ownership-aware: the lanes come from OUR orderedLaneIds_ and the
    // links are checked by POINTER identity (leftExpander.module), so a foreign
    // Straits chain parked adjacent to ours can never confuse it. One pass checks
    // contiguity (a gap or an inserted module breaks a left-link) AND canonical
    // order (the same comparator as resnapLanes). Dead IDs (deleted modules) are
    // skipped, matching the flag-poll loop in step().
    bool chainIntact(StraitsBaseModule* baseMod) {
        std::vector<StraitsLaneExpander*> lanes;
        lanes.reserve(baseMod->orderedLaneIds_.size());
        for (int64_t id : baseMod->orderedLaneIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (!m) continue;
            auto* lane = dynamic_cast<StraitsLaneExpander*>(m);
            if (lane) lanes.push_back(lane);
        }
        std::vector<StraitsSubgatePanelModule*> panels;
        panels.reserve(baseMod->orderedSubgateIds_.size());
        for (int64_t id : baseMod->orderedSubgateIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (!m) continue;
            auto* panel = dynamic_cast<StraitsSubgatePanelModule*>(m);
            if (panel) panels.push_back(panel);
        }
        // QMIX_OCTAVE Stage 3: the qmix-oct panels walk after the subgate
        // panels (the dock order — the chain's contiguity check must cover
        // the whole run).
        std::vector<StraitsQmixOctPanelModule*> qoPanels;
        qoPanels.reserve(baseMod->orderedQmixOctIds_.size());
        for (int64_t id : baseMod->orderedQmixOctIds_) {
            rack::Module* m = APP->engine->getModule(id);
            if (!m) continue;
            auto* panel = dynamic_cast<StraitsQmixOctPanelModule*>(m);
            if (panel) qoPanels.push_back(panel);
        }
        if (lanes.empty() && panels.empty() && qoPanels.empty()) return true;
        std::sort(lanes.begin(), lanes.end(),
            [](const StraitsLaneExpander* a, const StraitsLaneExpander* b) {
                int oa = (a->desc) ? a->desc->arcLane : 99;
                int ob = (b->desc) ? b->desc->arcLane : 99;
                return oa < ob;
            });
        std::sort(panels.begin(), panels.end(),
            [](const StraitsSubgatePanelModule* a, const StraitsSubgatePanelModule* b) {
                return SKns::lvlDec(a->level, a->dec) < SKns::lvlDec(b->level, b->dec);
            });
        rack::Module* prev = module;   // lane[0]'s left neighbour must be the base (us)
        for (StraitsLaneExpander* lane : lanes) {
            if (lane->leftExpander.module != prev) return false;
            prev = lane;
        }
        for (StraitsSubgatePanelModule* panel : panels) {
            if (panel->leftExpander.module != prev) return false;
            prev = panel;
        }
        for (StraitsQmixOctPanelModule* panel : qoPanels) {
            if (panel->leftExpander.module != prev) return false;
            prev = panel;
        }
        return true;
    }

    // ── onDragEnd: set the resnap flag (fires once on drag completion) ──────────
    void onDragEnd(const event::DragEnd& e) override {
        ModuleWidget::onDragEnd(e);
        if (auto* baseMod = dynamic_cast<StraitsBaseModule*>(module))
            baseMod->needsResnap = true;
    }
};

Model* modelStraitsBase =
    createModel<StraitsBaseModule, StraitsBaseWidget>("StraitsBase");
