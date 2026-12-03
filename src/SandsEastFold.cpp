// SandsEastFold.cpp — the East container's widget half.
//
// As thin as SandsFold's, and for the same reason: redDot::fold::ContainerWidget does the
// width, the procedural background, the screw anchoring, the neighbour push, the undo and the
// band tiling. What is left here is the family chrome text and the model registration.
//
// CANNOT VERIFY HERE (the Rack feel-test list): that the Distribution band in EAST role reads
// and writes the displayed voice's warp row rather than the global one. That is the half of
// the band's getter/setter the Macro group never exercises, and it is the whole point of this
// container existing now.
#include <rack.hpp>
#include "SandsEastFold.hpp"
#include "Monsoon.hpp"

using namespace rack;

struct SandsEastFoldWidget : redDot::fold::ContainerWidget {
    explicit SandsEastFoldWidget(SandsEastFold* m) {
        setModule(m);
        initChrome();     // box size from the model's width, the screw pairs, right-anchoring
        rebuildLayout();  // width -> order -> rects -> band.place(x0)
    }

    void drawChrome(const DrawArgs& args) override {
        NVGcontext* vg = args.vg;
        nvgFillColor(vg, nvgRGB(0xe8, 0xe8, 0xea));
        nvgFontSize(vg, mm2px(2.4f));
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, mm2px(4.f), mm2px(12.f), "SANDS EAST \xc2\xb7 FOLD", NULL);

        nvgFillColor(vg, nvgRGB(0x9a, 0x9a, 0xa2));
        nvgFontSize(vg, mm2px(1.8f));
        nvgText(vg, mm2px(4.f), box.size.y - mm2px(4.f), "dot modular", NULL);
    }
};

// ── the model (the slug in ONE constant — SandsEastFold.hpp's kSandsEastFoldSlug) ──
Model* modelSandsEastFold = createModel<SandsEastFold, SandsEastFoldWidget>(kSandsEastFoldSlug);
