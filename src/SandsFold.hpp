// SandsFold — the seamless-fold spike, now expressed through the reusable bases.
//
// WAS a bespoke Module + ModuleWidget pair (CC_PROMPT_FOLD_RESIZE_SPIKE.md, the WIDGET HALF).
// FOLD_CONTAINER_ARCHITECTURE build order step 1 is "generalise SandsFold -> ContainerWidget /
// ContainerModule base; re-express the Sends-only fold as ONE BAND through the base
// (behaviour-identical - the regression pin)". This is the result: the width law, the resize and
// its neighbour push, the exact-restore undo and the procedural background all moved into
// redDot::fold::ContainerModule / ContainerWidget (src/ui/FoldContainer.hpp), and the Sends panel
// became redDot::SandsSendsBand (src/SandsSendsBand.hpp).
//
// What SandsFold still owns is only what is SPECIFIC to it: which bands it has, its default
// width, and its own title text. That is the point of the exercise - the next container
// (the Straits group) should be the same three things and nothing more.
//
// Every number still comes from the Rack-free cores, each with its own suite: the width law and
// the resize plan from FoldPanelWidthCore (test_fold_panel_width, test_fold_resize_adjacency,
// test_fold_undo_restore), the set-to-width derivation from FoldBandSetCore (test_fold_band_set),
// the band tiling from FoldBandLayoutCore (test_fold_band_layout). test_sands_fold_width pins
// this module's own round trip and garbage set with independent oracles.
#pragma once
#include <rack.hpp>
#include <vector>
#include "ui/FoldContainer.hpp"
#include "SandsSendsBand.hpp"

// THE NAME — ONE constant (Rodney renames; Singapore-geography naming is brand identity, so the
// slug lives here and nowhere else).
constexpr const char* kSandsFoldSlug = "SandsFold";

struct SandsFold : redDot::fold::ContainerModule {
    // The one band. Held by value and exposed as a pointer list, so the band's lifetime is the
    // module's and the container needs no ownership rules.
    redDot::SandsSendsBand sends;
    std::vector<redDot::fold::IFoldBand*> bandList;

    // ── the geometry constants, kept as aliases ──
    // These were SandsFold's own and are now the BAND's. Aliased rather than deleted because
    // SandsFold.cpp's static_asserts and the subpanel cross-reference comments name them, and a
    // reader coming from the old code should land somewhere true rather than nowhere.
    static constexpr int   LANES = redDot::SandsSendsBand::LANES;
    static constexpr int   NITEM = redDot::SandsSendsBand::NITEM;
    static constexpr int   NTAP  = redDot::SandsSendsBand::NTAP;
    static constexpr int   NPAR  = redDot::SandsSendsBand::NPAR;
    static constexpr float BAND_RIGHT_MM = redDot::SandsSendsBand::BAND_RIGHT_MM;

    const std::vector<redDot::fold::IFoldBand*>& allBands() const override { return bandList; }

    // the container's own chrome: the lane labels sit left of the band, the title above it
    // The band area starts where the first knob column sits, so the band's relative
    // stations land back on the subpanel's absolute mm. Was 16 mm, which neither matched
    // the band's own 20 mm inset nor was ever added to a band position.
    float basePx() const override { return rack::mm2px(redDot::SandsSendsBand::ORIGIN_MM); }

    // the spike's default - 40 HP, clamped to whatever the enabled set needs
    int defaultHp() const override { return redDot::fold::clampHp(40, minContentHp()); }

    void onReset() override {
        enabledBands.clear();
        enabledBands.push_back(redDot::SandsSendsBand::kBandId);
        panelHp = defaultHp();
    }

    json_t* dataToJson() override { return foldStateToJson(); }
    void dataFromJson(json_t* rootJ) override { foldStateFromJson(rootJ); }

    SandsFold() {
        // ORDER MATTERS. The band list is filled FIRST, because config() sizes the port space
        // from it: unionInCount()/unionOutCount() walk allBands() through the port plan. This
        // used to read config(0, 0, 0, 0) with the push_back after it, which was correct only
        // because the Sends band has no ports. Adding Distribution to the group would have left
        // config() reserving 0 inputs while declareAllPorts handed that band a base and a count,
        // and the writes would have gone past the end of the port vector.
        //
        // Still no params and no lights of its own: the de-param law. Those stay literal
        // because they are the container's own business, not a band's.
        bandList.push_back(&sends);
        config(0, unionInCount(), unionOutCount(), 0);
        declareAllPorts();    // the Sends band has none; the call is the contract, not a no-op
        onReset();
    }
};

// the model pointer (defined in src/SandsFold.cpp; declared here beside the model, the
// Monsoon.hpp extern family's convention — plugin.cpp reaches it via Monsoon.hpp)
extern Model* modelSandsFold;
