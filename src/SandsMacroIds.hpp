#pragma once
// SandsMacroIds — the FROZEN union port enum for the Sands Macro fold group.
//
// FOLD_CONTAINER_ARCHITECTURE.md build order step 3: "Freeze the union port enum (per
// group) → add the Distribution + Macro bands". GROUP_PANEL_INVENTORY.md §2 is the input:
//
//   Sands Macro (StraitsSandsMacroVisual) [host] — 39 in / 7 out. JACKS.
//   0/1 Sends (SandsMacroSendSubpanel)          — 98 store-backed knobs, NO ports.
//   0/1 Distribution (Macro role)               — 56 in, read at channel 0.
//
// WHY A UNION AND NOT PER-BAND PORTS. Rack calls config() ONCE per module and asserts on a
// re-call, so the container cannot grow its port space when a band pops out. It reserves
// every band's jacks up front; popping a band out only reveals port widgets that were
// already declared.
//
// WHY THE DECLARED ORDER IS FROZEN. The slices are planned over the DECLARED band list,
// never the enabled subset. Plan over the enabled subset and popping a band in renumbers
// every later band's jacks, which silently moves the cables in a saved patch to different
// jacks. Append new bands at the END; never insert, never renumber, never reuse an id.
//
// RACK-FREE ON PURPOSE. The per-panel counts below are mirrored from panel headers that
// include <rack.hpp>, so a unit test cannot reach them. Two independent checks keep this
// honest, and neither restates the other:
//   - test/test_sands_macro_ports.cpp runs FoldPortPlanCore::planPorts over the band specs
//     and compares its slices with the bases declared here (a different implementation of
//     the same arithmetic, so a disagreement is a real one);
//   - src/SandsMacroIdsCheck.cpp is compiled against Rack and static_asserts these counts
//     against StraitsMacroVisualIds and SandsDistributionIds themselves.

#include "SandsTierIds.hpp"   // bandLocalToGlobal — the ONE band-union mapper (shared with SandsEastIds)

namespace redDot {
namespace sandsMacro {

// ── band ids ──
// PERSISTED in FoldState (the saved state is the band SET), so these are permanent: never
// renumber, never reuse a retired value.
enum BandId : int {
    kMacroHost    = 0,
    kSends        = 1,
    kDistribution = 2,
    kNumBands     = 3,
};

// ── per-band jack counts, in DECLARED order ──
// Mirrored from the panels. SandsMacroIdsCheck.cpp is what makes these true rather than
// merely written down.
constexpr int kMacroHostIn  = 39;   // StraitsMacroVisualIds::NUM_INPUTS  (= VLOR_DIR_MOD + 1)
constexpr int kMacroHostOut = 7;    // StraitsMacroVisualIds::NUM_OUTPUTS (= SandsGrid::POLY_LANES)
constexpr int kSendsIn      = 0;    // the Sends subpanel is 98 store-backed knobs and no jacks
constexpr int kSendsOut     = 0;
constexpr int kDistIn       = 56;   // SandsDistributionIds::NUM_MOD_INPUTS (= LANES * PARAMS_PER_LANE)
constexpr int kDistOut      = 0;

// ── the union, accumulated in declared order ──
constexpr int kMacroHostInBase = 0;
constexpr int kSendsInBase      = kMacroHostInBase + kMacroHostIn;   // 39
constexpr int kDistInBase       = kSendsInBase + kSendsIn;           // 39 — Sends takes no id
constexpr int kNumInputs        = kDistInBase + kDistIn;             // 95

constexpr int kMacroHostOutBase = 0;
constexpr int kSendsOutBase     = kMacroHostOutBase + kMacroHostOut; // 7
constexpr int kDistOutBase      = kSendsOutBase + kSendsOut;         // 7
constexpr int kNumOutputs       = kDistOutBase + kDistOut;           // 7

// A band with no jacks must not consume an id. Stated as its own check because it is the
// property a reader is most likely to doubt, and because it would otherwise only show up
// as an off-by-one in Distribution's base.
static_assert(kSendsInBase == kDistInBase, "a jackless band must not consume an input id");
static_assert(kSendsOutBase == kDistOutBase, "a jackless band must not consume an output id");

// Deliberately NOT asserted here: that kNumInputs equals kMacroHostIn + kSendsIn + kDistIn.
// kNumInputs is DEFINED as that sum, so the assertion expands to the same expression on
// both sides and cannot fail. #430 shipped exactly that shape in MonsoonStraitsExpander
// (SG_MOD_0 + (LEVELS-1)*DECS + (DECS-1) == SG_NUM_MOD_INPUTS) and it took a mutation to
// notice. The sum is checked instead by planPorts in the unit test, which computes it
// independently.

// ── band-local to container-global ──
// Both return -1 for an unknown band or an out-of-range local id, so a caller that gets a
// valid index knows the id belongs to that band's run.
constexpr int inputBase(int bandId) {
    return bandId == kMacroHost    ? kMacroHostInBase
         : bandId == kSends        ? kSendsInBase
         : bandId == kDistribution ? kDistInBase
         : -1;
}
constexpr int inputCount(int bandId) {
    return bandId == kMacroHost    ? kMacroHostIn
         : bandId == kSends        ? kSendsIn
         : bandId == kDistribution ? kDistIn
         : -1;
}
constexpr int outputBase(int bandId) {
    return bandId == kMacroHost    ? kMacroHostOutBase
         : bandId == kSends        ? kSendsOutBase
         : bandId == kDistribution ? kDistOutBase
         : -1;
}
constexpr int outputCount(int bandId) {
    return bandId == kMacroHost    ? kMacroHostOut
         : bandId == kSends        ? kSendsOut
         : bandId == kDistribution ? kDistOut
         : -1;
}

constexpr int globalInput(int bandId, int localId) {
    return sandsTierIds::bandLocalToGlobal(inputBase(bandId), inputCount(bandId), localId);
}
constexpr int globalOutput(int bandId, int localId) {
    return sandsTierIds::bandLocalToGlobal(outputBase(bandId), outputCount(bandId), localId);
}

}  // namespace sandsMacro
}  // namespace redDot
