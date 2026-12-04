// test/test_sands_band_ladder.cpp — the bands of one Sands container share a lane ladder.
//
// WHAT THIS CATCHES, and why a static_assert in each header does not.
// Each band geometry asserts that its own rows follow SandsGrid. That is two separate claims
// about one shared grid, and it leaves the thing that actually matters unchecked: whether the
// bands agree WITH EACH OTHER on screen. A change that moved SandsGrid would keep both asserts
// true while moving both bands, and a band that stopped asking SandsGrid at all would keep
// compiling until someone looked at a knob row sitting between two lanes.
//
// It was that shape before this test existed. The Distribution band took ROW_TOP 27 and
// ROW_PITCH 12.6 from its own 52 HP expander panel while SandsGrid said 25.5 and 13, so the
// two drifted from +1.5 mm at lane 0 to -0.9 mm at lane 6 -- nearly level at the ends, worst
// in the middle, which is the hardest version to notice by eye.
//
// The oracle here is the ladder stated arithmetically, not either header's accessor:
// lanes start below the voice-LOR strip and step by one lane height.
//
// Compile: see test/run_all.sh (the registry is the source of truth).
#include <cmath>
#include <cstdio>

#include "../src/SandsDistributionBandGeometry.hpp"
#include "../src/SandsMacroHostBandGeometry.hpp"
#include "../src/ui/SandsGrid.hpp"

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

namespace SG = dotModular::SandsGrid;

// The ladder, written out rather than called: editor box top, then the LOR strip, then lanes.
static float oracleRow(int lane) {
    return SG::LANE_TOP + SG::RANGE_LANE_H + ((float)lane + 0.5f) * SG::LANE_H;
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    std::printf("sands band ladder:\n");

    const int lanes = SG::POLY_LANES;
    CHECK(lanes == 7, "SandsGrid says seven poly lanes");
    CHECK(redDot::sandsDist::LANES == lanes,
          "the Distribution band covers the same lane count as the grid");
    CHECK(redDot::sandsMacroHost::LANES == lanes,
          "the Macro host band covers the same lane count as the grid");

    for (int l = 0; l < lanes; ++l) {
        char msg[160];
        const float want = oracleRow(l);
        const float dist = redDot::sandsDist::rowY(l);
        const float edit = redDot::sandsMacroHost::laneCentreY(l);

        std::snprintf(msg, sizeof msg,
                      "lane %d: the Distribution band's knob row is %.3f, the ladder says %.3f",
                      l, (double)dist, (double)want);
        CHECK(near(dist, want), msg);

        std::snprintf(msg, sizeof msg,
                      "lane %d: the Macro host editor's lane is %.3f, the ladder says %.3f",
                      l, (double)edit, (double)want);
        CHECK(near(edit, want), msg);

        // The one that matters on screen: the two bands level with each other.
        std::snprintf(msg, sizeof msg,
                      "lane %d: knob row %.3f and editor lane %.3f are %.3f mm apart -- side by "
                      "side in a container that reads as a row not belonging to its lane",
                      l, (double)dist, (double)edit, (double)std::fabs(dist - edit));
        CHECK(near(dist, edit), msg);
    }

    // The LOR strip is above lane 0 and the lanes do not start inside it.
    CHECK(near(SG::laneAreaTop(), SG::LANE_TOP + SG::RANGE_LANE_H),
          "the lane area starts below the voice-LOR strip");
    CHECK(oracleRow(0) - SG::LANE_H * 0.5f >= SG::laneAreaTop() - 1e-4f,
          "lane 0's top edge is at or below the lane area's top");

    // The ladder fills the editor box exactly: strip + lanes, no slack, no overrun.
    CHECK(near(SG::RANGE_LANE_H + (float)lanes * SG::LANE_H, SG::polyBoxHeight()),
          "the LOR strip plus the lanes is exactly the editor box height");
    CHECK(near(redDot::sandsMacroHost::ED_H, SG::polyBoxHeight()),
          "the Macro host band sizes the editor to the grid's box height");

    // And the last row still clears the footer the Distribution band was built against.
    CHECK(redDot::sandsDist::rowY(lanes - 1) < 113.f,
          "the last knob row clears the footer at 113 mm");

    if (g_fail == 0)
        std::printf("  ok (%d lanes, both bands on the ladder, rows level)\n", lanes);
    return g_fail == 0 ? 0 : 1;
}
