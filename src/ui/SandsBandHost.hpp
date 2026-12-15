#pragma once
// SandsBandHostWidget — the fold CONTAINER widget a Sands band hands to the shared builder.
//
// CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b, "and a host". The step-1a builder
// (buildSandsDistributionControls) is templated on its widget W: it writes the knob registry
// (knobs_), reads the lane-focus state (editorLane_ / themeLight_), calls W::slotLiveFrom, and
// issues the kit's own bind*. The STANDALONE's W is SandsDistributionExpanderWidget. A fold band
// needs the same surface on whatever it places into — so this is fold::ContainerWidget with that
// surface added, and a concrete Sands container widget (SandsFoldWidget, later the East one)
// derives from it rather than from ContainerWidget directly.
//
// WHY THE CONTAINER WIDGET ITSELF, not a child adapter the band owns: a port is found at patch
// load through its ModuleWidget (Rack walks the module widget for the PortWidget with that id).
// The standalone band added its jacks as DIRECT children of the container widget for exactly
// that reason; placing them under a band-owned sub-widget risks the load-time walk not finding
// them, and that is a cable-restore regression a unit test cannot catch. So the band places onto
// THIS — the registered module widget — and the builder's addInput/addChild land on it directly.
//
// It loads no panel of its own: ContainerWidget draws the procedural background, and every bind*
// resolves through the band's siteFromBand (SvgPanelKit::kitResolve's siteActive branch), so this
// widget's shapeCache is never read. ShapeQuery is composed only because Bind::kitResolve names
// findNamed in its untaken fallback branch.
//
// ONE surface for all four Sands bands (Distribution, the two hosts, Sends): they differ in what
// the builder places and in the per-frame feed, never in this — which is why the builder is
// W-templated rather than wired to the expander widget. (For now a container hosts one band that
// uses knobs_; a multi-band Sands container sharing this one registry is step 2+ work — see the
// FoldBand notes.)

#include <rack.hpp>
#include <utility>
#include <vector>

#include <functional>

#include "FoldContainer.hpp"               // redDot::fold::ContainerWidget
#include "SvgPanelKit.hpp"                 // Compose<ShapeQuery, Bind>
#include "StoreBound.hpp"                  // redDot::StoreKnob<Monsoon>
#include "SandsEditorFeed.hpp"             // DistEditorViews + WarpCurveEditor (the Distribution band's editor)
#include "../Monsoon.hpp"                  // Monsoon (slotLiveFrom reads the displayed voice)
#include "ModuleLookup.hpp"                // THE lookup authority: redDot::lookupMonsoon
#include "../SandsDistributionExpander.hpp" // SandsDistributionIds (LANES / PARAMS_PER_LANE)
#include <array>

namespace redDot {

struct SandsBandHostWidget : redDot::fold::ContainerWidget,
    dotModular::Compose<SandsBandHostWidget, dotModular::ShapeQuery, dotModular::Bind> {

    static constexpr int LANES = SandsDistributionIds::LANES;
    static constexpr int NPAR  = SandsDistributionIds::PARAMS_PER_LANE;

    // The builder's registry: the P1/P2 knobs it re-windows on a warp-kind flip. A band that
    // places no knobs leaves these null. (One registry per container — fine while one band uses
    // it; a second knob-placing band on the same container is step 2+.)
    redDot::StoreKnob<Monsoon>* knobs_[LANES][NPAR] = {};
    // Per-lane last-seen distribution KIND, for refreshDistKindWindows (ui/SandsDistributionBuild.hpp).
    // -1 = never seen, so the first frame always sets P1/P2's window. The band had the registry
    // above but not this, so nothing ever moved those two knobs' min/max off their construction
    // values -- the 2026-12-10 frozen-P1/P2 + wrong-curve pair.
    std::array<int, LANES> lastKind_ = {-1, -1, -1, -1, -1, -1, -1};

    // The Macro builder's scratch, the SAME surface the standalone widget carries: the left CV-
    // depth knobs (the standalone hides them on the mono tab) and the trimpots that want a spread
    // mod-arc on top (the standalone's flushSpreadArcs reads this). The fold band places the
    // controls but attaches no arcs and hides nothing, so it never reads these — but the shared
    // builder fills them, so the host must have them. The builder clears them at its start, so a
    // band that re-places on every reflow does not accumulate stale pointers here.
    std::vector<rack::Widget*> leftAttenuverters;
    std::vector<std::pair<rack::widget::Widget*, int>> pendingSpreadArcs;

    // Lane-focus state the builder wires into the focus dots. UI-only (the standalone's rule): a
    // VIEW choice, not musical state, so it is not a store field and not persisted.
    int  editorLane_ = 0;

    // themeLight_ now lives on fold::ContainerWidget -- one flag per container, read by the bands.
    // This supplies its value: for a Sands fold the theme is Monsoon's, the same source every
    // standalone Sands panel reads.
    bool hostLightTheme() const override {
        const Monsoon* m = redDot::lookupMonsoon(const_cast<rack::engine::Module*>(module));
        return m && m->lightTheme;
    }

    // The shared voice selection, READ not owned — the SAME law the standalone widget applies
    // (PatternEngine::displayedVoice is the shared state the voice tabs publish). The builder
    // resolves the slot through this at every knob access, so it tracks a voice switch live.
    static int slotLiveFrom(Monsoon* m) { return m ? m->engine.pe.displayedVoice().v : 0; }

    // A hosting band's live lane editor + its voice tabs, when it has one (the Macro host does;
    // Distribution does not). Held as base Widget pointers so this header — and FoldBand through
    // it — stays free of SandsVisualEditorV4.hpp; the band's placeEditor sets them to the
    // concrete widgets and its feed casts back. FoldBand deletes them via its placed_ list on
    // re-layout and nulls these, so the per-frame feed never reads a freed editor. Only one band
    // per container hosts an editor, so one pair of slots is enough.
    rack::widget::Widget* bandEditor_ = nullptr;
    rack::widget::Widget* bandTabs_   = nullptr;

    // The shared Macro builder (buildSandsMacroEditor) constructs the lane editor + voice tabs
    // and hands them here — ONE construction for the standalone and every host band
    // (CC_PROMPT_SANDS_STEP2_FIXUP §1). Taken as base Widget* so this header, and FoldBand
    // through it, stay free of SandsVisualEditorV4; the per-frame feed casts bandEditor_ back.
    // FoldBand pushes them onto placed_ after place() and deletes + nulls them on re-layout.
    void attachMacroVisualEditor(rack::widget::Widget* editor, rack::widget::Widget* tabs) {
        bandEditor_ = editor;
        bandTabs_   = tabs;
    }

    // The Distribution band's permanent curve editor (a WarpCurveEditor, NOT the Macro lane
    // editor — a different type in its own slot, so a Macro-and-Distribution container hosts both
    // at once). Its view objects + change-detector live in bandDistViews_ (the editor borrows
    // them). distRoleOf_ is the band's role, captured at place time: the feed needs it and the
    // feed wrapper is a free function that only gets the host. FoldBand tracks bandDistEditor_ in
    // placed_ and nulls it on re-layout, like the lane editor.
    dotModular::WarpCurveEditor* bandDistEditor_ = nullptr;
    DistEditorViews              bandDistViews_;
    std::function<bool()>        distRoleOf_;
    void attachDistEditor(dotModular::WarpCurveEditor* editor, std::function<bool()> roleOf) {
        bandDistEditor_ = editor;
        distRoleOf_     = std::move(roleOf);
    }
};

}  // namespace redDot
