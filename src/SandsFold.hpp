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
#include "SandsDistributionBand.hpp"
#include "SandsMacroHostBand.hpp"
#include "dsp/MacroTierSurface.hpp"   // this container hosts the Macro tier
#include "SandsMacroIds.hpp"
#include "SandsSendsBand.hpp"
#include "ui/ModuleLookup.hpp"        // lookupMonsoon (the probe's store reach)
#include "ui/StoreParamQuantity.hpp"  // the automation probe (Rodney 2026-12-03)

// THE NAME — ONE constant (Rodney renames; Singapore-geography naming is brand identity, so the
// slug lives here and nowhere else).
constexpr const char* kSandsFoldSlug = "SandsFold";

// HOSTS THE MACRO TIER, which is why it answers redDot::MacroTierSurface. Its Macro host
// band owns the same CV jacks the standalone panel does -- at its own port ids -- and the
// manager writes its display scratchpad through the base. Without this the expander scan
// never set cachedMacroSandsVisual for a fold, so publishGlobalProduce_ returned on its
// first line: global LOR and global spread were never published, which is why lane lengths
// would not move off their default and the spread knobs did nothing.
struct SandsFold : redDot::fold::ContainerModule, redDot::MacroTierSurface {
    // The group's bands. Held by value and exposed as a pointer list, so each band's lifetime
    // is the module's and the container needs no ownership rules.
    //
    // THE LIST ORDER IS THE FROZEN DECLARED ORDER (SandsMacroIds::BandId): host, sends,
    // distribution. planPorts slices in list order, so this order IS the port map -- host
    // takes inputs 0..38, sends takes none, distribution starts at 39. Reordering this list
    // renumbers jacks and moves the cables in saved patches.
    // Macro role band ids and port bases from the frozen enum, same as distribution below.
    redDot::SandsMacroHostBand   host{ redDot::sandsMacro::kMacroHostInBase,
                                       redDot::sandsMacro::kMacroHostOutBase };
    redDot::SandsSendsBand       sends;
    // Macro role, this group's band id, this group's port base -- all from the frozen enum.
    redDot::SandsDistributionBand distribution{ /*macroRole=*/true,
                                                redDot::sandsMacro::kDistribution,
                                                redDot::sandsMacro::kDistInBase };
    std::vector<redDot::fold::IFoldBand*> bandList;
    redDot::StoreParamQuantity<Monsoon>* probe_ = nullptr;   // the probe, for drawChrome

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

    // ── THE AUTOMATION PROBE (Rodney 2026-12-03) ────────────────────────────────────────────
    // ONE param, to answer one question a test here cannot: does Rack Pro's DAW automation go
    // through ParamQuantity::setValue (virtual, so StoreParamQuantity catches it and writes the
    // store) or through setImmediateValue (NOT virtual, so it writes params[] and the store
    // never sees it)? That is in Rack's closed Pro code.
    //
    // It is bound to a REAL control -- the Sends band's lane-0 mix-in send -- so the answer is
    // visible rather than inferred: automate this param in a DAW and the top-left Sends knob
    // either follows or does not. If it does not, drawChrome says BYPASS and shows the value the
    // DAW sent, which distinguishes "automation never arrived" from "arrived and was dropped".
    //
    // If the answer is setValue, ~140 Straits knobs can become store-backed AND automatable this
    // way. If it is setImmediateValue, the fallback is the pattern StraitsBase already runs for
    // the lane expanders: read params[] and reconcile into the store, which is bypass-proof
    // because it never relies on being called.
    enum ParamIds { PROBE_SEND_L0_I0, NUM_PARAMS };

    // SandsSendsBand predates the frozen enum and declares kBandId = 1 as its own literal,
    // so this is a real tie-back rather than a restatement: if either moves, the build stops.
    static_assert(redDot::SandsSendsBand::kBandId == redDot::sandsMacro::kSends,
                  "the Sends band id and the frozen union disagree");
    // bandList is pushed in this order and planPorts slices in list order, so the ids must
    // ascend or a band would be handed another band's base.
    static_assert(redDot::SandsMacroHostBand::kBandId < redDot::SandsSendsBand::kBandId
                  && redDot::SandsSendsBand::kBandId < redDot::sandsMacro::kDistribution,
                  "the declared band order must ascend by band id");

