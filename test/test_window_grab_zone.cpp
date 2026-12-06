// test_window_grab_zone — CC_PROMPT (sands-grab-and-width) FINDING 1, the END grab zone.
//
// THE REPORTED BUG (2026-12-06 Rack run): a probability lane's LENGTH could not be dragged off
// its default. Every length drag classified Z_WINDOW (a body MOVE), never Z_END (an edge
// RESIZE) — the diagnostic showed "commit before=16 after=16" with only the offset moving.
//
// THE CAUSE: windowEdgeW fed classifyWindow a one-cell END zone. It was max(stepW, 4 mm) with no
// span term, and on a 32-cell grid stepW (~14 px) already exceeds 4 mm, so the span/3 cap never
// bound and every window longer than ~3 cells got an END zone of ONE cell (~14 px of a 224 px
// window). Miss that ~14 px and the press fell into the body, which slides.
//
// THE FIX: SandsRangeGestureCore::windowEdgeZoneW gives a quarter of the span per edge, floored
// at one cell / 4 mm and capped at span/3 (so the middle third stays a MOVE body). This pins
// that, driving classifyWindow with the SAME core windowEdgeZoneW the editor now uses (the
// editor's windowEdgeW is a one-line call to it). It FAILS against the old one-cell zone: the
// reproduce below recomputes the old width and shows the same press read as Z_WINDOW.
//
// Rack-free: SandsRangeGestureCore only. Compile: see test/run_all.sh (the TESTS[] registry).
#include "../src/ui/SandsRangeGestureCore.hpp"

#include <cstdio>

using Core = redDot::SandsRangeGestureCore;

static int checks = 0, failures = 0;
static void CHECK(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

int main() {
    std::printf("== window grab zone: a length-16 window on a 32-cell grid has a findable END zone ==\n");

    // A representative 32-cell grid. stepW 14 px is the real lane cell width; minPx 12 stands in
    // for the editor's mm2px(4) ~= 11.8 px (the core takes it as a parameter, so this is Rack-free).
    const int   STEP_COUNT = 32;
    const float stepW      = 14.f;
    const float minPx      = 12.f;
    const float gridL      = 0.f;
    const float gridR      = STEP_COUNT * stepW;   // 448

    // A contiguous length-16 window at offset 0: bars 0..15.
    const int   len         = 16;
    const float startBoundX = 0.f * stepW;               // getStepX(0)
    const float endBoundX   = 15.f * stepW + stepW;      // getStepX(15) + stepW == 224
    const float spanPx      = len * stepW;               // 224

    // ── the fix: the END zone is several cells, not one ──
    const float edgeW = Core::windowEdgeZoneW(spanPx, stepW, minPx);
    char msg[160];
    std::snprintf(msg, sizeof msg,
                  "windowEdgeZoneW is at least 3 cells on a 16-cell window (got %.1f px = %.2f cells; "
                  "one cell = %.1f)", edgeW, edgeW / stepW, stepW);
    CHECK(edgeW >= 3.f * stepW - 0.5f, msg);

    // ── the END zone's x-range returns Z_END ──
    // A press 3 cells inboard of the end boundary must grab the END edge, not the body. This is
    // exactly where the old one-cell zone sent the drag into Z_WINDOW (the bug).
    auto classify = [&](float x) {
        return Core::classifyWindow(x, startBoundX, endBoundX, edgeW, gridL, gridR, spanPx, stepW);
    };
    const float x3in = endBoundX - 3.f * stepW;   // 182 — 3 cells inside the end
    const float x2in = endBoundX - 2.f * stepW;   // 196 — 2 cells inside the end
    CHECK(classify(x3in) == Core::Z_END, "a press 3 cells inboard of the end grabs Z_END");
    CHECK(classify(x2in) == Core::Z_END, "a press 2 cells inboard of the end grabs Z_END");

    // The body (MOVE) still exists — the span/3 cap keeps a non-empty middle.
    const float xMid = startBoundX + spanPx * 0.5f;   // 112
    CHECK(classify(xMid) == Core::Z_WINDOW, "the window centre is still a MOVE body (Z_WINDOW)");
    // And the START edge is unaffected.
    CHECK(classify(startBoundX + 0.5f * stepW) == Core::Z_START, "the first cell grabs Z_START");

    // ── REPRODUCE: the old one-cell zone read the same press as a body MOVE ──
    // The old width was max(stepW, minPx) capped at span/3, with NO quarter-span term.
    const float oldWant  = std::max(stepW, minPx);
    const float oldEdgeW = std::min(oldWant, spanPx / 3.f);   // == stepW == one cell here
    CHECK(oldEdgeW <= stepW + 0.5f, "the OLD zone was one cell (the reproduce premise)");
    const Core::Zone oldZoneAt3in =
        Core::classifyWindow(x3in, startBoundX, endBoundX, oldEdgeW, gridL, gridR, spanPx, stepW);
    CHECK(oldZoneAt3in == Core::Z_WINDOW,
          "with the OLD one-cell zone the same press was Z_WINDOW (a slide) — the bug this fixes");

    // ── COST at short windows (span/3 binds; body stays non-empty) ──
    for (int L : {2, 3}) {
        const float sp = L * stepW;
        const float ew = Core::windowEdgeZoneW(sp, stepW, minPx);
        const float body = sp - 2.f * std::min(ew, sp / 3.f);
        std::snprintf(msg, sizeof msg,
                      "length %d: edge capped at span/3, MOVE body stays non-empty (body=%.1f px)", L, body);
        CHECK(body > 0.f, msg);
    }

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
