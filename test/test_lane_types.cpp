// test_lane_types.cpp — the EditorLane/EngineLane strong types + toEngine/toEditor bridge.
//
// Lane-index unification: editor == engine == strand (the PL_* enum was reordered
// to match the visual/editor/strand order). toEngine/toEditor are now IDENTITY.
// These types are kept for call-site readability but no longer permute.
#include "dsp/LaneMapping.hpp"
#include "dsp/VoiceLaneTypes.hpp"   // Element + allElements (also compiles that header's namespace-scope static_asserts)
#include <cstdio>

using namespace dotModular;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

int main() {
    // Lane-index unification: editor == engine (identity).
    //   0 MEL  1 OCT  2 QMIX  3 REST  4 ACC  5 VAR  6 LEG
    CHECK(toEngine(EditorLane(0)).v == 0, "editor MELODY -> engine 0 (identity)");
    CHECK(toEngine(EditorLane(1)).v == 1, "editor OCTAVE -> engine 1 (identity)");
    CHECK(toEngine(EditorLane(2)).v == 2, "editor QMIX -> engine 2 (identity)");
    CHECK(toEngine(EditorLane(3)).v == 3, "editor REST -> engine 3 (identity)");
    CHECK(toEngine(EditorLane(4)).v == 4, "editor ACCENT -> engine 4 (identity)");

    // VAR/LEG are full poly lanes (identity too).
    CHECK(toEngine(EditorLane(5)).v == 5, "editor VAR -> engine 5 (identity)");
    CHECK(toEngine(EditorLane(6)).v == 6, "editor LEG -> engine 6 (identity)");
    CHECK(toEditor(toEngine(EditorLane(5))).v == 5, "editor VAR round-trips (identity)");
    CHECK(toEditor(toEngine(EditorLane(6))).v == 6, "editor LEG round-trips (identity)");

    // Inverse: engine -> editor (identity).
    CHECK(toEditor(EngineLane(0)).v == 0, "engine 0 -> editor 0 (identity)");
    CHECK(toEditor(EngineLane(1)).v == 1, "engine 1 -> editor 1 (identity)");
    CHECK(toEditor(EngineLane(2)).v == 2, "engine 2 -> editor 2 (identity)");
    CHECK(toEditor(EngineLane(3)).v == 3, "engine 3 -> editor 3 (identity)");
    CHECK(toEditor(EngineLane(4)).v == 4, "engine 4 -> editor 4 (identity)");

    // Round-trip over the poly lanes.
    for (int el = 0; el < POLY_LANE_COUNT; ++el)
        CHECK(toEditor(toEngine(EditorLane(el))).v == el, "editor->engine->editor round-trips");

    // ── Compile-time safety (documented; uncommenting must FAIL to compile) ──────
    // EngineLane bad = EditorLane(0);        // no EditorLane -> EngineLane conversion
    // int raw = EditorLane(0);               // no EditorLane -> int conversion
    // EditorLane x = 0;                      // construction is explicit only
    // if (EditorLane(0) == EngineLane(0)) {} // no cross-type comparison

    // ── Element: the 9 ownable things on one voice ───────────────────────────────
    // The capability matrix is pinned at compile time in VoiceLaneTypes.hpp; these
    // runtime checks cover what a static_assert cannot say well — that a LOOP over
    // allElements() sees each element once, that the two singletons appear exactly
    // once each, and that the prob-lane prefix lines up with allLanes() index for
    // index (the property an ownership loop relies on).
    {
        int perKind[3] = {0,0,0};
        bool laneSeen[kLaneIdCount] = {};
        for (const Element& e : allElements()) {
            perKind[(int)e.kind()]++;
            if (e.isProbLane()) {
                const int l = e.lane().l;
                CHECK(l >= 0 && l < kLaneIdCount, "a prob-lane element carries an in-range LaneId");
                if (l >= 0 && l < kLaneIdCount) {
                    CHECK(!laneSeen[l], "each probability lane appears exactly once in allElements()");
                    laneSeen[l] = true;
                }
            }
        }
        CHECK(perKind[(int)Element::Kind::ProbLane]  == kLaneIdCount, "allElements() holds all 7 probability lanes");
        CHECK(perKind[(int)Element::Kind::VoiceLane] == 1, "exactly ONE voice lane per voice (a singleton, not a set)");
        CHECK(perKind[(int)Element::Kind::Mask]      == 1, "exactly ONE mask per voice (a singleton, not a set)");
        for (int l = 0; l < kLaneIdCount; ++l)
            CHECK(laneSeen[l], "every probability lane is covered by allElements()");
        // The prefix alignment: element i IS lane i for the first 7.
        for (int l = 0; l < kLaneIdCount; ++l)
            CHECK(allElements()[l] == Element::probLane(allLanes()[l]),
                  "allElements()[i] is allLanes()[i] for the 7-lane prefix");
        // Exactly one element answers each singleton capability — so a loop asking
        // "who owns the cycle mode?" or "who carries the painted pattern?" cannot
        // get two answers.
        int cyc = 0, paint = 0, borrow = 0, prob = 0;
        for (const Element& e : allElements()) {
            cyc    += e.hasCycleMode()      ? 1 : 0;
            paint  += e.hasPaintedPattern() ? 1 : 0;
            borrow += e.borrowsTiming()     ? 1 : 0;
            prob   += e.hasProbability()    ? 1 : 0;
        }
        CHECK(cyc    == 1, "exactly one element carries the cycle mode (the voice lane)");
        CHECK(paint  == 1, "exactly one element carries a painted pattern (the mask)");
        CHECK(borrow == 1, "exactly one element borrows its timing (the mask)");
        CHECK(prob   == kLaneIdCount, "exactly the 7 probability lanes carry probability");
    }
    // Element compile-time safety (uncommenting must FAIL):
    // Element e{Element::Kind::Mask, -1};   // mint-only: the ctor is private
    // Element f = LaneId(0);                 // no LaneId -> Element conversion
    // LaneId g = Element::mask();            // no Element -> LaneId conversion

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
