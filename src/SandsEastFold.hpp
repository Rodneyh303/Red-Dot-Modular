#pragma once
// SandsEastFold — the Sands EAST fold container.
//
// The second of the two Sands groups, and the reason the Distribution band takes its role,
// band id and port base as arguments: this container hosts the SAME band class as SandsFold,
// constructed for the East role. If that reuse did not work, the "two groups for now" ruling
// would cost a second copy of 56 knobs and 56 jacks.
//
// Side by side with the Macro group:
//
//                     Macro group (SandsFold)        East group (this)
//   bands             host, sends, distribution      host, distribution
//   union             95 in / 7 out                  103 in / 7 out
//   distribution id   2, base 39                     1, base 47
//   distribution role MACRO  (global warp row)       EAST (the displayed voice's row)
//
// Nothing is shared between the two port maps. Each container is its own Rack module with its
// own config(), so the same band sits at a different base in each -- which is exactly why the
// band cannot own its base.

#include <rack.hpp>
#include <vector>

#include "SandsDistributionBand.hpp"
#include "SandsEastHostBand.hpp"
#include "SandsEastIds.hpp"
#include "ui/FoldContainer.hpp"

// THE NAME — ONE constant (Singapore-geography naming is brand identity, so the slug lives
// here and nowhere else), matching kSandsFoldSlug's convention.
constexpr const char* kSandsEastFoldSlug = "SandsEastFold";

struct SandsEastFold : redDot::fold::ContainerModule {
    // THE LIST ORDER IS THE FROZEN DECLARED ORDER (SandsEastIds::BandId): host, distribution.
    // planPorts slices in list order, so this order IS the port map -- host takes inputs 0..46
    // and distribution starts at 47. Reordering renumbers jacks and moves saved cables.
    redDot::SandsEastHostBand    host;    // a PORT RESERVATION for now; its controls come later
    redDot::SandsDistributionBand distribution{ /*macroRole=*/false,
                                                redDot::sandsEast::kDistribution,
                                                redDot::sandsEast::kDistInBase };
    std::vector<redDot::fold::IFoldBand*> bandList;

    const std::vector<redDot::fold::IFoldBand*>& allBands() const override { return bandList; }

    static_assert(redDot::SandsEastHostBand::kBandId < redDot::sandsEast::kDistribution,
                  "the declared band order must ascend by band id");

    // The family chrome, the same width SandsFold uses, so the two Sands containers read as a
    // pair. It is a visual choice rather than a derived number -- a feel-test item.
    static constexpr float CHROME_MM = 20.f;
    float basePx() const override { return rack::mm2px(CHROME_MM); }

    // Distribution alone needs ~54 HP, so 40 would be clamped straight up to the floor; asking
    // for the floor says what is meant.
    int defaultHp() const override { return minContentHp(); }

    void onReset() override {
        enabledBands.clear();
        enabledBands.push_back(redDot::sandsEast::kDistribution);
        // The host band is DECLARED but not ENABLED: it reserves its 47 inputs and 7 outputs so
        // the port map is frozen now, and contributes no width until its controls exist.
        panelHp = defaultHp();
    }

    json_t* dataToJson() override { return foldStateToJson(); }
    void dataFromJson(json_t* rootJ) override { foldStateFromJson(rootJ); }

    SandsEastFold() {
        // ORDER MATTERS: the band list is filled FIRST, because config() sizes the port space
        // from it (unionInCount()/unionOutCount() walk allBands() through the port plan).
        bandList.push_back(&host);           // frozen order: host, distribution
        bandList.push_back(&distribution);
        config(0, unionInCount(), unionOutCount(), 0);   // 103 in / 7 out, the frozen union
        declareAllPorts();                   // host reserves silently; distribution configures its 56
        onReset();
    }
};

extern Model* modelSandsEastFold;
