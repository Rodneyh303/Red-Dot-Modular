#pragma once
// SandsFold — the fold container, rebuilt on ControlSite (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE
// step 1b §5, grown in step 2 Part Two). Same slug as the deleted spike; no backward
// compatibility for saved patches (CLAUDE.md). It now hosts TWO bands: the Macro host band
// (the lane editor + the global CV/direction/warp controls, pinned left) and the Distribution
// band to its right, both through the shared builders and the container bases in
// src/ui/FoldContainer.hpp. This is the first two-band container, so it is the first real test
// of FoldPlacementCore, the frozen port union and the column reflow together. The Sends band
// returns in step 4.
//
// Everything specific to this container is here — which bands it has, their port bases, its
// default width and its title. The Macro group role (the bands write the GLOBAL rows) lives in
// each descriptor's macroRole, not here. The width law, the resize + neighbour push, the
// exact-restore undo and the procedural background all live in the reusable bases, each pinned
// by its own suite (FoldPanelWidthCore / FoldBandSetCore / FoldBandLayoutCore / FoldPlacementCore
// / FoldPortPlanCore + FoldColumnGroupCore).
//
// CANNOT VERIFY HERE (the Rack feel-test list): the controls reading/writing the same store as
// the standalone; the Macro lane editor actually updating (the feed); rows level across the two
// bands (2a's ladder fix); column hide/show reflow with two bands; cables surviving save/load;
// opening it with no Monsoon and no Macro in the chain (the 2026-12-05 crash case).
#include <rack.hpp>
#include <vector>
#include "ui/FoldContainer.hpp"
#include "SandsMacroHostBand.hpp"
#include "SandsDistributionBand.hpp"
#include "dsp/MacroTierSurface.hpp"   // the surface this container presents for its Macro host band
#include "SandsMacroIds.hpp"          // kMacroHostInBase — the band's base in the container port union

// THE NAME — ONE constant (Singapore-geography naming is brand identity; the slug lives here).
constexpr const char* kSandsFoldSlug = "SandsFold";

// Derives MacroTierSurface on SandsFold, NOT on ContainerModule. The expander scan claims the
// Macro tier by dynamic_cast<redDot::MacroTierSurface*> on the chain MODULE
// (MonsoonExpanderManager.hpp:307), and a band is a widget the scan never sees, so the module
// must answer the surface on the band's behalf. Without it, cachedMacroSandsVisual stayed null
// on a fold and publishGlobalProduce_ returned on its first line -- the "lane lengths stuck at
// 16, spread knobs do nothing" report. It is on SandsFold and not on the base because the cast
// succeeds on TYPE, not on state: a future container that hosts no Macro band must not answer
// the tier, and a deriving ContainerModule would make every fold claim it.
struct SandsFold : redDot::fold::ContainerModule, redDot::MacroTierSurface {
    // The group's bands, held by value and exposed as a pointer list so their lifetime is the
    // module's. The Macro host is FIRST in the list, so the port plan hands it inBase 0 / outBase
    // 0 and Distribution starts at input 39 — the frozen union (SandsMacroIds' old 95 in / 7
    // out). The ctor bases below are cross-checked against the plan in declarePorts, so a wrong
    // base here no-ops that band's port naming loudly rather than mis-wiring a cable.
    redDot::FoldBand macroHost{ redDot::kSandsMacroHostDescriptor,
                                /*bandId=*/0, /*inBase=*/0,  /*outBase=*/0 };
    redDot::FoldBand distribution{ redDot::kSandsDistributionDescriptor,
                                /*bandId=*/1, /*inBase=*/39, /*outBase=*/7 };
    std::vector<redDot::fold::IFoldBand*> bandList;

    const std::vector<redDot::fold::IFoldBand*>& allBands() const override { return bandList; }

    // The chrome left of the FIRST band: a band's relative stations land back on the panel's
    // absolute mm when offset by this, so the Macro band's leftmost CV jack sits at its authored
    // 6 mm. The leftmost band is the Macro host now, so this follows its origin, not
    // Distribution's — the clipped-SVG art aligns with the controls only when they agree.
    float basePx() const override { return rack::mm2px(redDot::sandsMacroHost::ORIGIN_MM); }

    // 40 HP asked, clamped up to whatever the enabled set needs. Both bands shown, that is the
    // full two-panel width (~98 HP), so this opens showing everything.
    int defaultHp() const override { return redDot::fold::clampHp(40, minContentHp()); }

    void onReset() override {
        enabledBands.clear();
        enabledBands.push_back(macroHost.bandId());
        enabledBands.push_back(distribution.bandId());
        ensureAlwaysOnBands();
        panelHp = defaultHp();
    }

    json_t* dataToJson() override { return foldStateToJson(); }
    void dataFromJson(json_t* rootJ) override { foldStateFromJson(rootJ); }

    SandsFold() {
        // The Macro group's global warp/direction rows are declared by each descriptor's
        // macroRole, not stored here: the role belongs to the group that hosts the band.

        // ORDER MATTERS twice over. (1) config() sizes the port space from the list, so it is
        // filled FIRST. (2) The ORDER in the list is the port-plan order: the Macro host must
        // come before Distribution so it takes inputs 0..38 / outputs 0..6 and Distribution
        // starts at input 39 — the frozen union that saved cables key against.
        bandList.push_back(&macroHost);
        bandList.push_back(&distribution);
        config(0, unionInCount(), unionOutCount(), 0);   // no params of its own (the de-param law)
        declareAllPorts();                               // each band names its own jacks
        onReset();
    }

    // ── MacroTierSurface — the three ports the manager reads off the host ────────────────
    // The scratchpad arrays (macroBase / spreadEffective / …) are inherited from the surface
    // and the manager writes them back here, exactly as on the standalone; the fold has nothing
    // of its own to recompute (see dsp/MacroTierSurface.hpp). Only the CV jacks are host-specific.

    // The hosting module, for lookupMonsoon and identity compares.
    rack::engine::Module* asModule() override { return this; }

    // The Macro host band is band 0 at inBase 0 (SandsMacroIds.hpp:54), so its jacks are the
    // container inputs [kMacroHostInBase, +kMacroHostIn) in the standalone's own order. The id
    // functions are StraitsMacroVisualIds' — the SAME numbering the standalone uses, not a second
    // copy — offset by the band's base in the container union. kMacroHostInBase is 0 today, so the
    // ids coincide with the standalone's; the offset is written out so the mapping stays right if
    // the band ever moves, and test_sands_fold_macro_surface trips the moment that base is perturbed.
    rack::engine::Input* macroCvPort(int lane, int param) override {
        const int id = redDot::sandsMacro::kMacroHostInBase
                     + StraitsMacroVisualIds::macroCvId(lane, param);
        if (id < 0 || id >= (int)inputs.size()) return nullptr;
        return &inputs[id];
    }

    rack::engine::Input* macroVoiceLorCvPort(int item) override {
        const int id = redDot::sandsMacro::kMacroHostInBase
                     + StraitsMacroVisualIds::vlCvId(item);
        if (id < 0 || id >= (int)inputs.size()) return nullptr;
        return &inputs[id];
    }
};

// the model pointer (defined in src/SandsFold.cpp; declared here and re-exported via Monsoon.hpp,
// the extern family plugin.cpp reaches)
extern rack::plugin::Model* modelSandsFold;
