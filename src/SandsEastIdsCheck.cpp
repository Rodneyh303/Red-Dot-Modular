// SandsEastIdsCheck — ties SandsEastIds' mirrored counts to the real panel enums.
//
// SandsEastIds.hpp is Rack-free so its slice arithmetic can be unit-tested, which means its
// per-band jack counts are written down rather than read. This TU includes the Rack-dependent
// panel headers and static_asserts that the mirrored numbers are the real ones, so a panel
// gaining a jack stops the build here rather than at a cable that moved in someone's patch.
//
// A translation unit with no code in it on purpose; run_all.sh's plugin-TU smoke compiles
// src/*.cpp against the real SDK headers, so these asserts run there as well as in the build.

#include "SandsEastHostBandGeometry.hpp"
#include "SandsEastIds.hpp"
#include "StraitsEastSandsVisual.hpp"
#include "SandsDistributionExpander.hpp"
#include "SandsMacroIds.hpp"   // for the cross-group base check below

namespace {

namespace se = redDot::sandsEast;

// The East host band's column-group port bases. SandsEastHostBandGeometry mirrors these so
// its id -> group mapping and station table can be Rack-free and constexpr-asserted; this is
// what makes the mirror true rather than merely written down. The mapping partitions the
// band's ports, so a panel that renumbered its inputs without the mirror following would hide
// and draw the wrong jacks.
static_assert(redDot::sandsEastHost::CV_BASE == (int)StraitsEastVisualIds::CV_START,
              "the column mapping's CV base no longer matches the panel enum");
static_assert(redDot::sandsEastHost::DIR_MOD_BASE == (int)StraitsEastVisualIds::DIR_MOD_START,
              "the column mapping's dir-mod base no longer matches the panel enum");
static_assert(redDot::sandsEastHost::DELEG_MOD_BASE == (int)StraitsEastVisualIds::DELEG_MOD_START,
              "the column mapping's deleg-mod base no longer matches the panel enum");
static_assert(redDot::sandsEastHost::VLOR_CV_BASE == (int)StraitsEastVisualIds::VLOR_CV_START,
              "the column mapping's VLOR CV base no longer matches the panel enum");
static_assert(redDot::sandsEastHost::VLOR_DIR_MOD == (int)StraitsEastVisualIds::VLOR_DIR_MOD,
              "the column mapping's VLOR dir-mod id no longer matches the panel enum");
static_assert(redDot::sandsEastHost::VLOR_DELEG_MOD == (int)StraitsEastVisualIds::VLOR_DELEG_MOD,
              "the column mapping's VLOR deleg-mod id no longer matches the panel enum");
static_assert(redDot::sandsEastHost::HOST_IN_COUNT == (int)StraitsEastVisualIds::NUM_INPUTS,
              "the column mapping covers a different number of inputs than the panel has");
static_assert(redDot::sandsEastHost::HOST_OUT_COUNT == (int)StraitsEastVisualIds::NUM_OUTPUTS,
              "the column mapping covers a different number of outputs than the panel has");
static_assert(redDot::sandsEastHost::PROB_OUT_BASE == (int)StraitsEastVisualIds::PROB_OUT_START,
              "the column mapping's prob-out base no longer matches the panel enum");
// The panel's own column x, against the band's. There is no shared authority for x, so the
// band's columns ARE the panel's.
static_assert(redDot::sandsEastHost::OWNER_X     == StraitsEastVisualIds::OWNER_X
              && redDot::sandsEastHost::DIR_X       == StraitsEastVisualIds::DIR_X
              && redDot::sandsEastHost::DELEG_MOD_X == StraitsEastVisualIds::DELEG_MOD_X
              && redDot::sandsEastHost::DIR_MOD_X   == StraitsEastVisualIds::DIR_MOD_X
              && redDot::sandsEastHost::PROB_OUT_X  == StraitsEastVisualIds::PROB_OUT_X
              && redDot::sandsEastHost::WARPEDIT_X  == StraitsEastVisualIds::WARPEDIT_X,
              "a right-hand column moved on the panel without the band following");
static_assert(redDot::sandsEastHost::SPREAD_X == StraitsEastVisualIds::SPREAD_X
              && redDot::sandsEastHost::WLEVEL_X == StraitsEastVisualIds::WLEVEL_X
              && redDot::sandsEastHost::JACK_X[0] == StraitsEastVisualIds::COL_J1
              && redDot::sandsEastHost::JACK_X[1] == StraitsEastVisualIds::COL_J2
              && redDot::sandsEastHost::JACK_X[2] == StraitsEastVisualIds::COL_J3
              && redDot::sandsEastHost::JACK_X[3] == StraitsEastVisualIds::COL_J4
              && redDot::sandsEastHost::ATTEN_X[0] == StraitsEastVisualIds::COL_A1
              && redDot::sandsEastHost::ATTEN_X[1] == StraitsEastVisualIds::COL_A2
              && redDot::sandsEastHost::ATTEN_X[2] == StraitsEastVisualIds::COL_A3
              && redDot::sandsEastHost::ATTEN_X[3] == StraitsEastVisualIds::COL_A4,
              "a left-hand column moved on the panel without the band following");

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
