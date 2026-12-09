// test_fold_band_overhang.cpp — the container owns a band's left widget overhang
// (CC_PROMPT_BAND_LEFT_OVERHANG), pinned rack-free.
//
// THE BUG, reported by Rodney in Rack 2026-12-08: on the Sands fold the Distribution band's
// lane-focus buttons overlapped the Macro host band's probability-out jacks. The focus button
// is placed by its CENTRE at ORIGIN_MM, and it is FOCUS_SIZE_MM wide, so FOCUS_HALF_MM (2.7) of
// it sits LEFT of the band's declared origin — on the band tiled to its left.
//
// THE CHOSEN FIX (option 2 of 2): the container accounts for the overhang when tiling. ORIGIN_MM
// stays the authored SVG anchor (lint_dist_band_geometry.py), and the band declares a left
// overhang the container tiles as extra room on the left, starting the content that far in. The
// overhang rides INSIDE the band's width, so tiling stays gapless — FoldPlacementCore rejects any
// gap between bands, which is why the overhang could not be inserted as spacing.
//
// This test pins the TWO rules the naive fixes break, TOGETHER: (1) the placement core still tiles
// the two real bands gaplessly, and (2) Macro's right content edge (COL_BOUND_MM) no longer falls
// inside Distribution's first widget. It computes both from the two real geometry headers, and runs
// the clearance at overhang 0 (the bug: overlap) and at FOCUS_HALF_MM (the fix: clears) so the
// check is shown to bite.
//
// Compile: see test/run_all.sh ("test_fold_band_overhang").
#include <cstdio>
#include <cmath>
#include <vector>

#include "ui/FoldPlacementCore.hpp"             // placeBands, placementsConsistent, fold::FoldBand
#include "ui/FoldPanelWidthCore.hpp"            // fold::mmToPx, fold::kMmPx
#include "SandsMacroHostBandGeometry.hpp"       // sandsMacroHost:: COL_BOUND_MM / ORIGIN_MM
#include "SandsDistributionBandGeometry.hpp"    // sandsDist:: COL_BOUND_MM / ORIGIN_MM / FOCUS_*

using namespace redDot::fold;
namespace MH = redDot::sandsMacroHost;
namespace DB = redDot::sandsDist;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, m) do { if (c) { ++g_pass; } else { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// The two bands' content widths, the way FoldBand::contentExtentPx reads them: colBound - the
// first group's x, which is ORIGIN_MM (the geometry headers static_assert COL_GROUP_X[0]==ORIGIN).
static constexpr float kMacroWidthMm = MH::COL_BOUND_MM - MH::ORIGIN_MM;   // 245.9
static constexpr float kDistWidthMm  = DB::COL_BOUND_MM - DB::ORIGIN_MM;   // 247.66

// One scenario at a given Distribution left-overhang. Tiles Macro (left-edge jack host) then
// Distribution (interior) at EXACTLY the min width, so neither stretches, and reports whether the
// run tiled gaplessly and how far Distribution's first widget's left edge clears Macro's bound.
struct Scene { bool gapless; float clearanceMm; float distDeclaredWidthMm; };

static Scene run(float distOverhangMm) {
    const int kMacroId = 0, kDistId = 1;
    const float macroExtentPx = mmToPx(kMacroWidthMm);                 // Macro has no overhang
    const float distExtentPx  = mmToPx(kDistWidthMm + distOverhangMm); // overhang rides in the width

    FoldBand macro; macro.id = kMacroId; macro.extentPx = macroExtentPx;
    macro.edge = BandEdge::Left; macro.isJackPanel = true;
    FoldBand dist;  dist.id  = kDistId;  dist.extentPx  = distExtentPx;
    dist.edge  = BandEdge::Interior;

    const std::vector<FoldBand> bands = { macro, dist };
    const float basePx  = 30.f;                                        // some chrome, value irrelevant
    const float totalPx = basePx + macroExtentPx + distExtentPx;       // exactly min: no slack to absorb
    const std::vector<BandPlacement> p = placeBands(totalPx, basePx, bands);

    Scene s{};
    s.gapless = placementsConsistent(p, basePx, bands);
    s.distDeclaredWidthMm = kDistWidthMm + distOverhangMm;

    // Macro sorts first (Left edge), Distribution second.
    float macroRightPx = 0.f, distX0Px = 0.f;
    for (const BandPlacement& q : p) {
        if (q.id == kMacroId) macroRightPx = q.x1Px;   // == Macro's COL_BOUND (extent is its width)
        if (q.id == kDistId)  distX0Px     = q.x0Px;
    }
    // Distribution's content starts overhang mm into its tile; the focus button is centred at
    // focusXRel()==0 (FOCUS_X - ORIGIN_MM), so its left edge is half a button further left.
    const float contentOriginPx = distX0Px + mmToPx(distOverhangMm);
    const float focusCenterPx    = contentOriginPx + mmToPx(DB::focusXRel());
    const float focusLeftPx      = focusCenterPx - mmToPx(DB::FOCUS_HALF_MM);
    s.clearanceMm = (focusLeftPx - macroRightPx) / kMmPx;
    return s;
}

int main() {
    std::printf("== FoldBandOverhang (the container owns a band's left overhang) ==\n");

    const Scene bug = run(0.f);                  // no overhang — the reported state
    const Scene fix = run(DB::FOCUS_HALF_MM);     // the 2.7mm overhang — the fix

    std::printf("  Distribution declared width: %.2f mm (no overhang) -> %.2f mm (overhang)\n",
                bug.distDeclaredWidthMm, fix.distDeclaredWidthMm);
    std::printf("  Macro bound -> Distribution focus-button left edge: %.2f mm (bug) -> %.2f mm (fix)\n",
                bug.clearanceMm, fix.clearanceMm);

    // ── Rule 1: the core tiles gaplessly in BOTH cases ───────────────────────
    // The overhang rides inside the band's width, so the run is gapless whatever its value — that
    // is the whole point of the chosen fix (a gap would fail FoldPlacementCore's no-gap check).
    CHECK(fix.gapless, "with the 2.7mm overhang the two bands still tile gaplessly");
    CHECK(bug.gapless, "and tiling is gapless with no overhang too (the overhang is not a gap)");

    // ── Rule 2: Macro's bound no longer falls inside Distribution's first widget ──
    // THE FIX: with the overhang, the focus button's left edge lands on the band boundary — it
    // clears Macro's prob-out jacks. 0 is exact here (overhang == FOCUS_HALF_MM); allow a sliver.
    CHECK(fix.clearanceMm >= -1e-3f,
          "with the overhang, Macro's bound sits at or left of Distribution's first widget");

    // THE BUG, pinned so the check is shown to bite: with no overhang the focus button reaches
    // FOCUS_HALF_MM left of the boundary, INTO Macro's last prob-out jack. If this stops being
    // true the gate has gone slack.
    CHECK(bug.clearanceMm < -1.0f,
          "with no overhang the focus button overlaps Macro's bound — the reported bug");
    CHECK(std::fabs(bug.clearanceMm - (-DB::FOCUS_HALF_MM)) < 1e-2f,
          "and the overlap is exactly half a focus button (2.7mm)");

    // The fix moved the clearance by exactly the overhang.
    CHECK(std::fabs((fix.clearanceMm - bug.clearanceMm) - DB::FOCUS_HALF_MM) < 1e-2f,
          "the 2.7mm overhang shifts the clearance by exactly 2.7mm");

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
