// test_fold_viewport.cpp — the Straits group viewport (FoldViewportCore.hpp): show N
// subpanels, scroll across the rest. INDEPENDENT oracles — expected values recomputed
// from the spec, never from the function under test. Compile: see run_all.sh.
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <vector>
#include "ui/FoldViewportCore.hpp"
#include "ui/FoldPanelWidthCore.hpp"

using namespace redDot::fold;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// Oracles (independent).
static int oMaxScroll(int total, int vis) {
    int t = std::max(0, total);
    int v = (t == 0) ? 1 : std::min(std::max(1, vis), t);
    return std::max(0, t - v);
}

int main() {
    std::printf("test_fold_viewport\n");

    // Sweep total panels and requested visible counts, cross-check every accessor.
    for (int total = 0; total <= 12; ++total) {
        for (int vis : {1, 2, 4, 6, 8}) {
            int ms = maxScroll(total, vis);
            CHECK(ms == oMaxScroll(total, vis), "maxScroll matches oracle");
            CHECK(ms >= 0, "maxScroll non-negative");

            // clampScroll lands in [0, maxScroll] for any raw offset incl. out of range.
            for (int raw : {-5, 0, 1, 3, 7, 100}) {
                int c = clampScroll(raw, total, vis);
                CHECK(c >= 0 && c <= ms, "clampScroll in range");
                if (raw >= 0 && raw <= ms) CHECK(c == raw, "clampScroll identity in range");
            }

            // visibleRange: window inside [0,total), count = min(visible',remaining),
            // and it exactly covers the tail when scrolled to the end.
            for (int scroll = -2; scroll <= total + 2; ++scroll) {
                VisibleRange r = visibleRange(scroll, vis, total);
                if (total == 0) { CHECK(r.first == 0 && r.count == 0, "empty viewport"); continue; }
                int v = std::min(std::max(1, vis), total);
                int first = std::min(std::max(scroll, 0), std::max(0, total - v));
                int count = std::min(v, total - first);
                CHECK(r.first == first && r.count == count, "visibleRange matches oracle");
                CHECK(r.first >= 0 && r.first + r.count <= total, "window inside panel list");
                CHECK(r.count >= 1, "at least one panel visible when panels exist");
            }

            // Arrow enablement is consistent with the clamped position.
            CHECK(canScrollLeft(0, total, vis) == false, "no left scroll at home");
            CHECK(canScrollLeft(ms, total, vis) == (ms > 0), "left enabled only when scrolled");
            CHECK(canScrollRight(ms, total, vis) == false, "no right scroll at end");
            CHECK(canScrollRight(0, total, vis) == (ms > 0), "right enabled when more remain");
            // everything fits -> no scrolling either way
            if (total <= std::min(std::max(1,vis), std::max(total,1)) && total <= vis) {
                CHECK(ms == 0, "fits -> no scroll");
                CHECK(!canScrollLeft(0,total,vis) && !canScrollRight(0,total,vis), "fits -> arrows off");
            }
        }
    }

    // Width: viewport content = visible panels + gaps; HP snapped to the even grid.
    {
        const float panel = 165.f, gap = 2.f, base = 90.f;   // Straits lane-panel ~165 wide
        for (int vis : {1, 2, 4, 6}) {
            float content = (float)vis * panel + (float)(vis - 1) * gap;
            CHECK(std::fabs(viewportContentPx(vis, panel, gap) - content) < 1e-3f, "viewport content px");
            int hp = widthHpForViewport(base, vis, panel, gap);
            int want = (int)std::ceil((base + content) / 15.f);
            if (want < 12) want = 12;
            if (want <= 120 && (want - 12) % 2 != 0) want += 1;
            if (want > 120) want = 120;
            CHECK(hp == want, "viewport HP matches oracle");
            CHECK(hp >= 12 && hp <= 120 && (hp == 120 || (hp - 12) % 2 == 0), "viewport HP allowed");
            // monotone: more visible panels -> wider (or capped)
            if (vis > 1) CHECK(widthHpForViewport(base, vis, panel, gap) >= widthHpForViewport(base, 1, panel, gap), "wider for more panels");
        }
    }

    // Changing visible re-clamps scroll, keeping the left edge where possible.
    {
        int total = 10;
        // at the end with visible=2 (scroll 8), switch to visible=6 -> maxScroll 4 -> clamps to 4.
        CHECK(reclampScrollOnVisibleChange(8, 6, total) == 4, "shrinking window clamps to new end");
        // at scroll 2 with visible=2, switch to visible=4 -> maxScroll 6 -> stays 2 (left stable).
        CHECK(reclampScrollOnVisibleChange(2, 4, total) == 2, "left edge stable when it still fits");
        // everything now fits -> scroll 0
        CHECK(reclampScrollOnVisibleChange(5, 10, total) == 0, "all fit -> home");
    }

    // ── viewportPlacements — the slots are FIXED, the panels scroll ────────────────────
    // The invariant that matters, and the one the obvious implementation gets wrong: slot k
    // always sits at k * pitch, and scrolling changes which PANEL is in slot k. Offsetting x
    // by scroll * pitch instead slides the content off the right edge -- a viewport that
    // scrolls its window rather than its contents.
    {
        char msg[200];
        const float panelPx = 30.58f * (15.f / 5.08f);   // a Straits subpanel: 6.02 HP of content
        const float gapPx   = 6.f;
        const float pitch   = panelPx + gapPx;
        const int   total   = 14;                        // 8 subgate + 5 lane + 1 qmix/oct

        for (const int visible : { 1, 2, 4, 6 }) {
            for (int scroll = 0; scroll <= oMaxScroll(total, visible); ++scroll) {
                const std::vector<ViewportSlot> pl =
                    viewportPlacements(scroll, visible, total, panelPx, gapPx);
                // independent oracle for the window, not visibleRange()
                const int oFirst = std::min(std::max(0, scroll), oMaxScroll(total, visible));
                const int oCount = std::min(visible, total - oFirst);

                std::snprintf(msg, sizeof msg, "visible=%d scroll=%d: %d slots, expected %d",
                              visible, scroll, (int)pl.size(), oCount);
                CHECK((int)pl.size() == oCount, msg);

                bool slotsFixed = true, panelsScroll = true;
                for (int k = 0; k < (int)pl.size(); ++k) {
                    if (std::fabs(pl[(std::size_t)k].x0Px - (float)k * pitch) > 1e-3f) slotsFixed = false;
                    if (pl[(std::size_t)k].panel != oFirst + k) panelsScroll = false;
                }
                std::snprintf(msg, sizeof msg,
                              "visible=%d scroll=%d: slot k must sit at k*pitch whatever the scroll",
                              visible, scroll);
                CHECK(slotsFixed, msg);
                std::snprintf(msg, sizeof msg,
                              "visible=%d scroll=%d: slot k must hold panel first+k", visible, scroll);
                CHECK(panelsScroll, msg);

                if (!pl.empty()) {
                    const float span = pl.back().x0Px + panelPx;
                    const float want = (float)oCount * panelPx + (float)(oCount - 1) * gapPx;
                    std::snprintf(msg, sizeof msg,
                                  "visible=%d scroll=%d: placed span %f, expected %f",
                                  visible, scroll, (double)span, (double)want);
                    CHECK(std::fabs(span - want) < 1e-3f, msg);
                }
            }
        }

        // Every panel must be REACHABLE by scrolling, or a subpanel exists the player can
        // never see -- the failure the viewport exists to prevent.
        for (const int visible : { 1, 2, 4, 6 }) {
            std::vector<bool> seen((std::size_t)total, false);
            for (int scroll = 0; scroll <= oMaxScroll(total, visible); ++scroll)
                for (const ViewportSlot& sl : viewportPlacements(scroll, visible, total, panelPx, gapPx))
                    if (sl.panel >= 0 && sl.panel < total) seen[(std::size_t)sl.panel] = true;
            bool all = true;
            for (bool b : seen) if (!b) all = false;
            std::snprintf(msg, sizeof msg, "visible=%d: all %d panels reachable by scrolling",
                          visible, total);
            CHECK(all, msg);
        }

        CHECK(viewportPlacements(0, 2, 0, panelPx, gapPx).empty(), "no panels -> no slots");
        CHECK(!viewportPlacements(99, 2, 3, panelPx, gapPx).empty(),
              "an out-of-range scroll is clamped, not emptied");
        CHECK(viewportPlacements(0, 99, 3, panelPx, gapPx).size() == 3,
              "visible beyond the panel count shows all, with no empty trailing slots");
    }

    if (g_fail == 0) std::printf("  OK\n");
    else             std::printf("  %d FAILURE(S)\n", g_fail);
    return g_fail ? 1 : 0;
}
