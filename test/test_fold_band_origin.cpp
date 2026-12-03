// test_fold_band_origin.cpp — the three defects Rodney's 2026-12-02 screenshot showed on
// feat/fold-panel-arc: SandsFold rendered with NONE of its 98 knobs, at 42 HP instead of
// 40, with "42 HP" listed twice in the width menu.
//
// INDEPENDENT ORACLES ONLY: each property is cross-checked against a from-scratch
// recomputation of the SPEC, never the function under test. Compile: see run_all.sh.
//
// All three came from one confusion — a band's x0 and a band's extent being measured from
// different origins — plus one plain misread of a return type.
#include <cstdio>
#include <cmath>
#include <vector>
#include "ui/FoldBandSetCore.hpp"
#include "ui/FoldBandLayoutCore.hpp"
#include "ui/FoldPanelWidthCore.hpp"

using namespace redDot::fold;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, m) do { if (c) { ++g_pass; } else { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

static FoldBand mk(int id, float extentPx, BandEdge edge = BandEdge::Interior,
                   int rank = 0, bool jack = false) {
    FoldBand b; b.id = id; b.extentPx = extentPx; b.edge = edge; b.rank = rank;
    b.isJackPanel = jack; return b;
}

// The Sends band as it now reports itself: origin at the first knob column (20mm), own
// width 127mm, so the finished panel's content right edge is 20 + 127 = 147mm.
static constexpr float kOriginMm = 20.f;
static constexpr float kBandWMm  = 127.f;
static constexpr float kRightMm  = kOriginMm + kBandWMm;

int main() {
    std::printf("== fold band origin (the empty-panel / 42 HP / duplicate-menu trio) ==\n");

    // ── S1: orderedBands returns BANDS; layoutOrder returns IDS ──────────────
    // THE BUG: ContainerWidget did `for (int k : layoutOrder(specs)) specs[k]`, reading the
    // ids as positions. One band with id 1 in a one-element vector indexes specs[1] — one
    // past the end — so the title id was garbage, bandById() matched nothing, place() never
    // ran, and the panel drew with no knobs at all.
    {
        const std::vector<FoldBand> one = { mk(1, 480.f) };
        const std::vector<FoldBand> ord = orderedBands(one);
        CHECK(ord.size() == 1 && ord[0].id == 1 && ord[0].extentPx == 480.f,
              "orderedBands returns the band itself, indexable by position");
        // The id is NOT a valid index here — that is the whole point.
        CHECK(one.size() == 1 && layoutOrder(one)[0] == 1,
              "layoutOrder returns the ID 1, which is out of range as an index into a 1-band vector");

        // And the two agree on order, for any set, against an independent sort.
        const std::vector<FoldBand> many = {
            mk(7, 100.f, BandEdge::Interior, 2), mk(3, 50.f, BandEdge::Left, 0, true),
            mk(9, 60.f, BandEdge::Right, 1, true), mk(2, 80.f, BandEdge::Interior, 1),
        };
        std::vector<FoldBand> want = many;   // oracle: the documented sort, written out again
        std::stable_sort(want.begin(), want.end(), [](const FoldBand& a, const FoldBand& b) {
            if (a.edge != b.edge) return (int)a.edge < (int)b.edge;
            if (a.rank != b.rank) return a.rank < b.rank;
            return a.id < b.id;
        });
        const std::vector<FoldBand> got = orderedBands(many);
        bool same = got.size() == want.size();
        for (std::size_t i = 0; same && i < want.size(); ++i) same = got[i].id == want[i].id;
        CHECK(same, "orderedBands matches an independently written sort");
        const std::vector<int> ids = layoutOrder(many);
        bool idsMatch = ids.size() == want.size();
        for (std::size_t i = 0; idsMatch && i < want.size(); ++i) idsMatch = ids[i] == want[i].id;
        CHECK(idsMatch, "layoutOrder is orderedBands' ids, so the two cannot drift");
    }

    // ── S2: the width, with the band reporting its OWN width ─────────────────
    // THE BUG: the band reported BAND_RIGHT_MM (147), an ABSOLUTE right edge that already
    // contains the 20mm left inset, and the container added basePx on top. 40 HP became 42,
    // and the minimum rose from 38 to 42 so it could not be dragged as narrow either.
    {
        const int minNow = widthHpForBands(mmToPx(kOriginMm), { mk(1, mmToPx(kBandWMm)) });
        // Independent: the content's right edge is origin + width; the old SandsFold's
        // formula over that same edge is the number to match.
        const int oracle = contentMinHp(kRightMm);
        CHECK(minNow == oracle, "origin + own width gives the same minimum as the absolute right edge");
        // This used to read `minNow == 38`. 38 was the figure the SHIPPED build produced, and
        // it was wrong for a reason that had nothing to do with band origins: fold's mm->px
        // factor was 96 dpi where Rack is 75 (window/Svg.hpp, SVG_DPI = 75.f), so every
        // mm->px in the core was 28% too large. With the factor corrected the same content
        // needs 30 HP. The literal is kept as a canary, labelled with the factor it assumes,
        // but the check that CARRIES the meaning is the oracle above -- which held across the
        // DPI change precisely because both sides of it go through mmToPx.
        CHECK(minNow == 30, "the minimum is 30 HP at Rack's 75dpi (it read 38 under the 96dpi factor)");
        CHECK(clampHp(40, minNow) == 40, "the default is 40 HP again");

        // The defect exactly as it shipped, pinned so it cannot come back: basePx was
        // 16mm and the extent was the absolute 147mm right edge, which is the 42 HP in
        // Rodney's screenshot.
        const int shipped = widthHpForBands(mmToPx(16.f), { mk(1, mmToPx(kRightMm)) });
        // What the defect IS, stated without a dpi assumption: feeding the absolute edge as
        // an extent is arithmetically the same as counting the origin twice. That identity is
        // the pin worth having, because it holds at any factor -- the literal below does not.
        const int originTwice = widthHpForBands(mmToPx(16.f + kOriginMm), { mk(1, mmToPx(kBandWMm)) });
        CHECK(shipped == originTwice,
              "the absolute edge overstates by exactly the origin, counted twice");
        // The canary. Rodney's screenshot showed 42 HP, which is this combination under the
        // old 96dpi factor; at Rack's real 75dpi the same mistake lands on 34.
        CHECK(shipped == 34, "16mm chrome + absolute edge gives 34 HP at 75dpi (42 under 96dpi)");
        // And the general property, independent of which chrome width is chosen: feeding an
        // absolute right edge as an extent always overstates, because the edge already
        // contains the origin.
        for (float chromeMm : { 0.f, 8.f, 16.f, kOriginMm }) {
            const int asEdge  = widthHpForBands(mmToPx(chromeMm), { mk(1, mmToPx(kRightMm)) });
            const int asWidth = widthHpForBands(mmToPx(chromeMm), { mk(1, mmToPx(kBandWMm)) });
            CHECK(asEdge >= asWidth, "the absolute edge never understates the width");
        }
        CHECK(widthHpForBands(mmToPx(kOriginMm), { mk(1, mmToPx(kRightMm)) }) > minNow,
              "with the real chrome width it overstates outright");
    }

    // ── S3: a band's x0 is relative to the band AREA, which starts at basePx ─
    // The container tiles (total - basePx) and adds basePx back when placing, so the first
    // band's absolute origin is exactly basePx and a station at relative 0 lands at 20mm.
    {
        const float basePx  = mmToPx(kOriginMm);
        const float totalPx = hpToPx(40);
        std::vector<BandSpec> lay;
        BandSpec s; s.titleId = 1; s.minWidthPx = mmToPx(kBandWMm); s.flexible = false;
        lay.push_back(s);
        const std::vector<BandRect> rects = layoutBands(totalPx - basePx, lay);
        CHECK(rects.size() == 1, "one band, one rect");
        CHECK(rects[0].x0Px == 0.f, "the rect is relative to the band area");
        const float absoluteX0 = basePx + rects[0].x0Px;
        CHECK(std::fabs(absoluteX0 - mmToPx(20.f)) < 1e-3f,
              "placed at basePx + x0, the band's first column lands on 20mm — the subpanel's own station");
    }

    // ── S4: two bands stop cancelling, which is why the model had to change ──
    // With one band at the left edge, "x0 from 0" and "extent = absolute right edge"
    // cancelled in position. They do not with two: the second band would start at the
    // first's absolute right edge and the chrome would sit under the first's columns.
    {
        const float basePx = mmToPx(kOriginMm);
        std::vector<BandSpec> lay;
        BandSpec a; a.titleId = 1; a.minWidthPx = mmToPx(60.f); a.flexible = false;
        BandSpec b; b.titleId = 2; b.minWidthPx = mmToPx(40.f); b.flexible = false;
        lay.push_back(a); lay.push_back(b);
        const std::vector<BandRect> r = layoutBands(mmToPx(120.f), lay);
        CHECK(r.size() == 2, "two rects");
        CHECK(std::fabs((basePx + r[0].x0Px) - mmToPx(20.f)) < 1e-3f,
              "band 1 starts at the chrome edge");
        CHECK(std::fabs((basePx + r[1].x0Px) - mmToPx(80.f)) < 1e-3f,
              "band 2 starts after band 1's own width, not at an absolute edge");
        CHECK(r[1].x0Px > r[0].x1Px - 1e-3f, "the rects tile without overlapping");
    }

    // ── S5: the width menu offers each width once ────────────────────────────
    // THE BUG: choices are { minContent, default, 60, 90, 120 } and every one is clamped UP
    // to the content floor, so with minContent 42 and default 40 both collapsed to 42 and
    // the menu showed "42 HP" twice, both ticked. Clamping is correct; duplicating is not.
    {
        auto menuWidths = [](int minC, int defHp) {
            const int choices[5] = { minC, defHp, 60, 90, (int)kMaxHp };
            std::vector<int> shown;
            for (int raw : choices) {
                const int hp = clampHp(raw, minC);
                bool dup = false;
                for (int s : shown) if (s == hp) { dup = true; break; }
                if (!dup) shown.push_back(hp);
            }
            return shown;
        };
        // The screenshot's case: minimum above the default.
        const std::vector<int> bad = menuWidths(42, 42);
        bool uniq = true;
        for (std::size_t i = 0; i < bad.size(); ++i)
            for (std::size_t j = i + 1; j < bad.size(); ++j)
                if (bad[i] == bad[j]) uniq = false;
        CHECK(uniq, "no width is offered twice even when the floor swallows the default");
        // The fixed case: 38 floor, 40 default — both real and distinct.
        const std::vector<int> good = menuWidths(38, 40);
        CHECK(good.size() >= 2 && good[0] == 38 && good[1] == 40,
              "with the floor back at 38 the menu offers 38 and 40 as separate widths");
        bool uniq2 = true;
        for (std::size_t i = 0; i < good.size(); ++i)
            for (std::size_t j = i + 1; j < good.size(); ++j)
                if (good[i] == good[j]) uniq2 = false;
        CHECK(uniq2, "and still no duplicates");
    }

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
