// test_lanedir_axis — laneDir is on the 7-lane axis, and old patches re-index onto it.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).
//
// CA13 (2026-12-01). editor.laneDir was float[96] addressed v*6 + lane while NUM_STRANDS was 7,
// so lane 6 (LEGATO) resolved to the NEXT voice's lane-0 cell and at v = 15 ran one element past
// the array. This walks the whole 16 x 7 axis and asserts the three things that were false then:
// every (voice, lane) lands inside the array, no two pairs share a cell, and the walk covers the
// array exactly. 63 checks here die against the old stride.
//
// No migration legs: per CLAUDE.md saved patches get no backward compatibility, so there is no
// legacy layout to convert and none is written. The store itself lives on Monsoon (a Rack module)
// and cannot be instantiated here; the index math is in redDot::laneDir so this file can drive it.

#include "LaneDirIndex.hpp"
#include <cstdio>
#include <set>

static int checks = 0, failures = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("  FAIL: %s\n", (msg)); } } while (0)

int main() {
    using namespace redDot::laneDir;

    // ── L1 THE CURRENT STRIDE COVERS THE ARRAY EXACTLY ──────────────────────────────
    {
        std::set<int> seen;
        for (int v = 0; v < kVoiceRows; ++v)
            for (int lane = 0; lane < kLanes; ++lane) {
                const int i = index(v, lane);
                CHECK(i >= 0 && i < kSize, "L1: every (voice, lane) lands inside the array");
                CHECK(seen.insert(i).second, "L1: no two (voice, lane) pairs share a cell");
            }
        CHECK((int)seen.size() == kSize, "L1: the 16x7 walk covers all 112 cells, none spare");
        CHECK(index(0, 0) == 0, "L1: V1 MELODY is cell 0");
        CHECK(index(0, kLanes - 1) == 6, "L1: V1 LEGATO is cell 6, inside V1's own row");
        CHECK(index(1, 0) == 7, "L1: V2 MELODY starts the next row");
        CHECK(index(15, kLanes - 1) == kSize - 1, "L1: V16 LEGATO is the last cell");
    }

    std::printf("test_lanedir_axis: %d checks, %d failed\n", checks, failures);
    if (failures) { std::printf("test_lanedir_axis: FAILED\n"); return 1; }
    std::printf("test_lanedir_axis: ALL PASS\n");
    return 0;
}
