#pragma once
// SandsMacroHostBandGeometry — the Macro host band's stations, origin-relative.
//
// Same shape as SandsDistributionBandGeometry.hpp and for the same reason: a band is handed an
// x by the container and must place by mm arithmetic from it, because the container's panel has
// none of the standalone's named SVG anchors to look up.
//
// The numbers come from panel_src/gen_macro_mono.py (the generator that writes
// res/panels/StraitsSandsMacroVisual_48HP.svg) and from ui/SandsGrid.hpp. Where the two could
// disagree, SandsGrid wins -- it is the stated authority for the lane ladder, existing because
// "nothing lined up when the modules sat side by side".
//
// VERTICAL IS NOT ORIGIN-RELATIVE. A band shifts horizontally only; y is panel mm throughout,
// the same convention SandsDistributionBand::place() uses (its `at` lambda adds x0Mm to x and
// passes y straight through).

#include "ui/SandsGrid.hpp"

namespace redDot {
namespace sandsMacroHost {

// ── the panel the band re-hosts ──
// gen_macro_mono.py: W_MM 259.08, H_MM 128.5. The file is named _48HP and is 51 HP wide.
constexpr float PANEL_W_MM = 259.08f;
constexpr float PANEL_H_MM = 128.5f;

// ── columns, gen_macro_mono.py line 45 ──
constexpr float JACK_X[4]  = { 6.f, 15.f, 24.f, 33.f };     // CV jacks
constexpr float ATTEN_X[4] = { 43.f, 52.f, 61.f, 70.f };    // attenuverters
constexpr float SPREAD_X   = 80.f;
constexpr float WLEVEL_X   = 88.f;
constexpr float ED_X       = dotModular::SandsGrid::ED_X;   // 97
constexpr float ED_W       = dotModular::SandsGrid::ED_W;   // 111
constexpr float OWNER_X    = 214.f;
constexpr float DIR_X      = 221.f;
constexpr float DIR_MOD_X  = 238.f;
constexpr float PROB_OUT_X = 248.f;

// ── the band's own span ──
// ORIGIN is the leftmost authored content, not the panel edge: the container draws the chrome,
// so a band contributes only what it re-hosts. Matches SandsMacroHostBand's declared bounds,
// which the width arithmetic has been using since the port reservation landed.
constexpr float ORIGIN_MM     = JACK_X[0];                    // 6
constexpr float BAND_RIGHT_MM = PROB_OUT_X;                   // 248
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;    // 242 = 47.64 HP

// ── origin-relative stations: what place() adds to the x0Px it is handed ──
constexpr float jackXRel(int col)  { return JACK_X[col]  - ORIGIN_MM; }
constexpr float attenXRel(int col) { return ATTEN_X[col] - ORIGIN_MM; }
constexpr float spreadXRel()       { return SPREAD_X   - ORIGIN_MM; }
constexpr float wlevelXRel()       { return WLEVEL_X   - ORIGIN_MM; }
constexpr float ownerXRel()        { return OWNER_X    - ORIGIN_MM; }
constexpr float dirXRel()          { return DIR_X      - ORIGIN_MM; }
constexpr float dirModXRel()       { return DIR_MOD_X  - ORIGIN_MM; }
constexpr float probOutXRel()      { return PROB_OUT_X - ORIGIN_MM; }

// ── rows (panel mm, not origin-relative) ──
// Straight from SandsGrid so the editor's lanes land on the same ladder every Sands panel uses.
constexpr float TAB_TOP     = dotModular::SandsGrid::TAB_TOP;        // 3
constexpr float TAB_ROW_H   = dotModular::SandsGrid::TAB_ROW_H;      // 5
constexpr float TAB_ROWS    = dotModular::SandsGrid::TAB_ROWS;       // 2
constexpr float TAB_BAND_H  = TAB_ROWS * TAB_ROW_H;                  // 10
constexpr float LANE_TOP    = dotModular::SandsGrid::LANE_TOP;       // 14  (editor box top)
constexpr float RANGE_H     = dotModular::SandsGrid::RANGE_LANE_H;   // 5   (the voice-LOR strip)
constexpr float LANE_H      = dotModular::SandsGrid::LANE_H;         // 13
constexpr int   LANES       = dotModular::SandsGrid::POLY_LANES;     // 7
constexpr float ED_H        = dotModular::SandsGrid::polyBoxHeight();// 96 = 5 + 7x13
constexpr float RANGE_ROW_Y = dotModular::SandsGrid::RANGE_ROW_Y;    // 16.5 (the LOR hardware row)

constexpr float editorTopY()        { return LANE_TOP; }                      // 14
constexpr float editorBottomY()     { return LANE_TOP + ED_H; }               // 110
constexpr float tabTopY()           { return TAB_TOP; }                       // 3
constexpr float laneTopY(int lane)  { return LANE_TOP + RANGE_H + (float)lane * LANE_H; }
constexpr float laneCentreY(int l)  { return laneTopY(l) + LANE_H * 0.5f; }

// ── the algebra, asserted rather than trusted ──
static_assert(jackXRel(0) == 0.f,
              "the leftmost station must sit at the band's origin -- otherwise the band's first "
              "control is inset from the x the container hands it and every station is off by "
              "the same amount");
static_assert(ORIGIN_MM + BAND_WIDTH_MM == BAND_RIGHT_MM,
              "width must be the span between the stations, not a measured-once literal");
static_assert(ED_X - ORIGIN_MM + ED_W == BAND_RIGHT_MM - ORIGIN_MM - (PROB_OUT_X - (ED_X + ED_W)),
              "the editor's right edge plus the right-hand column gap must reach the band's "
              "right edge");
static_assert(TAB_TOP + TAB_BAND_H <= LANE_TOP,
              "the voice-tab band must finish above the editor box, as SandsGrid requires");
static_assert(editorBottomY() <= PANEL_H_MM,
              "the editor must fit on the panel");
static_assert(laneTopY(0) == LANE_TOP + RANGE_H,
              "lane 0 starts BELOW the voice-LOR strip -- the strip is reserved at the top of "
              "the grid and the box grows down by it (SandsGrid::RANGE_LANE_H)");
static_assert(laneCentreY(LANES - 1) < editorBottomY(),
              "the last lane's centre must be inside the editor box");

// Same ladder as every other Sands band. The editor's lanes and the Distribution band's knob
// rows are the two things that have to be level with each other on screen.
constexpr bool lanesFollowSandsGrid() {
    for (int l = 0; l < LANES; ++l)
        if (laneCentreY(l) != dotModular::SandsGrid::laneRowY(l)) return false;
    return true;
}
static_assert(lanesFollowSandsGrid(),
              "the editor's lanes must land on SandsGrid's ladder");

// The LOR strip's own hardware row sits at the strip's vertical centre, in the same columns as
// every lane (SandsGrid's "(B) VOICE-LOR PARITY"). Its jacks are r 3.9 mm per gen_macro_mono.py,
// so they are TALLER than the 5 mm strip and overhang it by 1.4 mm either side. That is the
// current geometry, not a defect introduced here -- the generator's recess starts at
// VR_Y - 3.9 - 1.2 to contain them. Recorded so the next reader does not "fix" the overhang by
// shrinking the jack.
constexpr float LOR_JACK_R_MM = 3.9f;
static_assert(LOR_JACK_R_MM * 2.f > RANGE_H,
              "the LOR row's jacks are wider than the strip they sit in -- if this stops being "
              "true the generator's recess inset (VR_Y - 3.9 - 1.2) is stale");

// ── COLUMN GROUPS: what shows and hides together ──────────────────────────────────────────
// "Being able to hide/show just what you need is a key point of this experiment" (Rodney,
// 2026-12-04). A band is too coarse a unit for that on this panel: the Macro host carries 28 CV
// jacks, 28 attenuverters, 7 spread trimpots, 7 warp knobs, 7 direction cells, 7 dir-mod jacks
// and 7 probability outs, and someone who wants the attenuverters does not want the other six
// columns' width. Each group below is one run of columns that appears and disappears together;
// ui/FoldColumnGroupCore.hpp does the layout.
//
// The ids PERSIST (the hidden set is saved state), so they are permanent: never renumber,
// never reuse a retired value, append at the end.
enum ColGroup : int {
    kColJacks   = 0,   // 4 CV jack columns, 28 inputs
    kColAtten   = 1,   // 4 attenuverter columns, 28 store-backed knobs
    kColSpread  = 2,   // per-lane spread trimpots, 7
    kColWarp    = 3,   // per-lane warp level, 7
    kColEditor  = 4,   // the lane editor + voice tabs -- ALWAYS ON
    kColOwner   = 5,   // owner cells
    kColDir     = 6,   // direction cells, 7
    kColDirMod  = 7,   // direction gate-mod jacks, 7 inputs
    kColProbOut = 8,   // poly probability outs, 7 outputs
    kColCount   = 9,
};

// Each group's LEFTMOST column, in panel mm. Same numbers as the stations above, by reference
// rather than re-typed, so a column that moves moves its group with it.
constexpr float COL_GROUP_X[kColCount] = {
    JACK_X[0], ATTEN_X[0], SPREAD_X, WLEVEL_X, ED_X, OWNER_X, DIR_X, DIR_MOD_X, PROB_OUT_X
};

// THE BOUND IS NOT BAND_RIGHT_MM, AND THAT IS DELIBERATE.
//
// BAND_RIGHT_MM is PROB_OUT_X, the rightmost column's CENTRE, so BAND_WIDTH_MM = 242 is a
// centre-to-centre span. With N columns that gives N-1 gaps, and one column's width is
// unaccounted for -- which is fine for reserving a fixed band, and wrong the moment a column
// can be hidden: bounded at 248 the prob-out group's width computes to 248-248 = 0, so hiding
// it would give back nothing. The bound has to be where the content ends. The jacks are
// r 3.9 mm centred on their column (panel_src/dotmod_design.py jack()), hence +LOR_JACK_R_MM.
//
// MEASURED COST, 2026-12-04: this makes the band 245.9 mm instead of 242, and after the 2-HP
// snap the Sands Macro container goes 98 -> 100 HP with Distribution shown and 146 -> 148 with
// all three bands. Macro alone is 50 HP either way. 2 HP is the price of the column groups
// giving back anything at the right-hand end; hiding the attenuverters alone returns 37 mm,
// about 7 HP, so the first use pays for it. NEEDS RACK FEEL-TEST.
constexpr float COL_BOUND_MM = PROB_OUT_X + LOR_JACK_R_MM;      // 251.9

// ── the algebra, asserted rather than trusted ──
constexpr bool colGroupsAscending() {
    for (int i = 1; i < kColCount; ++i)
        if (!(COL_GROUP_X[i] > COL_GROUP_X[i - 1])) return false;
    return true;
}
static_assert(colGroupsAscending(),
              "column groups must be in ascending x -- FoldColumnGroupCore's widths are gaps to "
              "the NEXT group, so an unsorted table gives negative widths and the core would "
              "fail safe to the authored panel, silently disabling show/hide");
static_assert(COL_GROUP_X[0] == ORIGIN_MM,
              "the first group must start at the band's origin, or every laid-out station is "
              "inset from the x the container hands the band");
static_assert(COL_BOUND_MM > COL_GROUP_X[kColCount - 1],
              "the bound must be PAST the last column, not on it -- on it the last group is "
              "zero-width and hiding it gives back nothing");

// The gaps must account for the whole span: this is what makes the all-shown layout reproduce
// the authored panel, so it is checked here rather than trusted to the core.
constexpr float colGapSum() {
    float s = 0.f;
    for (int i = 0; i + 1 < kColCount; ++i) s += COL_GROUP_X[i + 1] - COL_GROUP_X[i];
    return s + (COL_BOUND_MM - COL_GROUP_X[kColCount - 1]);
}
static_assert(colGapSum() == COL_BOUND_MM - ORIGIN_MM,
              "the group gaps must sum to the band's span");
static_assert(colGapSum() == BAND_WIDTH_MM + LOR_JACK_R_MM,
              "and that span is the declared centre-to-centre width plus the one jack radius "
              "the centre-to-centre convention leaves out -- if this stops holding, either a "
              "column moved or BAND_WIDTH_MM was redefined");
static_assert(COL_GROUP_X[kColEditor] == ED_X,
              "the editor group must sit at the editor column; it is the always-on one and the "
              "band's layout is read against it");

// A column INSIDE a group keeps its offset from the group's leftmost column, so the group moves
// as one block and the spacing the generator authored survives. Pass the generator's own x.
constexpr float colMemberXRel(float authoredMemberX, int group) {
    return authoredMemberX - COL_GROUP_X[group];
}

// A member must fall inside its OWN group's span. Otherwise it reaches into the next group's
// space, and the day that group is hidden the member lands on top of whatever slid left into it.
constexpr bool membersInsideTheirGroups() {
    for (int c = 0; c < 4; ++c) {
        if (colMemberXRel(JACK_X[c],  kColJacks) >= COL_GROUP_X[kColAtten]  - COL_GROUP_X[kColJacks])
            return false;
        if (colMemberXRel(ATTEN_X[c], kColAtten) >= COL_GROUP_X[kColSpread] - COL_GROUP_X[kColAtten])
            return false;
    }
    return true;
}
static_assert(membersInsideTheirGroups(),
              "every CV jack and attenuverter column must sit inside its own group's span -- a "
              "column that reaches past it would collide with whatever slides left when the "
              "next group is hidden");

// ── WHICH GROUP OWNS WHICH PORT ──────────────────────────────────────────────────────────
// Hiding a column of jacks hides their port widgets, and a port with no widget cannot hold a
// cable -- the same problem hiding a whole band has, and it asks the same guard. For that the
// container needs to know which of the band's ports belong to a group.
//
// The mapping is written ONE WAY ONLY: id -> group. The per-group lists are derived by scanning
// it (SandsMacroHostBand::columnGroupPorts), so there is no second copy of the arithmetic to
// drift out of step with the first. Writing both directions is how the enum and the band would
// come to disagree about which jack is jack 35.
//
// Bases mirrored from StraitsMacroVisualIds; SandsMacroIdsCheck.cpp pins them against the real
// enum, so a panel that gains or loses a jack stops the build there.
constexpr int CV_BASE        = 0;
constexpr int DIR_MOD_BASE   = CV_BASE + LANES * 4;        // 28
constexpr int VLOR_CV_BASE   = DIR_MOD_BASE + LANES;       // 35
constexpr int VLOR_DIR_MOD   = VLOR_CV_BASE + 3;           // 38
constexpr int HOST_IN_COUNT  = VLOR_DIR_MOD + 1;           // 39
constexpr int PROB_OUT_BASE  = 0;
constexpr int HOST_OUT_COUNT = LANES;                      // 7

// The VLOR strip's three CV jacks sit in the CV JACK COLUMNS, not in a column of their own:
// SandsGrid's "VOICE-LOR PARITY" puts the strip's hardware at the same x as the lanes. So they
// go with kColJacks and are hidden by it. Its dir-mod jack goes with the other dir-mods for the
// same reason. Returns -1 for an id outside the band.
constexpr int inputColGroup(int localIn) {
    if (localIn < 0 || localIn >= HOST_IN_COUNT)              return -1;
    if (localIn <  DIR_MOD_BASE)                              return kColJacks;
    if (localIn <  VLOR_CV_BASE)                              return kColDirMod;
    if (localIn <  VLOR_DIR_MOD)                              return kColJacks;    // VLOR CVs
    return kColDirMod;                                                              // VLOR dir-mod
}
constexpr int outputColGroup(int localOut) {
    return (localOut >= PROB_OUT_BASE && localOut < PROB_OUT_BASE + HOST_OUT_COUNT)
         ? kColProbOut : -1;
}

// EVERY PORT IN EXACTLY ONE GROUP. A port in no group would be a jack that no column hides, so
// it would stay on screen with its column gone; a port in a group past the end of the table
// would be hidden by nothing.
constexpr bool everyPortHasAGroup() {
    for (int i = 0; i < HOST_IN_COUNT; ++i) {
        const int g = inputColGroup(i);
        if (g < 0 || g >= kColCount) return false;
    }
    for (int o = 0; o < HOST_OUT_COUNT; ++o) {
        const int g = outputColGroup(o);
        if (g < 0 || g >= kColCount) return false;
    }
    return true;
}
static_assert(everyPortHasAGroup(),
              "every one of the host's 39 inputs and 7 outputs must belong to exactly one "
              "column group -- a port in none would survive its own column being hidden");
static_assert(inputColGroup(-1) == -1 && inputColGroup(HOST_IN_COUNT) == -1,
              "an id outside the band belongs to no group");
static_assert(outputColGroup(HOST_OUT_COUNT) == -1,
              "an output past the band belongs to no group");

// ── WHERE EACH PORT GOES ─────────────────────────────────────────────────────────────────
// One station per band-local port id, so place() walks the ports and asks where each goes
// instead of running its own nest of loops per column. The loops were the problem: a bound
// written 6 instead of 7 places six jacks, and nothing downstream notices because the port was
// still declared. Walking the id space makes the count right by construction.
//
// x is PANEL mm (the authored column); place() rebases it onto the group's laid-out x.
struct PortStation {
    float xMm  = 0.f;
    float yMm  = 0.f;
    int   group = -1;
};

constexpr PortStation inputStation(int localIn) {
    if (localIn < 0 || localIn >= HOST_IN_COUNT) return PortStation{};
    if (localIn < DIR_MOD_BASE) {                                   // 28 lane CV jacks
        const int lane = (localIn - CV_BASE) / 4, col = (localIn - CV_BASE) % 4;
        return PortStation{ JACK_X[col], laneCentreY(lane), kColJacks };
    }
    if (localIn < VLOR_CV_BASE)                                     // 7 lane dir-mod jacks
        return PortStation{ DIR_MOD_X, laneCentreY(localIn - DIR_MOD_BASE), kColDirMod };
    if (localIn < VLOR_DIR_MOD)                                     // the strip's 3 L/O/R CVs
        return PortStation{ JACK_X[localIn - VLOR_CV_BASE], RANGE_ROW_Y, kColJacks };
    return PortStation{ DIR_MOD_X, RANGE_ROW_Y, kColDirMod };       // the strip's dir-mod
}

constexpr PortStation outputStation(int localOut) {
    if (localOut < 0 || localOut >= HOST_OUT_COUNT) return PortStation{};
    return PortStation{ PROB_OUT_X, laneCentreY(localOut - PROB_OUT_BASE), kColProbOut };
}

// The stations and the id -> group mapping must AGREE. They are two statements of the same
// fact and the only reason both exist is that one carries coordinates; if they disagree, a
// jack is drawn in one column and hidden by another.
constexpr bool stationsAgreeWithGroups() {
    for (int i = 0; i < HOST_IN_COUNT; ++i)
        if (inputStation(i).group != inputColGroup(i)) return false;
    for (int o = 0; o < HOST_OUT_COUNT; ++o)
        if (outputStation(o).group != outputColGroup(o)) return false;
    return true;
}
static_assert(stationsAgreeWithGroups(),
              "a port's station and its column group disagree -- it would be drawn in one "
              "column and hidden by another");

// NO TWO PORTS AT ONE STATION. This is the check that catches an off-by-one in the station
// arithmetic: a lane divisor or a base that is one out stacks two jacks on the same spot, and
// on a panel that is invisible until someone tries to patch the one underneath.
constexpr bool stationsAreDistinct() {
    for (int i = 0; i < HOST_IN_COUNT; ++i)
        for (int j = i + 1; j < HOST_IN_COUNT; ++j) {
            const PortStation a = inputStation(i), b = inputStation(j);
            if (a.xMm == b.xMm && a.yMm == b.yMm) return false;
        }
    for (int i = 0; i < HOST_OUT_COUNT; ++i)
        for (int j = i + 1; j < HOST_OUT_COUNT; ++j) {
            const PortStation a = outputStation(i), b = outputStation(j);
            if (a.xMm == b.xMm && a.yMm == b.yMm) return false;
        }
    return true;
}
static_assert(stationsAreDistinct(),
              "two of the host's ports share a station -- one jack is drawn on top of another");

// Every station must sit inside its own group's span, for the same reason colMemberXRel's
// members do: a jack past its group's span lands on whatever slid left when the next group
// was hidden.
constexpr bool stationsInsideTheirGroups() {
    for (int i = 0; i < HOST_IN_COUNT; ++i) {
        const PortStation s = inputStation(i);
        const float rel = s.xMm - COL_GROUP_X[s.group];
        const float span = (s.group + 1 < kColCount)
                         ? COL_GROUP_X[s.group + 1] - COL_GROUP_X[s.group]
                         : COL_BOUND_MM - COL_GROUP_X[s.group];
        if (rel < 0.f || rel >= span) return false;
    }
    for (int o = 0; o < HOST_OUT_COUNT; ++o) {
        const PortStation s = outputStation(o);
        const float rel = s.xMm - COL_GROUP_X[s.group];
        const float span = (s.group + 1 < kColCount)
                         ? COL_GROUP_X[s.group + 1] - COL_GROUP_X[s.group]
                         : COL_BOUND_MM - COL_GROUP_X[s.group];
        if (rel < 0.f || rel >= span) return false;
    }
    return true;
}
static_assert(stationsInsideTheirGroups(),
              "a port's station is outside its own column group's span");

// And every station is on the panel at all.
constexpr bool stationsOnPanel() {
    for (int i = 0; i < HOST_IN_COUNT; ++i) {
        const PortStation s = inputStation(i);
        if (s.yMm < 0.f || s.yMm > PANEL_H_MM || s.xMm < 0.f || s.xMm > PANEL_W_MM) return false;
    }
    return true;
}
static_assert(stationsOnPanel(), "a port's station is off the panel");

// The counts per group, derived from the one mapping. Named so the test and the menu can state
// what hiding a group costs without recomputing it.
constexpr int inputsInColGroup(int g) {
    int n = 0;
    for (int i = 0; i < HOST_IN_COUNT; ++i) if (inputColGroup(i) == g) ++n;
    return n;
}
constexpr int outputsInColGroup(int g) {
    int n = 0;
    for (int o = 0; o < HOST_OUT_COUNT; ++o) if (outputColGroup(o) == g) ++n;
    return n;
}
static_assert(inputsInColGroup(kColJacks)   == LANES * 4 + 3,
              "the CV jack group is the 28 lane CVs plus the LOR strip's 3");
static_assert(inputsInColGroup(kColDirMod)  == LANES + 1,
              "the dir-mod group is 7 lane jacks plus the LOR strip's one");
static_assert(outputsInColGroup(kColProbOut) == LANES,
              "the prob-out group is one jack per lane");
static_assert(inputsInColGroup(kColAtten) == 0 && inputsInColGroup(kColSpread) == 0
              && inputsInColGroup(kColWarp) == 0 && inputsInColGroup(kColEditor) == 0,
              "the knob columns own no jacks, so hiding one cannot drop a cable");

// And the partition closes: the groups' port counts sum to the band's own.
constexpr int colGroupInputSum() {
    int n = 0;
    for (int g = 0; g < kColCount; ++g) n += inputsInColGroup(g);
    return n;
}
static_assert(colGroupInputSum() == HOST_IN_COUNT,
              "the groups' input counts must sum to the band's 39 -- a mismatch means a jack "
              "is counted twice or not at all");

}  // namespace sandsMacroHost
}  // namespace redDot
