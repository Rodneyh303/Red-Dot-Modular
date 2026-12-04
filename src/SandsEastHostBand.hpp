#pragma once
// SandsEastHostBand — the East visual host's slot in the Sands East group.
//
// A PORT RESERVATION, like SandsMacroHostBand: it declares the East host's 47 inputs and 7
// outputs and places nothing. The host's controls are a later piece of work.
//
// It exists now for the same reason the Macro one does. Rack calls config() once per module
// and asserts on a re-call, so a container cannot grow its port space later. The East group's
// union is frozen at 103 in / 7 out (SandsEastIds.hpp), with the host on inputs 0..46 and
// Distribution starting at 47. Leave the host out of the declared list until its panel exists
// and Distribution takes base 0 today and base 47 the day the host arrives -- moving every
// cable in every saved patch.
//
// Extent measured from the art it will host: res/panels/StraitsEastSandsVisual_48HP.svg,
// content 6.0..254.0 mm, per panel_src/measure_band_content.py. That is 48.82 HP of a 52 HP
// panel -- the container draws the chrome once, so the band contributes only its content.

#include <rack.hpp>

#include "SandsEastIds.hpp"
#include "ui/FoldContainer.hpp"

namespace redDot {

struct SandsEastHostBand : fold::IFoldBand {
    static constexpr float ORIGIN_MM     = 6.f;
    static constexpr float BAND_RIGHT_MM = 254.f;
    static constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;   // 248 mm = 48.82 HP

    static constexpr int kBandId = sandsEast::kEastHost;

    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "EAST"; }
    float       contentExtentPx() const override { return fold::mmToPx(BAND_WIDTH_MM); }
    // GROUP_PANEL_INVENTORY.md §3 marks the host JACKS, so it edge-pins.
    bool        isJackPanel()     const override { return true; }
    // East's host owns the group's 47 inputs and will carry its lane editor, the same job the
    // Macro host does. Hiding it would leave the Distribution knobs with no lanes to read
    // against and the group's whole jack field gone. The menu lists it as always shown.
    bool        alwaysOn()        const override { return true; }
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    int inCount()  const override { return sandsEast::kEastHostIn;  }
    int outCount() const override { return sandsEast::kEastHostOut; }

    // Empty on purpose: config() has reserved these ids from the counts above, and the port
    // widgets arrive with the host's controls. configInput here with no widget to point at
    // would put 47 tooltips on nothing -- the defect #434 removed from Intertropical.
    void declarePorts(rack::engine::Module* /*m*/, int /*inBase*/, int /*outBase*/) const override {}

    void releasePlaced() override {}
    void place(rack::app::ModuleWidget* /*host*/, float /*x0Px*/) override {}
    void draw(const rack::widget::Widget::DrawArgs& /*args*/, float /*x0Px*/) const override {}
};

}  // namespace redDot
