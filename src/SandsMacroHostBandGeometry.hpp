#pragma once
// SandsMacroHostBandGeometry — the Macro host panel's COLUMN GROUPS and the band's bound.
//
// Same shape and the same reason as SandsDistributionBandGeometry.hpp. A band hosted in a
// container has none of the standalone's named SVG anchors on the container's panel, so it
// places by the ControlSite transform: the per-control coordinates come from the standalone
// SVG, and this header carries only what the SVG does NOT — the column groups (what shows and
// hides together), the band's right bound, its origin, and the id→group / name→group maps the
// transform needs. The deleted pre-restart SandsMacroHostBandGeometry carried a full PortStation
// table; that is gone, because the coordinates live in the SVG now (CC_PROMPT_SANDS_STEP2_MACRO
// §1: "the column groups and the bound, not the per-control stations").
//
// kColOwner is DROPPED from the pre-restart table: gen_macro_mono.py draws an owner_block but
// the live panel has no owner ANCHORS and the Macro builder binds no owner widget (the Macro
// tier IS the global — "NO owner/deleg"). An empty, portless column group would reserve width
// for nothing and never be returned by groupOf, so the owner paint rides with the always-on
// editor group instead (its span runs ED_X→DIR_X, which contains the owner art at 214).

#include <string>
#include "ui/FoldColumnGroupCore.hpp"
#include "ui/SandsGrid.hpp"

