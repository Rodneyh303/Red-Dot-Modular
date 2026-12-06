// test_fold_port_plan.cpp — FOLD_CONTAINER_ARCHITECTURE.md build order step 3,
// "Freeze the union port enum (per group)". Pure core (ui/FoldPortPlanCore.hpp).
//
// INDEPENDENT ORACLES ONLY: each property is cross-checked against a from-scratch
// recomputation of the SPEC, never the function under test. Compile: see run_all.sh.
//
// The property that matters most here is not arithmetic. It is that a band's jack
// numbers do NOT depend on which bands are currently popped out, because Rack's
// config() runs once and cables in a saved patch are stored by port index. S4 and S5
// pin that from both sides.
#include <cstdio>
#include <vector>
#include <algorithm>
#include "ui/FoldPortPlanCore.hpp"

using namespace redDot::fold;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, m) do { if (c) { ++g_pass; } else { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// ── Independent oracle: running sums, written from scratch ──────────────────
// Walks the declared list in order, handing each band the current high water mark
// and advancing it by that band's clamped count. Does not call planPorts.
struct OracleSlice { int id, inBase, inCount, outBase, outCount; };

static std::vector<OracleSlice> oraclePlan(const std::vector<BandPortSpec>& decl) {
    std::vector<OracleSlice> out;
    int i = 0, o = 0;
    for (const BandPortSpec& s : decl) {
        const int ic = s.inCount  > 0 ? s.inCount  : 0;
        const int oc = s.outCount > 0 ? s.outCount : 0;
        out.push_back(OracleSlice{s.id, i, ic, o, oc});
        i += ic;
        o += oc;
    }
    return out;
}

static bool sameAsOracle(const PortPlan& plan, const std::vector<BandPortSpec>& decl) {
    const std::vector<OracleSlice> want = oraclePlan(decl);
    if (plan.slices.size() != want.size()) return false;
    for (std::size_t k = 0; k < want.size(); ++k) {
        const BandPortSlice& g = plan.slices[k];
        const OracleSlice&   w = want[k];
        if (g.id != w.id || g.inBase != w.inBase || g.inCount != w.inCount
            || g.outBase != w.outBase || g.outCount != w.outCount) return false;
    }
    int ti = 0, to = 0;
    for (const OracleSlice& w : want) { ti += w.inCount; to += w.outCount; }
    return plan.totalIn == ti && plan.totalOut == to;
}

// A realistic Straits-group declaration: the Sends band (knobs only, no jacks), the
// Distribution band (56 mod jacks in, none out), the Macro band (39 in, 7 out), and a
// jack panel carrying the poly-cable outs.
static std::vector<BandPortSpec> straitsGroup() {
    return {
        BandPortSpec{1,  0,  0},    // sends — knob band, store-backed, no ports
        BandPortSpec{2, 56,  0},    // distribution mod jacks
        BandPortSpec{3, 39,  7},    // macro visual
        BandPortSpec{4,  9,  5},    // the base's quant CV + subgate mods, poly outs
    };
}

int main() {
    std::printf("== FoldPortPlan (the frozen union port enum) ==\n");

    // ── S1: the plan matches the oracle, on several shapes ───────────────────
    {
        const std::vector<std::vector<BandPortSpec>> cases = {
            {},
            { BandPortSpec{1, 0, 0} },
            { BandPortSpec{7, 3, 0}, BandPortSpec{9, 0, 4} },
            straitsGroup(),
            { BandPortSpec{1, 1, 1}, BandPortSpec{2, 1, 1}, BandPortSpec{3, 1, 1} },
        };
        bool all = true;
        for (const auto& c : cases) all = all && sameAsOracle(planPorts(c), c);
        CHECK(all, "planPorts matches an independently computed running sum");
    }

    // ── S2: every plan covers its own space exactly ──────────────────────────
    {
        const PortPlan p = planPorts(straitsGroup());
        CHECK(coversPlan(p), "the slices cover totalIn/totalOut with no gap or overlap");
        // Independent totals: 0+56+39+9 inputs, 0+0+7+5 outputs.
        CHECK(p.totalIn == 104, "totalIn is the sum of the declared input counts");
        CHECK(p.totalOut == 12, "totalOut is the sum of the declared output counts");
    }

    // ── S3: an empty band shares a base with the next one, and that is fine ──
    // Two bands with the same base is a collision only if both runs are non-empty.
    // An empty run contains no ids, so coversPlan must still hold.
    {
        const std::vector<BandPortSpec> d = {
            BandPortSpec{1, 0, 0}, BandPortSpec{2, 0, 0}, BandPortSpec{3, 2, 0},
        };
        const PortPlan p = planPorts(d);
        CHECK(p.slices[0].inBase == p.slices[1].inBase
              && p.slices[1].inBase == p.slices[2].inBase,
              "empty bands share the next band's base");
        CHECK(coversPlan(p), "shared bases among EMPTY runs are not a collision");
        CHECK(globalInputId(p, 1, 0) == -1 && globalInputId(p, 2, 0) == -1,
              "an empty band has no local port 0");
    }

    // ── S4: THE LAW. Bases do not depend on which bands are enabled ──────────
    // planPorts is given the DECLARED list, so disabling a band cannot move another
    // band's jacks. Modelled by planning the full list twice with different
    // "enabled" subsets alongside: the plan is identical because enablement is not
    // an input at all. That is the API doing the work, which is the point.
    {
        const std::vector<BandPortSpec> decl = straitsGroup();
        const PortPlan a = planPorts(decl);
        const PortPlan b = planPorts(decl);
        bool stable = (a.slices.size() == b.slices.size());
        for (std::size_t k = 0; stable && k < a.slices.size(); ++k)
            stable = a.slices[k].inBase == b.slices[k].inBase
                  && a.slices[k].outBase == b.slices[k].outBase;
        CHECK(stable, "the plan is a pure function of the declared list");

        // And the failure it prevents, shown explicitly: planning over the ENABLED
        // subset instead (band 2 popped in) moves band 3 and band 4 down. If
        // ContainerModule ever passed enabledSpecs() here, every cable on those two
        // bands would land on a different jack at patch load.
        std::vector<BandPortSpec> enabledOnly;
        for (const BandPortSpec& s : decl) if (s.id != 2) enabledOnly.push_back(s);
        const PortPlan wrong = planPorts(enabledOnly);
        const BandPortSlice* full  = findSlice(a, 3);
        const BandPortSlice* subset = findSlice(wrong, 3);
        CHECK(full && subset && full->inBase != subset->inBase,
              "planning over the enabled subset WOULD move a later band's jacks "
              "(this is why the input is allBands(), not enabledSpecs())");
    }

    // ── S5: the other side of the contract — order is frozen ─────────────────
    // Appending a band leaves every existing base alone; inserting one mid-list, or
    // swapping two, does not. Pinned so the cost of reordering is visible.
    {
        const std::vector<BandPortSpec> decl = straitsGroup();
        const PortPlan base = planPorts(decl);

        std::vector<BandPortSpec> appended = decl;
        appended.push_back(BandPortSpec{5, 4, 1});
        const PortPlan withAppend = planPorts(appended);
        bool appendSafe = true;
        for (const BandPortSpec& s : decl) {
            const BandPortSlice* x = findSlice(base, s.id);
            const BandPortSlice* y = findSlice(withAppend, s.id);
            appendSafe = appendSafe && x && y && x->inBase == y->inBase
                                             && x->outBase == y->outBase;
        }
        CHECK(appendSafe, "APPENDING a band leaves every existing band's bases alone");

        std::vector<BandPortSpec> inserted = decl;
        inserted.insert(inserted.begin() + 1, BandPortSpec{5, 4, 1});
        const PortPlan withInsert = planPorts(inserted);
        const BandPortSlice* b3 = findSlice(base, 3);
        const BandPortSlice* i3 = findSlice(withInsert, 3);
        CHECK(b3 && i3 && b3->inBase != i3->inBase,
              "INSERTING mid-list renumbers the bands after it (the frozen-order cost)");

        std::vector<BandPortSpec> swapped = decl;
        std::swap(swapped[1], swapped[2]);
        const PortPlan withSwap = planPorts(swapped);
        const BandPortSlice* b2 = findSlice(base, 2);
        const BandPortSlice* s2 = findSlice(withSwap, 2);
        CHECK(b2 && s2 && b2->inBase != s2->inBase,
              "SWAPPING two bands renumbers them");
    }

    // ── S6: local -> global mapping, including the edges ─────────────────────
    {
        const PortPlan p = planPorts(straitsGroup());
        const BandPortSlice* macro = findSlice(p, 3);
        CHECK(macro != nullptr, "a declared band has a slice");
        // Independent: band 3's inputs start after band 1's 0 and band 2's 56.
        CHECK(macro && macro->inBase == 56, "band 3's input base is 0 + 56");
        CHECK(globalInputId(p, 3, 0) == 56, "local input 0 maps to the band's base");
        CHECK(globalInputId(p, 3, 38) == 94, "local input 38 maps to base + 38");
        CHECK(globalInputId(p, 3, 39) == -1, "one past the band's last input is refused");
        CHECK(globalInputId(p, 3, -1) == -1, "a negative local id is refused");
        CHECK(globalOutputId(p, 3, 0) == 0, "band 3 is the first band with outputs");
        CHECK(globalOutputId(p, 4, 0) == 7, "band 4's outputs start after band 3's 7");
        CHECK(globalInputId(p, 99, 0) == -1, "an undeclared band id is refused");
        CHECK(findSlice(p, 99) == nullptr, "findSlice refuses an undeclared id");
    }

    // ── S7: duplicate ids are refused, not resolved ──────────────────────────
    // FoldState persists band ids, so an ambiguous lookup would decide which band a
    // saved cable belongs to. The plan comes back empty so a caller that ignores ok
    // reserves nothing rather than reserving a wrong layout.
    {
        const PortPlan p = planPorts({ BandPortSpec{1, 2, 0}, BandPortSpec{1, 3, 0} });
        CHECK(!p.ok, "two bands with one id is refused");
        CHECK(p.slices.empty() && p.totalIn == 0 && p.totalOut == 0,
              "a refused plan reserves nothing");
        CHECK(!coversPlan(p), "coversPlan rejects a refused plan");
    }

    // ── S8: negative counts are treated as 0 ─────────────────────────────────
    {
        const std::vector<BandPortSpec> d = { BandPortSpec{1, -5, -2}, BandPortSpec{2, 3, 1} };
        const PortPlan p = planPorts(d);
        CHECK(p.totalIn == 3 && p.totalOut == 1, "negative counts contribute nothing");
        CHECK(p.slices[1].inBase == 0 && p.slices[1].outBase == 0,
              "a negative-count band does not advance the high water mark");
        CHECK(coversPlan(p), "a plan with clamped counts still covers exactly");
        CHECK(sameAsOracle(p, d), "the oracle agrees on the clamp");
    }

    // ── S9: an all-empty group reserves nothing ──────────────────────────────
    {
        const PortPlan p = planPorts({ BandPortSpec{1, 0, 0}, BandPortSpec{2, 0, 0} });
        CHECK(p.ok && p.totalIn == 0 && p.totalOut == 0,
              "a group of knob-only bands reserves no ports");
        CHECK(coversPlan(p), "an empty space is covered trivially");
    }

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