    // the container's own chrome: the lane labels sit left of the band, the title above it
    // The band area starts where the first knob column sits, so the band's relative
    // stations land back on the subpanel's absolute mm. Was 16 mm, which neither matched
    // the band's own 20 mm inset nor was ever added to a band position.
    float basePx() const override { return rack::mm2px(redDot::SandsSendsBand::ORIGIN_MM); }

    // the spike's default - 40 HP, clamped to whatever the enabled set needs
    int defaultHp() const override { return redDot::fold::clampHp(40, minContentHp()); }

    void onReset() override {
        enabledBands.clear();
        // The host band carries the lane editor and the voice tabs, so it leads: it is the
        // display the other two bands' controls are read against.
        enabledBands.push_back(redDot::sandsMacro::kMacroHost);
        enabledBands.push_back(redDot::SandsSendsBand::kBandId);
        enabledBands.push_back(redDot::sandsMacro::kDistribution);
        // All three fit now. They did not under the old kMaxHp of 120: their content is
        // 47.64 + 48.75 + 23.82 = 120.21 HP, so any two fit and three never did, which is why
        // the host band shipped disabled. The cap was raised rather than the group split --
        // see FoldPanelWidthCore.hpp for what the cap is actually for.
        panelHp = defaultHp();
    }

    // ── redDot::MacroTierSurface ──
    rack::engine::Module* asModule() override { return this; }

    // The Macro host band's own numbering: its CV jacks run from the band's input base at
    // CV_BASE + lane*4 + param (SandsMacroHostBandGeometry). The standalone answers the same
    // question with macroCvId(); neither caller needs to know the other's layout.
    rack::engine::Input* macroCvPort(int lane, int param) override {
        using namespace redDot::sandsMacroHost;
        if (lane < 0 || lane >= LANES || param < 0 || param >= 4) return nullptr;
        const int id = redDot::sandsMacro::kMacroHostInBase + CV_BASE + lane * 4 + param;
        if (id < 0 || id >= (int)inputs.size()) return nullptr;
        return &inputs[id];
    }

    // The voice-LOR CV jacks: the LOR strip's 3, at VLOR_CV_BASE.
    rack::engine::Input* macroVoiceLorCvPort(int item) override {
        using namespace redDot::sandsMacroHost;
        if (item < 0 || item >= 3) return nullptr;
        const int id = redDot::sandsMacro::kMacroHostInBase + VLOR_CV_BASE + item;
        if (id < 0 || id >= (int)inputs.size()) return nullptr;
        return &inputs[id];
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
        bandList.push_back(&host);           // frozen order: host, sends, distribution
        bandList.push_back(&sends);
        bandList.push_back(&distribution);
        config(NUM_PARAMS, unionInCount(), unionOutCount(), 0);   // 95 in / 7 out, the frozen union

        // The probe. Its VALUE lives in Monsoon's store; this paramId exists only so a DAW has
        // something to bind to. Bounds and default match the Sends band's mix-in knob.
        if (auto* q = configParam<redDot::StoreParamQuantity<Monsoon>>(
                PROBE_SEND_L0_I0, -1.f, 1.f, 0.f,
                "AUTOMATION PROBE \xe2\x80\x94 Sends lane 0 mix-in (store-backed)")) {
            Module* self = this;
            q->resolve = [self]() { return redDot::lookupMonsoon(self); };
            // The send-voice slot resolves at CALL time, exactly as the Sends band's knobs do.
            q->get = [](Monsoon& m) { return m.getMacroSend(m.engine.pe.sendVoice().v, 0, 0); };
            q->set = [](Monsoon& m, float v) { m.setMacroSend(m.engine.pe.sendVoice().v, 0, 0, v); };
            probe_ = q;
        }
        declareAllPorts();    // host reserves silently, sends has none, distribution configures its 56
        onReset();
    }
};

// the model pointer (defined in src/SandsFold.cpp; declared here beside the model, the
// Monsoon.hpp extern family's convention — plugin.cpp reaches it via Monsoon.hpp)
extern Model* modelSandsFold;
