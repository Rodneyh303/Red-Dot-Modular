// test_sands_fold_width.cpp — the fold-resize spike's WIDGET-HALF tests
// (CC_PROMPT_FOLD_RESIZE_SPIKE.md): the core EXTENSIONS the widget needs — the
// mm→px factor + the min-content rule (the band's floor) — plus the saved-width
// round trip and the garbage set. INDEPENDENT ORACLES ONLY: never isAllowedHp
// (the doc's circularity note — the first draft's "allowed" check was circular,
// so the oracle here recomputes the SPEC: an allowed width is a multiple of 2
// inside [kMinHp, kMaxHp] -- read off the core, never restated. A literal 120 here was a
// second copy of the cap, so raising it in FoldPanelWidthCore.hpp broke five checks that
// were pinning the number rather than the law.
//
// Compile: see test/run_all.sh ("test_sands_fold_width").
#include <algorithm>
#include <cstdio>
#include <cmath>
#include "ui/FoldPanelWidthCore.hpp"

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// The INDEPENDENT oracle — the prompt's spec, not the core's code:
// The spec, in the core's own terms: inside [kMinHp, kMaxHp], on the kStepHp grid, with
// kMaxHp always allowed even when the grid would skip it.
static bool specAllowed(int v) {
    using namespace redDot::fold;
    return v >= kMinHp && v <= kMaxHp && (v % kStepHp == 0 || v == kMaxHp);
}

