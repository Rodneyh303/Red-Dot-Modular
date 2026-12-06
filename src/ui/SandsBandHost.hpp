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

#include "FoldContainer.hpp"               // redDot::fold::ContainerWidget
#include "SvgPanelKit.hpp"                 // Compose<ShapeQuery, Bind>
#include "StoreBound.hpp"                  // redDot::StoreKnob<Monsoon>
#include "../Monsoon.hpp"                  // Monsoon (slotLiveFrom reads the displayed voice)
#include "../SandsDistributionExpander.hpp" // SandsDistributionIds (LANES / PARAMS_PER_LANE)

namespace redDot {

struct SandsBandHostWidget : redDot::fold::ContainerWidget,
    dotModular::Compose<SandsBandHostWidget, dotModular::ShapeQuery, dotModular::Bind> {

    static constexpr int LANES = SandsDistributionIds::LANES;
    static constexpr int NPAR  = SandsDistributionIds::PARAMS_PER_LANE;

    // The builder's registry: the P1/P2 knobs it re-windows on a warp-kind flip. A band that
    // places no knobs leaves these null. (One registry per container — fine while one band uses
    // it; a second knob-placing band on the same container is step 2+.)
    redDot::StoreKnob<Monsoon>* knobs_[LANES][NPAR] = {};

    // Lane-focus state the builder wires into the focus dots. UI-only (the standalone's rule): a
    // VIEW choice, not musical state, so it is not a store field and not persisted.
    int  editorLane_ = 0;
    bool themeLight_ = false;

    // The shared voice selection, READ not owned — the SAME law the standalone widget applies
    // (PatternEngine::displayedVoice is the shared state the voice tabs publish). The builder
    // resolves the slot through this at every knob access, so it tracks a voice switch live.
    static int slotLiveFrom(Monsoon* m) { return m ? m->engine.pe.displayedVoice().v : 0; }
};

}  // namespace redDot
