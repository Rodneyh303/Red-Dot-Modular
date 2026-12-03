// test_sands_macro_ports — the Sands Macro group's FROZEN union port enum.
//
// SandsMacroIds.hpp declares the union by accumulating per-band counts. This test checks it
// with FoldPortPlanCore::planPorts, which computes the same slices from the band specs by a
// different route. Two implementations, so a disagreement is a real one.
//
// What it will NOT do is assert kNumInputs == kMacroHostIn + kSendsIn + kDistIn. kNumInputs
// is DEFINED as that sum, so both sides expand identically and the check cannot fail. #430
// shipped exactly that shape and only a mutation found it. planPorts' totals are the
// independent version of the same statement.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).

#include "../src/SandsMacroIds.hpp"
#include "../src/ui/FoldPortPlanCore.hpp"

#include <cstdio>
#include <vector>

static int checks = 0, failures = 0;
static void CHECK(bool cond, const char* msg) {
    ++checks;
    if (!cond) { ++failures; std::printf("  FAIL: %s\n", msg); }
}

namespace sm = redDot::sandsMacro;
using redDot::fold::BandPortSpec;
using redDot::fold::BandPortSlice;
using redDot::fold::PortPlan;
using redDot::fold::planPorts;
using redDot::fold::findSlice;
using redDot::fold::globalInputId;
using redDot::fold::globalOutputId;

// The DECLARED band list, in declared order. This is the list a container must plan over.
static std::vector<BandPortSpec> declaredBands() {
    return {
        { sm::kMacroHost,    sm::kMacroHostIn, sm::kMacroHostOut },
        { sm::kSends,        sm::kSendsIn,     sm::kSendsOut     },
        { sm::kDistribution, sm::kDistIn,      sm::kDistOut      },
    };
}

int main() {
    std::printf("== sands macro union port enum ==\n");
    char msg[320];

    const PortPlan plan = planPorts(declaredBands());

    // ── S1: the plan is well formed ──
    CHECK(plan.ok, "planPorts accepts the declared band list");
    CHECK(plan.slices.size() == (std::size_t)sm::kNumBands,
          "every declared band gets a slice");

    // ── S2: the totals, computed independently of SandsMacroIds' accumulation ──
    std::snprintf(msg, sizeof msg, "planPorts totalIn = %d, SandsMacroIds says %d",
                  plan.totalIn, sm::kNumInputs);
    CHECK(plan.totalIn == sm::kNumInputs, msg);
    std::snprintf(msg, sizeof msg, "planPorts totalOut = %d, SandsMacroIds says %d",
                  plan.totalOut, sm::kNumOutputs);
    CHECK(plan.totalOut == sm::kNumOutputs, msg);

    // The canary, labelled with where the numbers come from so it is obvious what to
    // recompute if a panel changes: GROUP_PANEL_INVENTORY.md §2 and the two panel enums,
    // which src/SandsMacroIdsCheck.cpp asserts against for real.
    std::snprintf(msg, sizeof msg,
                  "the union is 95 in / 7 out (39 host + 0 sends + 56 distribution), got %d / %d",
                  plan.totalIn, plan.totalOut);
    CHECK(plan.totalIn == 95 && plan.totalOut == 7, msg);

    // ── S3: each band's base matches what SandsMacroIds declares ──
    for (const int id : { sm::kMacroHost, sm::kSends, sm::kDistribution }) {
        const BandPortSlice* s = findSlice(plan, id);
        std::snprintf(msg, sizeof msg, "band %d has a slice", id);
        CHECK(s != nullptr, msg);
        if (!s) continue;
        std::snprintf(msg, sizeof msg, "band %d inBase: plan %d, SandsMacroIds %d",
                      id, s->inBase, sm::inputBase(id));
        CHECK(s->inBase == sm::inputBase(id), msg);
        std::snprintf(msg, sizeof msg, "band %d outBase: plan %d, SandsMacroIds %d",
                      id, s->outBase, sm::outputBase(id));
        CHECK(s->outBase == sm::outputBase(id), msg);
        std::snprintf(msg, sizeof msg, "band %d inCount: plan %d, SandsMacroIds %d",
                      id, s->inCount, sm::inputCount(id));
        CHECK(s->inCount == sm::inputCount(id), msg);
    }

    // ── S4: the slices TILE the union exactly — no gap, no overlap ──
    // Walked as coverage rather than by comparing bases, so an overlap shows up as a cell
    // claimed twice instead of as an arithmetic surprise.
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

    // ── S5: a jackless band consumes no id ──
    // Sends is 98 store-backed knobs and no jacks, so Distribution must start exactly where
    // the Macro host's run ends.
    {
        const BandPortSlice* sends = findSlice(plan, sm::kSends);
        const BandPortSlice* dist  = findSlice(plan, sm::kDistribution);
        CHECK(sends && dist && sends->inBase == dist->inBase,
              "the jackless Sends band does not consume an input id");
        CHECK(dist && dist->inBase == sm::kMacroHostIn,
              "Distribution's run begins where the Macro host's run ends");
    }

    // ── S6: band-local to global is a bijection onto the band's run ──
    for (const int id : { sm::kMacroHost, sm::kDistribution }) {
        const int n = sm::inputCount(id);
        bool ok = true;
        for (int k = 0; k < n; ++k) {
            const int viaCore = globalInputId(plan, id, k);
            const int viaIds  = sm::globalInput(id, k);
            if (viaCore != viaIds || viaCore < 0 || viaCore >= plan.totalIn) ok = false;
        }
        std::snprintf(msg, sizeof msg, "band %d: local->global agrees with the core across its run", id);
        CHECK(ok, msg);
        std::snprintf(msg, sizeof msg, "band %d: one past the end is rejected", id);
        CHECK(sm::globalInput(id, n) == -1 && globalInputId(plan, id, n) == -1, msg);
        std::snprintf(msg, sizeof msg, "band %d: a negative local id is rejected", id);
        CHECK(sm::globalInput(id, -1) == -1, msg);
    }
    CHECK(sm::globalInput(sm::kSends, 0) == -1,
          "the jackless band has no local id 0 to map");
    CHECK(sm::globalInput(99, 0) == -1 && sm::inputBase(99) == -1,
          "an unknown band id maps to nothing");

    // ── S7: WHY the declared list and not the enabled subset ──
    // Planning over the enabled subset is the mistake the union exists to prevent. With the
    // Macro host popped out, Distribution would be handed base 0 instead of 39, so a saved
    // patch's cables would land on different jacks. Pinned so the rule has a reason
    // attached rather than only a comment.
    {
        const std::vector<BandPortSpec> enabledOnly = {
            { sm::kSends,        sm::kSendsIn, sm::kSendsOut },
            { sm::kDistribution, sm::kDistIn,  sm::kDistOut  },
        };
        const PortPlan subset = planPorts(enabledOnly);
        const BandPortSlice* d = findSlice(subset, sm::kDistribution);
        CHECK(d && d->inBase == 0,
              "planning over the enabled subset puts Distribution at base 0");
        CHECK(d && d->inBase != sm::kDistInBase,
              "which differs from its declared base — the reason slices are planned over "
              "the declared list");
    }

    // ── S8: a duplicate band id is refused, for THIS group's specs ──
    {
        std::vector<BandPortSpec> dup = declaredBands();
        dup.push_back({ sm::kDistribution, sm::kDistIn, sm::kDistOut });
        const PortPlan bad = planPorts(dup);
        CHECK(!bad.ok, "a duplicate band id is refused");
        CHECK(bad.slices.empty() && bad.totalIn == 0,
              "a refused plan reserves nothing, so no band is handed a base");
    }

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
