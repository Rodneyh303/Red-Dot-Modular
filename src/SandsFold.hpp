#pragma once
// SandsFold — the fold container, rebuilt on ControlSite (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE
// step 1b §5, grown in step 2 Part Two). Same slug as the deleted spike; no backward
// compatibility for saved patches (CLAUDE.md). It now hosts THREE bands in the frozen union
// order (SandsMacroIds): the Macro host band (the lane editor + the global CV/direction/warp
// controls, pinned left), the Sends band (98 store-backed knobs, no jacks), and the Distribution
// band, all through the shared builders and the container bases in src/ui/FoldContainer.hpp. It
// exercises FoldPlacementCore, the frozen port union and the column reflow together. The Sends
// band returned in step 4 (CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §2).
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
#include "SandsSendsBand.hpp"
#include "SandsDistributionBand.hpp"
#include "SandsMacroIds.hpp"   // the frozen union: band ids + per-band port bases
#include "dsp/DistributionTierSurface.hpp"   // the distribution tier surface (this container hosts it)

// THE NAME — ONE constant (Singapore-geography naming is brand identity; the slug lives here).
constexpr const char* kSandsFoldSlug = "SandsFold";

// MacroTierSurface is a SECOND base, exactly as on StraitsSandsMacroVisual. The engine reaches
// the Macro tier only through it: MonsoonExpanderManager's hop-through arm claims
// cachedMacroSandsVisual with a dynamic_cast to this type, and without that claim
// MonsoonSandsManager::publishGlobalProduce_ returns on its first line (`if (!macroVis) return;`),
// so every global LOR and spread consumer reads through a null and nothing is published.
//
// That is not hypothetical. The manager's own comment on the claim predicted it -- "the 'lane
// lengths stuck at 16, spread does nothing' report" -- and Rodney hit precisely that on
// 2026-12-11: the fold's Macro spread knob moved, wrote editor.globalSpread through the shared
// builder's bindStoreKnob, and nothing ever read it, because the fold declared a band with
// macroRole true while answering no surface. The claim arm was already correct; the cast had
// nothing to land on.
struct SandsFold : redDot::fold::ContainerModule, redDot::MacroTierSurface,
                   redDot::DistributionTierSurface {
    // The group's bands, held by value and exposed as a pointer list so their lifetime is the
    // module's. Order and bases are the frozen union's (SandsMacroIds), NOT literals: the Macro
    // host is FIRST (inBase 0 / outBase 0), Sends is next but takes NO id (0 jacks, so its base ==
    // Distribution's), and Distribution starts at input 39 / output 7 — the frozen 95 in / 7 out.
    // The ctor bases are cross-checked against the plan in declarePorts, so a wrong base here
    // no-ops that band's port naming loudly rather than mis-wiring a cable.
    redDot::FoldBand macroHost{ redDot::kSandsMacroHostDescriptor,
                                redDot::sandsMacro::kMacroHost,
                                redDot::sandsMacro::kMacroHostInBase,
                                redDot::sandsMacro::kMacroHostOutBase };
    redDot::FoldBand sends{ redDot::kSandsSendsDescriptor,
                            redDot::sandsMacro::kSends,
                            redDot::sandsMacro::kSendsInBase,
                            redDot::sandsMacro::kSendsOutBase };
    redDot::FoldBand distribution{ redDot::kSandsDistributionDescriptor,
                                redDot::sandsMacro::kDistribution,
                                redDot::sandsMacro::kDistInBase,
                                redDot::sandsMacro::kDistOutBase };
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
        enabledBands.push_back(sends.bandId());
        enabledBands.push_back(distribution.bandId());
        ensureAlwaysOnBands();
        panelHp = defaultHp();
    }

    json_t* dataToJson() override { return foldStateToJson(); }
    void dataFromJson(json_t* rootJ) override { foldStateFromJson(rootJ); }

    // ── MacroTierSurface ──────────────────────────────────────────────────────────────────
    // Three virtuals, each the standalone's own accessor shifted onto the frozen union. The
    // surface's DATA (macroBase, spreadEffective, the pre/post deltas, the LOR gesture pair)
    // lives on the base, so the container simply owns its own copy -- nothing to forward.
    rack::engine::Module* asModule() override { return this; }

    // The band's LOCAL input ids ARE the standalone's ids: configSandsMacroPorts names every
    // jack at `inBase + cvId(lane, c)` / `inBase + vlCvId(item)`, which is what makes a tooltip
    // read the same folded or not. So the mapping is the local id through the union mapper, and
    // NOT hand arithmetic -- sandsMacro::globalInput already range-checks the local id against
    // that band's run and answers -1 outside it, which is the off-by-one this file most needs
    // not to reinvent.
    rack::engine::Input* hostInput(int localId) {
        const int id = redDot::sandsMacro::globalInput(redDot::sandsMacro::kMacroHost, localId);
        if (id < 0 || id >= (int) inputs.size()) return nullptr;
        return &inputs[id];
    }

    rack::engine::Input* macroCvPort(int lane, int param) override {
        return hostInput(StraitsMacroVisualIds::macroCvId(lane, param));
    }

    rack::engine::Input* macroVoiceLorCvPort(int item) override {
        return hostInput(StraitsMacroVisualIds::vlCvId(item));
    }

    // The direction gate-mod jacks, the same slice mapping. Without these the band's dir-mod
    // jacks do nothing: MacroTierSurface's defaults return nullptr, the scan finds no port, and
    // nothing fails -- which is the shape of every fold gap on this arc. lint_arming_gate_one_scan
    // is what requires them, because the virtuals are non-pure on purpose (a pure one would have
    // broken this branch the moment the header merged) and so the compiler stays quiet.
    rack::engine::Input* macroDirModPort(int lane) override {
        return hostInput(StraitsMacroVisualIds::dirModId(lane));
    }

    rack::engine::Input* macroVoiceLorDirModPort() override {
        return hostInput(StraitsMacroVisualIds::VLOR_DIR_MOD);
    }

    // ── DistributionTierSurface ─────────────────────────────────────────────────────────────
    // The twin of the Macro slice above, for the distribution mod jacks. A band's LOCAL mod-jack
    // ids run lane*npar + param == SandsDistributionIds::modInputId (FoldBand's regular grid), so
    // the mapping is that local id through the SAME union mapper, range-checked to -1 outside the
    // band's run. Before this the fold declared these 56 jacks and nothing read them.
    // asModule() is shared with MacroTierSurface above (one final override serves both bases).
    rack::engine::Input* distInput(int localId) {
        const int id = redDot::sandsMacro::globalInput(redDot::sandsMacro::kDistribution, localId);
        if (id < 0 || id >= (int) inputs.size()) return nullptr;
        return &inputs[id];
    }
    rack::engine::Input* distModPort(int lane, int param) override {
        return distInput(SandsDistributionIds::modInputId(lane, param));
    }
    // SandsFold is the MACRO group (its Distribution band carries macroRole true), so the
    // distribution tier here is CROSS-VOICE. The East-group fold, when it returns, answers false
    // -- the same split the MacroTierSurface comment records as NOT DONE.
    bool distMacroRole() override { return true; }

    SandsFold() {
        // The Macro group's global warp/direction rows are declared by each descriptor's
        // macroRole, not stored here: the role belongs to the group that hosts the band.

        // ORDER MATTERS twice over. (1) config() sizes the port space from the list, so it is
        // filled FIRST. (2) The ORDER in the list is the port-plan order: Macro host, then Sends,
        // then Distribution — the frozen union order (SandsMacroIds). Macro takes inputs 0..38 /
        // outputs 0..6, Sends takes none (0 jacks), and Distribution starts at input 39 — the
        // frozen union that saved cables key against. Insert nothing before an existing band.
        bandList.push_back(&macroHost);
        bandList.push_back(&sends);
        bandList.push_back(&distribution);
        config(0, unionInCount(), unionOutCount(), 0);   // no params of its own (the de-param law)
        declareAllPorts();                               // each band names its own jacks
        onReset();
    }
};

// the model pointer (defined in src/SandsFold.cpp; declared here and re-exported via Monsoon.hpp,
// the extern family plugin.cpp reaches)
extern rack::plugin::Model* modelSandsFold;
