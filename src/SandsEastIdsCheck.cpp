// SandsEastIdsCheck — ties SandsEastIds' mirrored counts to the real panel enums.
//
// SandsEastIds.hpp is Rack-free so its slice arithmetic can be unit-tested, which means its
// per-band jack counts are written down rather than read. This TU includes the Rack-dependent
// panel headers and static_asserts that the mirrored numbers are the real ones, so a panel
// gaining a jack stops the build here rather than at a cable that moved in someone's patch.
//
// A translation unit with no code in it on purpose; run_all.sh's plugin-TU smoke compiles
// src/*.cpp against the real SDK headers, so these asserts run there as well as in the build.

#include "SandsEastIds.hpp"
#include "StraitsEastSandsVisual.hpp"
#include "SandsDistributionExpander.hpp"
#include "SandsMacroIds.hpp"   // for the cross-group base check below

// The *BandGeometry column-mapping static_asserts (sandsEastHost:: CV_BASE / the column
// x positions == the panel enums) were deleted in CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE
// step 0 along with SandsEastHostBandGeometry.hpp — the band geometry is rebuilt on
// ControlSite in steps 1-4 and those asserts return with it. The frozen-enum union
// checks below do NOT depend on the geometry and stay.

namespace {

namespace se = redDot::sandsEast;

static_assert(se::kEastHostIn == (int)StraitsEastVisualIds::NUM_INPUTS,
              "SandsEastIds::kEastHostIn no longer matches StraitsEastVisualIds::NUM_INPUTS");
static_assert(se::kEastHostOut == (int)StraitsEastVisualIds::NUM_OUTPUTS,
              "SandsEastIds::kEastHostOut no longer matches StraitsEastVisualIds::NUM_OUTPUTS");
static_assert(se::kDistIn == SandsDistributionIds::NUM_MOD_INPUTS,
              "SandsEastIds::kDistIn no longer matches SandsDistributionIds::NUM_MOD_INPUTS");
static_assert(se::kDistOut == 0, "Distribution has no outputs");

// The union, against the panels rather than against itself -- this one CAN fail, unlike an
// assertion written over kNumInputs' own definition.
static_assert(se::kNumInputs == (int)StraitsEastVisualIds::NUM_INPUTS
                                 + SandsDistributionIds::NUM_MOD_INPUTS,
              "the union input count does not match the panels it is the union of");
static_assert(se::kNumOutputs == (int)StraitsEastVisualIds::NUM_OUTPUTS,
              "the union output count does not match the panels it is the union of");

// The two Sands groups must NOT accidentally share a port map: Distribution sits behind a
// 39-input host in Macro and a 47-input host here, so its base differs by construction.
static_assert(se::kDistInBase != redDot::sandsMacro::kDistInBase,
              "the two Sands groups' Distribution bases coincide -- check both frozen enums");

}  // namespace