int main() {
    std::printf("test_sands_fold_width: the fold core extensions (mmToPx, contentMinHp) + the saved-width round trip — independent oracles\n");
    char msg[256];

    // ── 1. mmToPx — Rack's mm→px factor ──
    // THIS CHECK USED TO ASSERT 96 DPI (mmToPx(25.4) == 96) and passed, because the
    // implementation said 96 too. An oracle that restates the constant it is checking
    // cannot fail; Rack is 75 dpi (Rack-SDK/include/window/Svg.hpp:16, SVG_DPI = 75.f),
    // so every mm→px conversion in the fold core was 28% too large and no test minded.
    //
    // The oracle now comes from the HP identity instead, which is independent of the
    // factor: one HP is 5.08 mm and 15 px by Rack's own definitions, so mm→px must carry
    // 5.08 onto 15. That is true whatever the dpi happens to be, and it is exactly what
    // 96 dpi violates (5.08 * 96/25.4 = 19.2 px).
    {
        const float oneHpMm = 5.08f;          // one HP, by definition
        const float oneHpPx = 15.f;           // == rack::RACK_GRID_WIDTH
        const float got = redDot::fold::mmToPx(oneHpMm);
        std::snprintf(msg, sizeof msg,
                      "mmToPx(5.08mm, one HP) = %f, want %f (one HP in px)", (double)got, (double)oneHpPx);
        CHECK(std::fabs(got - oneHpPx) < 1e-3f, msg);

        // and the same identity the other way: a whole inch.
        const float wantPerIn = 75.f;         // SVG_DPI
        std::snprintf(msg, sizeof msg, "mmToPx(25.4) = %f, want %f (75 dpi)",
                      (double)redDot::fold::mmToPx(25.4f), (double)wantPerIn);
        CHECK(std::fabs(redDot::fold::mmToPx(25.4f) - wantPerIn) < 1e-3f, msg);
    }

    // ── 2. contentMinHp — the smallest width that FITS the content, independently:
    //    hp * 15px >= the content's px, and taking 2HP less would NOT fit ──
    // The content's px is derived from the HP identity (15 px per 5.08 mm) rather than
    // from a dpi literal, so this oracle does not restate kMmPx the way the 96/25.4
    // version did. 147mm (SandsFold's BAND_RIGHT_MM) is in the set because that is the
    // case the old factor got wrong: it reported 38 HP where 30 fits.
    for (const float rightMm : { 10.f, 50.f, 100.f, 141.f, 147.f, 300.f, 600.f }) {
        const int hp = redDot::fold::contentMinHp(rightMm);
        const float contentPx = rightMm * (15.f / 5.08f);
        std::snprintf(msg, sizeof msg, "contentMinHp(%fmm) = %d: %fpx < the content %fpx", (double)rightMm, hp, (double)(hp * 15.f), (double)contentPx);
        CHECK((float)hp * 15.f >= contentPx - 1e-3f || hp == redDot::fold::kMaxHp, msg);   // oversized content clamps at the cap (the never-trusted law)
        std::snprintf(msg, sizeof msg, "contentMinHp(%fmm) = %d is not spec-allowed", (double)rightMm, hp);
        CHECK(specAllowed(hp), msg);
        std::snprintf(msg, sizeof msg, "contentMinHp(%fmm) = %d: two HP less (%d) would still fit — not minimal", (double)rightMm, hp, hp - 2);
        CHECK(((float)(hp - 2)) * 15.f < contentPx - 1e-3f || hp == 12, msg);
    }

    // ── 3. the round trip: a saved allowed width decodes to itself, every step ──
    for (int hp = redDot::fold::kMinHp; hp <= redDot::fold::kMaxHp; hp += redDot::fold::kStepHp) {
        std::snprintf(msg, sizeof msg, "round trip %d HP", hp);
        CHECK(redDot::fold::decodeSavedHp(true, (double)hp, 40, 12) == hp, msg);
    }

    // ── 4. the garbage set (the patch-JSON reality: absent / NaN / inf / huge /
    //    off-grid / below-min / over-cap) — every result SPEC-allowed, never a crash ──
    {
        CHECK(redDot::fold::decodeSavedHp(false, 0.0, 40, 12) == 40, "absent key -> the default");
        CHECK(redDot::fold::decodeSavedHp(true, NAN, 40, 12) == 40, "NaN -> the default");
        CHECK(redDot::fold::decodeSavedHp(true, INFINITY, 40, 12) == 40, "inf -> the default");
        CHECK(redDot::fold::decodeSavedHp(true, -1e9, 40, 12) == 12, "huge negative -> the floor");
        CHECK(redDot::fold::decodeSavedHp(true, 1e9, 40, 12) == redDot::fold::kMaxHp, "huge positive -> the cap");
        CHECK(redDot::fold::decodeSavedHp(true, 13.0, 40, 12) == 14, "off-grid 13 -> 14 (snap UP, content fits)");
        CHECK(redDot::fold::decodeSavedHp(true, 5.0, 40, 12) == 12, "below-min 5 -> 12");
        CHECK(redDot::fold::decodeSavedHp(true, 200.0, 40, 12) == std::min(200, redDot::fold::kMaxHp),
              "a saved width above the cap clamps to it; below it, it survives");
        const double garbage[] = { 0.0, -0.0, 3.7, 11.9, 13.0, 17.5, 121.0, 1e6, -1e6, 1e300, -1e300 };
        for (double g : garbage) {
            const int v = redDot::fold::decodeSavedHp(true, g, 40, 12);
            std::snprintf(msg, sizeof msg, "garbage %f -> %d, not spec-allowed", g, v);
            CHECK(specAllowed(v), msg);
        }
    }

    // ── 5. the min-content floor is honoured through decode: with a band floor of 30,
    //    no decode ever lands below it (the content can never be squeezed) ──
    {
        const double garbage[] = { 0.0, 5.0, 13.0, 20.0, NAN, -1e9 };
        for (double g : garbage) {
            const int v = redDot::fold::decodeSavedHp(true, g, 40, 30);
            std::snprintf(msg, sizeof msg, "decode(%f) with minContent 30 -> %d, below the band floor", g, v);
            CHECK(v >= 30, msg);
        }
        CHECK(redDot::fold::decodeSavedHp(false, 0.0, 40, 30) == 40, "absent with a floor -> the default (above the floor)");
    }

    if (g_fail == 0) std::printf("all green\n");
    else std::printf("%d FAILED\n", g_fail);
    return g_fail ? 1 : 0;
}
