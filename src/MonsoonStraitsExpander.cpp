#include <rack.hpp>
#include <vector>
#include <tuple>
#include <cmath>
#include "Monsoon.hpp"
#include "MonsoonStraitsExpander.hpp"
#include "ui/ModuleLookup.hpp"   // THE module-lookup authority: lookupMonsoon — memoized, event-driven (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "ui/SvgPanelKit.hpp"
#include "ui/ConnectMark.hpp"
#include "ui/ModArcOverlay.hpp"
#include "ui/Controls.hpp"

using namespace rack;
using namespace MonsoonIds;
using namespace StraitsIds;

// Straits — base poly expander widget. Simplified from the old East widget:
// the per-voice REST + ACCENT probability knobs and three 16ch poly-cable output
// jacks. CV-mod inputs live on Causeway; per-voice out jacks on Changi. The
// per-voice REST and ACCENT knobs carry mod-arc overlays showing the effective
// (CV-modulated, via Causeway) value vs the set value — restored from the old East.
struct MonsoonStraitsExpanderWidget : ModuleWidget,
    dotModular::Compose<MonsoonStraitsExpanderWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {
    std::shared_ptr<rack::window::Svg> panelSvgDark, panelSvgLight;
    // Cached once per frame in step(); the 32 knobs' lightWhen read THIS, not a
    // per-frame host lookup each (the memoized lookupMonsoon makes even that cheap —
    // one walk per topology generation — but one cached bool per frame stays simplest).
    bool themeLight_ = false;
    // Also cached per frame: how many poly voices Monsoon has active (numPolyVoices,
    // 0..15 meaning 1..16). -1 = no Monsoon connected. The poly knobs' dimWhen reads
    // THIS, not a chain-walk each. Dimming a voice's knob when it's above the active
    // count makes the panel self-documenting: lit knobs = live voices. Only dims when
    // CONNECTED (poly mode is gated on Straits being present, so disconnected = show all).
    int activeVoices_ = -1;
    // Latches once per Monsoon connection: on first frame after attach we ADOPT Monsoon's
    // count into our knob (so we don't clobber a saved/menu value with the param default),
    // then the knob drives numPolyVoices. Cleared on disconnect so a re-attach re-syncs.
    bool voiceCountSynced_ = false;
    redDot::ConnectMark* connectMark = nullptr;
    int lastThemeLight = -1;

    // Per-voice mod-arc overlays, queued during binding and attached after. lane 0 = REST,
    // lane 1 = ACCENT, lane 2 = QMIX. Each arc shows the effective (Causeway-modulated) value vs
    // the set value. QMIX has no Causeway CV yet (effective == base), so its arc is never active
    // — but it is queued for parity so a future q-mix CV drops in exactly like rest/accent.
    std::vector<std::tuple<rack::ParamWidget*, int, int>> pendingArcs;  // (knob, voice, lane)
    void queueArc(rack::ParamWidget* knob, int voice, int lane) {
        if (knob) pendingArcs.push_back({knob, voice, lane});
    }
    void flushArcs() {
        for (auto& pr : pendingArcs) {
            rack::ParamWidget* knob = std::get<0>(pr);
            int voice = std::get<1>(pr);
            int lane  = std::get<2>(pr);
            auto* self = this;
            auto* arc = new redDot::ModArcOverlay();
            arc->radius = std::min(knob->box.size.x, knob->box.size.y) * 0.5f + mm2px(0.6f);
            arc->attachOverKnob(knob, mm2px(2.5f));
            // voice == -1 → the MONO lane (voice 1): set = Monsoon's own mono base, mod = the
            // Causeway ch0-modulated effective value. Gives the Straits voice-1 knobs the same mod
            // arc that Monsoon's own rest/accent knobs show. voice 0..14 → poly voices 2..16.
            // lane: 0 = REST, 1 = ACCENT, 2 = QMIX. QMIX now has a Causeway CV path (QMIX_CV_INPUT),
            // so its arc shows the effective-vs-set delta like rest/accent.
            auto setOf = [self](Monsoon* m, int voice, int lane) -> float {
                if (voice == -1) {
                    switch (lane) {
                        case dotModular::STRAND_RHYTHM: return m->getMonoRestBase();
                        case dotModular::STRAND_ACCENT: return m->getMonoAccentBase();
                        case dotModular::STRAND_QMIX: return m->getMonoQmixBase();
                        case dotModular::STRAND_VARIATION: return m->getMonoVariationBase();
                        case dotModular::STRAND_LEGATO: return m->getMonoLegatoBase();
                        default: return 0.f;
                    }
                }
                if (voice < 0 || voice >= 15) return 0.f;
                switch (lane) {
                    case dotModular::STRAND_RHYTHM: return m->getBasePolyRest(voice);
                    case dotModular::STRAND_ACCENT: return m->getBasePolyAccent(voice);
                    case dotModular::STRAND_QMIX: return m->getBasePolyQmix(voice);
                    case dotModular::STRAND_VARIATION: return m->getBasePolyVariation(voice);
                    case dotModular::STRAND_LEGATO: return m->getBasePolyLegato(voice);
                    default: return 0.f;
                }
            };
            auto modOf = [self](Monsoon* m, int voice, int lane) -> float {
                if (voice == -1) {
                    switch (lane) {
                        case dotModular::STRAND_RHYTHM: return m->getRestParam();
                        case dotModular::STRAND_ACCENT: return m->getAccentParam();
                        case dotModular::STRAND_QMIX: return m->getQmixParam();
                        case dotModular::STRAND_VARIATION: return m->getVariationParam();
                        case dotModular::STRAND_LEGATO: return m->getLegatoParam();
                        default: return 0.f;
                    }
                }
                if (voice < 0 || voice >= 15) return 0.f;
                switch (lane) {
                    case dotModular::STRAND_RHYTHM: return m->getEffectivePolyRest(voice);
                    case dotModular::STRAND_ACCENT: return m->getEffectivePolyAccent(voice);
                    case dotModular::STRAND_QMIX: return m->getEffectivePolyQmix(voice);
                    // VAR is BIPOLAR [-1,+1] (CC_FIX_PER_VOICE_ADVANCE_WANDER) — present
                    // the resolved value in the KNOB's [0,1] scale ((v+1)/2) so the mod
                    // arc + isActive compare against the base coherently (see the twin
                    // note in StraitsLaneExpander.cpp).
                    case dotModular::STRAND_VARIATION: return (m->getEffectivePolyVariation(voice) + 1.f) * 0.5f;
                    case dotModular::STRAND_LEGATO: return m->getEffectivePolyLegato(voice);
                    default: return 0.f;
                }
            };
            arc->getSetNorm = [self, voice, lane, setOf]() -> float {
                Monsoon* m = redDot::lookupMonsoon(self->module);
                return m ? setOf(m, voice, lane) : 0.f;
            };
            arc->getModNorm = [self, voice, lane, modOf]() -> float {
                Monsoon* m = redDot::lookupMonsoon(self->module);
                return m ? modOf(m, voice, lane) : 0.f;
            };
            arc->isActive = [self, voice, lane, setOf, modOf]() -> bool {
                Monsoon* m = redDot::lookupMonsoon(self->module);
                if (!m || !m->modVizEast) return false;
                // Inactive poly voice (beyond Monsoon's active count) → no arc: the knob is
                // dimmed + locked, so it isn't a live param. voice 0..14 = V2..V16; active iff
                // activeVoices_ >= voice+1, hence inactive iff voice >= activeVoices_.
                if (voice >= 0 && self->activeVoices_ >= 0 && voice >= self->activeVoices_) return false;
                if (voice >= 0 && (voice < 0 || voice >= 15)) return false;
                return std::fabs(modOf(m, voice, lane) - setOf(m, voice, lane)) > 1e-4f;
            };
            addChild(arc);
        }
        pendingArcs.clear();
    }

    MonsoonStraitsExpanderWidget(MonsoonStraitsExpander* mod) {
        setModule(mod);
        const char* darkPath  = "res/panels/Straits_panel_dark.svg";
        const char* lightPath = "res/panels/Straits_panel_light.svg";
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance, darkPath));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance, lightPath));
        loadPanel(asset::plugin(pluginInstance, darkPath));

        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // 16 voices. New panel convention: marker 0 = mono/voice-1, markers 1..15 = poly voices 2..16.
        // ── voice 0 = mono: binds the parent's mono REST/ACCENT params. No poly mod-arc (the arc reads
        //    getBasePolyRest which is poly-indexed 0..14; there is no mono equivalent, so the mono knob
        //    shows no East-mod arc — its value is the mono base directly). ──
        // ── voice 0 = mono: LOCKED knobs that MIRROR the parent Monsoon's mono rest/accent.
        //    Uses the shared Dimmable idiom (ui/Controls.hpp; same as Sands ceded-lane spread):
        //      lockWhen       → always true: swallow input, so the knob can't be dragged.
        //      displayValueFn → show the parent's value WITHOUT clobbering the local store.
        //    Monsoon stays authoritative (the engine reads its knob); these just display it.
        //    Arc queued with voice -1 = the MONO lane, so it shows the same Causeway/mono mod arc
        //    that Monsoon's own rest/accent knobs show. ──
        bindParam<redDot::Themed_Compact_Cog_Dim>("param_rest_0", StraitsIds::MONO_REST_PARAM,
            std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this](redDot::Themed_Compact_Cog_Dim* k){
                k->lightWhen = [this](){ return themeLight_; };
                k->lockWhen = [](){ return true; };
                k->displayValueFn = [this]() -> float {
                    Monsoon* m = redDot::lookupMonsoon(module);
                    return m ? m->params[MonsoonIds::REST_PARAM].getValue() : NAN;
                };
                queueArc(k, -1, dotModular::STRAND_RHYTHM);
            }));
        bindParam<redDot::Themed_Compact_Cog_Dim>("param_accent_0", StraitsIds::MONO_ACCENT_PARAM,
            std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this](redDot::Themed_Compact_Cog_Dim* k){
                k->lightWhen = [this](){ return themeLight_; };
                k->lockWhen = [](){ return true; };
                k->displayValueFn = [this]() -> float {
                    Monsoon* m = redDot::lookupMonsoon(module);
                    return m ? m->params[MonsoonIds::ACCENT_KNOB].getValue() : NAN;
                };
                queueArc(k, -1, dotModular::STRAND_ACCENT);
            }));
        // ── voice 0 = mono Q-MIX: LOCKED knob that MIRRORS the parent Monsoon's QMIX_LEVEL_PARAM,
        //    exactly like the mono rest/accent mirrors above. Q-mix now has a Causeway CV path
        //    (QMIX_CV_INPUT ch0), so its mod-arc shows the effective-vs-set delta — lane 2, voice -1.
        bindParam<redDot::Themed_Compact_Cog_Dim>("param_qmix_0", StraitsIds::MONO_QMIX_PARAM,
            std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this](redDot::Themed_Compact_Cog_Dim* k){
                k->lightWhen = [this](){ return themeLight_; };
                k->lockWhen = [](){ return true; };
                k->displayValueFn = [this]() -> float {
                    Monsoon* m = redDot::lookupMonsoon(module);
                    return m ? m->params[MonsoonIds::QMIX_LEVEL_PARAM].getValue() : NAN;
                };
                queueArc(k, -1, dotModular::STRAND_QMIX);
            }));
        // ── voice 0 = mono VARIATION + LEGATO: LOCKED knobs mirroring Monsoon's VARIATION_PARAM /
        //    LEGATO_PARAM, exactly like the mono rest/accent/q-mix mirrors above.
        bindParam<redDot::Themed_Compact_Cog_Dim>("param_variation_0", StraitsIds::MONO_VARIATION_PARAM,
            std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this](redDot::Themed_Compact_Cog_Dim* k){
                k->lightWhen = [this](){ return themeLight_; };
                k->lockWhen = [](){ return true; };
                k->displayValueFn = [this]() -> float {
                    Monsoon* m = redDot::lookupMonsoon(module);
                    return m ? m->params[MonsoonIds::VARIATION_PARAM].getValue() : NAN;
                };
                queueArc(k, -1, dotModular::STRAND_VARIATION);
            }));
        bindParam<redDot::Themed_Compact_Cog_Dim>("param_legato_0", StraitsIds::MONO_LEGATO_PARAM,
            std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this](redDot::Themed_Compact_Cog_Dim* k){
                k->lightWhen = [this](){ return themeLight_; };
                k->lockWhen = [](){ return true; };
                k->displayValueFn = [this]() -> float {
                    Monsoon* m = redDot::lookupMonsoon(module);
                    return m ? m->params[MonsoonIds::LEGATO_PARAM].getValue() : NAN;
                };
                queueArc(k, -1, dotModular::STRAND_LEGATO);
            }));
        // ── voices 1..15 = poly. Param = POLY_*_PARAM_1 + (i-1); arc voice index = poly index (i-1),
        //    which maps to getBasePolyRest(0..14). Themed_Compact_Cog_Dim (not plain) so each
        //    poly knob can dim when its voice is above Monsoon's active count -- lit = live. ──
        for (int i = 1; i < 16; i++) {
            std::string r = std::to_string(i);
            int polyIdx = i - 1;                 // 0..14 for the mod-arc + POLY_*_PARAM offset
            int voiceNum = i;                    // this knob is voice (i+1) in 1-based; active when activeVoices_ > i
            auto dimIfInactive = [this, voiceNum](){
                // activeVoices_ is numPolyVoices (0..15 => 1..16 active). Voice index i (1..15)
                // is active iff activeVoices_ >= i. Only dim when CONNECTED (-1 = show all).
                return activeVoices_ >= 0 && voiceNum > activeVoices_;
            };
            bindParam<redDot::Themed_Compact_Cog_Dim>("param_rest_"   + r, StraitsIds::POLY_REST_PARAM_1   + polyIdx,
                std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this, polyIdx, dimIfInactive](redDot::Themed_Compact_Cog_Dim* k){
                    k->lightWhen = [this](){ return themeLight_; };
                    k->dimWhen   = dimIfInactive;
                    k->lockWhen  = dimIfInactive;   // inactive voice → inoperative (was draggable)
                    queueArc(k, polyIdx, dotModular::STRAND_RHYTHM);
                }));
            bindParam<redDot::Themed_Compact_Cog_Dim>("param_accent_" + r, StraitsIds::POLY_ACCENT_PARAM_1 + polyIdx,
                std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this, polyIdx, dimIfInactive](redDot::Themed_Compact_Cog_Dim* k){
                    k->lightWhen = [this](){ return themeLight_; };
                    k->dimWhen   = dimIfInactive;
                    k->lockWhen  = dimIfInactive;   // inactive voice → inoperative (was draggable)
                    queueArc(k, polyIdx, dotModular::STRAND_ACCENT);
                }));
            // Per-voice Q-MIX level knob, mirroring rest/accent above (same knob type, same
            // dim/lock-when-inactive). Q-mix now has a Causeway CV path (QMIX_CV_INPUT attenuated
            // by the per-voice/global q-mix attenuators), so its mod-arc shows the effective-vs-set
            // delta — QMIX's lane in the arc resolver, which is the editor/strand index.
            bindParam<redDot::Themed_Compact_Cog_Dim>("param_qmix_"   + r, StraitsIds::POLY_QMIX_PARAM_1   + polyIdx,
                std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this, polyIdx, dimIfInactive](redDot::Themed_Compact_Cog_Dim* k){
                    k->lightWhen = [this](){ return themeLight_; };
                    k->dimWhen   = dimIfInactive;
                    k->lockWhen  = dimIfInactive;   // inactive voice → inoperative (was draggable)
                    queueArc(k, polyIdx, dotModular::STRAND_QMIX);
                }));
                // Per-voice VARIATION + LEGATO knobs, mirroring rest/accent/q-mix above.
                bindParam<redDot::Themed_Compact_Cog_Dim>("param_variation_" + r, StraitsIds::POLY_VARIATION_PARAM_1 + polyIdx,
                    std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this, polyIdx, dimIfInactive](redDot::Themed_Compact_Cog_Dim* k){
                        k->lightWhen = [this](){ return themeLight_; };
                        k->dimWhen   = dimIfInactive;
                        k->lockWhen  = dimIfInactive;
                        queueArc(k, polyIdx, dotModular::STRAND_VARIATION);
                    }));
                bindParam<redDot::Themed_Compact_Cog_Dim>("param_legato_" + r, StraitsIds::POLY_LEGATO_PARAM_1 + polyIdx,
                    std::function<void(redDot::Themed_Compact_Cog_Dim*)>([this, polyIdx, dimIfInactive](redDot::Themed_Compact_Cog_Dim* k){
                        k->lightWhen = [this](){ return themeLight_; };
                        k->dimWhen   = dimIfInactive;
                        k->lockWhen  = dimIfInactive;
                        queueArc(k, polyIdx, dotModular::STRAND_LEGATO);
                    }));
            }

        // Three 16-channel poly-cable outputs (ch1 = mono, ch2.. = poly).
        bindOutput<PJ301MPort>("output_polygate",     POLY_GATE_OUT);
        bindOutput<PJ301MPort>("output_polystepgate", POLY_STEP_GATE_OUT);
        bindOutput<PJ301MPort>("output_polyslegato",  POLY_STEP_LEGATO_GATE_OUT);
        bindOutput<PJ301MPort>("output_polycv",       POLY_CV_OUT);
        bindOutput<PJ301MPort>("output_polyaccent",   POLY_ACCENT_OUT);

        // QUANTISER Q2: the poly note-CV IN for the quantiser modes. Monsoon reads it per-channel
        // into engine.quantiserCV[v] each quantiser step (see ModeController::beginQuantiserSource_).
        bindInput<PJ301MPort>("input_quantcv", StraitsIds::QUANT_CV_INPUT);

        // Poly voice-count knob: stepped 1..16, Slot style (set-and-forget). Themed so it
        // follows the panel like the cogs. This param is the SOURCE of truth for the poly
        // count -- the dimming reads it (below), and Monsoon reads it engine-side (pending).
        bindParam<redDot::Themed_Trim_Slot>("param_voicecount", StraitsIds::VOICE_COUNT_PARAM,
            std::function<void(redDot::Themed_Trim_Slot*)>([this](redDot::Themed_Trim_Slot* k){
                k->lightWhen = [this](){ return themeLight_; };
            }));

        flushArcs();   // attach per-voice REST + ACCENT mod-arcs on top of the knobs

        if (auto* s = findNamed("light_connect")) {
            connectMark = redDot::makeConnectMark(module, centerOf(s), mm2px(8.f));
            addChild(connectMark);
        }
    }

    void step() override {
        // Resolve the theme BEFORE stepping children: the knobs' lightWhen reads
        // themeLight_, and ModuleWidget::step() is what steps them. Doing this after
        // would leave every knob a frame behind the panel on a toggle.
        if (module) {
            Monsoon* mm = redDot::lookupMonsoon(module);
            themeLight_ = (mm && mm->lightTheme);
            // Straits OWNS the poly voice count: write its knob (1..16) into Monsoon's
            // numPolyVoices (0..15) so that field stays the SINGLE authority every consumer
            // reads (Sands/East/Macro tab counts, Causeway dimming, the Lantern, our dimming).
            // This replaces the context menu as the source when Straits is connected -- poly
            // is gated on Straits being present, so Straits driving the count is correct.
            // (Half-migrating -- reading the param only for our own dimming -- created two
            // disagreeing sources and drove Sands' tabs off the menu, not the knob. One
            // authority fixes all consumers at once.)
            if (mm) {
                // First frame after (re)connect: adopt Monsoon's current count INTO our knob,
                // so attaching Straits doesn't clobber a patch's saved numPolyVoices (or a
                // menu value) with the param's default. After that, the knob is authority and
                // drives the field. voiceCountSynced_ latches per-connection.
                if (!voiceCountSynced_) {
                    float knob = (float)(mm->engine.numPolyVoices + 1);   // 0..15 -> 1..16
                    module->params[StraitsIds::VOICE_COUNT_PARAM].setValue(knob);
                    voiceCountSynced_ = true;
                }
                int want = (int)module->params[StraitsIds::VOICE_COUNT_PARAM].getValue() - 1; // 0..15
                if (want < 0) want = 0; else if (want > 15) want = 15;
                mm->engine.numPolyVoices = want;
                activeVoices_ = want;
            } else {
                activeVoices_ = -1;
                voiceCountSynced_ = false;   // re-sync on next connect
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
};

Model* modelMonsoonStraitsExpander =
    createModel<MonsoonStraitsExpander, MonsoonStraitsExpanderWidget>("Straits");
