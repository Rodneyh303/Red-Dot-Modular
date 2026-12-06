// test_fold_band_layout.cpp — CC_PROMPT_FOLD_SEAMLESS_DRAW §2. The band tiling core
// (FoldBandLayoutCore.hpp): exact tiling, integer dividers, mins honoured, titles that
// fit. INDEPENDENT oracle — the expected tiling is recomputed by brute force (accumulate
// mins, remainder to the flexible band), never by calling layoutBands. Compile: run_all.sh.
#include <cstdio>
#include <cmath>
#include <vector>
#include "ui/FoldBandLayoutCore.hpp"
#include "ui/FoldPanelWidthCore.hpp"

using namespace redDot::fold;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// Independent oracle: the flexible index = first flagged, else last.
static int oracleFlex(const std::vector<BandSpec>& s) {
    for (size_t i = 0; i < s.size(); ++i) if (s[i].flexible) return (int)i;
    return s.empty() ? -1 : (int)s.size() - 1;
}
// Independent oracle: the band widths, computed from scratch.
static std::vector<float> oracleWidths(float total, const std::vector<BandSpec>& s) {
    int flex = oracleFlex(s);
    float others = 0.f;
    for (int i = 0; i < (int)s.size(); ++i) if (i != flex) others += std::max(0.f, s[i].minWidthPx);
    float flexMin = (flex >= 0) ? std::max(0.f, s[flex].minWidthPx) : 0.f;
    float flexW = std::max(flexMin, (std::isfinite(total) && total > 0.f ? total : 0.f) - others);
    std::vector<float> w;
    for (int i = 0; i < (int)s.size(); ++i) w.push_back(i == flex ? flexW : std::max(0.f, s[i].minWidthPx));
    return w;
}

static void checkTiling(float total, const std::vector<BandSpec>& specs, const char* tag) {
    auto rects = layoutBands(total, specs);
    auto wo = oracleWidths(total, specs);
    CHECK(rects.size() == specs.size(), tag);
    // widths match oracle; x0==0; contiguous; titleIds preserved in order
    float x = 0.f;
    float sumMins = 0.f; for (auto& s : specs) sumMins += std::max(0.f, s.minWidthPx);
    for (size_t i = 0; i < rects.size(); ++i) {
        CHECK(std::fabs(rects[i].widthPx() - wo[i]) < 1e-3f, tag);
        CHECK(std::fabs(rects[i].x0Px - x) < 1e-3f, tag);          // contiguous, first x0==0
        CHECK(rects[i].widthPx() >= -1e-6f, tag);                  // never negative
        CHECK(rects[i].titleId == specs[i].titleId, tag);
        if (i + 1 < rects.size())
            CHECK(std::fabs(rects[i].x1Px - rects[i+1].x0Px) < 1e-6f, tag);  // x1==next.x0, no gap/overlap
        x = rects[i].x1Px;
    }
    // last x1 == max(total, sumMins): exact when total allows, overflow-to-mins otherwise
    float expectEnd = std::max((std::isfinite(total) && total > 0.f ? total : 0.f), sumMins);
    CHECK(std::fabs(rects.back().x1Px - expectEnd) < 1e-3f, tag);
}

