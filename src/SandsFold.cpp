// SandsFold.cpp — the container's WIDGET half + the model (step 1b §5).
//
// The widget is a thin subclass of SandsBandHostWidget (= fold::ContainerWidget + the SvgPanelKit
// surface the shared builder needs). The base owns the whole fold behaviour — the procedural
// background, the right-anchored screw pair, the neighbour-push resize, the exact-restore undo,
// the band tiling with each band placing at its x0 — so what remains here is the Sands family's
// own title text and the model registration.
//
// The band places its controls onto THIS widget (the registered module widget), so its 56 mod
// jacks are direct children of the module widget and reconnect at patch load the way the
// standalone band's did. CANNOT VERIFY HERE: that load-time reconnection, and everything else on
// the header's feel-test list.
#include <rack.hpp>
#include "SandsFold.hpp"
#include "ui/SandsBandHost.hpp"

using namespace rack;

struct SandsFoldWidget : redDot::SandsBandHostWidget {
    explicit SandsFoldWidget(SandsFold* m) {
        setModule(m);
        initChrome();     // box size from the model's width, the screw pairs, right-anchoring
        rebuildLayout();  // width -> order -> rects -> band.place(x0)
    }

    // The base paints the background, the header/footer rules and the bands; this adds the
    // family's own title + footer. (No automation probe — that rode the Sends band, which is not
    // in this container yet.)
    void drawChrome(const DrawArgs& args) override {
        NVGcontext* vg = args.vg;
        nvgFillColor(vg, nvgRGB(0xe8, 0xe8, 0xea));
        nvgFontSize(vg, mm2px(2.4f));
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, mm2px(4.f), mm2px(8.f), "DISTRIBUTION \xc2\xb7 FOLD", NULL);

        nvgFillColor(vg, nvgRGB(0x9a, 0x9a, 0xa2));
        nvgFontSize(vg, mm2px(1.8f));
        nvgText(vg, mm2px(4.f), box.size.y - mm2px(4.f), "dot modular \xe2\x80\x94 fold", NULL);
    }
};

// ── the model (the slug in ONE constant — SandsFold.hpp's kSandsFoldSlug) ──────
Model* modelSandsFold = createModel<SandsFold, SandsFoldWidget>(kSandsFoldSlug);