namespace redDot {
namespace sandsMacroHost {

// ── authored column x, in panel mm (panel_src/gen_macro_mono.py) ──
constexpr int   LANES      = dotModular::SandsGrid::POLY_LANES;   // 7 editor lanes
constexpr float JACK_X0    = 6.f;                                 // first CV jack column
constexpr float ATTEN_X0   = 43.f;                                // first attenuverter column
constexpr float SPREAD_X   = 80.f;                                // per-lane spread trimpot
constexpr float WLEVEL_X   = 88.f;                                // per-lane warp level
constexpr float ED_X       = dotModular::SandsGrid::ED_X;         // 97 — the editor box
constexpr float DIR_X      = 221.f;                               // direction cells
constexpr float DIR_MOD_X  = 238.f;                               // direction gate-mod jacks
constexpr float PROB_OUT_X = 248.f;                               // poly probability outs
constexpr float LOR_JACK_R_MM = 3.9f;                             // the prob-out jack radius

// ── the band's own span ──
// ORIGIN is the leftmost authored content (the first CV jack), not the panel edge: the
// container draws the chrome, so the band contributes only what it re-hosts.
constexpr float ORIGIN_MM = JACK_X0;                              // 6

// ── COLUMN GROUPS: what shows and hides together ──
// Rodney, 2026-12-04: "being able to hide/show just what you need is a key point of this
// experiment". The host carries 28 CV jacks, 28 attenuverters, 7 spread trimpots, 7 warp knobs,
// the lane editor, 7 direction cells, 8 dir-mod jacks and 7 prob-outs; someone adjusting the
// attenuverters does not want the other columns' width.
//
// The ids PERSIST (the hidden set is saved state): never renumber, never reuse, append at end.
enum ColGroup : int {
    kColJacks   = 0,   // 4 CV jack columns (28 lane CVs) + the voice-range strip's 3 L/O/R CVs
    kColAtten   = 1,   // 4 attenuverter columns (28) + the strip's 3
    kColSpread  = 2,   // per-lane spread trimpots, 7
    kColWarp    = 3,   // per-lane warp level, 7
    kColEditor  = 4,   // the lane editor + voice tabs — ALWAYS ON (and it carries the owner art)
    kColDir     = 5,   // direction cells, 7 + the strip's one
    kColDirMod  = 6,   // direction gate-mod jacks, 7 + the strip's one
    kColProbOut = 7,   // poly probability outs, 7
    kColCount   = 8,
};

// Each group's leftmost column, panel mm — the same numbers as the stations above, by reference.
constexpr float COL_GROUP_X[kColCount] = {
    JACK_X0, ATTEN_X0, SPREAD_X, WLEVEL_X, ED_X, DIR_X, DIR_MOD_X, PROB_OUT_X
};

// THE BOUND IS PAST THE LAST COLUMN, not on it — unlike the Distribution band's. The rightmost
// thing here is a jack COLUMN (the prob-outs), so its centre, PROB_OUT_X, would leave the
// prob-out group zero-width and hiding it would give nothing back. The content ends one jack
// radius past the centre (gen_macro_mono.py jacks are r 3.9 mm centred on the column).
constexpr float COL_BOUND_MM = PROB_OUT_X + LOR_JACK_R_MM;        // 251.9
constexpr float BAND_WIDTH_MM = COL_BOUND_MM - ORIGIN_MM;         // 245.9 mm

// ── the port partition, written ONE WAY ONLY (id → group) ──
// Mirrors StraitsMacroVisualIds' InputId/OutputId arithmetic; SandsMacroHostBand.hpp
// static_asserts HOST_IN_COUNT/HOST_OUT_COUNT against the real enum so a jack that appears or
// disappears there stops the build. The per-group lists are DERIVED by scanning this (FoldBand::
// columnGroupPorts), so there is no second copy to drift.
constexpr int CV_COUNT       = LANES * 4;          // 28 lane CV jacks
constexpr int DIR_MOD_BASE   = CV_COUNT;           // 28 — lane dir-mod jacks start
constexpr int VLOR_CV_BASE   = DIR_MOD_BASE + LANES;   // 35 — the strip's 3 L/O/R CVs
constexpr int VLOR_DIR_MOD   = VLOR_CV_BASE + 3;       // 38 — the strip's dir-mod
constexpr int HOST_IN_COUNT  = VLOR_DIR_MOD + 1;       // 39
constexpr int HOST_OUT_COUNT = LANES;                  // 7 prob-outs

// The strip's 3 CV jacks sit in the CV JACK columns (SandsGrid VOICE-LOR PARITY puts the strip's
// hardware at the lanes' x), so they hide with kColJacks; its dir-mod goes with the other
// dir-mods. Returns -1 for an id outside the band.
constexpr int inputColGroup(int localIn) {
    if (localIn < 0 || localIn >= HOST_IN_COUNT) return -1;
    if (localIn <  DIR_MOD_BASE)                 return kColJacks;    // 28 lane CVs
    if (localIn <  VLOR_CV_BASE)                 return kColDirMod;   // 7 lane dir-mods
    if (localIn <  VLOR_DIR_MOD)                 return kColJacks;    // 3 strip CVs
    return kColDirMod;                                                // 1 strip dir-mod
}
constexpr int outputColGroup(int localOut) {
    return (localOut >= 0 && localOut < HOST_OUT_COUNT) ? kColProbOut : -1;
}

// Which column group a panel ANCHOR belongs to (the siteFromBand groupOf, §3): prefix-matched on
// the standalone's own anchor names, so the band and the standalone read the SAME SVG by the SAME
// names. The editor group has no builder-placed anchor (the editor is a hand-placed widget), so
// nothing maps to it here. A name the band does not place returns -1 → "not shown here".
inline int colGroupOfAnchor(const std::string& name) {
    if (name.rfind("input_cv_", 0) == 0)          return kColJacks;
    if (name.rfind("input_vlor_cv_", 0) == 0)     return kColJacks;     // strip L/O/R in the CV columns
    if (name.rfind("param_atten_", 0) == 0)       return kColAtten;
    if (name.rfind("param_vlor_atten_", 0) == 0)  return kColAtten;
    if (name.rfind("param_spr_", 0) == 0)         return kColSpread;
    if (name.rfind("param_wlevel_", 0) == 0)      return kColWarp;
    if (name == "param_vlor_dir")                 return kColDir;
    if (name.rfind("param_dir_", 0) == 0)         return kColDir;
    if (name == "input_vlor_dir_mod")             return kColDirMod;
    if (name.rfind("input_dir_mod_", 0) == 0)     return kColDirMod;
    if (name.rfind("output_prob_", 0) == 0)       return kColProbOut;
    return -1;
}

// ── the column algebra, asserted rather than trusted ──
constexpr bool colGroupsAscending() {
    for (int i = 1; i < kColCount; ++i)
        if (!(COL_GROUP_X[i] > COL_GROUP_X[i - 1])) return false;
    return true;
}
static_assert(colGroupsAscending(),
              "column groups must be in ascending x — FoldColumnGroupCore's widths are gaps to "
              "the NEXT group, so an unsorted table gives negative widths and fails safe to the "
              "authored panel, silently disabling show/hide");
static_assert(COL_GROUP_X[0] == ORIGIN_MM,
              "the first group must start at the band's origin");
static_assert(COL_GROUP_X[kColEditor] == dotModular::SandsGrid::ED_X,
              "the editor group must sit at the editor column — it is the always-on one and the "
              "band's layout is read against it");
static_assert(COL_BOUND_MM > COL_GROUP_X[kColCount - 1],
              "the bound must be PAST the last column, not on it — on it the prob-out group is "
              "zero-width and hiding it gives back nothing");

constexpr float colGapSum() {
    float s = 0.f;
    for (int i = 0; i + 1 < kColCount; ++i) s += COL_GROUP_X[i + 1] - COL_GROUP_X[i];
    return s + (COL_BOUND_MM - COL_GROUP_X[kColCount - 1]);
}
static_assert(colGapSum() == BAND_WIDTH_MM,
              "the group gaps must sum to the band's span");

// The port partition closes: every id lands in exactly one group, and the per-group counts sum
// to the band's own. This is the check that catches a base one out — it would drop an id into
// the wrong group or past the table.
constexpr int inputsInColGroup(int g) {
    int n = 0;
    for (int i = 0; i < HOST_IN_COUNT; ++i) if (inputColGroup(i) == g) ++n;
    return n;
}
constexpr bool everyInputHasAGroup() {
    for (int i = 0; i < HOST_IN_COUNT; ++i) {
        const int g = inputColGroup(i);
        if (g < 0 || g >= kColCount) return false;
    }
    return true;
}
static_assert(everyInputHasAGroup(),
              "every one of the host's 39 inputs must belong to exactly one column group — a "
              "port in none would survive its own column being hidden, with no hole to patch");
static_assert(inputColGroup(-1) == -1 && inputColGroup(HOST_IN_COUNT) == -1,
              "an id outside the band belongs to no group");
static_assert(outputColGroup(HOST_OUT_COUNT) == -1 && outputColGroup(-1) == -1,
              "an output outside the band belongs to no group");
static_assert(inputsInColGroup(kColJacks)  == LANES * 4 + 3,
              "the CV jack group is the 28 lane CVs plus the strip's 3");
static_assert(inputsInColGroup(kColDirMod) == LANES + 1,
              "the dir-mod group is the 7 lane jacks plus the strip's one");
static_assert(inputsInColGroup(kColAtten) == 0 && inputsInColGroup(kColSpread) == 0
              && inputsInColGroup(kColWarp) == 0 && inputsInColGroup(kColEditor) == 0
              && inputsInColGroup(kColDir) == 0 && inputsInColGroup(kColProbOut) == 0,
              "the knob/editor/dir/prob-out columns own no INPUT jacks, so hiding one cannot "
              "drop an input cable (prob-outs are outputs, counted separately)");
constexpr int colGroupInputSum() {
    int n = 0;
    for (int g = 0; g < kColCount; ++g) n += inputsInColGroup(g);
    return n;
}
static_assert(colGroupInputSum() == HOST_IN_COUNT,
              "the groups' input counts must sum to the band's 39");

}  // namespace sandsMacroHost
}  // namespace redDot
