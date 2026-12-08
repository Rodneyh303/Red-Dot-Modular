#include <rack.hpp>
#include <algorithm>
#include <osdialog.h>
#include "MonsoonWidget.hpp"
#include "Monsoon.hpp"
#include "tuning/TuningPreset.hpp"        // MONSOON_SCALE_AUTHORING: save scale-only .dmtune
#include "MonsoonChangeAlleyV2.hpp"        // shared-CA: presentPairIdsT<MonsoonChangeAlleyV2>
#include "ui/IntertropicalPairing.hpp"     // shared-CA: presentPairIdsT template
#include "ui/OutputAccent.hpp"
#include "ui/ModArcOverlay.hpp"
#include "ui/HostBadge.hpp"                 // shared connection-identity badge (CONNECTION_MODEL_SPEC §4)
#include "dsp/managers/MonsoonScaleManager.hpp"
#include "dsp/LaneMapping.hpp"            // canonical lane names (spread-target menu)

using namespace rack;
using namespace MonsoonIds;

// ── Custom Slider for Scale (non-destructive display) ────────────────────────
// Display layer of the non-destructive scale change (SHOPHOUSE_SPEC.md). Enforcement is
// read-time in getSemitoneWeight (out-of-scale-when-locked → 0 probability → note never
// plays). This widget only DISPLAYS; it never writes the store. Three concerns kept
// separate + swappable so the open UX choices are one-line changes later:
//   (1) dim-on-out-of-scale  — dims the fader without changing its position (the stored
//       value stays visible, greyed). Flip DISPLAY_OUT_OF_SCALE_AS_ZERO to instead render
//       the handle at zero (both are display-only; the store is untouched either way).
//   (2) never-bright invariant — the handle FLASH light is play-driven (semiLedBrightness ←
//       semiPlayRemain, set only when a note actually plays). An out-of-scale locked note
//       reads weight 0 → never plays → never flashes. So the user never sees an out-of-scale
//       fader light up: guaranteed by enforcement, not by this widget. (The alpha dim below
//       also attenuates any residual, belt-and-suspenders.)
//   (3) modulation display — Conservation-GATED (fader-specific, automatic): show the modulated
//       marker EXCEPT on an out-of-scale fader when Conservation is ON (that note is silenced, so
//       its modulation is misleading). Conservation OFF (guide mode) shows everything freely.
//       Layered on top of the existing global modVizMonsoonMelody context-menu choice. Conservation
//       mode is the differentiator. (Isolated in drawModMarker.)
// FADER_SEQ_QUANT_COLOURS: 4-channel semitone-fader light (replaces the 2ch GreenRedLight).
//   ch0 = WHITE  — the weight bar (driven by the slider from the param value; automatic).
//   ch1 = RED    — seq flash   (a voice's generated note landed on this fader).
//   ch2 = GREEN  — quant flash (a voice's quantised note landed here).
//   ch3 = BLUE   — BOTH (poly: >=1 seq AND >=1 quant voice on this fader this frame).
// Per voice a note is EITHER seq OR quant (q-mix selects one pitch source); "both" arises only
// across different voices on the same fader. With no quant source (cv2Mode!=5, no Straits) no
// quant marks are set => ch2/ch3 stay dark => faders read red-only (exactly as pre-collapse).
struct WhiteRgbLight : GrayModuleLightWidget {
    WhiteRgbLight() {
        addBaseColor(SCHEME_WHITE);
        addBaseColor(SCHEME_RED);
        addBaseColor(SCHEME_GREEN);
        addBaseColor(SCHEME_BLUE);
    }
};

template <typename TLightBase = RedLight>
struct MonsoonLightSlider : VCVLightSlider<TLightBase> {
    // Flip to true to render out-of-scale faders at ZERO position instead of dim-in-place.
    // Display-only in both cases (store never written). Default false = dim-in-place (chosen).
    static constexpr bool DISPLAY_OUT_OF_SCALE_AS_ZERO = false;

    bool semiOutOfScale(Monsoon* m) const {
        if (!m || !m->scaleManager) return false;
        if (this->paramId < MonsoonIds::SEMI0_PARAM || this->paramId >= MonsoonIds::SEMI0_PARAM + 12)
            return false;
        int sem = this->paramId - MonsoonIds::SEMI0_PARAM;
        return !(m->scaleManager->activeScaleMask & (1 << sem));
    }

    // A mask-authoring Micro-12 has DELEGATED the scale mask (Model A): Monsoon's own SEMI faders no
    // longer drive the scale, so they grey out + go inert (the reciprocal of the Micro's ConnectMark
    // lighting). Only the 12 SEMI faders; octave-range sliders are unaffected (octave stays on Monsoon).
    bool microAuthored(Monsoon* m) const {
        if (!m) return false;
        if (this->paramId < MonsoonIds::SEMI0_PARAM || this->paramId >= MonsoonIds::SEMI0_PARAM + 12)
            return false;
        return m->engine.pe.tuning.maskAuthored;
    }

    // Block interaction while a Micro owns the mask — dragging a delegated fader would do nothing
    // (the engine reads the Micro's weight[]), so swallow the gesture to make the inert state honest.
    void onButton(const event::Button& e) override {
        if (microAuthored(dynamic_cast<Monsoon*>(this->module))) { e.consume(this); return; }
        VCVLightSlider<TLightBase>::onButton(e);
    }
    void onDragStart(const event::DragStart& e) override {
        if (microAuthored(dynamic_cast<Monsoon*>(this->module))) return;
        VCVLightSlider<TLightBase>::onDragStart(e);
    }
    // Rack applies the value change in onDragMove (not onDragStart), so this is the override that
    // actually makes the fader immovable while a Micro owns the mask.
    void onDragMove(const event::DragMove& e) override {
        if (microAuthored(dynamic_cast<Monsoon*>(this->module))) return;
        VCVLightSlider<TLightBase>::onDragMove(e);
    }

    // Pitch-class (0..11) this fader represents, or -1 if not a SEMI fader.
    int semiPc() const {
        if (this->paramId < MonsoonIds::SEMI0_PARAM || this->paramId >= MonsoonIds::SEMI0_PARAM + 12)
            return -1;
        return this->paramId - MonsoonIds::SEMI0_PARAM;
    }
    // TONIC_TRANSPOSE STEP 2: append "Set as tonic / Unset tonic" to the fader's PARAM context menu
    // (do NOT replace the standard entries). Only an enabled (in-scale) degree can be a tonic.
    void appendContextMenu(ui::Menu* menu) override {
        auto* m = dynamic_cast<Monsoon*>(this->module);
        int pc = semiPc();
        if (!m || !m->scaleManager || pc < 0) return;
        auto* sm = m->scaleManager.get();
        menu->addChild(new ui::MenuSeparator);
        // While a Shophouse OVERRIDES the scale, the tonic is driven by the front root — the user's own
        // Set/Unset would be immediately overwritten, so show it inert with a hint.
        if (sm->overrideValid) {
            auto* it = createMenuItem("Set as tonic", "(driven by Shophouse)", []() {});
            it->disabled = true;
            menu->addChild(it);
            return;
        }
        const bool isTonic = (sm->tonicPitchClass() == pc);
        if (isTonic) {
            menu->addChild(createMenuItem("Unset tonic", "", [sm]() { sm->unsetTonic(); }));
        } else {
            const bool inScale = (sm->activeScaleMask & (1u << pc)) != 0;
            auto* it = createMenuItem("Set as tonic", "", [sm, pc]() { sm->setTonicAbsolute(pc); });
            it->disabled = !inScale;   // tonic must be an enabled degree
            menu->addChild(it);
        }
    }

    void draw(const widget::Widget::DrawArgs& args) override {
        auto* m = dynamic_cast<Monsoon*>(this->module);
        // Grey when out-of-scale OR when a Micro-12 has taken over the mask (delegated/inert).
        const bool dimmed = semiOutOfScale(m) || microAuthored(m);

        // (Option, flexible) render at zero instead of dim-in-place. Display-only: we transiently
        // present 0 to the handle draw then restore, never writing the store — same present-then-
        // restore idea as the spread knob's displayValueFn.
        float restore = 0.f; bool didZero = false;
        if (dimmed && DISPLAY_OUT_OF_SCALE_AS_ZERO) {
            if (auto* pq = this->getParamQuantity()) { restore = pq->getValue(); pq->setValue(0.f); didZero = true; }  // semitone faders are 0..1; min is 0
        }

        if (dimmed) nvgGlobalAlpha(args.vg, 0.4f);   // dim, position unchanged (chosen default)
        VCVLightSlider<TLightBase>::draw(args);
        if (dimmed) nvgGlobalAlpha(args.vg, 1.0f);

        if (didZero) { if (auto* pq = this->getParamQuantity()) pq->setValue(restore); }

        drawModMarker(args, m);

        // TONIC_TRANSPOSE STEP 3: a small dot.modular-red cap on the tonic fader (orthogonal to the
        // lit/dimmed/greyed states). The tonic's absolute pitch-class = scaleManager->tonicPitchClass().
        if (m && m->scaleManager && m->scaleManager->tonicPitchClass() == semiPc()) {
            float cx = this->box.size.x * 0.5f, w = this->box.size.x * 0.55f;
            nvgBeginPath(args.vg);
            nvgRoundedRect(args.vg, cx - w * 0.5f, 1.5f, w, 2.6f, 1.0f);
            nvgFillColor(args.vg, nvgRGB(0xd4, 0x00, 0x1a));   // dot.modular red
            nvgFill(args.vg);
        }
    }

    // ── Modulation display (SWAPPABLE — final method TODO, see SHOPHOUSE_SPEC.md) ─────────
    // Superimposed contrasting-colour marker at the MODULATED value's height (the handle
    // light shows the SET value). Shown when pitch modulation is active and differs from set.
    // Modulation floored at 0 (slider min is 0). Kept for now even on out-of-scale faders;
    // isolate here so the final gated-fader mod-display choice is a localized change.
    void drawModMarker(const widget::Widget::DrawArgs& args, Monsoon* m) {
        if (!(m && m->modVizMonsoonMelody &&
              this->paramId >= MonsoonIds::SEMI0_PARAM && this->paramId < MonsoonIds::SEMI0_PARAM + 12 &&
              m->modViz.pitchLane[this->paramId - MonsoonIds::SEMI0_PARAM]))
            return;
        // A Micro (Colonnades/Duo) owns the scale mask this block → Monsoon's SEMI faders are delegated
        // (greyed, not read for pitch). Any Interchange bound to that Micro modulates the MICRO's faders,
        // not these — so do NOT draw a semitone mod-arc on Monsoon (it would wrongly appear here). Octave
        // arcs use a separate path and stay (octave modulation is still tuning-native under a Micro).
        if (m->engine.pe.tuning.maskAuthored) return;
        // Conservation-gated, fader-specific mod suppression (automatic — on top of the existing
        // global modVizMonsoonMelody context-menu choice). When Conservation is ON, an out-of-
        // scale note is silenced (read as 0), so showing its modulation is misleading (movement
        // on a note that can't sound) — HIDE it. Conservation OFF = guide mode, nothing silenced,
        // show everything freely. So Conservation mode is the differentiator; in-scale faders and
        // all faders when Conservation is off are unaffected. (SHOPHOUSE_SPEC.md.)
        if (m->scaleManager && m->scaleManager->lockScaleNotes && semiOutOfScale(m))
            return;
        int sem = this->paramId - MonsoonIds::SEMI0_PARAM;
        float modN = rack::math::clamp(m->modViz.semitone[sem], 0.f, 1.f);  // floored at 0
        float setN = 0.f;
        if (auto* pq = m->paramQuantities[this->paramId]) setN = (float)pq->getScaledValue();
        if (std::fabs(modN - setN) <= 0.01f) return;
        float top = this->box.size.y * 0.10f;
        float bot = this->box.size.y * 0.90f;
        float y = top + (1.f - modN) * (bot - top);
        float cx = this->box.size.x * 0.5f;
        nvgBeginPath(args.vg);
        nvgCircle(args.vg, cx, y, 4.2f);
        nvgFillColor(args.vg, nvgRGBAf(0.1f, 0.8f, 0.95f, 0.30f));   // halo
        nvgFill(args.vg);
        nvgBeginPath(args.vg);
        nvgCircle(args.vg, cx, y, 2.2f);
        nvgFillColor(args.vg, nvgRGBAf(0.4f, 0.95f, 1.0f, 0.95f));   // core
        nvgFill(args.vg);
    }
};

// Trial dice button that disables itself (visually dimmed + press swallowed) when its
// stream is in Reversible mode, where auditioning is blocked. isMelody picks which
// stream's reversible flag to read.
struct TrialButton : VCVButton {
    bool isMelody = false;
    bool inert() const {
        auto* m = dynamic_cast<Monsoon*>(this->module);
        if (!m) return false;
        return false;  // reversible mode removed (scrub model) -- no per-stream flag
    }
    void onDragStart(const event::DragStart& e) override {
        if (inert()) return;                 // swallow — no actuation, no value change
        VCVButton::onDragStart(e);
    }
    void onButton(const event::Button& e) override {
        if (inert()) { e.consume(this); return; }   // block click before it actuates
        VCVButton::onButton(e);
    }
    void draw(const widget::Widget::DrawArgs& args) override {
        bool dim = inert();
        if (dim) nvgGlobalAlpha(args.vg, 0.4f);
        VCVButton::draw(args);
        if (dim) nvgGlobalAlpha(args.vg, 1.0f);
    }
};

// ── Scale enable-band (MONSOON_SCALE_AUTHORING Phase B) ───────────────────────
// A thin interactive strip under the 12 semitone faders: click / swipe-paint each pitch-class
// on/off to hand-author the scale mask (drives ScaleManager::authoredMask via the arbiter). Ported
// from Colonnades' MicroEnableBand (rounds 9/10), simplified — Monsoon is fixed 12-TET so there is
// no N / greyed-beyond-N state, just the 12-degree enable mask. Absolute pitch-classes (D2). The
// faders themselves already dim via activeScaleMask (semiOutOfScale), so this only edits the mask.
struct MonsoonEnableBand : OpaqueWidget {
    Monsoon* module = nullptr;
    std::vector<float> faderX;    // fader centres, box-local px (index = pitch-class 0..11)
    int   paintState = -1;        // -1 none; 0 painting-disable; 1 painting-enable
    int   lastDeg    = -1;
    float dragX      = 0.f;

