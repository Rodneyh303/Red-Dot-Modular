#pragma once
// SandsEastIds — the FROZEN union port enum for the Sands East fold group.
//
// The second of the two Sands groups (GROUP_PANEL_INVENTORY.md §3, Rodney's "TWO groups FOR
// NOW" ruling):
//
//   Sands East (StraitsEastSandsVisual) [host] — 47 inputs, voice-poly (not packable). JACKS.
//   0/1 Distribution (East role)               — 56 jacks, channel = voice slot.
//
// SAME SHAPE AS SandsMacroIds, DIFFERENT NUMBERS, and that is the point. The Distribution
// band is ONE class used by both groups: it takes its role as a constructor argument, so East
// constructs SandsDistributionBand{false} and reads the displayed voice's warp row where Macro
// reads the global one. If this group needed its own Distribution band, the "two groups for
// now" ruling would cost two copies of 56 knobs and 56 jacks instead of one.
//
// The two groups' port maps are INDEPENDENT. Distribution sits at input 39 in the Macro group
// (behind a 39-input host) and at input 47 here. Nothing shares an id across groups, because
// each container is its own Rack module with its own config().
//
// Rack-free, like SandsMacroIds, so its arithmetic can be unit-tested. Two checks keep the
// mirrored counts honest and neither restates the other:
//   - test/test_sands_east_ports.cpp runs FoldPortPlanCore::planPorts over the band specs and
//     compares its slices with the bases declared here;
//   - src/SandsEastIdsCheck.cpp is compiled against Rack and static_asserts these counts
//     against StraitsEastVisualIds and SandsDistributionIds themselves.

#include "SandsTierIds.hpp"   // bandLocalToGlobal — the ONE band-union mapper (shared with SandsMacroIds)

namespace redDot {
namespace sandsEast {

// ── band ids ──
// PERSISTED in FoldState, so permanent: never renumber, never reuse a retired value.
enum BandId : int {
    kEastHost     = 0,
    kDistribution = 1,
    kNumBands     = 2,
};

// ── per-band jack counts, in DECLARED order ──
constexpr int kEastHostIn  = 47;   // StraitsEastVisualIds::NUM_INPUTS  (= VLOR_DELEG_MOD + 1)
constexpr int kEastHostOut = 7;    // StraitsEastVisualIds::NUM_OUTPUTS (= SandsGrid::POLY_LANES)
constexpr int kDistIn      = 56;   // SandsDistributionIds::NUM_MOD_INPUTS (= LANES * PARAMS_PER_LANE)
constexpr int kDistOut     = 0;

// ── the union, accumulated in declared order ──
constexpr int kEastHostInBase = 0;
constexpr int kDistInBase     = kEastHostInBase + kEastHostIn;   // 47
constexpr int kNumInputs      = kDistInBase + kDistIn;           // 103

constexpr int kEastHostOutBase = 0;
constexpr int kDistOutBase     = kEastHostOutBase + kEastHostOut;  // 7
constexpr int kNumOutputs      = kDistOutBase + kDistOut;          // 7

// Deliberately NOT asserted here: kNumInputs == kEastHostIn + kDistIn. kNumInputs is DEFINED
// as that sum, so both sides expand identically and the check cannot fail -- the #430 shape.
// planPorts' independently computed totals do that job in the unit test.

// Unlike the Macro group there is no jackless band here, so no "a jackless band takes no id"
// assertion: Sends belongs to the Macro group only.
static_assert(kDistInBase == kEastHostIn,
              "Distribution's run must begin where the host's run ends");

// ── band-local to container-global ──
constexpr int inputBase(int bandId) {
    return bandId == kEastHost     ? kEastHostInBase
         : bandId == kDistribution ? kDistInBase
         : -1;
}
constexpr int inputCount(int bandId) {
    return bandId == kEastHost     ? kEastHostIn
         : bandId == kDistribution ? kDistIn
         : -1;
}
constexpr int outputBase(int bandId) {
    return bandId == kEastHost     ? kEastHostOutBase
         : bandId == kDistribution ? kDistOutBase
         : -1;
}
constexpr int outputCount(int bandId) {
    return bandId == kEastHost     ? kEastHostOut
         : bandId == kDistribution ? kDistOut
         : -1;
}

constexpr int globalInput(int bandId, int localId) {
    return sandsTierIds::bandLocalToGlobal(inputBase(bandId), inputCount(bandId), localId);
}
constexpr int globalOutput(int bandId, int localId) {
    return sandsTierIds::bandLocalToGlobal(outputBase(bandId), outputCount(bandId), localId);
}

}  // namespace sandsEast
}  // namespace redDot
