// SandsFold.cpp — the spike's WIDGET HALF, now a thin subclass of the reusable base.
//
// Everything that used to live here moved to redDot::fold::ContainerWidget
// (src/ui/FoldContainer.hpp), unchanged in behaviour:
//   - the width: box.size.x from FoldPanelWidthCore (hpToPx); no sizing arithmetic anywhere;
//   - the procedural background: one fill + the header/footer rules at the current box.size.x,
//     no setPanel and no per-width asset (the doc's ruling);
//   - the right-anchored screw pair, repositioned via fold::rightAnchoredX on every change;
//   - the neighbour push via APP->scene->rack->setModulePosForce, ordered by
//     FoldPanelWidthCore::resizeNeighbourOrder (GROW farthest-first + self last, SHRINK self
//     first + nearest-first) so every push lands on empty space;
//   - the undo: FoldWidthAction, a STATE restore gated on each neighbour still being where the
//     action left it (never a re-run of the resize);
//   - the band tiling via FoldBandLayoutCore, with each band placing and drawing at its x0.
//
// What remains here is the Sands family's own chrome text and the model registration. The whole
// widget is now ~40 lines, which is the measure of whether the bases were worth writing.
//
// CANNOT VERIFY HERE (Rodney's Rack feel-test list): the neighbour push leaving no overlap;
// undo/redo; patch save/load keeping the width (and old patches loading byte-for-byte); the
// background at every allowed width (no seams or flicker); the knobs reading and writing the
// same store as the old subpanel.
#include <rack.hpp>
#include "SandsFold.hpp"
#include "Monsoon.hpp"
#include "SandsMacroSendSubpanel.hpp"   // SandsMacroSendIds (the counts the band static_asserts)

using namespace rack;

struct SandsFoldWidget : redDot::fold::ContainerWidget {
    explicit SandsFoldWidget(SandsFold* m) {
        setModule(m);
        initChrome();     // box size from the model's width, the screw pairs, right-anchoring
        rebuildLayout();  // width -> order -> rects -> band.place(x0)
    }

    // the Sands family's own title and footer; the base draws the fill, the rules and the bands
    void drawChrome(const DrawArgs& args) override {
        NVGcontext* vg = args.vg;
        nvgFillColor(vg, nvgRGB(0xe8, 0xe8, 0xea));
        nvgFontSize(vg, mm2px(2.4f));
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, mm2px(4.f), mm2px(12.f), "SENDS · FOLD", NULL);

        nvgFillColor(vg, nvgRGB(0x9a, 0x9a, 0xa2));
        nvgFontSize(vg, mm2px(1.8f));
        nvgText(vg, mm2px(4.f), box.size.y - mm2px(4.f), "dot modular — fold spike", NULL);
    }
};

// ── the model (the slug in ONE constant — SandsFold.hpp's kSandsFoldSlug) ──────
Model* modelSandsFold = createModel<SandsFold, SandsFoldWidget>(kSandsFoldSlug);