    int degreeAt(float xLocal) const {
        int best = -1; float bestD = 1e9f;
        for (int i = 0; i < (int)faderX.size(); ++i) {
            float d = std::fabs(xLocal - faderX[i]);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }
    // Editing is disabled when the Monsoon's scale is OWNED elsewhere, matching how the SEMI faders go
    // inert under a Micro (MonsoonLightSlider::microAuthored):
    //   • a regular Shophouse is OVERRIDING the scale this phrase (scaleManager->overrideValid), OR
    //   • a Colonnades/Duo owns the whole tuning+scale mask (engine.pe.tuning.maskAuthored).
    // In both cases the band would edit a mask the engine isn't reading, so swallow the gesture.
    bool inert() const {
        if (!module) return true;
        if (module->scaleManager && module->scaleManager->overrideValid) return true;
        if (module->engine.pe.tuning.maskAuthored) return true;
        return false;
    }
    void onButton(const event::Button& e) override {
        if (inert()) { e.consume(this); return; }
        if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT && module && module->scaleManager) {
            dragX = e.pos.x;
            int deg = degreeAt(e.pos.x);
            if (deg >= 0) module->scaleManager->toggleAuthoredDegree(deg);   // single-click toggle
            e.consume(this);
            return;
        }
        OpaqueWidget::onButton(e);
    }
    void onDragStart(const event::DragStart&) override { paintState = -1; lastDeg = -1; }
    void onDragMove(const event::DragMove& e) override {
        if (inert() || !module || !module->scaleManager) return;
        dragX += e.mouseDelta.x;
        int deg = degreeAt(dragX);
        if (deg < 0) return;
        if (paintState < 0) {
            // The onButton click already flipped the seed degree; paint the rest of the sweep to that
            // degree's (now-current) state, so one gesture builds or clears a contiguous scale.
            paintState = module->scaleManager->authoredDegreeOn(deg) ? 1 : 0;
            lastDeg = deg;
            return;
        }
        if (deg != lastDeg) {
            module->scaleManager->setAuthoredDegree(deg, paintState != 0);
            lastDeg = deg;
        }
    }
    void onDragEnd(const event::DragEnd&) override { paintState = -1; lastDeg = -1; }

    // No per-cell "LED" readout — scale in/out-of-scale is shown by the FADER DIM (semiOutOfScale →
    // 0.4 alpha), exactly like Colonnades (whose MicroEnableBand draws nothing and relies on the same
    // fader dim). We draw only a faint well so the strip is discoverable as interactive; Colonnades
    // gets that anchor free from the number row it sits behind, Monsoon has nothing there.
    void draw(const DrawArgs& args) override {
        const float a = inert() ? 0.4f : 1.f;   // dim the well while the scale is owned elsewhere
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, 0, 0, box.size.x, box.size.y, 2.f);
        nvgFillColor(args.vg, nvgRGBA(0x16, 0x1f, 0x2e, (int)(0x80 * a)));
        nvgFill(args.vg);
        nvgStrokeColor(args.vg, nvgRGBA(0x8b, 0xa2, 0xb8, (int)(0x50 * a)));
        nvgStrokeWidth(args.vg, 0.4f);
        nvgStroke(args.vg);
    }
};

// ── Knobs ────────────────────────────────────────────────────────────────────
// redDot::<Palette>_<Size>_<Style> from ui/Controls.hpp (generated). Angles and the
// CircularShadow kill (hard-edged disc: blurRadius defaults to 0) live once in
// redDot::KnobT -- see the note there before re-enabling any shadow.

bool MonsoonWidget::getLightTheme() const {
    auto* m = dynamic_cast<const Monsoon*>(module);
    return m ? m->lightTheme : false;
}

void MonsoonWidget::setLightTheme(bool v) {
    auto* m = dynamic_cast<Monsoon*>(module);
    if (m) m->lightTheme = v;
}

// Attach a ModArcOverlay on top of a just-bound knob, wired to read the knob's
// SET value (its param, normalised) and the module's published MODULATED value
// (a ModViz field) + the active flag. Decoupled: the overlay only sees floats.
// MUST be called AFTER the knob is added to the widget (z-order: overlay on top).
// Queue a mod-arc for a just-bound knob (created in attachModArc's caller). The
// arc itself is built later in flushModArcs(), AFTER all knobs are added, so it
// draws on top. field() reads the module's published normalised MODULATED value.
// Queue a LINEAR (vertical-slider) mod indicator. Same deferred-attach scheme as
// queueModArc; flushModArcs builds it (mode flag carried via PendingModArc).
static void queueModArcLinear(MonsoonWidget* mw, Monsoon* module, rack::ParamWidget* slider,
                              std::function<float(const Monsoon::ModViz&)> field,
                              std::function<bool(const Monsoon::ModViz&)> active,
                              std::function<bool(const Monsoon&)> enabled = nullptr) {
    if (!slider || !mw || !module) return;
    MonsoonWidget::PendingModArc p;
    p.knob = slider;
    p.linear = true;
    p.getModNorm = [module, field]()  -> float { return module ? field(module->modViz)  : 0.f; };
    p.isActive   = [module, active, enabled]() -> bool  {
        if (!module) return false;
        if (enabled && !enabled(*module)) return false;   // modviz toggle (by surface)
        return active(module->modViz);
    };
    mw->pendingModArcs.push_back(p);
}

static void queueModArc(MonsoonWidget* mw, Monsoon* module, rack::ParamWidget* knob,
                        std::function<float(const Monsoon::ModViz&)> field,
                        std::function<bool(const Monsoon::ModViz&)> active,
                        float radiusFrac = 0.5f,
                        std::function<bool(const Monsoon&)> enabled = nullptr) {
    if (!knob || !mw || !module) return;
    MonsoonWidget::PendingModArc p;
    p.knob = knob;
    p.radiusFrac = radiusFrac;
    p.getModNorm = [module, field]()  -> float { return module ? field(module->modViz)  : 0.f; };
    p.isActive   = [module, active, enabled]() -> bool  {
        if (!module) return false;
        if (enabled && !enabled(*module)) return false;   // modviz toggle (by surface)
        return active(module->modViz);
    };
    mw->pendingModArcs.push_back(p);
}

// Build all queued mod-arc overlays as children of the MAIN widget (panel-space
// coords, like the Sands editor — not framebuffered knob children). Called after
// the knob bind block so the arcs draw on top of the knobs.
static void flushModArcs(MonsoonWidget* mw, Monsoon* module) {
    for (auto& p : mw->pendingModArcs) {
        if (!p.knob) continue;
        auto* arc = new redDot::ModArcOverlay();
        // attachOverKnob (below) pads the overlay box beyond the knob so the arc
        // (drawn at radius + stroke + end-dot, past the knob's bounds) stays fully
        // inside the box — otherwise stale pixels linger as a "mouse-trail" smear
        // when the knob is turned (bug #2).
        if (p.linear) {
            arc->mode = redDot::ModArcOverlay::LINEAR_V;
            arc->travelTopPx = p.knob->box.size.y * 0.10f;
            arc->travelBotPx = p.knob->box.size.y * 0.10f;
        } else {
            arc->radius = std::min(p.knob->box.size.x, p.knob->box.size.y) * p.radiusFrac + mm2px(0.6f);
        }
        // Pad the overlay box so the arc/caps never draw outside it (prevents the
        // stale "trail" pixels on manual knob turns). Sets box pos/size + LINEAR
        // travel insets in one place.
        arc->attachOverKnob(p.knob, mm2px(2.5f));
        int pid = p.knob->paramId;
        arc->getSetNorm = [module, pid]() -> float {
            if (!module) return 0.f;
            auto* pq = module->paramQuantities[pid];
            return pq ? (float)pq->getScaledValue() : 0.f;
        };
        arc->getModNorm = p.getModNorm;
        arc->isActive   = p.isActive;
        mw->addChild(arc);
    }
    mw->pendingModArcs.clear();
}

