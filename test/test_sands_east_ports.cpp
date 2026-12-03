// test_sands_east_ports — the Sands EAST group's FROZEN union port enum.
//
// Same shape as test_sands_macro_ports, different numbers, plus the checks that only exist
// because there are now TWO groups: that their port maps are independent, and that the
// Distribution band's id and base differ between them (which is why the band cannot own
// either one).
//
// As there, the obvious assertion -- kNumInputs == kEastHostIn + kDistIn -- is deliberately
// absent: kNumInputs is DEFINED as that sum, so both sides expand identically and it cannot
// fail. planPorts computes the totals by a different route and that is what is compared.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).

#include "../src/SandsEastIds.hpp"
#include "../src/SandsMacroIds.hpp"
#include "../src/ui/FoldPortPlanCore.hpp"

#include <cstdio>
#include <vector>

static int checks = 0, failures = 0;
static void CHECK(bool cond, const char* msg) {
    ++checks;
    if (!cond) { ++failures; std::printf("  FAIL: %s\n", msg); }
}

namespace se = redDot::sandsEast;
namespace sm = redDot::sandsMacro;
using redDot::fold::BandPortSpec;
using redDot::fold::BandPortSlice;
using redDot::fold::PortPlan;
using redDot::fold::planPorts;
using redDot::fold::findSlice;
using redDot::fold::globalInputId;

static std::vector<BandPortSpec> declaredBands() {
    return {
        { se::kEastHost,     se::kEastHostIn, se::kEastHostOut },
        { se::kDistribution, se::kDistIn,     se::kDistOut     },
    };
}

int main() {
    std::printf("== sands east union port enum ==\n");
    char msg[320];

    const PortPlan plan = planPorts(declaredBands());

    CHECK(plan.ok, "planPorts accepts the declared band list");
    CHECK(plan.slices.size() == (std::size_t)se::kNumBands, "every declared band gets a slice");

    // ── totals, computed independently of SandsEastIds' accumulation ──
    std::snprintf(msg, sizeof msg, "planPorts totalIn = %d, SandsEastIds says %d",
                  plan.totalIn, se::kNumInputs);
    CHECK(plan.totalIn == se::kNumInputs, msg);
    std::snprintf(msg, sizeof msg, "planPorts totalOut = %d, SandsEastIds says %d",
                  plan.totalOut, se::kNumOutputs);
    CHECK(plan.totalOut == se::kNumOutputs, msg);

    // The canary. 47 and 56 come from StraitsEastVisualIds and SandsDistributionIds, which
    // src/SandsEastIdsCheck.cpp asserts against for real.
    std::snprintf(msg, sizeof msg,
                  "the union is 103 in / 7 out (47 host + 56 distribution), got %d / %d",
                  plan.totalIn, plan.totalOut);
    CHECK(plan.totalIn == 103 && plan.totalOut == 7, msg);

    // ── bases ──
    for (const int id : { se::kEastHost, se::kDistribution }) {
        const BandPortSlice* s = findSlice(plan, id);
        std::snprintf(msg, sizeof msg, "band %d has a slice", id);
        CHECK(s != nullptr, msg);
        if (!s) continue;
        std::snprintf(msg, sizeof msg, "band %d inBase: plan %d, SandsEastIds %d",
                      id, s->inBase, se::inputBase(id));
        CHECK(s->inBase == se::inputBase(id), msg);
        std::snprintf(msg, sizeof msg, "band %d outBase: plan %d, SandsEastIds %d",
                      id, s->outBase, se::outputBase(id));
        CHECK(s->outBase == se::outputBase(id), msg);
    }
    const BandPortSlice* dist = findSlice(plan, se::kDistribution);
    CHECK(dist && dist->inBase == se::kEastHostIn,
          "Distribution's run begins where the host's run ends (47, not 39)");

    // ── the slices tile the union exactly ──
    {
        std::vector<int> owner((std::size_t)plan.totalIn, -1);
        bool twice = false;
        for (const BandPortSlice& s : plan.slices)
            for (int k = 0; k < s.inCount; ++k) {
                const int g = s.inBase + k;
                if (g < 0 || g >= plan.totalIn) { twice = true; break; }
                if (owner[(std::size_t)g] != -1) twice = true;
                owner[(std::size_t)g] = s.id;
            }
        CHECK(!twice, "no input id is claimed by two bands or lands outside the union");
        bool covered = true;
        for (int g = 0; g < plan.totalIn; ++g) if (owner[(std::size_t)g] == -1) covered = false;
        CHECK(covered, "every input id in the union belongs to some band — no gaps");
    }

    // ── local -> global ──
    for (const int id : { se::kEastHost, se::kDistribution }) {
        const int n = se::inputCount(id);
        bool ok = true;
        for (int k = 0; k < n; ++k) {
            const int viaCore = globalInputId(plan, id, k);
            if (viaCore != se::globalInput(id, k) || viaCore < 0 || viaCore >= plan.totalIn) ok = false;
        }
        std::snprintf(msg, sizeof msg, "band %d: local->global agrees with the core across its run", id);
        CHECK(ok, msg);
        std::snprintf(msg, sizeof msg, "band %d: one past the end is rejected", id);
        CHECK(se::globalInput(id, n) == -1 && globalInputId(plan, id, n) == -1, msg);
    }
    CHECK(se::globalInput(99, 0) == -1 && se::inputBase(99) == -1,
          "an unknown band id maps to nothing");

    // ── THE TWO GROUPS ARE INDEPENDENT ──
    // This is what the "two groups for now" ruling rests on, and what makes the Distribution
    // band's id and base constructor arguments rather than constants. The same band sits at a
    // different id AND a different base in each group; a band that owned either would be
    // correct in one group and silently wrong in the other.
    std::snprintf(msg, sizeof msg,
                  "Distribution's band id differs by group: East %d, Macro %d",
                  (int)se::kDistribution, (int)sm::kDistribution);
    // cast: the two BandId enums are different types, and comparing them unconverted is
    // exactly the -Wenum-compare warning. The comparison is intended -- that is the point.
    CHECK((int)se::kDistribution != (int)sm::kDistribution, msg);
    std::snprintf(msg, sizeof msg,
                  "Distribution's input base differs by group: East %d, Macro %d",
                  se::kDistInBase, sm::kDistInBase);
    CHECK(se::kDistInBase != sm::kDistInBase, msg);
    // Same panel, so the same jack COUNT in both — only the base moves.
    std::snprintf(msg, sizeof msg,
                  "the same Distribution panel: East %d jacks, Macro %d", se::kDistIn, sm::kDistIn);
    CHECK(se::kDistIn == sm::kDistIn, msg);
    CHECK(se::kNumInputs != sm::kNumInputs,
          "the two groups' unions differ (103 vs 95), so neither container can borrow the other's");

    // ── a duplicate band id is refused ──
    {
        std::vector<BandPortSpec> dup = declaredBands();
        dup.push_back({ se::kDistribution, se::kDistIn, se::kDistOut });
        const PortPlan bad = planPorts(dup);
        CHECK(!bad.ok, "a duplicate band id is refused");
        CHECK(bad.slices.empty() && bad.totalIn == 0,
              "a refused plan reserves nothing, so no band is handed a base");
    }

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
