// SandsMacroIdsCheck — ties SandsMacroIds' mirrored counts to the real panel enums.
//
// SandsMacroIds.hpp is Rack-free so its slice arithmetic can be unit-tested, which means
// its per-band jack counts are written down rather than read from the panels. This TU is
// the other half: it includes the Rack-dependent panel headers and static_asserts that the
// mirrored numbers are the real ones. If a panel gains or loses a jack, the build stops
// here rather than at a cable that moved in someone's saved patch.
//
// A translation unit with no code in it on purpose. test/run_all.sh's plugin-TU smoke
// compiles src/*.cpp against the real SDK headers, so these asserts run there as well as
// in the plugin build.

#include "SandsMacroIds.hpp"
#include "SandsDistributionBandGeometry.hpp"   // its static_asserts, compiled
#include "StraitsSandsMacroVisual.hpp"
#include "SandsDistributionExpander.hpp"

namespace {

namespace sm = redDot::sandsMacro;

// The Macro host's jacks.
static_assert(sm::kMacroHostIn == (int)StraitsMacroVisualIds::NUM_INPUTS,
              "SandsMacroIds::kMacroHostIn no longer matches StraitsMacroVisualIds::NUM_INPUTS");
static_assert(sm::kMacroHostOut == (int)StraitsMacroVisualIds::NUM_OUTPUTS,
              "SandsMacroIds::kMacroHostOut no longer matches StraitsMacroVisualIds::NUM_OUTPUTS");

// Distribution's mod jacks.
static_assert(sm::kDistIn == SandsDistributionIds::NUM_MOD_INPUTS,
              "SandsMacroIds::kDistIn no longer matches SandsDistributionIds::NUM_MOD_INPUTS");

// Distribution declares no outputs: its own config() is config(0, NUM_MOD_INPUTS, 0, 0).
static_assert(sm::kDistOut == 0, "Distribution has no outputs");

// And the union, against the panels rather than against itself. This one CAN fail, unlike
// an assertion written over kNumInputs' own definition: the right-hand side here comes from
// the panel headers, so a panel changing its port count without SandsMacroIds following
// breaks the build.
static_assert(sm::kNumInputs == (int)StraitsMacroVisualIds::NUM_INPUTS
                                 + SandsDistributionIds::NUM_MOD_INPUTS,
              "the union input count does not match the panels it is the union of");
static_assert(sm::kNumOutputs == (int)StraitsMacroVisualIds::NUM_OUTPUTS,
              "the union output count does not match the panels it is the union of");

}  // namespace