MonsoonWidget::MonsoonWidget(Monsoon* module) {
        setModule(module);
        applyTheme();
        if (box.size.x == 0) box.size = mm2px(Vec(W_MM, 128.5f));

        // ── 12 semitone sliders: 9mm pitch ───────────────────────────────────
        // EXPERIMENT branch: the semitone modulation is shown by a superimposed
        // light marker inside MonsoonLightSlider::draw (not the linear tick), so
        // no queueModArcLinear here — this lets us compare the two approaches.
        // Bound by ANCHOR, not coordinates: panel_src/fader_level_markers.py emits each
        // param_SEMIn_PARAM anchor AND that fader's level ticks from one loop, so the ticks
        // cannot drift from the slider (cleanup doc A3). Do not reintroduce mm here.
        // FADER_SEQ_QUANT_COLOURS: 4ch WhiteRgbLight per fader (white weight + RGB flash), 4 slots each.
        for (int i = 0; i < 12; ++i) {
            bindLightParam<MonsoonLightSlider<WhiteRgbLight>>(
                "param_SEMI" + std::to_string(i) + "_PARAM", SEMI0_PARAM + i, SEMI_LED_START + 4*i);
        }

        // ── Scale enable-band (MONSOON_SCALE_AUTHORING Phase B) ─────────────────
        // Positioned from the SEMI fader anchors (the active panel is hand-authored, so there is no
        // panel marker to add): a thin strip just below the fader field, cells aligned to the columns.
        // Only added when all 12 anchors resolve.
        {
            std::vector<float> cx(12, 0.f);
            bool ok = true;
            for (int i = 0; i < 12; ++i) {
                if (NSVGshape* s = findNamed("param_SEMI" + std::to_string(i) + "_PARAM"))
                    cx[i] = centerOf(s).x;
                else ok = false;
            }
            if (ok) {
                auto* eb = new MonsoonEnableBand();
                eb->module = dynamic_cast<Monsoon*>(module);
                float x0 = cx[0]  - mm2px(4.5f);
                float x1 = cx[11] + mm2px(4.5f);
                eb->box.pos  = Vec(x0, mm2px(75.0f));   // midway between the fader field and the knob-label
                                                        // rows: below the 1–12 numbers, clear of slew R/M.
                eb->box.size = Vec(x1 - x0, mm2px(4.2f));
                eb->faderX.assign(12, 0.f);
                for (int i = 0; i < 12; ++i) eb->faderX[i] = cx[i] - x0;   // band-local
                addChild(eb);
            }
        }

        // ── OCT sliders ───────────────────────────────────────────────────────
        {
            VCVLightSlider<RedLight>* lo = nullptr;
            bindLightParam<VCVLightSlider<RedLight>>("param_OCT_LO_PARAM",
                MonsoonIds::OCT_LO_PARAM, MonsoonIds::OCT_LO_LED,
                std::function<void(VCVLightSlider<RedLight>*)>([&lo](VCVLightSlider<RedLight>* w){ lo = w; }));
            // Guard: bindLightParam only WARNs on a missing anchor, so the slider may be null.
            if (lo) queueModArcLinear(this, module, lo,
                [](const Monsoon::ModViz& m){ return m.octaveLo; },
                [](const Monsoon::ModViz& m){ return m.pitchLane[12]; },
                [](const Monsoon& mm){ return mm.modVizMonsoonMelody; });
            VCVLightSlider<RedLight>* hi = nullptr;
            bindLightParam<VCVLightSlider<RedLight>>("param_OCT_HI_PARAM",
                MonsoonIds::OCT_HI_PARAM, MonsoonIds::OCT_HI_LED,
                std::function<void(VCVLightSlider<RedLight>*)>([&hi](VCVLightSlider<RedLight>* w){ hi = w; }));
            // Guard: bindLightParam only WARNs on a missing anchor, so the slider may be null.
            if (hi) queueModArcLinear(this, module, hi,
                [](const Monsoon::ModViz& m){ return m.octaveHi; },
                [](const Monsoon::ModViz& m){ return m.pitchLane[13]; },
                [](const Monsoon& mm){ return mm.modVizMonsoonMelody; });
        }

        // ── 16-step light ring (Flyer): bound by name from the panel anchors ──
        // Was a C++ formula (RCX/RCY/RLED at 162,30,r14). Now each LED binds to its
        // light_STEPn_LIGHT anchor emitted by monsoon_art.py, so the ring geometry
        // lives in the generator table (single source of truth). Colour pattern is
        // preserved: every 4th step (downbeat) is red, the rest green. The ring STAYS
        // 16 lamps (the D15 16-stay form): lamp k carries masters k and k+16, the
        // current lap from the playhead's half — the twice-around feed lives in
        // SequencerEngine::getStepLightBrightness. The `i % 4` red rule is MUSICAL
        // (quarters at the clock's 16th resolution); 16 ≡ 0 (mod 4), so the two bars'
        // quarters coincide on the same four lamps (the D15 accepted loss).
        for (int i = 0; i < 16; ++i) {
            const std::string id = "light_STEP" + std::to_string(i) + "_LIGHT";
            if (i % 4 == 0) bindLight<SmallLight<RedLight>>  (id, MonsoonIds::STEP_LIGHTS_START + i);
            else            bindLight<SmallLight<GreenLight>>(id, MonsoonIds::STEP_LIGHTS_START + i);
        }

        // ── BAR 1 / BAR 2 — the inner-disc bar indicator (D10 (2) as amended by D15) ──
        // Two LEDs INSIDE the ring's unused center: upper = bar 1, lower = bar 2 (the
        // disc's hemisphere cut). Anchors emitted by monsoon_art.py next to the STEP
        // family (the generator table stays the single source of truth). Amber — a
        // third colour, distinct from the ring's red-quarter/green-rest content code.
        // Brightness from SequencerEngine::getBarLightBrightness via the UIManager
        // (lit exclusively; the inactive bar dims; both silent with no discrete
        // playhead — mode D — and before the first tick).
        bindLight<SmallLight<YellowLight>>("light_BAR1_LIGHT", MonsoonIds::BAR1_LIGHT);
        bindLight<SmallLight<YellowLight>>("light_BAR2_LIGHT", MonsoonIds::BAR2_LIGHT);

        // ── Mode button + lights: right strip, bound by ANCHOR ────────────────
        // MODE_COLLAPSE_6_TO_3: THREE timing origins (clock/gate/phase = lights A/B/C). Pitch origin
        // is the q-mix axis, not a mode. Anchors come from panel_src/mode_column.py (3 LEDs now; rows
        // 4..6 retired, freeing ~27mm for the subtitle). The cycle is (modeSelect+1)%3.
        bindParam<TL1105>("param_MODE_PARAM", MonsoonIds::MODE_PARAM);
        for (int i = 0; i < 3; ++i)
            bindLight<MediumLight<YellowLight>>("light_MODE_" + std::string(1, char('A'+i)) + "_LIGHT",
                                                MonsoonIds::MODE_A_LIGHT + i);

        // ── Single control row: all dice/slew/mix + utility, bound by NAME ───
        // Discrete controls AND their row lights now bind by name via the panel
        // anchors (the light formula row at y=93 is retired — the 7 control-row
        // lights have light_*_LIGHT anchors from monsoon_art.py).
        // Control row params (positions from SVG; widget types preserved)
        bindParam<Trimpot>  ("param_DICE_SLEW_R_PARAM",   MonsoonIds::DICE_SLEW_R_PARAM,
            std::function<void(Trimpot*)>([this, module](Trimpot* k){ queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.rhythmSlew;}, [](const Monsoon::ModViz& m){return m.cv3Lane[0];},0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
        bindParam<Trimpot>  ("param_DICE_SLEW_M_PARAM",   MonsoonIds::DICE_SLEW_M_PARAM,
            std::function<void(Trimpot*)>([this, module](Trimpot* k){ queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.melodySlew;}, [](const Monsoon::ModViz& m){return m.cv3Lane[1];}, 0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
        // Task 4 (QMIX): Slew Q mirrors Slew R/M (Trimpot + mod arc). TEMP position beside Slew M.
        bindParam<Trimpot>  ("param_DICE_SLEW_Q_PARAM",   MonsoonIds::DICE_SLEW_Q_PARAM,
            std::function<void(Trimpot*)>([this, module](Trimpot* k){ queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.qmixSlew;}, [](const Monsoon::ModViz& m){return m.cv3Lane[4];}, 0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
        bindParam<VCVButton>("param_DICE_R_PARAM",        MonsoonIds::DICE_R_PARAM);
        bindParam<VCVButton>("param_DICE_M_PARAM",        MonsoonIds::DICE_M_PARAM);
        // Task 4 (QMIX): Dice Q mirrors Dice R/M (plain VCVButton — q-mix uses plain
        // dice, not the removed Trial mechanism). Was param_DICE_TRIAL_R_PARAM.
        bindParam<VCVButton>("param_DICE_Q_PARAM",        MonsoonIds::DICE_Q_PARAM);
        // Last dice — same TrialButton (dims + inert on reversible streams,
        // which is correct since Last* is Normal-mode only). These warn-and-skip until
        // the panel SVG gains param_LAST_* markers (panels phase); harmless until then.
        bindParam<TrialButton>("param_LAST_DICE_R_PARAM",   MonsoonIds::LAST_DICE_R_PARAM,
            std::function<void(TrialButton*)>([](TrialButton* b){ b->isMelody = false; }));
        bindParam<TrialButton>("param_LAST_DICE_M_PARAM",   MonsoonIds::LAST_DICE_M_PARAM,
            std::function<void(TrialButton*)>([](TrialButton* b){ b->isMelody = true; }));
        // Task 4 (QMIX): Last-Dice Q mirrors Last-Dice R/M. Was param_DICE_TRIAL_M_PARAM.
        bindParam<TrialButton>("param_LAST_DICE_Q_PARAM",   MonsoonIds::LAST_DICE_Q_PARAM,
            std::function<void(TrialButton*)>([](TrialButton* b){ b->isMelody = true; }));
         bindParam<redDot::Scrub_Small_Cog>("param_RHYTHM_MIX_PARAM", MonsoonIds::RHYTHM_MIX_PARAM,
            std::function<void(redDot::Scrub_Small_Cog*)>([this, module](redDot::Scrub_Small_Cog* k){ k->activeLimitFn = [module]() { return module ? redDot::scrub::maxScrubForK(module->engine.pe.rhythmWin_.phraseDepth()) : redDot::scrub::SCRUB_K; }; queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.rhythmMix;}, [](const Monsoon::ModViz& m){return m.cv3Lane[2];}, 0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
        bindParam<redDot::Scrub_Small_Cog>("param_MELODY_MIX_PARAM", MonsoonIds::MELODY_MIX_PARAM,
            std::function<void(redDot::Scrub_Small_Cog*)>([this, module](redDot::Scrub_Small_Cog* k){ k->activeLimitFn = [module]() { return module ? redDot::scrub::maxScrubForK(module->engine.pe.melodyWin_.phraseDepth()) : redDot::scrub::SCRUB_K; }; queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.melodyMix;}, [](const Monsoon::ModViz& m){return m.cv3Lane[3];}, 0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
        // Task 4 (QMIX): Mix Q mirrors Mix R/M (Scrub_Small_Cog + mod arc). Was param_LAST_TRIAL_R_PARAM.
        bindParam<redDot::Scrub_Small_Cog>("param_QMIX_MIX_PARAM", MonsoonIds::QMIX_MIX_PARAM,
            std::function<void(redDot::Scrub_Small_Cog*)>([this, module](redDot::Scrub_Small_Cog* k){ k->activeLimitFn = [module]() { return module ? redDot::scrub::maxScrubForK(module->engine.pe.qmixWin_.phraseDepth()) : redDot::scrub::SCRUB_K; }; queueModArc(this, module, k, [](const Monsoon::ModViz& m){return m.qmixMix;}, [](const Monsoon::ModViz& m){return m.cv3Lane[5];}, 0.30f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));

        // Part B (CC_PROMPT_SCRUB32): per-stream MA DEPTH — plain snapped trims on the
        // provisional right strip (ids frozen; geometry temporary until the panel rework).
        // REVERSE MODE (CC_PROMPT_CLOCK_GATE_REVERSE): the arm button. Geometry is
        // provisional — the spare band right of the jack row, aligned to the DEPTH
        // columns ("functional now, pretty later", Rodney). The param id is not
        // provisional: saved patches carry it.
        bindParam<VCVButton>("param_REVERSE_PARAM", MonsoonIds::REVERSE_PARAM);
        bindParam<Trimpot>  ("param_DEPTH_R_PARAM", MonsoonIds::DEPTH_R_PARAM);
        bindParam<Trimpot>  ("param_DEPTH_M_PARAM", MonsoonIds::DEPTH_M_PARAM);
        bindParam<Trimpot>  ("param_DEPTH_Q_PARAM", MonsoonIds::DEPTH_Q_PARAM);
        // Task 4 (QMIX): Q-mix LEVEL is now the 6th BIG-FIVE knob (panel widened to 45HP, monsoon_art.py
        // BIG5_IDS). It is therefore bound in the theme-branched Big-Five block in applyTheme() with the
        // same Medium_Cog class + mod ring as ACCENT — NOT here in the control row.
        bindParam<TL1105>("param_LOCK_PARAM",             MonsoonIds::LOCK_PARAM);
        bindParam<TL1105>("param_MUTE_PARAM",             MonsoonIds::MUTE_PARAM);
        bindParam<TL1105>("param_RESET_BUTTON_PARAM",     MonsoonIds::RESET_BUTTON_PARAM);
        bindParam<TL1105>("param_RUN_GATE_PARAM",         MonsoonIds::RUN_GATE_PARAM);
        // Control-row lights — bound by name from the panel anchors (was a C++
        // formula row at y=93 keyed off rx(i)). monsoon_art.py emits one
        // light_*_LIGHT anchor per row light, so the light positions now track the
        // generator table and can't drift from the buttons they annotate.
        bindLight<MediumLight<GreenLight>>("light_RHYTHM_DICE_LIGHT", MonsoonIds::RHYTHM_DICE_LIGHT);
        bindLight<MediumLight<GreenLight>>("light_MELODY_DICE_LIGHT", MonsoonIds::MELODY_DICE_LIGHT);
        bindLight<MediumLight<GreenLight>>("light_QMIX_DICE_LIGHT",   MonsoonIds::QMIX_DICE_LIGHT);
        bindLight<MediumLight<BlueLight>> ("light_LOCK_LIGHT",        MonsoonIds::LOCK_LIGHT);
        bindLight<MediumLight<RedLight>>  ("light_MUTE_LIGHT",        MonsoonIds::MUTE_LIGHT);
        bindLight<MediumLight<BlueLight>> ("light_RESET_LIGHT",       MonsoonIds::RESET_LIGHT);
        bindLight<MediumLight<GreenLight>>("light_RUN_GATE_LIGHT",    MonsoonIds::RUN_GATE_LIGHT);
        // Lit while a reverse flip is ARMED and the phrase has not wrapped — the same
        // arm/consume shape as the dice lights.
        bindLight<MediumLight<GreenLight>>("light_REVERSE_PENDING_LIGHT", MonsoonIds::REVERSE_PENDING_LIGHT);

        // Inputs (two rows) — bound by name
        bindInput<PJ301MPort>("input_RUN_GATE_INPUT",      MonsoonIds::RUN_GATE_INPUT);
        bindInput<PJ301MPort>("input_RESET_TRIGGER_INPUT", MonsoonIds::RESET_TRIGGER_INPUT);
        bindInput<PJ301MPort>("input_SEED_INPUT",          MonsoonIds::SEED_INPUT);
        bindInput<PJ301MPort>("input_GATE1_INPUT",         MonsoonIds::GATE1_INPUT);
        bindInput<PJ301MPort>("input_GATE2_INPUT",         MonsoonIds::GATE2_INPUT);
        bindInput<PJ301MPort>("input_GATE3_MOD_INPUT",     MonsoonIds::GATE3_MOD_INPUT);
        bindInput<PJ301MPort>("input_GATE4_INPUT",         MonsoonIds::GATE4_INPUT);   // REVERSE: 2nd arming source
        bindInput<PJ301MPort>("input_CLK_INPUT",           MonsoonIds::CLK_INPUT);
        bindInput<PJ301MPort>("input_LENGTH_INPUT",        MonsoonIds::LENGTH_INPUT);
        bindInput<PJ301MPort>("input_OFFSET_INPUT",        MonsoonIds::OFFSET_INPUT);
        bindInput<PJ301MPort>("input_CV1_INPUT",           MonsoonIds::CV1_INPUT);
        bindInput<PJ301MPort>("input_CV2_INPUT",           MonsoonIds::CV2_INPUT);
        bindInput<PJ301MPort>("input_CV3_MOD_INPUT",       MonsoonIds::CV3_MOD_INPUT);

        // Output-group accent region: REMOVED (see below).
        {
            // Monsoon* mm = dynamic_cast<Monsoon*>(module);   // only fed the accent's theme fn
            // Output-accent region REMOVED. It implemented a real Rack convention (outputs
            // should read distinctly from inputs), but as a slab at hardcoded mm — 106,97
            // 88x31 — sized by eye rather than derived from the output jacks it covers, so
            // it neither fitted them nor matched the two SVG group boxes it sat beside (all
            // three now gone). Flat fill + hairline outline reads as taped-on paper, not a
            // recess. If in/out differentiation is wanted back, derive the region from the
            // output jack ANCHORS in the generator (cleanup step 5) so it cannot drift:
            // redDot::addOutputAccent still exists and takes a rect.
            //             redDot::addOutputAccent(this, 106.f, 97.f, 88.f, 31.f,
            //                 [mm]() { return mm ? mm->lightTheme : false; });
        }
        // Outputs (two rows) — bound by name
        bindOutput<PJ301MPort>("output_GATE_OUTPUT",          MonsoonIds::GATE_OUTPUT);
        // STEP GATE (the un-fused gate) reuses the old T|L jack position; STEP LEGATO GATE
        // (slur-masked) reuses the old LEG position. The old TIE spot stays empty for now --
        // cleaned up (all three re-placed deliberately) in a future panel iteration.
        // Marker ids kept to avoid a panel-artifact rebuild; they BIND to the new outputs.
        bindOutput<PJ301MPort>("output_TIE_OR_LEGATO_OUTPUT", MonsoonIds::STEP_GATE_OUTPUT);
        bindOutput<PJ301MPort>("output_LEGATO_OUTPUT",        MonsoonIds::STEP_LEGATO_GATE_OUTPUT);
        bindOutput<PJ301MPort>("output_ACCENT_OUTPUT",        MonsoonIds::ACCENT_OUTPUT);
        bindOutput<PJ301MPort>("output_CV_OUTPUT",            MonsoonIds::CV_OUTPUT);
        bindOutput<PJ301MPort>("output_SEED_OUTPUT",          MonsoonIds::SEED_OUTPUT);
        bindOutput<PJ301MPort>("output_RUN_GATE_OUTPUT",      MonsoonIds::RUN_GATE_OUTPUT);
        bindOutput<PJ301MPort>("output_RESET_TRIGGER_OUTPUT", MonsoonIds::RESET_TRIGGER_OUTPUT);

        // ── Expander lights ───────────────────────────────────────────────────
        // (Legacy Monsoon-side expander indicator lights removed — each expander
        // now shows its own dot.modular red-dot "connected" light instead.)

        // The big-6 arcs are queued + flushed inside applyTheme() (called above).
        // The slew/mix arcs (and any slider arcs) are queued in THIS constructor
        // AFTER that applyTheme() flush, so they need their own flush here or they
        // never get built. flushModArcs clears the pending list, so this only
        // builds the as-yet-unflushed (slew/mix/slider) overlays.
        flushModArcs(this, dynamic_cast<Monsoon*>(module));

        // ── Mode E phase knob — now bound by name from the panel anchor. ──
        // In the CONSTRUCTOR (added once), NOT applyTheme() (which re-runs on theme toggle
        // and would stack duplicates). Was a TEMPORARY hardcoded mm2px(178,72); monsoon_art.py
        // now emits param_PHASE_PARAM, so it binds like every other control. Plain small cog,
        // no theme swap (fine for this control). Placement lives in the generator table.
        bindParam<redDot::Dark_Small_Cog>("param_PHASE_PARAM", MonsoonIds::PHASE_PARAM);

        // ── PHASE TIER Stage 2 — the SUBPHASE CALIBRATION knob, one step left of PHASE ──
        // The pair reads as a pair (the transport's PHASE, then the tier's SUBPH). Same
        // plain small cog, no theme swap. The anchor lives in the generator table
        // (monsoon_art.py SUBPHASE_CAL_XY), so the SVG, this bind and the caption draw
        // share the one position source.
        bindParam<redDot::Dark_Small_Cog>("param_SUBPHASE_CAL_PARAM", MonsoonIds::SUBPHASE_CAL_PARAM);

        // ── §14 SET INDICES — NO KNOBS (Rodney: "No new knobs on monsoon. Context
        // menu choice for index only.") — PHASE_SET_PARAM / SUBPHASE_SET_PARAM stay
        // ENGINE params (the landed routing reads them; Rack auto-persists them with
        // the patch), but they carry NO panel widget: the pick lives in
        // appendContextMenu (below), the only UI for the index.

        // ── Host-identity badge (CONNECTION_MODEL_SPEC §2/§4) ────────────────────────────────────
        // The Monsoon shows its OWN pairId colour+number so a bound expander's matching badge can be
        // verified by eye. Suppressed automatically when <2 Monsoons (HostBadge::draw), so the common
        // single-Monsoon rig is visually unchanged. Placed top-right, near the status dot; always
        // primary (a host is never "secondary"). Anchor-free (STATUS_DOT is base art, not a kit anchor):
        // positioned in mm to sit just left of the top-right dot.
        {
            Monsoon* mm = dynamic_cast<Monsoon*>(module);
            auto* badge = redDot::makeHostBadge(
                mm2px(Vec(W_MM - 6.0f, 6.0f)), mm2px(4.0f),
                [mm]() { return mm ? mm->pairId : 0; },
                [mm]() { return mm && mm->lightTheme; });
            addChild(badge);
        }
    }

void MonsoonWidget::applyTheme() {
 // Panel
    bool lightTheme = getLightTheme();  // read from module
    auto panelPath = asset::plugin(pluginInstance,
        lightTheme ? "res/panels/Monsoon_panel_light_monsoon.svg"
                   : "res/panels/Monsoon_panel_dark_monsoon.svg");

    // Standard SvgPanel for BOTH the browser preview (module==nullptr) and a
    // placed module. Same code path either way so they render identically.
    app::SvgPanel* sp = nullptr;
    for (widget::Widget* child : children) {
        sp = dynamic_cast<app::SvgPanel*>(child);
        if (sp) break;
    }

    if (sp) {
        // theme toggle on an existing widget: just swap the background SVG
        sp->setBackground(APP->window->loadSvg(panelPath));
    } else {
        // First load: route through Compose loadPanel so the panel pointer is set and
        // bindParam() can resolve named shapes. (Experiment.)
        loadPanel(panelPath);
    }

    // Remove any existing knob params at the 7 top knob positions
        // so we can re-add with the correct type.
        // Rack allows re-adding after clearing; easiest is to replace
        // the ParamWidget at the known indices. We use the positions directly.
        // Since this is called once at construction (no existing widgets yet),
        // we just add fresh. On theme toggle, widgets are rebuilt via
        // removing children with the affected paramIds first.
        //auto* mod = dynamic_cast<Monsoon*>(module);
        // auto removeKnob = [&](int paramId) {
        //     for (auto it = children.begin(); it != children.end(); ) {
        //         auto* pw = dynamic_cast<ParamWidget*>(*it);
        //         if (pw && pw->paramId == paramId) {
        //             it = children.erase(it);
        //         } else { ++it; }
        //     }
        // };
        // Remove the 7 top knobs (they get re-added below with correct type)
        for (int pid : {(int)MonsoonIds::NOTE_VALUE_PARAM,
                        (int)MonsoonIds::VARIATION_PARAM,
                        (int)MonsoonIds::LEGATO_PARAM,
                        (int)MonsoonIds::REST_PARAM,
                        (int)MonsoonIds::ACCENT_KNOB,
                        (int)MonsoonIds::BPM_PARAM,
                        (int)MonsoonIds::PATTERN_LENGTH_PARAM,
                        (int)MonsoonIds::PATTERN_OFFSET_PARAM}) {
            ParamWidget* pw = getParam(pid);
            if (pw) {
                removeChild(pw);
                delete pw;
            }
        }

        // Resolve the specific module type for the helper function
        Monsoon* m = dynamic_cast<Monsoon*>(module);

        // EXPERIMENT: bind the 8 discrete top knobs by NAME from the panel SVG
        // (positions come from named shapes param_*; only the knob graphic varies
        // by theme). Ring + sliders stay C++-computed elsewhere. The named shapes
        // live in res/panels/Monsoon_panel_*_monsoon.svg (components layer).
        if (lightTheme) {
            bindParam<redDot::Dark_Medium_Cog> ("param_NOTE_VALUE_PARAM",     MonsoonIds::NOTE_VALUE_PARAM,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.noteValue;}, [](const Monsoon::ModViz& v){return v.big6Lane[0];}, 0.50f,[](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::Dark_Medium_Cog>("param_VARIATION_PARAM",      MonsoonIds::VARIATION_PARAM,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.variation;}, [](const Monsoon::ModViz& v){return v.big6Lane[1];},0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::Dark_Medium_Cog>("param_LEGATO_PARAM",         MonsoonIds::LEGATO_PARAM,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.legato;}, [](const Monsoon::ModViz& v){return v.big6Lane[2];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::Dark_Medium_Cog>("param_REST_PARAM",           MonsoonIds::REST_PARAM,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.rest;}, [](const Monsoon::ModViz& v){return v.big6Lane[3];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::Dark_Medium_Cog>("param_ACCENT_KNOB",          MonsoonIds::ACCENT_KNOB,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.accent;}, [](const Monsoon::ModViz& v){return v.big6Lane[4];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            // Q-mix LEVEL — the 6th Big-Five knob (same Dark_Medium_Cog + mod-ring treatment as ACCENT).
            // Q-MIX LEVEL arc, live since 2026-12-08: Junction row 5 feeds junctionOffsets[5]
            // into getQmixLevel, ModViz carries qmixLevel, and big6Lane[5] gates it. (Was
            // stubbed to value 0 / isActive false while there was no q-mix-level mod path.)
            bindParam<redDot::Dark_Medium_Cog>("param_QMIX_LEVEL_PARAM",     MonsoonIds::QMIX_LEVEL_PARAM,
                std::function<void(redDot::Dark_Medium_Cog*)>([this, m](redDot::Dark_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.qmixLevel;}, [](const Monsoon::ModViz& v){return v.big6Lane[5];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));

            bindParam<redDot::Dark_Small_Cog>     ("param_BPM_PARAM",            MonsoonIds::BPM_PARAM);
            bindParam<redDot::Dark_Small_Cog>     ("param_PATTERN_LENGTH_PARAM", MonsoonIds::PATTERN_LENGTH_PARAM);
            bindParam<redDot::Dark_Small_Cog>     ("param_PATTERN_OFFSET_PARAM", MonsoonIds::PATTERN_OFFSET_PARAM);
        } else {
            bindParam<redDot::OffWhite_Medium_Cog>("param_NOTE_VALUE_PARAM",     MonsoonIds::NOTE_VALUE_PARAM,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.noteValue;}, [](const Monsoon::ModViz& v){return v.big6Lane[0];},0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::OffWhite_Medium_Cog>("param_VARIATION_PARAM",      MonsoonIds::VARIATION_PARAM,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.variation;}, [](const Monsoon::ModViz& v){return v.big6Lane[1];},0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::OffWhite_Medium_Cog>("param_LEGATO_PARAM",         MonsoonIds::LEGATO_PARAM,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.legato;}, [](const Monsoon::ModViz& v){return v.big6Lane[2];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::OffWhite_Medium_Cog>("param_REST_PARAM",           MonsoonIds::REST_PARAM,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.rest;}, [](const Monsoon::ModViz& v){return v.big6Lane[3];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            bindParam<redDot::OffWhite_Medium_Cog>("param_ACCENT_KNOB",          MonsoonIds::ACCENT_KNOB,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.accent;}, [](const Monsoon::ModViz& v){return v.big6Lane[4];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));
            // Q-mix LEVEL — 6th Big-Five knob (light theme twin; see the dark-branch note on the null arc).
            bindParam<redDot::OffWhite_Medium_Cog>("param_QMIX_LEVEL_PARAM",     MonsoonIds::QMIX_LEVEL_PARAM,
                std::function<void(redDot::OffWhite_Medium_Cog*)>([this, m](redDot::OffWhite_Medium_Cog* k){ queueModArc(this, m, k, [](const Monsoon::ModViz& v){return v.qmixLevel;}, [](const Monsoon::ModViz& v){return v.big6Lane[5];}, 0.50f, [](const Monsoon& mm){return mm.modVizMonsoonOther;}); }));

            bindParam<redDot::Dark_Small_Cog>      ("param_BPM_PARAM",            MonsoonIds::BPM_PARAM);
            bindParam<redDot::Dark_Small_Cog>      ("param_PATTERN_LENGTH_PARAM", MonsoonIds::PATTERN_LENGTH_PARAM);
            bindParam<redDot::Dark_Small_Cog>      ("param_PATTERN_OFFSET_PARAM", MonsoonIds::PATTERN_OFFSET_PARAM);
        }

        // All big-6 knobs are bound; build their modulation-arc overlays on top.
        flushModArcs(this, m);
    }

// ── Dice-undo (item 4) ──────────────────────────────────────────────────────────────────────
// One committed dice ROLL = one undo step. The roll advances the draw counter on the audio thread
// (PatternEngine::applyPendingSeedsAndRedraw); Monsoon::onPhraseBoundary_ publishes the before/after
// (seedFloat, counter) to a lock-free ring, drained below on the UI thread into these actions.
// Restore re-derives the exact Philox key from the recorded seed float then restores the counter
// (Monsoon::restore*Dice); the next control-rate refresh regenerates the pattern. Module-id
// resolution (not a raw pointer) so it survives module deletion / undo-of-delete, matching
// StoreEditAction + CA's TransformUndoAction discipline.
struct DiceUndoAction : rack::history::Action {
    int64_t moduleId = -1;
    Monsoon::DiceUndoSnapshot s{};
    // Rack prepends "Undo "/"Redo " to name, so set the stream-specific remainder. A single dice
    // press moves one stream; a combined gesture (if any) moves both.
    void setName() {
        // Compose from whichever streams moved (a single dice press moves one; combined gestures more).
        int n = (int)s.movedR + (int)s.movedM + (int)s.movedQ;
        if (n >= 2) {
            std::string parts;
            if (s.movedR) parts += "Rhythm";
            if (s.movedM) parts += (parts.empty() ? "" : " & ") + std::string("Melody");
            if (s.movedQ) parts += (parts.empty() ? "" : " & ") + std::string("Q-mix");
            name = parts + " Dice Roll";
        } else {
            name = s.movedM ? "Melody Dice Roll"
                 : s.movedQ ? "Q-mix Dice Roll"
                            : "Rhythm Dice Roll";
        }
    }
    Monsoon* resolve() { return dynamic_cast<Monsoon*>(APP->engine->getModule(moduleId)); }
    void apply(bool before) {
        if (auto* m = resolve()) {
            if (s.movedR) m->restoreRhythmDice(before ? s.rSeedBefore : s.rSeedAfter,
                                               before ? s.rCtrBefore  : s.rCtrAfter);
            if (s.movedM) m->restoreMelodyDice(before ? s.mSeedBefore : s.mSeedAfter,
                                               before ? s.mCtrBefore  : s.mCtrAfter);
            if (s.movedQ) m->restoreQmixDice(before ? s.qSeedBefore : s.qSeedAfter,
                                             before ? s.qCtrBefore  : s.qCtrAfter);
        }
    }
    void undo() override { apply(/*before=*/true);  }
    void redo() override { apply(/*before=*/false); }
};

void MonsoonWidget::step() {
    ModuleWidget::step();
    kitStep();  // variadic Compose: dev poll-reload

    // Drain the dice-undo ring produced on the audio thread (SPSC: this widget is the sole
    // consumer). Each committed roll becomes one Rack history action (UI-thread push, required).
    if (auto* mon = dynamic_cast<Monsoon*>(module)) {
        uint32_t t = mon->diceUndoTail.load(std::memory_order_relaxed);
        uint32_t h = mon->diceUndoHead.load(std::memory_order_acquire);
        while (t != h) {
            auto* act = new DiceUndoAction();
            act->moduleId = mon->id;
            act->s = mon->diceUndoRing[t % Monsoon::DICE_UNDO_RING];
            act->setName();
            APP->history->push(act);
            ++t;
        }
        mon->diceUndoTail.store(t, std::memory_order_release);
    }
}

void MonsoonWidget::draw(const DrawArgs& args) {
        NVGcontext* vg=args.vg;

        // Force a solid opaque background fill (alpha 255) to prevent transparency
    // Draw solid opaque background to prevent transparency
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, box.size.x, box.size.y);
    nvgFillColor(vg, getLightTheme() ? nvgRGBA(0xe6, 0xe6, 0xe6, 255) : nvgRGBA(0x23, 0x23, 0x23, 255));
    nvgFill(vg);

    // (Cluster recess + wells + output-group accent are now SVG panel art —
    // see panel_src/embed_cluster_art.py. The widget only draws TEXT labels,
    // since nanosvg ignores <text>.)

    ModuleWidget::draw(args); // renders the panel SVG + child widgets (knobs/jacks/LEDs)

        nvgFontFaceId(vg,APP->window->uiFont->handle);
        nvgTextAlign(vg,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
        const bool lt = getLightTheme();
        auto fillNvgColour=[&](int r,int g,int b,int a=255){
            if (lt) {
                auto inv=[](int v){ return std::max(0, 220-v); };
                bool isGrey = (std::abs(r-g)<20 && std::abs(g-b)<20);
                if (isGrey) { r=inv(r); g=inv(g); b=inv(b); }
                else { r=std::max(0,r*7/10); g=std::max(0,g*7/10); b=std::max(0,b*7/10); }
            }
            nvgFillColor(vg,nvgRGBA(r,g,b,a));
        };
        auto writeNvgText=[&](float x,float y,const char* t){ nvgText(vg,mm2px(x),mm2px(y),t,nullptr); };
        auto setNvgFontSize=[&](float mm){ nvgFontSize(vg,mm2px(mm)); };

        // Label anchored to a named SVG shape (so labels track their controls).
        auto labelAt = [&](const char* shapeId, float dy_mm, const char* txt){
            if (NSVGshape* s = findNamed(shapeId)) {
                Vec c = centerOf(s);
                nvgText(vg, c.x, c.y + mm2px(dy_mm), txt, nullptr);
            }
        };

        // Anchor centre in MM space (labels below work in mm, then mm2px once). Falls back to
        // the passed (fx,fy) if the shape is missing, so a not-yet-emitted anchor degrades to
        // the old fixed spot instead of vanishing. mmPerPx = 1 / mm2px(1).
        const float mmPerPx = 1.f / mm2px(1.f);
        auto centerMM = [&](const char* shapeId, float fx, float fy) -> Vec {
            if (NSVGshape* s = findNamed(shapeId)) { Vec c = centerOf(s); return Vec(c.x * mmPerPx, c.y * mmPerPx); }
            return Vec(fx, fy);
        };

        // Knob names sit BELOW each dial's own arc labels (1/1, 1/32, 0%, 100%), which the
        // arcLabel() calls place at r*sin(45 deg) ~= 8.5-9.5mm under the knob centre. At dy=12
        // the name spanned 10.3..13.7mm and nearly touched them; 14.5 leaves ~2-3mm clear.
        setNvgFontSize(3.4f); fillNvgColour(200,200,200);
        labelAt("param_NOTE_VALUE_PARAM", 14.5f, "NOTE VALUE");
        labelAt("param_VARIATION_PARAM",  14.5f, "VARIATION");
        labelAt("param_LEGATO_PARAM",     14.5f, "LEGATO");
        labelAt("param_REST_PARAM",       14.5f, "REST");
        labelAt("param_ACCENT_KNOB",      14.5f, "ACCENT");
        labelAt("param_QMIX_LEVEL_PARAM", 14.5f, "QMIX");   // 6th Big-Five knob

        // arcLabel now takes the knob's SVG anchor id (+ fallback mm) instead of raw cx/cy,
        // so each dial's arc labels track the knob position from the generator table. cy is
        // read from the anchor too (dials share y=22 today, but this no longer hardcodes it).
        auto arcLabel = [&](const char* anchorId, float fx_mm, float fy_mm, float r_mm, float angle_deg, const char* text, int ri=160, int gi=160, int bi=160) {
            Vec c = centerMM(anchorId, fx_mm, fy_mm);
            float a=angle_deg*float(M_PI)/180.f, tx=c.x+r_mm*std::cos(a), ty=c.y+r_mm*std::sin(a);
            nvgSave(vg); nvgTranslate(vg,mm2px(tx),mm2px(ty)); nvgRotate(vg,a+float(M_PI)/2.f);
            if(lt){auto inv=[](int v){return std::max(0,220-v);}; bool isGrey=(std::abs(ri-gi)<20&&std::abs(gi-bi)<20); if(isGrey){ri=inv(ri);gi=inv(gi);bi=inv(bi);}else{ri=ri*7/10;gi=gi*7/10;bi=bi*7/10;}}
            nvgFillColor(vg,nvgRGBA(ri,gi,bi,200)); nvgTextAlign(vg,NVG_ALIGN_CENTER|NVG_ALIGN_MIDDLE);
            nvgText(vg,0,0,text,nullptr); nvgRestore(vg);
        };

        setNvgFontSize(2.5f);
        // DOTTED BUILD: the dial walks DIAL_ORDER (the spec's grouped reading —
        // families together: base, triplet, then the next family's dotted); the
        // engine table itself stays in strict duration order.
        { for(int k=0;k<NUM_NOTE_VALUES;++k) arcLabel("param_NOTE_VALUE_PARAM",16.f,22.f,13.5f,-225.f+k*(270.f/(NUM_NOTE_VALUES-1)),NOTE_VALUES[DIAL_ORDER[k]].label,150,150,135); }
        setNvgFontSize(2.8f);
        arcLabel("param_VARIATION_PARAM",42.f,22.f,13.f,-225.f,"LONGER",130,130,120); arcLabel("param_VARIATION_PARAM",42.f,22.f,13.f,45.f,"SHORTER",130,130,120);
        arcLabel("param_LEGATO_PARAM",68.f,22.f,12.f,-225.f,"0%",130,130,120);        arcLabel("param_LEGATO_PARAM",68.f,22.f,12.f,45.f,"100%",130,130,120);
        arcLabel("param_REST_PARAM",94.f,22.f,12.f,-225.f,"0%",130,130,120);          arcLabel("param_REST_PARAM",94.f,22.f,12.f,45.f,"100%",130,130,120);
        arcLabel("param_ACCENT_KNOB",120.f,22.f,12.f,-225.f,"0%",130,130,120);        arcLabel("param_ACCENT_KNOB",120.f,22.f,12.f,45.f,"100%",130,130,120);
        // QMIX polarity (MODE_COLLAPSE_6_TO_3 §29): 0 = generated, 1 = quantised.
        arcLabel("param_QMIX_LEVEL_PARAM",146.f,22.f,12.f,-225.f,"GEN",130,130,120);   arcLabel("param_QMIX_LEVEL_PARAM",146.f,22.f,12.f,45.f,"QUANT",130,130,120);

        // Seq knob labels (below ring)
        setNvgFontSize(3.2f); fillNvgColour(170,170,170);
        labelAt("param_BPM_PARAM", 12.f, "BPM"); labelAt("param_PATTERN_LENGTH_PARAM", 12.f, "LEN"); labelAt("param_PATTERN_OFFSET_PARAM", 12.f, "OFFSET");
        // Mode E phase knob — now one step left of BPM on the phase row; label matches the others.
        labelAt("param_PHASE_PARAM", 12.f, "PHASE");
        // PHASE TIER Stage 2 — the subphase tier's calibration, labelled beside its partner.
        labelAt("param_SUBPHASE_CAL_PARAM", 12.f, "SUBPH");

        // (The §14 set indices draw NOTHING here — no knobs on Monsoon (Rodney);
        // the index pick lives in appendContextMenu, the store's sets on the
        // Sands phase-dist subpanel.)

        // ── Control-row labels — ONE per control, centred ABOVE it (y≈81), anchor-relative ──
        // The row was consolidated into a single y=87 row (panel_src/monsoon_art.py ROW). Every
        // label anchors to the param it annotates (labelAt) so it tracks the generator table.
        // dy = -6 puts the baseline ~6mm above each control centre (row y=87 → labels ~y=81).
        // NB: the dice lamps get NO label (they sit inline between NEXT and LAST); utilities are
        // labelled here too — the old red "DICE R/M/Q" below-labels and the stale "TRIAL"/duplicate
        // MIX-below text are removed so there is exactly one label per control.
        setNvgFontSize(2.4f); fillNvgColour(150,150,140);
        labelAt("param_DICE_R_PARAM",       -6.f, "DICE R");
        labelAt("param_LAST_DICE_R_PARAM",  -6.f, "LAST R");
        labelAt("param_DICE_M_PARAM",       -6.f, "DICE M");
        labelAt("param_LAST_DICE_M_PARAM",  -6.f, "LAST M");
        labelAt("param_DICE_Q_PARAM",       -6.f, "DICE Q");
        labelAt("param_LAST_DICE_Q_PARAM",  -6.f, "LAST Q");
        labelAt("param_DICE_SLEW_R_PARAM",  -6.f, "SLEW R");
        labelAt("param_DICE_SLEW_M_PARAM",  -6.f, "SLEW M");
        labelAt("param_DICE_SLEW_Q_PARAM",  -6.f, "SLEW Q");
        labelAt("param_RHYTHM_MIX_PARAM",   -6.f, "MIX R");
        labelAt("param_MELODY_MIX_PARAM",   -6.f, "MIX M");
        labelAt("param_QMIX_MIX_PARAM",     -6.f, "MIX Q");
        labelAt("param_DEPTH_R_PARAM",      -6.f, "DEPTH R");
        labelAt("param_DEPTH_M_PARAM",      -6.f, "DEPTH M");
        labelAt("param_DEPTH_Q_PARAM",      -6.f, "DEPTH Q");
        // Part B READOUTS (required, not a nicety: an endless jog gives no absolute
        // feedback). The CLAMPED offset over the ACTIVE range, drawn under each scrub
        // knob: "+12.3/32". Browser preview (module == nullptr) shows the neutral form.
        {
            auto* mod = dynamic_cast<Monsoon*>(this->module);
            auto readout = [&](const char* anchorId, float latched, int kAct){
                const int lim = redDot::scrub::maxScrubForK(kAct);
                const float v = rack::math::clamp(latched, (float)-lim, (float)lim);
                char buf[24]; std::snprintf(buf, sizeof buf, "%+.1f/%d", v, lim);
                labelAt(anchorId, +6.f, buf);
            };
            if (mod) {
                readout("param_RHYTHM_MIX_PARAM", mod->engine.pe.rhythmMixLatched, mod->engine.pe.rhythmWin_.phraseDepth());
                readout("param_MELODY_MIX_PARAM", mod->engine.pe.melodyMixLatched, mod->engine.pe.melodyWin_.phraseDepth());
                readout("param_QMIX_MIX_PARAM",   mod->engine.pe.qmixMixLatched,   mod->engine.pe.qmixWin_.phraseDepth());
            } else {
                labelAt("param_RHYTHM_MIX_PARAM", +6.f, "+0.0/32");
                labelAt("param_MELODY_MIX_PARAM", +6.f, "+0.0/32");
                labelAt("param_QMIX_MIX_PARAM",   +6.f, "+0.0/32");
            }
        }
        labelAt("param_LOCK_PARAM",         -6.f, "LOCK");
        labelAt("param_MUTE_PARAM",         -6.f, "MUTE");
        labelAt("param_RESET_BUTTON_PARAM", -6.f, "RESET");
        labelAt("param_RUN_GATE_PARAM",     -6.f, "RUN");

        // Semitone note + numeral labels: X now derived from each fader's param_SEMIi_PARAM
        // anchor (was raw 7.5+i*9). Y stays a label-row constant (names at 43, numerals just
        // under the travel) — those are text rows, not control positions. Fallback keeps the
        // old x if an anchor is missing.
        setNvgFontSize(3.0f);
        const char* sn[12]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
        for(int i=0;i<12;++i){
            fillNvgColour(200,200,200);
            const std::string id = "param_SEMI" + std::to_string(i) + "_PARAM";
            writeNvgText(centerMM(id.c_str(), 7.5f+i*9.f, 43.f).x, 43.f, sn[i]);
        }
        // Fader numerals: sit just under the sliders. They used to be at SL_TOP+SLH+6 = 80.5mm,
        // i.e. 0.5mm from the control-row labels at y=81 -- hence the overlap with SLEW/DICE/
        // TRIAL. Pulled up to 2.8mm below the travel, which leaves ~3.7mm clear of that row.
        // Brightness raised 85 -> 165: at 85 they read far fainter than the note names above.
        setNvgFontSize(2.7f); fillNvgColour(165,165,165);
        const char* nums[12]={"1","2","3","4","5","6","7","8","9","10","11","12"};
        for(int i=0;i<12;++i){
            const std::string id = "param_SEMI" + std::to_string(i) + "_PARAM";
            writeNvgText(centerMM(id.c_str(), 7.5f+i*9.f, 0.f).x, SL_TOP+SLH+2.8f, nums[i]);
        }
        setNvgFontSize(2.9f); fillNvgColour(38,166,154);
        writeNvgText(centerMM("param_OCT_LO_PARAM", 119.f, 43.f).x, 43.f, "LO");
        writeNvgText(centerMM("param_OCT_HI_PARAM", 128.f, 43.f).x, 43.f, "HI");

        // Slider level ticks are SVG panel art now, emitted by
        // panel_src/fader_level_markers.py from the same loop as the fader anchors.
        // The runtime drawer that used to live here was a SECOND tick system: 9 levels x 14
        // faders at hw 2.2/1.4mm centred ON each slider, off its own hardcoded tickXs[14].
        // It is what drew lines through the tracks, and it was a third copy of the fader
        // positions (widget mm, tickXs, SVG). Do not reintroduce it.

        // ── Mode column (meloDICER layout: boxed letter, LED beside it, description under) ──
        // Everything is positioned FROM the light anchor emitted by panel_src/mode_column.py,
        // so a glyph can never drift off its LED. That was the original bug: the letters were
        // drawn at EXACTLY the light coordinates, so each letter covered its own light -- the
        // letter appeared to light up instead of the LED, and on the light theme a near-black
        // glyph on an unlit light's dark circle vanished completely.
        {
            // MODE_COLLAPSE_6_TO_3: three timing origins. Pitch origin is the q-mix axis.
            static const char* kModeLetter[3] = { "C", "G", "P" };          // Clock / Gate / Phase
            static const char* kModeDesc[3]   = { "clock", "gate", "phase" };
            const float BOX_DX = -7.0f;   // box centre, relative to the LED
            const float BOX_W  =  5.5f, BOX_H = 5.5f;
            const float TXT_DX = -3.5f, TXT_DY = 4.6f;   // description, relative to the LED

            // "MODE" title derived from the Mode-A light anchor (was raw 193,6). Sits above the
            // top LED of the mode column, so it tracks the column position from the generator.
            setNvgFontSize(3.2f); fillNvgColour(210,210,210);
            {
                Vec a = centerMM("light_MODE_A_LIGHT", 193.f, 12.f);
                writeNvgText(a.x, a.y - 6.f, "MODE");
            }

            for (int i = 0; i < 3; ++i) {
                const std::string id = "light_MODE_" + std::string(1, char('A'+i)) + "_LIGHT";
                NSVGshape* sh = findNamed(id.c_str());
                if (!sh) continue;
                const Vec c = centerOf(sh);

                // Key-cap box: always the OPPOSITE luminance to the panel, so the letter reads
                // on either theme (meloDICER uses a light cap on its dark panel).
                const float bx = c.x + mm2px(BOX_DX) - mm2px(BOX_W)*0.5f;
                const float by = c.y - mm2px(BOX_H)*0.5f;
                nvgBeginPath(vg);
                nvgRoundedRect(vg, bx, by, mm2px(BOX_W), mm2px(BOX_H), mm2px(0.9f));
                nvgFillColor(vg,   lt ? nvgRGB(0x3a,0x40,0x48) : nvgRGB(0xd8,0xda,0xde));
                nvgFill(vg);
                nvgStrokeColor(vg, lt ? nvgRGB(0x20,0x24,0x2a) : nvgRGB(0x9a,0x9a,0x9a));
                nvgStrokeWidth(vg, 0.8f); nvgStroke(vg);

                setNvgFontSize(3.4f);
                nvgFillColor(vg, lt ? nvgRGB(0xe6,0xe8,0xec) : nvgRGB(0x10,0x12,0x16));
                nvgText(vg, c.x + mm2px(BOX_DX), c.y, kModeLetter[i], nullptr);

                setNvgFontSize(1.9f); fillNvgColour(150,150,140);
                nvgText(vg, c.x + mm2px(TXT_DX), c.y + mm2px(TXT_DY), kModeDesc[i], nullptr);
            }
        }

        // (Legacy S/D/P expander-light labels removed along with their lights.)

        // ── Labels derived from the SAME named SVG shapes the controls bind to,
        //    so they can never fall behind a control reorg again. (labelAt is
        //    defined above.) ───────────────────────────────────────────────────

        // (Control-row button labels moved ABOVE their controls into the single consolidated
        //  block earlier — DICE R/M/Q, LOCK/MUTE/RESET/RUN etc. are all labelled once at y≈81.
        //  The old red DICE-below text and duplicate below-labels were removed for the clean row.)

        // Jack labels (above each jack) — names now MATCH the reorganised jacks
        // (incl. the added GATE3 / CV3), because they read the same shapes.
        const float PR = 7.7f/2.f, JLBL = -(PR + 2.2f);
        setNvgFontSize(2.7f); fillNvgColour(195,195,195);
        labelAt("input_RUN_GATE_INPUT",      JLBL, "RUN");
        labelAt("input_RESET_TRIGGER_INPUT", JLBL, "RST");
        labelAt("input_SEED_INPUT",          JLBL, "SEED");
        labelAt("input_GATE1_INPUT",         JLBL, "G1");
        labelAt("input_GATE2_INPUT",         JLBL, "G2");
        labelAt("input_GATE3_MOD_INPUT",     JLBL, "G3");
        labelAt("input_GATE4_INPUT",         JLBL, "G4");
        labelAt("param_REVERSE_PARAM",      -6.f, "REV");
        labelAt("input_CLK_INPUT",           JLBL, "CLK");
        labelAt("input_LENGTH_INPUT",        JLBL, "LEN");
        labelAt("input_OFFSET_INPUT",        JLBL, "OFF");
        labelAt("input_CV1_INPUT",           JLBL, "CV1");
        labelAt("input_CV2_INPUT",           JLBL, "CV2");
        labelAt("input_CV3_MOD_INPUT",       JLBL, "CV3");
        fillNvgColour(180,180,180);
        labelAt("output_GATE_OUTPUT",          JLBL, "GATE");
        // TIE retired (spot empty for now); STEP reuses T|L, SLEG (step-legato) reuses LEG.
        labelAt("output_TIE_OR_LEGATO_OUTPUT", JLBL, "STEP");
        labelAt("output_LEGATO_OUTPUT",        JLBL, "SLEG");
        labelAt("output_ACCENT_OUTPUT",        JLBL, "ACC");
        labelAt("output_CV_OUTPUT",            JLBL, "CV");
        labelAt("output_SEED_OUTPUT",          JLBL, "SEED");
        labelAt("output_RUN_GATE_OUTPUT",      JLBL, "RUN");
        labelAt("output_RESET_TRIGGER_OUTPUT", JLBL, "RST");
    }

void MonsoonWidget::appendContextMenu(ui::Menu* menu) {
        auto* m = dynamic_cast<Monsoon*>(module);
        if (!m) return;
        setDevMode(true);
        appendKitMenu(menu);
        menu->addChild(new ui::MenuSeparator);
        struct ThemeItem : ui::MenuItem {
            MonsoonWidget* widget = nullptr;
            void onAction(const event::Action&) override { widget->setLightTheme(!widget->getLightTheme()); widget->applyTheme(); }
            void step() override { rightText = widget->getLightTheme() ? "Light ✔" : "Dark ✔"; ui::MenuItem::step(); }
        };
        auto* themeItem = createMenuItem<ThemeItem>("Theme"); themeItem->widget = this; menu->addChild(themeItem);
        menu->addChild(new ui::MenuSeparator);


        // Modulation-arc visibility, by surface. Each flag toggles whether mod arcs
        // are drawn on that surface (default all on).
        struct ModVizFlagItem : ui::MenuItem {
            bool* flag = nullptr;
            void onAction(const event::Action&) override { if (flag) *flag = !*flag; }
            void step() override { rightText = (flag && *flag) ? "✔" : ""; ui::MenuItem::step(); }
        };
        menu->addChild(createSubmenuItem("Modulation arcs", "", [=](ui::Menu* sm) {
            auto add = [&](const char* label, bool* f) {
                auto* it = createMenuItem<ModVizFlagItem>(label); it->flag = f; sm->addChild(it);
            };
            add("Monsoon — pitch/octave sliders", &m->modVizMonsoonMelody);
            add("Monsoon — knobs (probability, slew, mix)", &m->modVizMonsoonOther);
            sm->addChild(new ui::MenuSeparator);
            add("Straits East (per-voice + range)", &m->modVizEast);   // (FINAL MODEL) now also gates the LOR-range pending wireframe
            add("Straits West (per-voice)", &m->modVizWest);
            add("Sands Macro (spread + range)", &m->modVizMacro);      // (FINAL MODEL) now also gates the LOR-range pending wireframe
            add("Sands Mono (spread)", &m->modVizMono);   // the Mono grid's own range overlay is the flagged follow-up — label unchanged until it draws
            add("Change Alley (grain/step)", &m->modVizChangeAlley);
        }));
        // Rhythm behaviour: the two leading-edge policy toggles (RHYTHM_BEHAVIOUR_POLICIES.md).
        // Reuses ModVizFlagItem (a plain bool* toggle) pointed at the engine flags.
        menu->addChild(createSubmenuItem("Rhythm behaviour", "", [=](ui::Menu* sm) {
            auto add = [&](const char* label, bool* f) {
                auto* it = createMenuItem<ModVizFlagItem>(label); it->flag = f; sm->addChild(it);
            };
            // ── Legato behaviour mode (all modes) ──
            sm->addChild(createMenuLabel("Legato behaviour mode"));
            // ON (default): a generated rest cancels a committed slur (N+1 silent). OFF: slur wins,
            // the rest is ignored and N+1 plays as a legato/tie of its own drawn pitch.
            add("Generated rest beats legato", &m->engine.generatedRestBeatsLegato);
            sm->addChild(new ui::MenuSeparator);
            // ── Gate-mode legato behaviour (gate mode only) ──
            sm->addChild(createMenuLabel("Gate-mode legato behaviour"));
            // "Tie across rests" — structural gaps (source sent no gate). ON (default) = TIE ACROSS
            // GAPS (bridge: the predecessor's slur commits the incoming tie; the arriving note
            // redraws only tying OUT; a rest arrival ends the chain). OFF = abutting-gates-only
            // (sample-accurate: overlap / <=1-sample gap ties, >=2-sample gap is fresh).
            add("Tie across rests", &m->engine.tieAcrossRests);
            // "Advance playhead on tie-into-rest" — OFF (default). ON = PROBABILISTIC
            // fall-advance (option 2, CC_PROMPT_TIE_INTO_REST_PROBABILISTIC_ADVANCE):
            // the fall into a tie-rest advances with probability = the rest step's
            // Variation draw (the same mechanism as the rise step-advance), so the rest
            // re-draws (and may end the slur chain) probabilistically; BIPOLAR — the
            // fall direction follows the Variation-governed motion (backward when
            // negative, hold near 0). OFF = never fall-advance. OPTION 3 (future, if
            // Rodney decides the flag isn't worth keeping): drop the flag, always
            // probabilistically fall-advance. See docs/design/LEGATO_GATE_GAP_BUG.md
            // (§345/§425).
            add("Advance playhead on tie-into-rest", &m->engine.advanceOnTieIntoRest);
            sm->addChild(new ui::MenuSeparator);
            // OFF (default): CONTINUE — gate carries across the loop, laps can differ. ON:
            // INTERRUPT — reset at the boundary, every lap identical (no cross-lap memory).
            add("Interrupt at phrase boundary", &m->engine.boundaryInterrupt);
            sm->addChild(new ui::MenuSeparator);
            // OFF (default): every poly voice uses mono's note length, as before. ON: each voice
            // derives its own note length from its VARIATION LOR window onto the SHARED mono
            // variation array, CLAMPED so it can never hold past mono's next event. Articulation is
            // therefore subtractive (voices release early, never late) — the clock stays mono's.
            // Also gates Rule 2: each voice rolls its own leading-edge legato from its LEGATO LOR
            // window and connects/re-articulates independently (EAST_EXTRA_LANES §4d). Silent unless
            // SANDS CONSOLIDATION Step 5: perVoiceArticulation menu item REMOVED.
            // The flag is gone — the per-voice VAR/LEG draw is always-on (Step 2).
        }));
        // Lane direction context menu removed (step 4 of lane_direction_homes.md).
        // Direction is now expander-homed — set it via DirCell or gate-mod on the Sands panels.
        // The flip-quant setting is still accessible; it's a global engine property.
        {
            struct FlipQuantItem : ui::MenuItem {
                Monsoon* module = nullptr; SequencerEngine::LaneFlipQuant value{};
                void onAction(const event::Action&) override { if (module) module->engine.laneFlipQuant = value; }
                void step() override { if (module) rightText = (module->engine.laneFlipQuant == value) ? "✔" : ""; ui::MenuItem::step(); }
            };
            menu->addChild(createSubmenuItem("Lane flip quant", "", [=](ui::Menu* sm) {
                auto addQ = [&](const char* label, SequencerEngine::LaneFlipQuant v) {
                    auto* it = createMenuItem<FlipQuantItem>(label); it->module = m; it->value = v; sm->addChild(it);
                };
                addQ("Flip at phrase boundary", SequencerEngine::LaneFlipQuant::Phrase);
                addQ("Flip at step edge",       SequencerEngine::LaneFlipQuant::StepEdge);
            }));
        }
        // Lock SCOPE (LOCK_SCOPE_MENU.md): a checklist of generative groups, split rhythm/melody, that
        // the user opts OUT of the lock freeze ("keep live under lock"). Each item toggles one bit of
        // engine.scopeLiveMask. Mask 0 = whole-module lock (everything freezes) = the default. CV rides
        // its target's bit automatically (§1a) — no CV row. Dice R/M = fire live under lock (§6).
        {
            // One checkable item per scope bit. Checked = that group is LIVE under lock (bit set).
            struct ScopeBitItem : ui::MenuItem {
                Monsoon* module = nullptr; uint32_t bit = 0;
                void onAction(const event::Action&) override { if (module) module->engine.scopeLiveMask ^= bit; }
                void step() override {
                    rightText = (module && (module->engine.scopeLiveMask & bit)) ? "✔" : "";
                    ui::MenuItem::step();
                }
            };
            // Preset setters: Whole-module lock (mask 0) and Free-all-prep (all bits set).
            struct ScopePresetItem : ui::MenuItem {
                Monsoon* module = nullptr; uint32_t maskValue = 0;
                void onAction(const event::Action&) override { if (module) module->engine.scopeLiveMask = maskValue; }
            };
            const uint32_t ALL = dotModular::SB_BIG5_R | dotModular::SB_SCALE_M
                               | dotModular::SB_SANDS_R | dotModular::SB_SANDS_M | dotModular::SB_SANDS_Q
                               | dotModular::SB_CA_R | dotModular::SB_CA_M | dotModular::SB_CA_Q
                               | dotModular::SB_ABRESEED_R | dotModular::SB_ABRESEED_M | dotModular::SB_ABRESEED_Q
                               | dotModular::SB_DICE_R | dotModular::SB_DICE_M | dotModular::SB_DICE_Q;
            menu->addChild(createSubmenuItem("Lock scope — keep live under lock", "", [=](ui::Menu* sm) {
                auto addBit = [&](const char* label, uint32_t b) {
                    auto* it = createMenuItem<ScopeBitItem>(label); it->module = m; it->bit = b; sm->addChild(it);
                };
                auto* hdr = new ui::MenuLabel; hdr->text = "Checked = adjustable/fires under lock"; sm->addChild(hdr);
                sm->addChild(new ui::MenuSeparator);
                addBit("Big-5 / articulation (rhythm)", dotModular::SB_BIG5_R);
                addBit("Scale & range (melody)",        dotModular::SB_SCALE_M);
                sm->addChild(new ui::MenuSeparator);
                addBit("Sands DNA — rhythm",  dotModular::SB_SANDS_R);
                addBit("Sands DNA — melody",  dotModular::SB_SANDS_M);
                addBit("Sands DNA — q-mix",   dotModular::SB_SANDS_Q);
                sm->addChild(new ui::MenuSeparator);
                addBit("Change Alley — rhythm", dotModular::SB_CA_R);
                addBit("Change Alley — melody", dotModular::SB_CA_M);
                addBit("Change Alley — q-mix",  dotModular::SB_CA_Q);
                sm->addChild(new ui::MenuSeparator);
                addBit("A/B mix + Reseed — rhythm", dotModular::SB_ABRESEED_R);
                addBit("A/B mix + Reseed — melody", dotModular::SB_ABRESEED_M);
                addBit("A/B mix + Reseed — q-mix", dotModular::SB_ABRESEED_Q);
                sm->addChild(new ui::MenuSeparator);
                addBit("Dice — rhythm (roll/live under lock)", dotModular::SB_DICE_R);
                addBit("Dice — melody (roll/live under lock)", dotModular::SB_DICE_M);
                addBit("Dice — q-mix (roll/live under lock)", dotModular::SB_DICE_Q);
                sm->addChild(new ui::MenuSeparator);
                { auto* it = createMenuItem<ScopePresetItem>("Whole module (freeze all)"); it->module = m; it->maskValue = 0u; sm->addChild(it); }
                { auto* it = createMenuItem<ScopePresetItem>("Free all prep");             it->module = m; it->maskValue = ALL; sm->addChild(it); }
            }));
        }
        // Shared Change Alley (CA_SHARED_EXPANDER): which CA V2 this Monsoon binds to. 0 = Auto
        // (nearest adjacent, today's behaviour); >0 = the CA whose pairId matches, anywhere in the
        // rack (cross-row sharing). Mirrors Lantern/Changi T3's "Follow Intertropical" menu.
        {
            std::vector<int> caIds = redDot::presentPairIdsT<MonsoonChangeAlleyV2>();
            menu->addChild(createSubmenuItem("Follow Change Alley",
                (m->followCA == 0) ? "Auto" : rack::string::f("#%d", m->followCA),
                [m, caIds](ui::Menu* sub) {
                    sub->addChild(createCheckMenuItem("Auto (nearest)", "",
                        [m]() { return m->followCA == 0; },
                        [m]() { m->followCA = 0; }));
                    for (int id : caIds) {
                        sub->addChild(createCheckMenuItem(rack::string::f("Change Alley #%d", id), "",
                            [m, id]() { return m->followCA == id; },
                            [m, id]() { m->followCA = id; }));
                    }
                }));
        }
        menu->addChild(new ui::MenuSeparator);
        struct IntItem : ui::MenuItem {
            Monsoon* module; int* target; int value;
            void onAction(const event::Action&) override { if (module && target) *target = value; }
            void step() override { rightText = (target && *target == value) ? "✔" : ""; ui::MenuItem::step(); }
        };
        struct BoolToggle : ui::MenuItem {
            int* target = nullptr;
            void onAction(const event::Action&) override { if (target) *target = (*target ? 0 : 1); }
            void step() override { rightText = (target && *target) ? "✔" : ""; ui::MenuItem::step(); }
        };

        menu->addChild(createSubmenuItem("Poly Voices", "", [=](ui::Menu* sub) {
            sub->addChild(new ui::MenuLabel);
            auto* l = new ui::MenuLabel; l->text = "Active Voices (1 = mono only)"; sub->addChild(l);
            const char* labels[] = {"1 (mono)", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16"};
            for (int v = 0; v <= 15; ++v) {
                auto* it = createMenuItem<IntItem>(labels[v]);
                it->module = m;
                it->target = &m->engine.numPolyVoices;
                it->value  = v;
                sub->addChild(it);
            }
            sub->addChild(new ui::MenuSeparator);
            auto* note = new ui::MenuLabel;
            note->text = "Requires PolyVoice expander(s) for outputs";
            sub->addChild(note);
        }));

        menu->addChild(createSubmenuItem("Sequencer Modes", "", [=](ui::Menu* sub) {
            { auto* l = new ui::MenuLabel; l->text = "Operating Mode"; sub->addChild(l);
              // MODE_COLLAPSE_6_TO_3: three timing origins; pitch origin is the q-mix axis.
              const char* n[] = {"Clock (gen rhythm)","Gate (your events)","Phase (your time-base)"};
              for (int v=0;v<3;++v){auto* it=createMenuItem<IntItem>(n[v]);it->module=m;it->target=&m->modeSelect;it->value=v;sub->addChild(it);} }


            sub->addChild(new ui::MenuSeparator);

            struct RMI : ui::MenuItem { Monsoon* module=nullptr; int value=0;
              void onAction(const event::Action&) override { if(module) module->switchRhythmMode(); }
              void step() override { if(module) rightText=(module->rhythmMode==value)?"✔":""; ui::MenuItem::step(); } };
            { auto* l = new ui::MenuLabel; l->text = "Rhythm Mode"; sub->addChild(l);
              auto* it0=createMenuItem<RMI>("Dice (static)"); it0->module=m; it0->value=0; sub->addChild(it0);
              auto* it1=createMenuItem<RMI>("Realtime");      it1->module=m; it1->value=1; sub->addChild(it1); }

            sub->addChild(new ui::MenuSeparator);

            struct MMI : ui::MenuItem { Monsoon* module=nullptr; int value=0;
              void onAction(const event::Action&) override { if(module) module->switchMelodyMode(); }
              void step() override { if(module) rightText=(module->melodyMode==value)?"✔":""; ui::MenuItem::step(); } };
            { auto* l = new ui::MenuLabel; l->text = "Melody Mode"; sub->addChild(l);
              auto* it2=createMenuItem<MMI>("Dice (static)"); it2->module=m; it2->value=0; sub->addChild(it2);
              auto* it3=createMenuItem<MMI>("Realtime");      it3->module=m; it3->value=1; sub->addChild(it3); }

            sub->addChild(new ui::MenuSeparator);

            struct QMI : ui::MenuItem { Monsoon* module=nullptr; int value=0;
              void onAction(const event::Action&) override { if(module) module->switchQmixMode(); }
              void step() override { if(module) rightText=(module->qmixMode==value)?"✔":""; ui::MenuItem::step(); } };
            { auto* l = new ui::MenuLabel; l->text = "Q-Mix Mode"; sub->addChild(l);
              auto* it4=createMenuItem<QMI>("Dice (static)"); it4->module=m; it4->value=0; sub->addChild(it4);
              auto* it5=createMenuItem<QMI>("Realtime");      it5->module=m; it5->value=1; sub->addChild(it5); }

            sub->addChild(new ui::MenuSeparator);

            {
                auto* l = new ui::MenuLabel; l->text = "Mute Behavior"; sub->addChild(l);
                sub->addChild(createBoolPtrMenuItem("Restart on unmute", "", &m->restartOnUnmute));
                sub->addChild(createBoolPtrMenuItem("Inverted Mute logic (GATE 2)", "", &m->invertMuteLogic));
            }

            sub->addChild(new ui::MenuSeparator);

            {
                auto* l = new ui::MenuLabel; l->text = "Reseed Policy"; sub->addChild(l);
                sub->addChild(createBoolPtrMenuItem("Reseed on restart", "", &m->reseedOnRestart));
            }

            sub->addChild(new ui::MenuSeparator);

            {
                // PHASE DRIVE origin (test_phase_initial_sync part C): absolute (default)
                // follows the ramp's absolute position — ramp at 50% IS step 9 of 16, good
                // for scrubbing to a song position. Relative measures from the ramp's value
                // at reset, so reset lands on pattern start wherever the ramp sits — two
                // Monsoons on a shared reset start step-synced from any ramp position.
                // Scrubbing (relative ramp movement) is identical in both.
                auto* l = new ui::MenuLabel; l->text = "Phase Drive"; sub->addChild(l);
                sub->addChild(createBoolPtrMenuItem("Relative origin (reset = pattern start)", "",
                                                    &m->phase.relativeOrigin));
            }
        }));

        // menu->addChild(createSubmenuItem("DNA Rotation", "", [=](ui::Menu* sub) {
        //     auto addRot = [=](ui::Menu* m, const char* label, std::function<void(int)> func) {
        //         m->addChild(createSubmenuItem(label, "", [=](ui::Menu* s) {
        //             s->addChild(createMenuItem("Rotate Forward (+1)", "", [=]() { func(1); }));
        //             s->addChild(createMenuItem("Rotate Backward (-1)", "", [=]() { func(-1); }));
        //         }));
        //     };

        //     addRot(sub, "Rhythm (Gates/Rests)", [=](int s) { m->rotateRhythm(s); }); // Individual
        //     addRot(sub, "Variation (Lengths)", [=](int s) { m->rotateVariation(s); });
        //     addRot(sub, "Legato/Tie", [=](int s) { m->rotateLegato(s); });
        //     sub->addChild(new ui::MenuSeparator);
        //     addRot(sub, "Melody (Pitch)", [=](int s) { m->rotateMelody(s); }); // Individual
        //     addRot(sub, "Octave", [=](int s) { m->rotateOctave(s); });
        //     sub->addChild(new ui::MenuSeparator);
        //     addRot(sub, "Rotate Rhythm Pattern", [=](int s) { m->rotateRhythmPattern(s); }); // Combined
        //     addRot(sub, "Rotate Melody Pattern", [=](int s) { m->rotateMelodyPattern(s); }); // Combined
        //     sub->addChild(new ui::MenuSeparator);
        //     sub->addChild(createMenuItem("Rotate EVERYTHING (+1)", "", [=]() { 
        //         m->rotateRhythmPattern(1); m->rotateMelodyPattern(1);
        //     }));
        //     sub->addChild(new ui::MenuSeparator);
        //     sub->addChild(createMenuItem("Scramble Rhythm DNA", "", [=]() { m->dnaManager.scrambleRhythmGroup(); }));
        //     sub->addChild(createMenuItem("Scramble Melody DNA", "", [=]() { m->dnaManager.scrambleMelodyGroup(); }));
        //     sub->addChild(createMenuItem("Scramble ALL DNA (Remix)", "DNA Remix", [=]() { m->dnaManager.scrambleAll(); }));
        //     sub->addChild(new ui::MenuSeparator);
        //     sub->addChild(createMenuItem("Reset DNA Alignment", "Original Draw", [=]() { m->dnaManager.resetAll(); }));
        // }));

        menu->addChild(createSubmenuItem("CV Assign", "", [=](ui::Menu* sub) {
            { auto* l = new ui::MenuLabel; l->text = "CV IN 1"; sub->addChild(l);
              const char* n[] = {"Add Seq","Transpose Seq","Mod Range LO","Mod Range HI","BPM Mod"}; // Added BPM Mod
              for (int v=0;v<5;++v){auto* it=createMenuItem<IntItem>(n[v]);it->module=m;it->target=&m->cv1Mode;it->value=v;sub->addChild(it);} }
            sub->addChild(new ui::MenuSeparator);
            { auto* l = new ui::MenuLabel; l->text = "CV IN 2 (mono)"; sub->addChild(l);
              // A SINGLE radio (mutually exclusive; MODE_COLLAPSE_6_TO_3 §"CV2 role clash"): CV2 is
              // EITHER a Big-5 modulation target (0..4) OR "Quantiser in" (5 = the mono quantise-pitch
              // input; q-mix quantises it, and CV2 does NOT modulate). Default 5 (quantiser in).
              const char* n[] = {"Note value","Variation","Legato","Rest","Accent","Quantiser in"};
              for (int v=0;v<6;++v){auto* it=createMenuItem<IntItem>(n[v]);it->module=m;it->target=&m->cv2Mode;it->value=v;sub->addChild(it);} }
            sub->addChild(new ui::MenuSeparator);
            { auto* l = new ui::MenuLabel; l->text = "CV IN 3 (assignable mod)"; sub->addChild(l);
              const char* n[] = {"Rhythm slew","Melody slew","Rhythm A>B mix","Melody A>B mix"};
              for (int v=0;v<4;++v){auto* it=createMenuItem<IntItem>(n[v]);it->module=m;it->target=&m->cv3Target;it->value=v;sub->addChild(it);} }
        }));

        menu->addChild(createSubmenuItem("Gate Assign", "", [=](ui::Menu* sub) {
            { auto* l = new ui::MenuLabel; l->text = "Gate 1 Assignment"; sub->addChild(l);
              const char* n1[] = {"Toggle Dice R","Re-dice R","Re-dice M","Restart"};
              for (int v=0;v<4;++v){auto* it=createMenuItem<IntItem>(n1[v]);it->module=m;it->target=&m->gate1Assign;it->value=v;sub->addChild(it);} }
            sub->addChild(new ui::MenuSeparator);
            { auto* l = new ui::MenuLabel; l->text = "Gate 2 Assignment"; sub->addChild(l);
              const char* n2[] = {"Toggle Dice M","Re-dice M","Mute","Restart"};
              for (int v=0;v<4;++v){auto* it=createMenuItem<IntItem>(n2[v]);it->module=m;it->target=&m->gate2Assign;it->value=v;sub->addChild(it);} }
            sub->addChild(new ui::MenuSeparator);
            { auto* l = new ui::MenuLabel; l->text = "Gate 3 (assignable mod)"; sub->addChild(l);
              const char* n3[] = {"Re-dice rhythm","Re-dice melody","Re-dice q-mix",
                                  "Toggle rhythm dice\u2194live","Toggle melody dice\u2194live","Toggle q-mix dice\u2194live",
                                  "Toggle reseed-on-restart"};
              for (int v=0;v<7;++v){auto* it=createMenuItem<IntItem>(n3[v]);it->module=m;it->target=&m->gate3Target;it->value=v;sub->addChild(it);} }
        }));

        menu->addChild(createSubmenuItem("Probability outs", "", [=](ui::Menu* sub) {
            sub->addChild(createMenuLabel("Sands visual expander CV outs"));
            sub->addChild(createIndexSubmenuItem("Output range",
                {"0-1 V", "0-5 V", "0-10 V"},
                [=]() { return m->probOutScale; },
                [=](int i) { m->probOutScale = i; }));
            sub->addChild(createIndexSubmenuItem("Output mode",
                {"Continuous", "Sample & hold (per step)"},
                [=]() { return m->probOutSampleHold ? 1 : 0; },
                [=](int i) { m->probOutSampleHold = (i == 1); }));
        }));

        menu->addChild(createSubmenuItem("Scales", "", [=](ui::Menu* sub) {
            sub->addChild(createBoolMenuItem("Lock Scale Notes", "",
                [=]() { return m->scaleManager ? m->scaleManager->lockScaleNotes : false; },
                [=](bool v) { if (m->scaleManager) { m->scaleManager->lockScaleNotes = v; m->scaleManager->updateScaleMask(); } }
            ));
            // MONSOON_SCALE_AUTHORING: clear the hand-authored band mask (the band's all-off guard means
            // it can't be cleared by de-selecting every degree — this is the escape hatch back to the
            // factory scale / all-12). Disabled/greyed when nothing is authored.
            {
                auto* clear = createMenuItem("Clear authored scale", "",
                    [=]() { if (m->scaleManager) m->scaleManager->clearAuthoredMask(); });
                clear->disabled = !(m->scaleManager && m->scaleManager->authoredValid);
                sub->addChild(clear);
            }
            // MONSOON_SCALE_AUTHORING: LOAD a scale .dmtune → authoredMask (the read side of Save
            // below; a Monsoon can round-trip the files it writes). Any .dmtune works — only enabled[]
            // is used (cents ignored, Monsoon is 12-TET); n must be 12.
            sub->addChild(createMenuItem("Load scale .dmtune…", "", [=]() {
                if (!m->scaleManager) return;
                osdialog_filters* filters = osdialog_filters_parse("dot.modular Tuning:dmtune");
                char* path = osdialog_file(OSDIALOG_OPEN, nullptr, nullptr, filters);
                osdialog_filters_free(filters);
                if (!path) return;
                std::string pathStr = path;
                std::free(path);
                auto p = dotModular::loadTuningPreset(pathStr,
                    [](int n){ return n == 12; },
                    "This .dmtune isn't a 12-note scale (Monsoon is 12-TET).");
                if (!p.ok()) { osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK, p.errorMessage.c_str()); return; }
                uint16_t mask = 0;
                for (int i = 0; i < 12; ++i) if (p.enabled[i]) mask |= (1u << i);
                if (mask == 0) mask = 0x0001;               // never a silent scale
                // TONIC_TRANSPOSE: a transposable file stores a ROOT-RELATIVE mask (tonic at bit 0) —
                // load it relative so the live root transposes it. Non-transposable → absolute (WYSIWYG).
                m->scaleManager->setAuthoredMask(mask, /*relative=*/p.transposable);
                m->scaleManager->authoredName = p.name;   // carry the file's label into the module
            }));
            // MONSOON_SCALE_AUTHORING: name the authored scale (written to a saved .dmtune's "name",
            // and round-tripped on load). Minimal in-menu text field: it mirrors its text into
            // authoredName every frame (base ui::TextField has no change callback in this SDK).
            {
                struct ScaleNameField : ui::TextField {
                    ScaleManager* sm = nullptr;
                    void step() override {
                        ui::TextField::step();
                        if (sm) sm->authoredName = text;
                    }
                };
                sub->addChild(createMenuLabel("Scale name"));
                auto* nameField = new ScaleNameField;
                nameField->box.size = Vec(160.f, 24.f);
                nameField->placeholder = "Scale name…";
                nameField->sm = m->scaleManager.get();
                nameField->text = m->scaleManager ? m->scaleManager->authoredName : "";
                sub->addChild(nameField);
            }
            // MONSOON_SCALE_AUTHORING Phase C: save the CURRENT scale mask as a scale-only .dmtune
            // (n=12, cents = implied 12-TET, enabled = the active mask). This is the file a regular
            // Shophouse can then load into a slot. Works whether the mask is hand-authored OR a factory
            // scale (D3: a valid full 12-TET .dmtune Colonnades can also read, tagged scaleOnly).
            sub->addChild(createMenuItem("Save scale as .dmtune…", "", [=]() {
                if (!m->scaleManager) return;
                osdialog_filters* filters = osdialog_filters_parse("dot.modular Tuning:dmtune");
                char* path = osdialog_file(OSDIALOG_SAVE, nullptr, "scale.dmtune", filters);
                osdialog_filters_free(filters);
                if (!path) return;
                std::string pathStr = path;
                std::free(path);
                if (pathStr.size() < 7 || pathStr.substr(pathStr.size() - 7) != ".dmtune")
                    pathStr += ".dmtune";
                dotModular::TuningPreset p;
                p.n = 12;
                // TONIC_TRANSPOSE STEP 4: if a tonic is designated, save the mask ROOT-RELATIVE (tonic
                // rotated to degree 0) + transposable flag, so it reloads as a transposable scale (no
                // absolute root in the file). No tonic → save the sounding mask absolute (not flagged).
                auto* sm = m->scaleManager.get();
                uint16_t mask;
                if (sm->hasTonic()) {
                    mask = dotModular::normaliseToTonic(sm->activeScaleMask, sm->tonicPitchClass());
                    p.transposable = true;
                } else {
                    mask = sm->activeScaleMask;
                }
                for (int i = 0; i < 12; ++i) {
                    p.cents[i]   = i * 100.f;          // implied 12-TET (scale-only subset, D3)
                    p.enabled[i] = (mask & (1u << i)) != 0;
                }
                p.scaleOnly = true;                    // UI hint only; still a valid full .dmtune
                p.name = sm->authoredName.empty() ? "Monsoon scale" : sm->authoredName;
                if (!dotModular::saveTuningPreset(pathStr, p))
                    osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK,
                                     ("Could not write file: " + pathStr).c_str());
            }));
            sub->addChild(new ui::MenuSeparator);

            sub->addChild(createSubmenuItem("Root Note", "Set the scale root", [=](ui::Menu* rootMenu) {
                const char* noteNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
                for (int i = 0; i < 12; i++) {
                    struct RootItem : ui::MenuItem {
                        Monsoon* module; int value;
                        void onAction(const event::Action&) override { 
                            if (module->scaleManager) { module->scaleManager->scaleRoot = value; module->scaleManager->updateScaleMask(); }
                        }
                        void step() override { rightText = (module->scaleManager && module->scaleManager->scaleRoot == value) ? "✔" : ""; ui::MenuItem::step(); }
                    };
                    auto* it = createMenuItem<RootItem>(noteNames[i]);
                    it->module = m; it->value = i;
                    rootMenu->addChild(it);
                }
            }));

            sub->addChild(createSubmenuItem("Scale Type", "Choose scale", [=](ui::Menu* typeMenu) {
                int scaleIdx = 0;
                for (const auto& scale : MONSOON_SCALES) {
                    struct ScaleItem : ui::MenuItem {
                        Monsoon* module; ScaleType scale; int index;
                        void onAction(const event::Action&) override {
                            if (module->scaleManager) { module->scaleManager->lastSelectedScale = index; module->scaleManager->updateScaleMask(); }
                        }
                        void step() override {
                            // Chromatic (index 0) is the DEFAULT scale: a fresh/unset Monsoon
                            // (lastSelectedScale = -1) falls through the mask arbiter to all-12,
                            // byte-identical to selecting Chromatic, so show it as checked. The
                            // no-preference quantiser/generative fallback snaps to this scale.
                            const bool sel = module->scaleManager &&
                                (module->scaleManager->lastSelectedScale == index ||
                                 (index == 0 && module->scaleManager->lastSelectedScale < 0));
                            rightText = sel ? "✔" : "";
                            ui::MenuItem::step();
                        }
                    };
                    auto* it = createMenuItem<ScaleItem>(scale.name);
                    it->module = m; it->scale = scale; it->index = scaleIdx++;
                    typeMenu->addChild(it);
                }
            }));
        }));

        menu->addChild(createSubmenuItem("Note Division and Clock", "", [=](ui::Menu* sub) {
            { auto* l = new ui::MenuLabel; l->text = "Note Variation"; sub->addChild(l);
              struct MaskItem : ui::MenuItem { Monsoon* module=nullptr; int bit=0;
                void onAction(const event::Action&) override { if(module) module->noteVariationMask ^= (1<<bit); }
                void step() override { rightText=(module&&(module->noteVariationMask&(1<<bit)))?"✔":""; ui::MenuItem::step(); } };
              auto add=[&](const char* t,int b){auto* it=createMenuItem<MaskItem>(t);it->module=m;it->bit=b;sub->addChild(it);};
              // DOTTED BUILD (spec v3): per-value toggles, bits 3..7 — individual
              // like the legacy triplets, all DEFAULT OFF (existing patches
              // byte-identical until flipped). A dotted/triplet BASE note always
              // plays (varyNoteIndex keeps the base rung regardless of its bit).
              add("Allow 1/4T",0); add("Allow 1/8T",1); add("Allow 1/16T",7);
              add("Allow 1/32",2);
              add("Allow 1/2.",3); add("Allow 1/4.",4); add("Allow 1/8.",5); add("Allow 1/16.",6); }
            sub->addChild(new ui::MenuSeparator);
            { auto* l = new ui::MenuLabel; l->text = "PPQN"; sub->addChild(l);
              struct PItem : ui::MenuItem { Monsoon* module=nullptr; int value=4;
                void onAction(const event::Action&) override { if(module) module->ppqnSetting=value; }
                void step() override { if(module) rightText=(module->ppqnSetting==value)?"✔":""; ui::MenuItem::step(); } };
              // PPQN: 24 / 48 (CC_PROMPT_PPQN_48 — re-arms the decision the PPQN_48_96_NOT_SAFE
              // doc parked). A STEP is PULSES_PER_STEP (6) pulses, FIXED: at 24 a step is a
              // 1/16, at 48 it is a 1/32 — the step rate doubles at the same BPM, nothing
              // double-speeds (the external clock multiplies ×ppqn/24, the internal clock
              // subdivides the 1/16 into ppqn/4 pulses). All 13 note values resolve at both
              // settings (integer pulse counts); 96 is out of scope. PPQN is SAVED in the
              // patch (ppqnSetting round-trips raw) and restored on load.
              for (int v : {24, 48}){auto* it=createMenuItem<PItem>(string::f("%d",v).c_str());it->module=m;it->value=v;sub->addChild(it);} }
        }));

        // ── Spread target modes (SPREAD_TARGET_MODES.md "Per-lane menu (Rodney)").
        // Per-lane submenu: Target radio (Anchor V1 / Follow CA), per-mode defaults
        // (-1/0/+1), apply-on-mode-change toggle, apply-now action. "Needs a CA" advisory
        // cue (greyed text, still selectable — persisted). Module-level apply-to-all.
        {
            const char* const* laneNames = dotModular::SandsLaneNames::EDITOR_LONG;
            bool caReachable = (m->expanderManager.cachedChangeAlleyV2 != nullptr);
            menu->addChild(createSubmenuItem("Spread target", "", [=](ui::Menu* sub) {
                for (int lane = 0; lane < 7; ++lane) {   // 7 = POLY_LANES (REST/MEL/OCT/ACC/QMIX/VAR/LEG)
                    sub->addChild(createSubmenuItem(laneNames[lane], "", [=](ui::Menu* lm) {
                        // ── Target radio ──
                        { auto* l = new ui::MenuLabel; l->text = "Target"; lm->addChild(l); }
                        lm->addChild(createCheckMenuItem("Anchor V1", "",
                            [=]() { return m->getSpreadTargetMode(lane) == 0; },
                            [=]() { m->setSpreadTargetModeAndApply(lane, 0); }));
                        // Follow CA: advisory text if no CA reachable, but still selectable.
                        std::string caLabel = "Follow CA";
                        if (!caReachable) caLabel += " \xe2\x80\x94 needs a Change Alley in the chain";
                        lm->addChild(createCheckMenuItem(caLabel.c_str(), "",
                            [=]() { return m->getSpreadTargetMode(lane) == 1; },
                            [=]() { m->setSpreadTargetModeAndApply(lane, 1); }));

                        lm->addChild(new ui::MenuSeparator);

                        // ── Default when Anchor V1: -1 / 0 / +1 ──
                        { auto* l = new ui::MenuLabel; l->text = "Default when Anchor V1"; lm->addChild(l); }
                        { const char* dl[] = {"-1 (oppose)", "0 (independent)", "+1 (follow)"};
                          const float dv[] = {-1.f, 0.f, 1.f};
                          for (int i = 0; i < 3; ++i) { float v = dv[i];
                              lm->addChild(createCheckMenuItem(dl[i], "",
                                  [=]() { return m->getSpreadDefault(lane, 0) == v; },
                                  [=]() { m->setSpreadDefault(lane, 0, v); })); } }

                        lm->addChild(new ui::MenuSeparator);

                        // ── Default when Follow CA: -1 / 0 / +1 ──
                        { auto* l = new ui::MenuLabel; l->text = "Default when Follow CA"; lm->addChild(l); }
                        { const char* dl[] = {"-1 (oppose)", "0 (independent)", "+1 (follow)"};
                          const float dv[] = {-1.f, 0.f, 1.f};
                          for (int i = 0; i < 3; ++i) { float v = dv[i];
                              lm->addChild(createCheckMenuItem(dl[i], "",
                                  [=]() { return m->getSpreadDefault(lane, 1) == v; },
                                  [=]() { m->setSpreadDefault(lane, 1, v); })); } }

                        lm->addChild(new ui::MenuSeparator);

                        // ── Apply default on mode change (toggle, default ON) ──
                        lm->addChild(createCheckMenuItem("Apply default on mode change", "",
                            [=]() { return m->getSpreadApplyOnModeChange(lane); },
                            [=]() { m->setSpreadApplyOnModeChange(lane, !m->getSpreadApplyOnModeChange(lane)); }));

                        // ── Apply default now (uses current mode's default) ──
                        {
                            uint8_t curMode = m->getSpreadTargetMode(lane);
                            float curDef = m->getSpreadDefault(lane, curMode);
                            const char* modeName = (curMode == 1) ? "Follow CA" : "Anchor V1";
                            std::string lbl = rack::string::f("Apply default now (%s: %+.0f)", modeName, curDef);
                            lm->addChild(createMenuItem(lbl.c_str(), "", [=]() { m->applySpreadDefault(lane); }));
                        }

                        // ── Advisory: Follow-CA with zero spread ──
                        if (m->getSpreadTargetMode(lane) == 1) {
                            bool allZero = true;
                            for (int slot = 0; slot < 16; ++slot)
                                if (m->getSpread(slot, lane) != 0.f) { allZero = false; break; }
                            if (allZero) {
                                auto* note = new ui::MenuLabel;
                                note->text = "Follow CA \xe2\x80\x94 spread is 0, so pins have no effect";
                                lm->addChild(note);
                            }
                        }
                    }));
                }
                sub->addChild(new ui::MenuSeparator);
                // ── Module-level: apply each lane's own current-mode default ──
                sub->addChild(createMenuItem("Apply defaults to all lanes", "",
                    // ALL lanes means all seven -- the panel carries param_spr_0..6 and the
                    // store is 7 wide. This ran to 5, so the item did not do what it said for
                    // VARIATION and LEGATO.
                    [=]() { for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) m->applySpreadDefault(l); }));
            }));
        }

        // ── §14 SET INDICES — the context menu is the ONLY index UI (Rodney: "No
        // new knobs on monsoon. Context menu choice for index only."). The two
        // ENGINE params (PHASE_SET_PARAM / SUBPHASE_SET_PARAM — the landed routing
        // reads them at the Control-tier tick, round+clamp, so a pick lands at a
        // block boundary like every set change) carry NO panel widget; Rack
        // auto-persists the params, so the picks save with the patch. INDEX ONLY:
        // the sets themselves are authored on the Sands PHASE DIST subpanel (the
        // store's owner), never here.
        {
            menu->addChild(createSubmenuItem("Phase-distortion sets", "", [=](ui::Menu* sub) {
                sub->addChild(createMenuLabel("Which store set distorts each tier"));
                // ── the phase tier's set index, 1..8 (radio) ──
                sub->addChild(createSubmenuItem("Phase set", "", [=](ui::Menu* sm) {
                    for (int i = 1; i <= 8; ++i) {
                        sm->addChild(createCheckMenuItem(rack::string::f("Set %d", i).c_str(), "",
                            [=]() { return (int)std::lround(m->params[MonsoonIds::PHASE_SET_PARAM].getValue()) == i; },
                            [=]() { m->params[MonsoonIds::PHASE_SET_PARAM].setValue((float)i); }));
                    }
                }));
                // ── the subphase tier's set index, 1..8 (radio) ──
                sub->addChild(createSubmenuItem("Subphase set", "", [=](ui::Menu* sm) {
                    for (int i = 1; i <= 8; ++i) {
                        sm->addChild(createCheckMenuItem(rack::string::f("Set %d", i).c_str(), "",
                            [=]() { return (int)std::lround(m->params[MonsoonIds::SUBPHASE_SET_PARAM].getValue()) == i; },
                            [=]() { m->params[MonsoonIds::SUBPHASE_SET_PARAM].setValue((float)i); }));
                    }
                }));
                sub->addChild(new ui::MenuSeparator);
                // The advisory cue (greyed label, the Spread-target idiom): where the
                // sets are authored — INDEX ONLY here, per Rodney.
                sub->addChild(createMenuLabel("Author the sets on the PHASE DIST subpanel"));
            }));
        }
    }