int main() {
    std::printf("test_fold_band_layout\n");

    // Spec lists: 1 band; 2 flexible-left; 2 flexible-right; 3 bands.
    std::vector<std::vector<BandSpec>> specLists = {
        { {100, 90.f, true} },
        { {100, 120.f, true}, {101, 90.f, false} },               // flexible left
        { {100, 90.f, false}, {101, 120.f, true} },               // flexible right
        { {100, 60.f, false}, {101, 120.f, true}, {102, 60.f, false} },
    };

    // 1. For every allowed HP from each list's min up to the cap, exact tiling + monotone width.
    for (auto& specs : specLists) {
        float sumMins = 0.f; for (auto& s : specs) sumMins += s.minWidthPx;
        int minHp = contentMinHp(sumMins / mmToPx(1.f));   // sumMins back to mm then min HP
        if (minHp < kMinHp) minHp = kMinHp;
        float prevFlexW = -1.f; int prevHp = -1;
        for (int hp = minHp; hp <= kMaxHp; hp += kStepHp) {
            if (!isAllowedHp(hp, kMinHp)) continue;
            float total = hpToPx(hp);
            checkTiling(total, specs, "exact tiling across HP");
            // dividers are integer-valued
            auto rects = layoutBands(total, specs);
            auto divs = dividerX(rects);
            // One divider per DISTINCT boundary. Equal to bands-1 here because none of these
            // specs is zero-width; the zero-width case is checked on its own below.
            bool anyEmpty = false;
            for (const auto& r : rects) if (r.widthPx() < 0.5f) anyEmpty = true;
            if (!anyEmpty)
                CHECK(divs.size() == (specs.size() > 1 ? specs.size() - 1 : 0), "divider count");
            for (size_t i = 0; i < divs.size(); ++i)
                CHECK(std::fabs((float)divs[i] - rects[i].x1Px) < 0.5f, "divider snaps to the boundary");
            // the flexible band width is monotone non-decreasing in HP
            int fi = oracleFlex(specs);
            if (fi >= 0) {
                float fw = rects[fi].widthPx();
                if (prevHp >= 0) CHECK(fw >= prevFlexW - 1e-3f, "flexible width monotone in HP");
                prevFlexW = fw; prevHp = hp;
            }
        }
    }

    // 2. Title fit: at the MINIMUM width a long title does not fit; a short one does;
    //    a fitting title never extends past its band.
    {
        std::vector<BandSpec> specs = { {100, 45.f, true} };       // narrow band (~3 HP)
        auto rects = layoutBands(hpToPx(kMinHp), specs);
        CHECK(titleFits(rects[0], 2, 10.f) == true,  "short title fits");
        CHECK(titleFits(rects[0], 40, 10.f) == false, "long title does not fit at min HP");
        // a fitting title's drawn extent stays inside the band
        if (titleFits(rects[0], 5, 10.f)) {
            float end = titleAnchorPx(rects[0]) + 5 * kCharAdvancePerFontPx * 10.f;
            CHECK(end <= rects[0].x1Px + 1e-3f, "fitting title stays in band");
        }
        CHECK(titleAnchorPx(rects[0]) >= rects[0].x0Px, "title anchor inside band");
    }

    // 3. Two titles never overlap at the minimum HP (each title clipped to its own band).
    {
        std::vector<BandSpec> specs = { {100, 90.f, false}, {101, 120.f, true} };
        float sumMins = 90.f + 120.f;
        auto rects = layoutBands(std::max(hpToPx(kMinHp), sumMins), specs);
        // the first title, if it fits, ends before the second band starts
        if (titleFits(rects[0], 6, 9.f)) {
            float end0 = titleAnchorPx(rects[0]) + 6 * kCharAdvancePerFontPx * 9.f;
            CHECK(end0 <= rects[1].x0Px + 1e-3f, "title0 ends before band1");
        }
    }

    // 4. Degenerate inputs: zero/negative total, no flexible, two flexible — no crash, defined.
    {
        std::vector<BandSpec> specs = { {100, 90.f, false}, {101, 60.f, false} };   // 0 flexible -> last absorbs
        checkTiling(0.f, specs, "zero total, 0 flexible");
        checkTiling(-50.f, specs, "negative total");
        auto r = layoutBands(400.f, specs);
        CHECK(r.back().widthPx() >= 60.f, "0-flexible: last band absorbs remainder");
        CHECK(std::fabs(r.back().x1Px - 400.f) < 1e-3f, "0-flexible still tiles to total");

        std::vector<BandSpec> two = { {100, 50.f, true}, {101, 50.f, true}, {102, 50.f, false} };
        checkTiling(300.f, two, "two flexible: first absorbs");
        auto r2 = layoutBands(300.f, two);
        CHECK(std::fabs(r2[1].widthPx() - 50.f) < 1e-3f, "second flexible stays at min");
    }

    // ── A ZERO-WIDTH BAND GETS ONE DIVIDER, NOT TWO ──
    // Reachable since SandsSendsBand gained column groups with NO always-on one: hide all
    // three and the band stays enabled while contributing nothing. Its rect is then x0 == x1,
    // both its boundaries round to the same pixel, and the seam was drawn twice -- double
    // alpha, at a position that marks nothing.
    {
        std::vector<BandSpec> specs = {
            { 0, 100.f, false },
            { 1,   0.f, false },      // the all-columns-hidden band
            { 2, 150.f, false },
        };
        auto rects = layoutBands(250.f, specs);
        CHECK(rects.size() == 3, "a zero-width band still gets a rect");
        CHECK(rects[1].widthPx() == 0.f, "and it is zero wide");
        CHECK(rects[1].x0Px == rects[1].x1Px, "so its edges coincide");

        auto divs = dividerX(rects);
        CHECK(divs.size() == 1, "one divider, not two -- the duplicate boundary is dropped");
        CHECK(divs[0] == 100, "at the one distinct position");

        // Two zero-width bands in a row collapse to the same one divider.
        std::vector<BandSpec> two = {
            { 0, 100.f, false }, { 1, 0.f, false }, { 2, 0.f, false }, { 3, 150.f, false },
        };
        auto r2 = layoutBands(250.f, two);
        auto d2 = dividerX(r2);
        CHECK(d2.size() == 1, "two adjacent zero-width bands still yield one divider");

        // A zero-width band at the END has no interior boundary of its own to add.
        std::vector<BandSpec> tail = { { 0, 100.f, false }, { 1, 150.f, false }, { 2, 0.f, false } };
        auto r3 = layoutBands(250.f, tail);
        auto d3 = dividerX(r3);
        // Its boundary lands on the module's OUTER edge, which is not an interior divider.
        CHECK(d3.size() == 1, "a trailing zero-width band adds no divider at the panel edge");
        CHECK(d3[0] == 100, "and the real seam is unmoved");

        // THE ZERO-WIDTH BAND NOT SECOND. Every case above has its empty band right after the
        // first, so each duplicate is a duplicate of the FIRST divider and comparing against
        // xs.front() instead of xs.back() gives the same answer. A mutation proved that, so
        // here is the case that separates them: two real seams, then an empty band whose
        // boundary duplicates the SECOND.
        std::vector<BandSpec> mid = {
            { 0, 80.f,  false },
            { 1, 90.f,  false },
            { 2, 0.f,   false },     // duplicates the seam at 170, not the one at 80
            { 3, 80.f,  false },
        };
        auto r5 = layoutBands(250.f, mid);
        auto d5 = dividerX(r5);
        CHECK(d5.size() == 2, "an empty band mid-run dedups against its own neighbour, not the first");
        CHECK(d5[0] == 80 && d5[1] == 170, "and the two real seams survive in order");

        // The ordinary case is untouched: distinct widths, one divider each.
        std::vector<BandSpec> plain = { { 0, 80.f, false }, { 1, 90.f, false }, { 2, 80.f, false } };
        auto r4 = layoutBands(250.f, plain);
        CHECK(dividerX(r4).size() == 2, "three non-empty bands still give two dividers");
    }

    if (g_fail == 0) std::printf("  OK\n");
    else             std::printf("  %d FAILURE(S)\n", g_fail);
    return g_fail ? 1 : 0;
}
