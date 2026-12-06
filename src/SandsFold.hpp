#pragma once
// SandsFold — the fold container, rebuilt on ControlSite (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE
// step 1b §5). Same slug as the deleted spike; no backward compatibility for saved patches
// (CLAUDE.md). It hosts ONE band for now, the Distribution band in the Macro role, through the
// shared builder and the container bases in src/ui/FoldContainer.hpp. The Macro host and Sends
// bands return in later steps; this is deliberately the smallest container that exercises the
// descriptor + host + model weave end to end.
//
// Everything specific to this container is here — which band it has, its default width, its
// title, and the group role (Macro: the band writes the GLOBAL warp row). The width law, the
// resize + neighbour push, the exact-restore undo and the procedural background all live in the
// reusable bases, each pinned by its own suite (FoldPanelWidthCore / FoldBandSetCore /
// FoldBandLayoutCore / FoldPlacementCore / FoldPortPlanCore + FoldColumnGroupCore).
//
// CANNOT VERIFY HERE (the Rack feel-test list): the 120 controls reading/writing the same store
// as the standalone; column hide/show reflow; cables surviving save/load; opening it with no
// Monsoon and no Macro in the chain (the 2026-12-05 crash case).
#include <rack.hpp>
#include <vector>
#include "ui/FoldContainer.hpp"
#include "SandsDistributionBand.hpp"

// THE NAME — ONE constant (Singapore-geography naming is brand identity; the slug lives here).
constexpr const char* kSandsFoldSlug = "SandsFold";

struct SandsFold : redDot::fold::ContainerModule {
    // The group's one band, held by value and exposed as a pointer list so its lifetime is the
    // module's. bandId 0 / inBase 0: this container hosts only the Distribution band, so the
    // port plan hands it base 0 — the Macro group's base of 39 was for the host band that ran
    // ahead of it, and there is no host band here. declarePorts cross-checks this base against
    // the plan, so the two cannot drift.
    redDot::FoldBand distribution{ redDot::kSandsDistributionDescriptor, /*bandId=*/0, /*inBase=*/0 };
    std::vector<redDot::fold::IFoldBand*> bandList;

    const std::vector<redDot::fold::IFoldBand*>& allBands() const override { return bandList; }

    // The chrome left of the first band: the band's relative stations land back on the panel's
    // absolute mm when offset by this, so the focus column sits at its authored 12.5 mm.
    float basePx() const override { return rack::mm2px(redDot::sandsDist::ORIGIN_MM); }

    // 40 HP asked, clamped up to whatever the enabled set needs (the Distribution band's content
    // is ~48.75 HP, so this opens at the full-panel width).
    int defaultHp() const override { return redDot::fold::clampHp(40, minContentHp()); }

    void onReset() override {
        enabledBands.clear();
        enabledBands.push_back(distribution.bandId());
        ensureAlwaysOnBands();
        panelHp = defaultHp();
    }

    json_t* dataToJson() override { return foldStateToJson(); }
    void dataFromJson(json_t* rootJ) override { foldStateFromJson(rootJ); }

    SandsFold() {
        // The Macro group's global warp row is declared by kSandsDistributionDescriptor's
        // macroRole, not stored here: the role belongs to the group that hosts the band.

        // ORDER MATTERS: the band list is filled FIRST, because config() sizes the port space
        // from it (unionInCount/unionOutCount walk allBands through the port plan).
        bandList.push_back(&distribution);
        config(0, unionInCount(), unionOutCount(), 0);   // no params of its own (the de-param law)
        declareAllPorts();                               // the band configures its 56 mod inputs
        onReset();
    }
};

// the model pointer (defined in src/SandsFold.cpp; declared here and re-exported via Monsoon.hpp,
// the extern family plugin.cpp reaches)
extern rack::plugin::Model* modelSandsFold;
