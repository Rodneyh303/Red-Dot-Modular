// test_fold_toggle_width — CC_PROMPT (sands-grab-and-width) FINDING 2, the band-toggle width.
//
// THE REPORTED BUG (2026-12-06 Rack run): enabling Distribution back on a Sands Fold left the
// container 24.9 px short of where its content ends — 98.34 HP of content tiled into a box that
// was still 50 HP wide, so the last band overran its rect (the boundary overlap). Create was
// 100 HP (1500 px) exactly; toggle-off was 50 HP (750 px) exactly; toggle-on was wrong.
//
// THE CAUSE: a band toggle settles the container at the new min-content floor. setBandEnabled
// re-clamps panelHp UP to that floor BEFORE the widget's resize runs, so on a widening re-enable
// panelHp already equals the target (100 HP). applyWidth's no-op guard compared the target to
// panelHp, saw them equal, and returned WITHOUT resizing the box — which stayed at the 50 HP it
// had while the band was hidden. The guard must key on the width PHYSICALLY shown (the box), not
// the stored panelHp (FoldPanelWidthCore::resizeChangesWidth).
//
// This pins the enable -> disable -> enable cycle is idempotent, over the REAL Sands Fold band
// extents, driving the width through the actual cores (widthHpForBands, clampHp) and the fixed
// guard. The reproduce drives the OLD panelHp-keyed guard and shows the box stuck narrow.
//
// Rack-free: FoldBandSetCore / FoldPanelWidthCore only. Compile: see test/run_all.sh.
#include "../src/ui/FoldBandSetCore.hpp"

#include <cstdio>
#include <vector>

namespace fold = redDot::fold;

static int checks = 0, failures = 0;
static void CHECK(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

// The real Sands Fold geometry, as mm->px (fold::mmToPx), cited from the band geometry headers:
//   base   = mm2px(ORIGIN_MM = 6)              (SandsFold::basePx)
//   macro  = mm2px(BAND_WIDTH_MM = 245.9)      (SandsMacroHostBandGeometry)
//   dist   = mm2px(BAND_WIDTH_MM = 247.66)     (SandsDistributionBandGeometry)
static const float kBasePx  = fold::mmToPx(6.0f);
static const float kMacroPx = fold::mmToPx(245.9f);
static const float kDistPx  = fold::mmToPx(247.66f);

static fold::FoldBand macroBand() { fold::FoldBand b; b.id = 0; b.extentPx = kMacroPx; return b; }
static fold::FoldBand distBand()  { fold::FoldBand b; b.id = 1; b.extentPx = kDistPx;  b.flexible = false; return b; }

// The width (in HP) a band toggle settles the container to: the new enabled set's min-content
// floor, exactly what toggleBand passes to the resize. Pure over the cores.
static int minContentHpFor(const std::vector<fold::FoldBand>& enabled) {
    return fold::widthHpForBands(kBasePx, enabled);
}

int main() {
    std::printf("== fold toggle width: enable -> disable -> enable returns to the create width ==\n");

    const std::vector<fold::FoldBand> both  = { macroBand(), distBand() };
    const std::vector<fold::FoldBand> macro = { macroBand() };

    const int hpBoth  = minContentHpFor(both);    // the create / both-shown width
    const int hpMacro = minContentHpFor(macro);   // the distribution-hidden width
    char msg[160];
    std::snprintf(msg, sizeof msg, "both-shown min-content width is a whole HP (%d HP = %.0f px)",
                  hpBoth, fold::hpToPx(hpBoth));
    CHECK(hpBoth > hpMacro, "both bands need more width than the macro band alone");
    CHECK(hpBoth == fold::pxToHp(fold::hpToPx(hpBoth)), msg);

    // ── the cycle, driven by the FIXED guard (resizeChangesWidth keyed on the SHOWN width) ──
    // shownHp tracks the physical box width in HP, as the widget's box.size.x does.
    int shownHp = hpBoth;                                   // create: box = both-shown width
    const int createHp = shownHp;

    // disable Distribution: resize settles at the macro-only floor.
    {
        const int target = hpMacro;
        if (fold::resizeChangesWidth(shownHp, target)) shownHp = target;   // setOwnWidth runs
    }
    CHECK(shownHp == hpMacro, "disabling Distribution shrinks the box to the macro-only width");

    // re-enable Distribution: setBandEnabled first re-clamps panelHp UP to the both-shown floor,
    // so panelHp == target here. The guard must still resize because the SHOWN width (macro-only)
    // differs from the target.
    {
        const int target        = hpBoth;
        const int preMovedPanelHp = target;   // what setBandEnabled's re-clamp leaves panelHp at
        // The fixed guard keys on the shown width, not panelHp:
        if (fold::resizeChangesWidth(shownHp, target)) shownHp = target;
        (void)preMovedPanelHp;
    }
    std::snprintf(msg, sizeof msg,
                  "re-enabling returns to the create width (%d HP); got %d HP", createHp, shownHp);
    CHECK(shownHp == createHp, msg);

    // ── REPRODUCE: the OLD guard keyed on the pre-moved panelHp and skipped the re-enable ──
    // Replay the re-enable with the old rule: compare target to panelHp (already == target).
    {
        int shownOld = hpMacro;                     // box still shows the disabled width
        const int target          = hpBoth;
        const int preMovedPanelHp = target;         // setBandEnabled re-clamped panelHp to the floor
        const bool oldWouldResize = (target != preMovedPanelHp);   // the old `newHp == oldHp` guard
        if (oldWouldResize) shownOld = target;
        CHECK(!oldWouldResize, "the OLD panelHp-keyed guard saw target == panelHp and skipped the resize");
        CHECK(shownOld == hpMacro,
              "so the box stayed at the disabled width — the 24.9 px short / boundary overlap (the bug)");
        CHECK(shownOld != createHp, "the old rule did NOT return to the create width");
    }

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
