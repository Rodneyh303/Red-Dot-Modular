#pragma once
// SandsMacroHostBand — the Macro visual host's slot in the Sands Macro group.
//
// WHAT THIS IS, PLAINLY: a PORT RESERVATION, not a panel. It declares the Macro host's 39
// inputs and 7 outputs and places nothing. The host's own controls are a later piece of work.
//
// WHY IT EXISTS NOW RATHER THAN WITH ITS CONTROLS. Rack calls config() once per module and
// asserts on a re-call, so a container cannot grow its port space later. The Sands Macro
// group's union is frozen at 95 in / 7 out (SandsMacroIds.hpp), with the host occupying
// inputs 0..38 and outputs 0..6 and Distribution starting at input 39. If the host were left
// out of the declared band list until its panel was built, Distribution would be handed base
// 0 today and base 39 the day the host arrived -- and every cable in every saved patch would
// move to a different jack. Declaring the slot now is what keeps that from happening.
//
// So this band is DECLARED but not ENABLED: it contributes its ports to config() and nothing
// to the container's width. Popping it in once its controls exist will reveal port widgets
// that were already declared, which is the behaviour the union exists to give.
//
// Its extent is measured from the art it will host (res/panels/StraitsSandsMacroVisual_48HP.svg,
// content 6.0..248.0 mm per panel_src/measure_band_content.py) so the width arithmetic is
// already right when the controls land.

#include <rack.hpp>

#include "SandsMacroIds.hpp"
#include "ui/FoldContainer.hpp"

namespace redDot {

struct SandsMacroHostBand : fold::IFoldBand {
    // ── the span, from the panel it will host ──
    // The file is named _48HP but is 51 HP wide; these are its CONTENT bounds, which is what
    // a band contributes. The container draws the chrome once.
    static constexpr float ORIGIN_MM     = 6.f;
    static constexpr float BAND_RIGHT_MM = 248.f;
    static constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;   // 242 mm = 47.64 HP

    static constexpr int kBandId = sandsMacro::kMacroHost;

    // ── IFoldBand ──
    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "MACRO"; }
    float       contentExtentPx() const override { return fold::mmToPx(BAND_WIDTH_MM); }
    // The Macro host is the group's jack panel (GROUP_PANEL_INVENTORY.md §2 marks it JACKS),
    // so it edge-pins and, once toggleBand has a caller, takes the cabled-removal guard.
    bool        isJackPanel()     const override { return true; }
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    int inCount()  const override { return sandsMacro::kMacroHostIn;  }
    int outCount() const override { return sandsMacro::kMacroHostOut; }

    // Deliberately empty, and empty is correct: config() has already reserved these ids from
    // the counts above, and the port WIDGETS arrive with the host's controls. Declaring a
    // configInput here with no widget to show would put 39 tooltips on a module with nothing
    // to point at, which is the "declared with a tooltip and no anchor" defect #434 removed
    // from Intertropical.
    void declarePorts(rack::engine::Module* /*m*/, int /*inBase*/, int /*outBase*/) const override {}

    void releasePlaced() override {}
    void place(rack::app::ModuleWidget* /*host*/, float /*x0Px*/) override {}
    void draw(const rack::widget::Widget::DrawArgs& /*args*/, float /*x0Px*/) const override {}
};

}  // namespace redDot
