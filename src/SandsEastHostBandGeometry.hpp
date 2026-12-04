#pragma once
// SandsEastHostBandGeometry — the East visual host band's stations, origin-relative.
//
// Same shape as SandsMacroHostBandGeometry.hpp and SandsDistributionBandGeometry.hpp, and for
// the same reason: a band is handed an x by the container and must place by mm arithmetic from
// it, because the container's panel has none of the standalone's named SVG anchors to look up.
//
// The numbers come from panel_src/gen_east_clean.py (which writes
// res/panels/StraitsEastSandsVisual*.svg) and from ui/SandsGrid.hpp. Where the two could
// disagree, SandsGrid wins.
//
// VERTICAL IS NOT ORIGIN-RELATIVE. A band shifts horizontally only; y is panel mm throughout.
//
// ── HOW EAST DIFFERS FROM MACRO, read off the panel rather than assumed ──
// The left half is identical: the same 4 CV jack columns, 4 attenuverters, spread and w-level
// at the same x, and the same editor at ED_X. The right-hand strip is not:
//   - OWNER_X carries REAL OwnerCell widgets here. On Macro it is painted art with no widget
//     (the Macro tier IS the global, so it has nothing to own).
//   - there is a DELEG_MOD column, which Macro has no equivalent of.
//   - dir-mod and prob-out sit 8 and 6 mm further right than Macro's, because of it.
//   - WARPEDIT_X (the "CRV" button column) is DECLARED in StraitsEastSandsVisual.hpp and
//     DRAWN NOWHERE: gen_east_clean.py has no such constant and emits no anchor for it. So it
//     is not a column group here -- see the note at COL_GROUP_X.
// And East's controls are PER-VOICE where Macro's are global, which is why the band needs
// Monsoon::eastViewVoice rather than a widget member. The store field carries that reasoning.

#include "ui/FoldColumnGroupCore.hpp"
#include "ui/SandsGrid.hpp"

