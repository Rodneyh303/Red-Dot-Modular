// test_tier_id_formulas — the shared tier id arithmetic produces exactly what the
// per-tier copies produced.
//
// CC_PROMPT_SHARED_TIER_IDS folded Macro's and East's duplicated port-id formulas into
// src/SandsTierIds.hpp. That removes the fork Rodney named ("the same START + lane*4 + col,
// written separately in each header") and concentrates both tiers on one copy — so the one
// copy now needs pinning. lint_tier_id_formulas.py stops a SECOND copy appearing; nothing
// stopped THIS copy being quietly changed.
//
// The delegations were textually one-to-one, so this asserts against the arithmetic the
// call sites used to spell inline, swept over the full lane/column space rather than a
// sample. A "tidy-up" of laneColId that changed the stride, dropped the base, or reordered
// the terms fails here.
//
// Rack-free: SandsTierIds.hpp is constexpr int over ints by design, so this needs no SDK.
//
// NOTE ON THE FAILURE MODE: the static_asserts at the bottom fire at COMPILE time, so a
// mutation of the shared header reports as "COMPILE ERROR" in run_all rather than
// "RUNTIME FAIL". That is earlier and stricter, not a broken test. Mutation-verified both
// ways: a 4 -> 5 column stride and a dropped `localId >= count` guard each fail the gate.
#include <cstdio>
#include "SandsTierIds.hpp"

using namespace redDot::sandsTierIds;
static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

int main() {
    std::printf("test_tier_id_formulas: the shared copy matches the arithmetic it replaced\n");

    // ── laneColId: base + lane*4 + col, the 4-columns-per-lane tier formula ──
    // Bases are the real ones the call sites pass (CV_START, ATTEN_START, SEND_DISP_START
    // differ per tier, so sweep a range rather than hard-code one tier's numbers).
    bool laneColOK = true;
    for (int base = 0; base <= 64; ++base)
        for (int lane = 0; lane < 7; ++lane)          // the full lane complement
            for (int col = 0; col < 4; ++col)          // LEN / OFF / ROT / SPR
                laneColOK = laneColOK && (laneColId(base, lane, col) == base + lane * 4 + col);
    CHECK(laneColOK, "laneColId(base,lane,col) == base + lane*4 + col over base 0..64, 7 lanes, 4 cols");

    // Column stride is FOUR. Pinned separately: a stride change is the single most likely
    // "improvement" to this header and would silently re-map every tier jack.
    CHECK(laneColId(0, 1, 0) - laneColId(0, 0, 0) == 4, "laneColId: consecutive lanes are 4 apart");
    CHECK(laneColId(0, 0, 1) - laneColId(0, 0, 0) == 1, "laneColId: consecutive columns are 1 apart");
    CHECK(laneColId(100, 0, 0) == 100, "laneColId: lane 0 col 0 IS the base");

    // ── laneId: base + lane, the per-lane formula ──
    bool laneOK = true;
    for (int base = 0; base <= 64; ++base)
        for (int lane = 0; lane < 7; ++lane)
            laneOK = laneOK && (laneId(base, lane) == base + lane);
    CHECK(laneOK, "laneId(base,lane) == base + lane over base 0..64, 7 lanes");

    // ── bandLocalToGlobal: the fold band-union mapper, guards included ──
    // The replaced body was:
    //   (base < 0 || localId < 0 || localId >= count) ? -1 : base + localId
    bool mapOK = true;
    for (int base = -2; base <= 48; ++base)
        for (int count = 0; count <= 48; ++count)
            for (int local = -2; local <= 50; ++local) {
                const int want = (base < 0 || local < 0 || local >= count) ? -1 : base + local;
                mapOK = mapOK && (bandLocalToGlobal(base, count, local) == want);
            }
    CHECK(mapOK, "bandLocalToGlobal matches the guarded ternary it replaced, sentinels included");

    // The three guards, named individually so a failure says which one went.
    CHECK(bandLocalToGlobal(-1, 10, 0) == -1, "bandLocalToGlobal: negative base -> -1 (unknown band)");
    CHECK(bandLocalToGlobal(0, 10, -1) == -1, "bandLocalToGlobal: negative local id -> -1");
    CHECK(bandLocalToGlobal(0, 10, 10) == -1, "bandLocalToGlobal: local id past the band's run -> -1");
    CHECK(bandLocalToGlobal(0, 10,  9) ==  9, "bandLocalToGlobal: the last id in the run maps");
    CHECK(bandLocalToGlobal(47, 10, 0) == 47, "bandLocalToGlobal: local 0 IS the base (kDistInBase case)");

    // constexpr in fact, not just in declaration — the band id headers use these in
    // constant expressions, so a change that cost constexpr-ness would break them.
    static_assert(laneColId(10, 3, 2) == 24, "laneColId must be usable in a constant expression");
    static_assert(laneId(10, 3) == 13, "laneId must be usable in a constant expression");
    static_assert(bandLocalToGlobal(5, 3, 2) == 7, "bandLocalToGlobal must be usable in a constant expression");
    static_assert(bandLocalToGlobal(5, 3, 3) == -1, "bandLocalToGlobal's guard must be constexpr too");

    std::printf(g_fail ? "\nFAILED (%d)\n" : "\nOK\n", g_fail);
    return g_fail ? 1 : 0;
}
