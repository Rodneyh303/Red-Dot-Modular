// test/test_sands_band_ladder.cpp — the bands of one Sands container share a lane ladder.
//
// WHAT THIS CATCHES, and why a static_assert in each header does not.
// Each band geometry asserts that its own rows follow SandsGrid. That is two separate claims
// about one shared grid, and it leaves the thing that actually matters unchecked: whether the
// bands agree WITH EACH OTHER on screen. A change that moved SandsGrid would keep both asserts
// true while moving every band, and a band that stopped asking SandsGrid at all would keep
// compiling until someone looked at a knob row sitting between two lanes.
//
// It was that shape before this test existed. The Distribution band took ROW_TOP 27 and
// ROW_PITCH 12.6 from its own 52 HP expander panel while SandsGrid said 25.5 and 13, so the
// two drifted from +1.5 mm at lane 0 to -0.9 mm at lane 6 -- nearly level at the ends, worst
// in the middle, which is the hardest version to notice by eye.
//
// AND IT STAYED THAT SHAPE FOR THE SENDS BAND, which this test did not cover until 2026-12-04.
// Its constants lived in SandsSendsBand.hpp, which includes rack.hpp through IFoldBand, so the
// test could not reach them -- and that was the band still carrying the subpanel's own
// 27.0/12.6 while the other two had moved. A test that covers two of three things is how the
// third keeps its old bug. The constants are in SandsSendsBandGeometry.hpp now, Rack-free,
// which is what made covering it possible. Every band of a Sands container belongs here.
//
// The oracle here is the ladder stated arithmetically, not either header's accessor:
// lanes start below the voice-LOR strip and step by one lane height.
//
// Compile: see test/run_all.sh (the registry is the source of truth).
#include <cmath>
#include <cstdio>

#include "../src/SandsDistributionBandGeometry.hpp"
#include "../src/SandsMacroHostBandGeometry.hpp"
#include "../src/SandsEastHostBandGeometry.hpp"
#include "../src/SandsSendsBandGeometry.hpp"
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
    CHECK(redDot::sandsSends::LANES == lanes,
          "the Sends band covers the same lane count as the grid");
    CHECK(redDot::sandsEastHost::LANES == lanes,
          "the East host band covers the same lane count as the grid");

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

        const float send = redDot::sandsSends::rowY(l);
        std::snprintf(msg, sizeof msg,
                      "lane %d: the Sends band's knob row is %.3f, the ladder says %.3f",
                      l, (double)send, (double)want);
        CHECK(near(send, want), msg);

        // The one that matters on screen: the bands level with EACH OTHER. Checked pairwise
        // across all three, not just against the oracle, because that is the comparison a
        // person makes when the three sit side by side in one container.
        std::snprintf(msg, sizeof msg,
                      "lane %d: Distribution knob row %.3f and editor lane %.3f are %.3f mm "
                      "apart -- side by side in a container that reads as a row not belonging "
                      "to its lane",
                      l, (double)dist, (double)edit, (double)std::fabs(dist - edit));
        CHECK(near(dist, edit), msg);

        std::snprintf(msg, sizeof msg,
                      "lane %d: Sends knob row %.3f and editor lane %.3f are %.3f mm apart",
                      l, (double)send, (double)edit, (double)std::fabs(send - edit));
        CHECK(near(send, edit), msg);

        std::snprintf(msg, sizeof msg,
                      "lane %d: Sends knob row %.3f and Distribution knob row %.3f are %.3f mm "
                      "apart -- the two knob bands of one container",
                      l, (double)send, (double)dist, (double)std::fabs(send - dist));
        CHECK(near(send, dist), msg);

        // East's editor, the other container's host. It shares the Distribution band with the
        // Macro group, so a drift here would show as East's lanes sitting off the SAME knob
        // rows that Macro's lanes line up with.
        const float east = redDot::sandsEastHost::laneCentreY(l);
        std::snprintf(msg, sizeof msg,
                      "lane %d: the East host editor's lane is %.3f, the ladder says %.3f",
                      l, (double)east, (double)want);
        CHECK(near(east, want), msg);
        std::snprintf(msg, sizeof msg,
                      "lane %d: East's editor lane %.3f and Macro's %.3f are %.3f mm apart -- "
                      "the two hosts must agree, they share the Distribution band",
                      l, (double)east, (double)edit, (double)std::fabs(east - edit));
        CHECK(near(east, edit), msg);
        std::snprintf(msg, sizeof msg,
                      "lane %d: East's editor lane %.3f and the Distribution knob row %.3f are "
                      "%.3f mm apart", l, (double)east, (double)dist,
                      (double)std::fabs(east - dist));
        CHECK(near(east, dist), msg);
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
        std::printf("  ok (%d lanes; Macro editor, East editor, Sends and Distribution all on the ladder, rows level pairwise)\n", lanes);
    return g_fail == 0 ? 0 : 1;
}