namespace redDot {
namespace sandsEastHost {

// ── the panel the band re-hosts ──
// gen_east_clean.py / StraitsEastVisualIds: W_MM 264.16 (52 HP exactly), H_MM 128.5.
constexpr float PANEL_W_MM = 264.16f;
constexpr float PANEL_H_MM = 128.5f;

// ── columns, gen_east_clean.py ──
constexpr float JACK_X[4]   = { 6.f, 15.f, 24.f, 33.f };     // LEN/OFF/ROT/SPR CV in
constexpr float ATTEN_X[4]  = { 43.f, 52.f, 61.f, 70.f };    // the matching CV depths
constexpr float SPREAD_X    = 80.f;
constexpr float WLEVEL_X    = 88.f;
constexpr float ED_X        = dotModular::SandsGrid::ED_X;   // 97
constexpr float ED_W        = dotModular::SandsGrid::ED_W;   // 111
constexpr float OWNER_X     = 214.f;
constexpr float DIR_X       = 221.f;
constexpr float WARPEDIT_X  = 229.f;   // the "CRV" column: reserved, nothing drawn there
constexpr float DELEG_MOD_X = 238.f;
constexpr float DIR_MOD_X   = 246.f;
constexpr float PROB_OUT_X  = 254.f;

// ── the band's own span ──
constexpr float ORIGIN_MM     = JACK_X[0];                    // 6
constexpr float BAND_RIGHT_MM = PROB_OUT_X;                   // 254
constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;    // 248 = 48.82 HP

// ── rows (panel mm): SandsGrid's ladder ──
constexpr float TAB_TOP     = dotModular::SandsGrid::TAB_TOP;        // 3
constexpr float TAB_ROW_H   = dotModular::SandsGrid::TAB_ROW_H;      // 5
constexpr float TAB_ROWS    = dotModular::SandsGrid::TAB_ROWS;       // 2
constexpr float TAB_BAND_H  = TAB_ROWS * TAB_ROW_H;                  // 10
constexpr float LANE_TOP    = dotModular::SandsGrid::LANE_TOP;       // 14
constexpr float RANGE_H     = dotModular::SandsGrid::RANGE_LANE_H;   // 5
constexpr float LANE_H      = dotModular::SandsGrid::LANE_H;         // 13
constexpr int   LANES       = dotModular::SandsGrid::POLY_LANES;     // 7
constexpr float ED_H        = dotModular::SandsGrid::polyBoxHeight();// 96
constexpr float RANGE_ROW_Y = dotModular::SandsGrid::RANGE_ROW_Y;    // 16.5
constexpr float LOR_JACK_R_MM = 3.9f;

constexpr float laneTopY(int lane)  { return LANE_TOP + RANGE_H + (float)lane * LANE_H; }
constexpr float laneCentreY(int l)  { return laneTopY(l) + LANE_H * 0.5f; }
constexpr float editorTopY()        { return LANE_TOP; }
constexpr float editorBottomY()     { return LANE_TOP + ED_H; }

// ── COLUMN GROUPS ─────────────────────────────────────────────────────────────────────────
// The ids PERSIST (the hidden set is saved state): never renumber, never reuse, append at end.
enum ColGroup : int {
    kColJacks    = 0,   // 4 CV jack columns: 28 lane inputs + the LOR strip's 3
    kColAtten    = 1,   // 4 attenuverter columns: 28 knobs + the LOR strip's 3
    kColSpread   = 2,   // per-lane spread base, 7
    kColWarp     = 3,   // per-lane warp level, 7
    kColEditor   = 4,   // the lane editor + voice tabs -- ALWAYS ON
    kColOwner    = 5,   // OwnerCell per lane, 7 + the LOR strip's 1 (REAL widgets, unlike Macro)
    kColDir      = 6,   // DirCell per lane, 7 + the LOR strip's 1
    kColDelegMod = 7,   // delegation gate-mod jacks, 7 + the LOR strip's 1
    kColDirMod   = 8,   // direction gate-mod jacks, 7 + the LOR strip's 1
    kColProbOut  = 9,   // poly probability outs, 7
    kColCount    = 10,
};

// WARPEDIT_X IS NOT A GROUP, and leaving it out is the deliberate choice.
// StraitsEastSandsVisual.hpp declares it and nothing is drawn at it: gen_east_clean.py has no
// WARPEDIT_X and emits no anchor there, and the voice-LOR comment says "NO spread/wlevel/CRV".
// Its 9 mm therefore falls inside the DIRECTION group's span (DIR_X 221 -> DELEG_MOD_X 238 is
// 17 mm, not the 8 the other right-hand columns get), so hiding Direction gives the reserved
// space back with it.
//
// A menu entry for it would read as "Curve buttons" and hide nothing a person can see, which
// is worse than not offering it. WHEN THE CRV BUTTONS ARE BUILT: add a group at WARPEDIT_X
// between kColDir and kColDelegMod (appending the ID at the end, since ids persist), which
// splits the 17 mm into 8 + 9 and needs no other change -- the layout is computed from
// COL_GROUP_X, not from a stored width.
constexpr float COL_GROUP_X[kColCount] = {
    JACK_X[0], ATTEN_X[0], SPREAD_X, WLEVEL_X, ED_X,
    OWNER_X, DIR_X, DELEG_MOD_X, DIR_MOD_X, PROB_OUT_X
};

// THE BOUND REACHES PAST THE LAST COLUMN, as on the Macro host band and for the same reason:
// BAND_RIGHT_MM is PROB_OUT_X, a column CENTRE, so bounded there the prob-out group would be
// zero-width and hiding it would give back nothing. The jacks are r 3.9 mm centred on their
// column (panel_src/dotmod_design.py jack()).
constexpr float COL_BOUND_MM = PROB_OUT_X + LOR_JACK_R_MM;      // 257.9

constexpr float colMemberXRel(float authoredMemberX, int group) {
    return authoredMemberX - COL_GROUP_X[group];
}
constexpr float colGroupLastMemberRelMm(int g) {
    return g == kColJacks ? JACK_X[3]  - JACK_X[0]       // 27
         : g == kColAtten ? ATTEN_X[3] - ATTEN_X[0]      // 27
         : 0.f;
}

// ── band-local port ids, mirrored from StraitsEastVisualIds ──
// SandsEastIdsCheck.cpp pins these against the real enum.
constexpr int CV_BASE         = 0;
constexpr int DIR_MOD_BASE    = CV_BASE + LANES * 4;        // 28
constexpr int DELEG_MOD_BASE  = DIR_MOD_BASE + LANES;       // 35
constexpr int VLOR_CV_BASE    = DELEG_MOD_BASE + LANES;     // 42
constexpr int VLOR_DIR_MOD    = VLOR_CV_BASE + 3;           // 45
constexpr int VLOR_DELEG_MOD  = VLOR_DIR_MOD + 1;           // 46
constexpr int HOST_IN_COUNT   = VLOR_DELEG_MOD + 1;         // 47
constexpr int PROB_OUT_BASE   = 0;
constexpr int HOST_OUT_COUNT  = LANES;                      // 7

// Which group owns which port. ONE WAY ONLY (id -> group); the per-group lists are derived by
// scanning it, so there is no second copy of the arithmetic to drift.
//
// The LOR strip's 3 CV jacks sit in the CV JACK COLUMNS (SandsGrid's VOICE-LOR PARITY puts the
// strip's hardware at the same x as the lanes), so they go with kColJacks. Its dir-mod and
// deleg-mod go with their own columns for the same reason.
constexpr int inputColGroup(int localIn) {
    if (localIn < 0 || localIn >= HOST_IN_COUNT) return -1;
    if (localIn <  DIR_MOD_BASE)                 return kColJacks;      // 28 lane CVs
    if (localIn <  DELEG_MOD_BASE)               return kColDirMod;     // 7 lane dir-mods
    if (localIn <  VLOR_CV_BASE)                 return kColDelegMod;   // 7 lane deleg-mods
    if (localIn <  VLOR_DIR_MOD)                 return kColJacks;      // the strip's 3 CVs
    if (localIn == VLOR_DIR_MOD)                 return kColDirMod;
    return kColDelegMod;                                                // VLOR_DELEG_MOD
}
constexpr int outputColGroup(int localOut) {
    return (localOut >= PROB_OUT_BASE && localOut < PROB_OUT_BASE + HOST_OUT_COUNT)
         ? kColProbOut : -1;
}

// ── where each port goes ──
// One station per band-local id, so place() walks the ports and asks rather than running its
// own nest of loops per column. A bound written 6 where the panel has 7 places six jacks and
// nothing downstream notices: the port is still declared, it just has no hole in the panel.
struct PortStation {
    float xMm   = 0.f;
    float yMm   = 0.f;
    int   group = -1;
};
constexpr PortStation inputStation(int localIn) {
    if (localIn < 0 || localIn >= HOST_IN_COUNT) return PortStation{};
    if (localIn < DIR_MOD_BASE) {
        const int lane = (localIn - CV_BASE) / 4, col = (localIn - CV_BASE) % 4;
        return PortStation{ JACK_X[col], laneCentreY(lane), kColJacks };
    }
    if (localIn < DELEG_MOD_BASE)
        return PortStation{ DIR_MOD_X, laneCentreY(localIn - DIR_MOD_BASE), kColDirMod };
    if (localIn < VLOR_CV_BASE)
        return PortStation{ DELEG_MOD_X, laneCentreY(localIn - DELEG_MOD_BASE), kColDelegMod };
    if (localIn < VLOR_DIR_MOD)
        return PortStation{ JACK_X[localIn - VLOR_CV_BASE], RANGE_ROW_Y, kColJacks };
    if (localIn == VLOR_DIR_MOD)
        return PortStation{ DIR_MOD_X, RANGE_ROW_Y, kColDirMod };
    return PortStation{ DELEG_MOD_X, RANGE_ROW_Y, kColDelegMod };
}
constexpr PortStation outputStation(int localOut) {
    if (localOut < 0 || localOut >= HOST_OUT_COUNT) return PortStation{};
    return PortStation{ PROB_OUT_X, laneCentreY(localOut - PROB_OUT_BASE), kColProbOut };
}

// ── THE PAINTED ART: the left control well ────────────────────────────────────────────────
// gen_east_clean.py wraps the jack, attenuverter, spread and warp columns and the voice-LOR
// row in one recess, the same shape Macro's panel uses. Pads defined so all-four-showing is
// exactly the authored rect.
constexpr float WELL_TOP_MM    = RANGE_ROW_Y - LOR_JACK_R_MM - 1.2f;             // 11.4
constexpr float WELL_PAD_L_MM  = JACK_X[0] - 1.5f;                               // 4.5
constexpr float WELL_PAD_R_MM  = 6.f;
constexpr float WELL_RADIUS_MM = 2.f;
constexpr float WELL_BOT_MM    = laneCentreY(LANES - 1) + LANE_H * 0.5f + 3.f;    // 113
constexpr int   WELL_GROUPS[4] = { kColJacks, kColAtten, kColSpread, kColWarp };
constexpr int   WELL_GROUP_COUNT = 4;
// NO SEPARATOR LINE. Macro's panel calls D.input_group with sep_mm, which draws a hairline
// between the jack and attenuverter columns. gen_east_clean.py emits the rect raw, with no
// such line. So East does not get one -- copying Macro's would paint a line this panel has
// never had.

struct WellSpan {
    float leftMm  = 0.f;
    float rightMm = 0.f;
    bool  any     = false;
};
inline WellSpan wellSpan(const fold::ColumnLayout& layout) {
    WellSpan s;
    int first = -1, last = -1;
    for (int i = 0; i < WELL_GROUP_COUNT; ++i) {
        const fold::ColumnSlot slot = fold::columnSlotById(layout, WELL_GROUPS[i]);
        if (!slot.shown) continue;
        if (first < 0) first = WELL_GROUPS[i];
        last = WELL_GROUPS[i];
    }
    if (first < 0) return s;
    s.any     = true;
    s.leftMm  = fold::columnSlotById(layout, first).xMm - ORIGIN_MM - WELL_PAD_L_MM;
    s.rightMm = fold::columnSlotById(layout, last).xMm - ORIGIN_MM
              + colGroupLastMemberRelMm(last) + WELL_PAD_R_MM;
    return s;
}

// ── THE PAINTED ART: the owner block's container ──────────────────────────────────────────
// gen_east_clean.py paints the faint backing, the separator from the editor grid, and the
// "SRC" label -- and NO static outline cells, because the live OwnerCell draws each one
// itself. Macro's panel paints cells (its block has no widget to draw them). So this is NOT
// Macro's owner block with different numbers; it is a different shape.
//
// The backing wraps the voice-LOR row's smaller cell at the top as well as the seven lanes,
// so its top comes off RANGE_ROW_Y and not off lane 0.
constexpr float OWNER_CELL_W_MM  = (ED_W - 2.f * 6.f) / 16.f;      // 6.1875: one editor step
constexpr float OWNER_PAD_MM     = 1.6f;
constexpr float OWNER_CELL_H_MM  = LANE_H * 0.9f;                  // the live cell's height
constexpr float OWNER_VR_CELL_H  = RANGE_H * 0.9f;                 // the voice row's cell
constexpr float OWNER_BOX_TOP_MM = RANGE_ROW_Y - OWNER_VR_CELL_H * 0.5f - OWNER_PAD_MM;
constexpr float OWNER_BOX_BOT_MM = laneCentreY(LANES - 1) + OWNER_CELL_H_MM * 0.5f + OWNER_PAD_MM;
static_assert(OWNER_BOX_TOP_MM < RANGE_ROW_Y,
              "the owner backing must start above the voice row's cell, which it wraps");
static_assert(OWNER_BOX_BOT_MM > laneCentreY(LANES - 1),
              "the owner backing must reach past the last lane's cell");
static_assert(OWNER_BOX_BOT_MM <= PANEL_H_MM, "the owner backing must fit on the panel");

// ── the algebra, asserted rather than trusted ──
static_assert(ORIGIN_MM + BAND_WIDTH_MM == BAND_RIGHT_MM,
              "width must be the span between the stations, not a measured-once literal");
static_assert(TAB_TOP + TAB_BAND_H <= LANE_TOP,
              "the voice-tab band must finish above the editor box");
static_assert(editorBottomY() <= PANEL_H_MM, "the editor must fit on the panel");
static_assert(laneTopY(0) == LANE_TOP + RANGE_H,
              "lane 0 starts BELOW the voice-LOR strip");
constexpr bool lanesFollowSandsGrid() {
    for (int l = 0; l < LANES; ++l)
        if (laneCentreY(l) != dotModular::SandsGrid::laneRowY(l)) return false;
    return true;
}
static_assert(lanesFollowSandsGrid(),
              "the editor's lanes must land on SandsGrid's ladder -- East, Macro and the "
              "Distribution band all sit in containers side by side");
static_assert(LOR_JACK_R_MM * 2.f > RANGE_H,
              "the LOR row's jacks are wider than the strip they sit in -- if this stops being "
              "true the generator's recess inset is stale");

constexpr bool colGroupsAscending() {
    for (int i = 1; i < kColCount; ++i)
        if (!(COL_GROUP_X[i] > COL_GROUP_X[i - 1])) return false;
    return true;
}
static_assert(colGroupsAscending(),
              "column groups must be in ascending x -- the core's widths are gaps to the NEXT "
              "group, so an unsorted table fails safe to the authored panel and silently "
              "disables show/hide");
static_assert(COL_GROUP_X[0] == ORIGIN_MM,
              "the first group must start at the band's origin");
static_assert(COL_BOUND_MM > COL_GROUP_X[kColCount - 1],
              "the bound must be PAST the last column, not on it -- on it the last group is "
              "zero-width and hiding it gives back nothing");
static_assert(COL_GROUP_X[kColEditor] == ED_X,
              "the editor group must sit at the editor column; it is the always-on one");

// The reserved CRV space is inside the DIRECTION group, which is why that group is 17 mm wide
// where the other right-hand columns get 8. Stated as a check so the next reader does not
// "fix" the asymmetry.
static_assert(COL_GROUP_X[kColDelegMod] - COL_GROUP_X[kColDir] == 17.f,
              "the Direction group spans 17 mm because the unused CRV column's 9 mm falls "
              "inside it -- see the note at COL_GROUP_X before splitting this");
static_assert(WARPEDIT_X > DIR_X && WARPEDIT_X < DELEG_MOD_X,
              "the reserved CRV column must lie inside the Direction group's span");

constexpr float colGapSum() {
    float s = 0.f;
    for (int i = 0; i + 1 < kColCount; ++i) s += COL_GROUP_X[i + 1] - COL_GROUP_X[i];
    return s + (COL_BOUND_MM - COL_GROUP_X[kColCount - 1]);
}
static_assert(colGapSum() == COL_BOUND_MM - ORIGIN_MM,
              "the group gaps must sum to the band's span");
static_assert(colGapSum() == BAND_WIDTH_MM + LOR_JACK_R_MM,
              "and that span is the declared centre-to-centre width plus the one jack radius "
              "the centre-to-centre convention leaves out");

constexpr bool colMembersInsideTheirGroups() {
    for (int g = 0; g < kColCount; ++g) {
        const float span = (g + 1 < kColCount) ? COL_GROUP_X[g + 1] - COL_GROUP_X[g]
                                               : COL_BOUND_MM - COL_GROUP_X[g];
        if (colGroupLastMemberRelMm(g) >= span) return false;
    }
    return true;
}
static_assert(colMembersInsideTheirGroups(),
              "a group's rightmost column must sit inside its own span");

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
              "every one of the host's 47 inputs and 7 outputs must belong to a column group -- "
              "a port in none would survive its own column being hidden");
static_assert(inputColGroup(-1) == -1 && inputColGroup(HOST_IN_COUNT) == -1
              && outputColGroup(HOST_OUT_COUNT) == -1,
              "an id outside the band belongs to no group");

constexpr int inputsInColGroup(int g) {
    int n = 0;
    for (int i = 0; i < HOST_IN_COUNT; ++i) if (inputColGroup(i) == g) ++n;
    return n;
}
static_assert(inputsInColGroup(kColJacks)    == LANES * 4 + 3,
              "the CV jack group is 28 lane CVs plus the LOR strip's 3");
static_assert(inputsInColGroup(kColDirMod)   == LANES + 1,
              "the dir-mod group is 7 lane jacks plus the strip's one");
static_assert(inputsInColGroup(kColDelegMod) == LANES + 1,
              "the deleg-mod group is 7 lane jacks plus the strip's one -- East only; Macro "
              "has no delegation column");
static_assert(inputsInColGroup(kColAtten) == 0 && inputsInColGroup(kColSpread) == 0
              && inputsInColGroup(kColWarp) == 0 && inputsInColGroup(kColEditor) == 0
              && inputsInColGroup(kColOwner) == 0 && inputsInColGroup(kColDir) == 0,
              "the knob and cell columns own no jacks, so hiding one cannot drop a cable");
constexpr int colGroupInputSum() {
    int n = 0;
    for (int g = 0; g < kColCount; ++g) n += inputsInColGroup(g);
    return n;
}
static_assert(colGroupInputSum() == HOST_IN_COUNT,
              "the groups' input counts must sum to the band's 47 -- a mismatch means a jack "
              "is counted twice or not at all");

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
              "two of the host's ports share a station -- one jack drawn on top of another, "
              "invisible until someone tries to patch the one underneath");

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

constexpr bool stationsOnPanel() {
    for (int i = 0; i < HOST_IN_COUNT; ++i) {
        const PortStation s = inputStation(i);
        if (s.yMm < 0.f || s.yMm > PANEL_H_MM || s.xMm < 0.f || s.xMm > PANEL_W_MM) return false;
    }
    return true;
}
static_assert(stationsOnPanel(), "a port's station is off the panel");

constexpr bool wellGroupsContiguous() {
    for (int i = 1; i < WELL_GROUP_COUNT; ++i)
        if (WELL_GROUPS[i] != WELL_GROUPS[i - 1] + 1) return false;
    return true;
}
static_assert(wellGroupsContiguous(),
              "the well's groups must be contiguous in the column table -- the well is one "
              "rect from the first showing to the last");
static_assert(WELL_BOT_MM <= PANEL_H_MM, "the well must fit on the panel");

}  // namespace sandsEastHost
}  // namespace redDot
