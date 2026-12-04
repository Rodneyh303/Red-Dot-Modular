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
#include "SandsMacroHostBandGeometry.hpp"
#include "StraitsSandsMacroVisual.hpp"
#include "SandsDistributionExpander.hpp"

namespace {

namespace sm = redDot::sandsMacro;

// The Macro host's column-group port bases. SandsMacroHostBandGeometry mirrors these so its
// id -> group mapping can be Rack-free and constexpr-asserted; this is what makes the mirror
// true rather than merely written down. The mapping partitions the band's ports, so a panel
// that renumbered its inputs without the mirror following would hide the wrong jacks.
static_assert(redDot::sandsMacroHost::CV_BASE == (int)StraitsMacroVisualIds::CV_START,
              "the column mapping's CV base no longer matches the panel enum");
static_assert(redDot::sandsMacroHost::DIR_MOD_BASE == (int)StraitsMacroVisualIds::DIR_MOD_START,
              "the column mapping's dir-mod base no longer matches the panel enum");
static_assert(redDot::sandsMacroHost::VLOR_CV_BASE == (int)StraitsMacroVisualIds::VLOR_CV_START,
              "the column mapping's VLOR CV base no longer matches the panel enum");
static_assert(redDot::sandsMacroHost::VLOR_DIR_MOD == (int)StraitsMacroVisualIds::VLOR_DIR_MOD,
              "the column mapping's VLOR dir-mod id no longer matches the panel enum");
static_assert(redDot::sandsMacroHost::HOST_IN_COUNT == (int)StraitsMacroVisualIds::NUM_INPUTS,
              "the column mapping covers a different number of inputs than the panel has");
static_assert(redDot::sandsMacroHost::HOST_OUT_COUNT == (int)StraitsMacroVisualIds::NUM_OUTPUTS,
              "the column mapping covers a different number of outputs than the panel has");
static_assert(redDot::sandsMacroHost::PROB_OUT_BASE == (int)StraitsMacroVisualIds::PROB_OUT_START,
              "the column mapping's prob-out base no longer matches the panel enum");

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
