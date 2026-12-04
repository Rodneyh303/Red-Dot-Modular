// test_fold_column_groups.cpp — show/hide WITHIN a band (ui/FoldColumnGroupCore.hpp).
//
// THE ORACLE IS THE AUTHORED PANEL. The Macro host band's column x values below are copied
// from panel_src/gen_macro_mono.py, which writes the SVG. With every group shown, the core's
// layout must reproduce them exactly -- that is the one property a person sees immediately if
// it breaks, because the panel art and the widgets would part company.
//
// The literals are a TRANSCRIPTION of the generator, so they are a guard against drift, not an
// independent derivation. What IS independent: the all-hidden-but-one widths, the round-trip,
// and the invariants, all recomputed here from the spec without calling the core.
#include <cstdio>
#include <cmath>
#include <vector>
#include "ui/FoldColumnGroupCore.hpp"
#include "ui/FoldBandSetCore.hpp"
#include "ui/FoldPanelWidthCore.hpp"
#include "SandsMacroHostBandGeometry.hpp"   // the REAL table, checked against the transcribed one
#include "SandsDistributionBandGeometry.hpp"
#include "SandsEastHostBandGeometry.hpp"
#include "SandsSendsBandGeometry.hpp"

using namespace redDot::fold;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// ── the Macro host band, from panel_src/gen_macro_mono.py ──
// Column x in panel mm. Group ids are local to the band.
enum MacroGroup { G_JACKS = 0, G_ATTEN, G_SPREAD, G_WARP, G_EDITOR,
                  G_OWNER, G_DIR, G_DIRMOD, G_PROBOUT, G_COUNT };
static const float AUTHORED_X[G_COUNT] = {
    6.f,     // JACK_X[0]   - 4 CV jack columns at 6/15/24/33
    43.f,    // ATTEN_X[0]  - 4 attenuverter columns at 43/52/61/70
    80.f,    // SPREAD_X
    88.f,    // WLEVEL_X
    97.f,    // ED_X        - the lane editor, always shown
    214.f,   // OWNER_X
    221.f,   // DIR_X
    238.f,   // DIR_MOD_X
    248.f,   // PROB_OUT_X  - also the band's right edge
};
// The band's right BOUND, which is NOT the geometry header's BAND_RIGHT_MM.
//
// BAND_RIGHT_MM is PROB_OUT_X = 248, the rightmost column's CENTRE, and the header's
// BAND_WIDTH_MM = 242 is therefore a centre-to-centre span: it understates the band's real
// content by one jack radius at each edge, because ORIGIN_MM = JACK_X[0] = 6 is a centre too.
// That predates this core.
//
// A bound of 248 would give the last group a width of 248 - 248 = 0, so hiding the prob-out
// jacks would give back nothing. The bound has to be where the content actually ends: the jacks
// are r = 3.9 mm centred on their column (panel_src/dotmod_design.py jack()), so 248 + 3.9.
static const float JACK_R    = 3.9f;
static const float BAND_RIGHT = 248.f + JACK_R;   // 251.9 — past the last column's content

static std::vector<ColumnGroup> macroGroups() {
    std::vector<ColumnGroup> g;
    for (int i = 0; i < G_COUNT; ++i)
        g.push_back({i, AUTHORED_X[i], true, i == G_EDITOR});
    return g;
}

// Independent width oracle: the sum of the SHOWN groups' spans, each span recomputed here as
// the distance to the next group's authored x (the last to the band's right edge).
static float oracleWidth(const std::vector<ColumnGroup>& g, float rightMm) {
    float w = 0.f;
    for (std::size_t i = 0; i < g.size(); ++i) {
        if (!(g[i].visible || g[i].alwaysOn)) continue;
        w += (i + 1 < g.size()) ? (g[i + 1].leftMm - g[i].leftMm) : (rightMm - g[i].leftMm);
    }
    return w;
}

static bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

int main() {
    std::printf("test_fold_column_groups\n");

    // 1. ALL SHOWN == THE AUTHORED PANEL. Every group lands on the generator's own x.
    {
        const ColumnLayout L = layoutColumnGroups(macroGroups(), BAND_RIGHT);
        CHECK(L.slots.size() == (std::size_t)G_COUNT, "a slot per group");
        bool allMatch = true;
        for (int i = 0; i < G_COUNT; ++i) {
            if (!near(L.slots[i].xMm, AUTHORED_X[i])) allMatch = false;
            if (!L.slots[i].shown) allMatch = false;
        }
        CHECK(allMatch, "with every group shown, each lands on the panel's authored x");
        CHECK(near(L.widthMm, BAND_RIGHT - AUTHORED_X[0]),
              "all-shown width is the band's whole span");
        // Pinned as a number so a change to either the columns or the bound shows up here.
        // 245.9 = 251.9 - 6, which is the geometry header's 242 plus the right jack radius the
        // header's centre-to-centre span leaves out.
        CHECK(near(L.widthMm, 245.9f), "the all-shown span is 245.9 mm (6 -> 251.9)");
    }

    // 2. HIDING ONE GROUP. The band narrows by exactly that group's span, every group to its
    //    LEFT is unmoved, and every group to its RIGHT slides left by that span.
    for (int hide = 0; hide < G_COUNT; ++hide) {
        if (hide == G_EDITOR) continue;                  // always-on; covered in 4
        std::vector<ColumnGroup> g = macroGroups();
        g[hide].visible = false;
        const ColumnLayout L = layoutColumnGroups(g, BAND_RIGHT);

        const float span = (hide + 1 < G_COUNT) ? (AUTHORED_X[hide + 1] - AUTHORED_X[hide])
                                                : (BAND_RIGHT - AUTHORED_X[hide]);
        CHECK(near(L.widthMm, (BAND_RIGHT - AUTHORED_X[0]) - span),
              "hiding a group narrows the band by exactly its span");
        CHECK(near(L.widthMm, oracleWidth(g, BAND_RIGHT)), "width matches the independent oracle");
        CHECK(!L.slots[hide].shown, "the hidden group is not shown");

        for (int i = 0; i < G_COUNT; ++i) {
            if (i == hide) continue;
            const float want = (i < hide) ? AUTHORED_X[i] : AUTHORED_X[i] - span;
            CHECK(near(L.slots[i].xMm, want),
                  i < hide ? "a group left of the hidden one does not move"
                           : "a group right of the hidden one slides left by the span");
        }
    }

    // 3. ROUND-TRIP. Hide a group, show it again, and every x is back where it was. The core
    //    holds no state, so this would only fail if layout depended on call order -- which is
    //    exactly what a cached origin or a remembered width would introduce.
    {
        const ColumnLayout before = layoutColumnGroups(macroGroups(), BAND_RIGHT);
        for (int hide = 0; hide < G_COUNT; ++hide) {
            std::vector<ColumnGroup> g = macroGroups();
            g[hide].visible = false;
            (void)layoutColumnGroups(g, BAND_RIGHT);
            g[hide].visible = true;
            const ColumnLayout after = layoutColumnGroups(g, BAND_RIGHT);
            bool same = near(after.widthMm, before.widthMm);
            for (int i = 0; i < G_COUNT && same; ++i)
                if (!near(after.slots[i].xMm, before.slots[i].xMm)) same = false;
            CHECK(same, "showing a group again restores every x and the width");
        }
    }

    // 4. ALWAYS-ON. The editor cannot be hidden: clearing its visible flag changes nothing.
    {
        std::vector<ColumnGroup> g = macroGroups();
        g[G_EDITOR].visible = false;
        const ColumnLayout L = layoutColumnGroups(g, BAND_RIGHT);
        CHECK(L.slots[G_EDITOR].shown, "an always-on group stays shown with visible false");
        CHECK(near(L.widthMm, BAND_RIGHT - AUTHORED_X[0]),
              "clearing an always-on group's flag does not narrow the band");
        CHECK(columnGroupShown(g[G_EDITOR]) == true, "shown = visible OR alwaysOn");
    }

    // 5. EVERYTHING OFF. Only the always-on editor survives, and the band is its span wide --
    //    not zero, and not the whole panel.
    {
        std::vector<ColumnGroup> g = macroGroups();
        for (ColumnGroup& c : g) c.visible = false;
        const ColumnLayout L = layoutColumnGroups(g, BAND_RIGHT);
        const float edSpan = AUTHORED_X[G_OWNER] - AUTHORED_X[G_EDITOR];   // 214 - 97 = 117
        CHECK(near(L.widthMm, edSpan), "all-off leaves the always-on group's span");
        CHECK(near(L.widthMm, 117.f), "that span is 117 mm");
        // The editor is now the FIRST shown group, so it sits at the band's origin, not at its
        // authored 97: everything to its left went away and it slid into the space.
        CHECK(near(L.slots[G_EDITOR].xMm, AUTHORED_X[0]),
              "the surviving group slides to the band's origin");
        int shown = 0;
        for (const ColumnSlot& s : L.slots) if (s.shown) ++shown;
        CHECK(shown == 1, "exactly one group survives");
    }

    // 6. ORDER INDEPENDENCE OF THE SET, not of the table. Hiding A then B gives the same
    //    layout as hiding B then A -- the visibility is a set, so the core must not care which
    //    flag was cleared first.
    {
        std::vector<ColumnGroup> ab = macroGroups(), ba = macroGroups();
        ab[G_ATTEN].visible = false; ab[G_DIR].visible = false;
        ba[G_DIR].visible = false;   ba[G_ATTEN].visible = false;
        const ColumnLayout L1 = layoutColumnGroups(ab, BAND_RIGHT);
        const ColumnLayout L2 = layoutColumnGroups(ba, BAND_RIGHT);
        bool same = near(L1.widthMm, L2.widthMm);
        for (int i = 0; i < G_COUNT && same; ++i)
            if (!near(L1.slots[i].xMm, L2.slots[i].xMm)) same = false;
        CHECK(same, "the hidden set is a set, not a sequence");
    }

    // 7. A MALFORMED TABLE FAILS SAFE TO THE AUTHORED PANEL. Unsorted, duplicated, or past the
    //    band's right edge: show everything where it was authored rather than lay out on
    //    negative widths and stack columns on each other.
    {
        CHECK(columnGroupsWellFormed(macroGroups(), BAND_RIGHT), "the real table is well formed");

        std::vector<ColumnGroup> unsorted = { {0, 80.f}, {1, 43.f}, {2, 97.f} };
        CHECK(!columnGroupsWellFormed(unsorted, BAND_RIGHT), "descending leftMm is malformed");
        unsorted[1].visible = false;
        const ColumnLayout U = layoutColumnGroups(unsorted, BAND_RIGHT);
        CHECK(U.slots[0].xMm == 80.f && U.slots[1].xMm == 43.f && U.slots[2].xMm == 97.f,
              "a malformed table places every group at its authored x");
        CHECK(U.slots[1].shown, "a malformed table ignores the hidden flag rather than act on it");

        std::vector<ColumnGroup> dup = { {0, 43.f}, {1, 43.f} };
        CHECK(!columnGroupsWellFormed(dup, BAND_RIGHT), "two groups at one x is malformed");

        std::vector<ColumnGroup> past = { {0, 6.f}, {1, BAND_RIGHT + 1.f} };
        CHECK(!columnGroupsWellFormed(past, BAND_RIGHT), "a group past the band's right edge is malformed");

        // A group sitting EXACTLY on the bound is malformed too, and this is the case worth
        // spelling out: it is the mistake that is easy to make, because the geometry header's
        // BAND_RIGHT_MM *is* the last column's centre. Pass that as the bound and the last
        // group's width comes out 0 -- hiding it would give back nothing, silently. The bound
        // is strict so that table is rejected instead of quietly laid out.
        std::vector<ColumnGroup> onEdge = { {0, 6.f}, {1, BAND_RIGHT} };
        CHECK(!columnGroupsWellFormed(onEdge, BAND_RIGHT),
              "a group sitting on the bound is malformed -- it would have zero width");
        CHECK(columnGroupWidthMm(onEdge, 1, BAND_RIGHT) == 0.f,
              "and that is what its width would have been");
    }

    // 8. EMPTY. A band with no column table lays out nothing and is zero wide, rather than
    //    reading groups.front() off an empty vector.
    {
        const ColumnLayout L = layoutColumnGroups({}, BAND_RIGHT);
        CHECK(L.slots.empty() && L.widthMm == 0.f, "no groups is no slots and no width");
    }

    // 9. LOOKUP BY ID. The place() path finds a group by id, and an unknown id must come back
    //    not-shown so a caller that places by lookup draws nothing instead of drawing at x=0.
    {
        const ColumnLayout L = layoutColumnGroups(macroGroups(), BAND_RIGHT);
        CHECK(near(columnSlotById(L, G_DIR).xMm, AUTHORED_X[G_DIR]), "lookup by id finds the slot");
        CHECK(columnSlotById(L, G_DIR).shown, "a shown group reports shown by id");
        CHECK(columnSlotById(L, 999).shown == false, "an unknown id is not shown");
        CHECK(columnSlotById(L, 999).id == -1, "an unknown id comes back empty, not defaulted to 0");
    }

    // 10. COLUMNS MUST BE RESTORED BEFORE THE WIDTH, and this is what goes wrong otherwise.
    //
    // ContainerModule::foldStateFromJson decodes panelHp through decodeSavedHp against
    // minContentHp(), and minContentHp() reads the enabled bands' extents, which now follow
    // their column visibility. So the hidden set has to be applied FIRST. Restore the width
    // against an all-columns-shown floor and a patch saved narrow loads wide -- silently, and
    // only for patches that used the feature.
    //
    // Composed from the real cores rather than asserted in prose: the column layout gives the
    // band's extent, FoldBandSetCore gives the module's HP, and decodeSavedHp is the function
    // the loader actually calls.
    {
        const float basePx = 6.f * 2.952756f;      // SandsFold::basePx = the Sends band's origin

        auto macroHp = [&](bool attenShown) {
            std::vector<ColumnGroup> g = macroGroups();
            g[G_ATTEN].visible = attenShown;
            redDot::fold::FoldBand b;
            b.id = 0;
            b.extentPx = layoutColumnGroups(g, BAND_RIGHT).widthMm * 2.952756f;
            return redDot::fold::widthHpForBands(basePx, { b });
        };

        const int hpAllShown  = macroHp(true);
        const int hpAttenHidden = macroHp(false);
        CHECK(hpAttenHidden < hpAllShown,
              "hiding the attenuverter columns narrows the module in whole HP");
        // Pinned so the numbers below are not a moving target: 50 HP with every column shown,
        // 44 with the 37 mm attenuverter block hidden.
        CHECK(hpAllShown == 50,    "all columns shown is 50 HP");
        CHECK(hpAttenHidden == 44, "attenuverters hidden is 44 HP");

        // The patch was saved at 44. Restored in the right order, the floor is already 44.
        const int right = redDot::fold::decodeSavedHp(true, (double)hpAttenHidden,
                                                      hpAttenHidden, hpAttenHidden);
        CHECK(right == hpAttenHidden, "columns first: the saved width survives the load");

        // Restored in the wrong order, the floor is still the all-shown 50 and the saved 44 is
        // clamped up to it. Six HP of width the person did not ask for.
        const int wrong = redDot::fold::decodeSavedHp(true, (double)hpAttenHidden,
                                                      hpAllShown, hpAllShown);
        CHECK(wrong == hpAllShown, "width first: the saved width is clamped up to the wrong floor");
        CHECK(wrong != right, "which is the whole reason the order is fixed");
    }

    // 11. THE REAL TABLE AGREES WITH THE TRANSCRIBED ONE. Everything above uses AUTHORED_X,
    //     copied from gen_macro_mono.py. This section brings in the geometry header the band
    //     actually uses and checks the two agree, so a column that moves in the header without
    //     the generator following (or the reverse) fails here rather than on the panel.
    {
        namespace MH = redDot::sandsMacroHost;
        CHECK((int)MH::kColCount == (int)G_COUNT, "the real table has the same number of groups");
        bool same = true;
        for (int i = 0; i < (int)G_COUNT && i < (int)MH::kColCount; ++i)
            if (!near(MH::COL_GROUP_X[i], AUTHORED_X[i])) same = false;
        CHECK(same, "every real group x matches the generator's authored column");
        CHECK(near(MH::COL_BOUND_MM, BAND_RIGHT), "the real bound matches 248 + the jack radius");
        CHECK((int)MH::kColEditor == (int)G_EDITOR, "the always-on group is the editor in both");
    }

    // 12. THE LEFT CONTROL WELL. gen_macro_mono.py draws ONE recess over four column groups:
    //     x from 1.5 mm to WLEVEL_X + 6 = 94 mm. With all four showing the band's wellSpan must
    //     reproduce that rect exactly, and narrow by a hidden group's span otherwise.
    //
    //     This section exists because the first draw() computed the well's right edge from
    //     LANE_H -- a VERTICAL 13 mm used as a horizontal column pitch. It compiled, and it was
    //     simply wrong. Arithmetic that is only read by a paint call needs a test like anything
    //     else.
    {
        namespace MH = redDot::sandsMacroHost;
        const float ORG = MH::ORIGIN_MM;      // well span is band-relative; the generator is panel mm
        auto span = [&](bool jacks, bool atten, bool spread, bool warp) {
            std::vector<ColumnGroup> g = macroGroups();
            g[G_JACKS].visible  = jacks;
            g[G_ATTEN].visible  = atten;
            g[G_SPREAD].visible = spread;
            g[G_WARP].visible   = warp;
            return MH::wellSpan(layoutColumnGroups(g, BAND_RIGHT));
        };

        const MH::WellSpan all = span(true, true, true, true);
        CHECK(all.any, "with its groups showing the well is drawn");
        CHECK(near(all.leftMm + ORG, 1.5f),  "the well's left edge is the generator's 1.5 mm");
        CHECK(near(all.rightMm + ORG, 94.f), "the well's right edge is the generator's 94 mm");

        // Hiding the attenuverters: 37 mm narrower, and the left edge does not move.
        const MH::WellSpan noAtten = span(true, false, true, true);
        CHECK(near(noAtten.leftMm, all.leftMm), "hiding a middle group leaves the left edge put");
        CHECK(near(all.rightMm - noAtten.rightMm, 37.f),
              "and takes 37 mm off the right -- the attenuverter group's span");

        // Hiding the LAST of the four: the well now closes the same pad past the SPREAD column,
        // which is the case the LANE_H bug got wrong.
        const MH::WellSpan noWarp = span(true, true, true, false);
        CHECK(near(noWarp.rightMm + ORG, MH::SPREAD_X + MH::WELL_PAD_R_MM),
              "with warp hidden the well closes one pad past the spread column");

        // Hiding the FIRST: the left edge moves to the attenuverters, which have slid left into
        // the jacks' place, so it lands where the jacks' own left edge was.
        const MH::WellSpan noJacks = span(false, true, true, true);
        CHECK(near(noJacks.leftMm, all.leftMm),
              "with the jacks hidden the attenuverters slid into their place, so the well's "
              "left edge is unmoved");
        CHECK(near(all.rightMm - noJacks.rightMm, 37.f), "and the well is the jack span narrower");

        // A multi-column group's right edge is its LAST column, not its first.
        const MH::WellSpan jacksOnly = span(true, false, false, false);
        CHECK(near(jacksOnly.rightMm + ORG, MH::JACK_X[3] + MH::WELL_PAD_R_MM),
              "with only the jacks showing the well closes past jack column 3, not column 0");

        // All four hidden: nothing to draw. The editor is always-on and keeps its own recess.
        const MH::WellSpan none = span(false, false, false, false);
        CHECK(!none.any, "with all four hidden the well is not drawn at all");
    }

    // 13. THE DISTRIBUTION BAND'S COLUMNS. Four groups: lane focus, the 8 parameter knob
    //     columns, the 8 mod-jack columns, and the curve editor's reserved span (always on).
    //
    //     Its bound is BAND_RIGHT_MM, unlike the Macro host band's. There the rightmost thing
    //     is a jack COLUMN, so the centre-to-centre right edge would have made the last group
    //     zero-width. Here it is the editor and EDITOR_X1 is PANEL_W_MM - 4: a content edge.
    //     So the gaps sum EXACTLY to BAND_WIDTH_MM, which is checked below rather than assumed.
    {
        namespace DB = redDot::sandsDist;
        auto groups = [&](bool focus, bool knobs, bool jacks) {
            std::vector<ColumnGroup> g;
            const bool vis[DB::kColCount] = { focus, knobs, jacks, true };
            for (int i = 0; i < DB::kColCount; ++i)
                g.push_back({i, DB::COL_GROUP_X[i], vis[i], i == DB::kColEditor});
            return g;
        };

        const ColumnLayout all = layoutColumnGroups(groups(true, true, true), DB::COL_BOUND_MM);
        CHECK(near(all.widthMm, DB::BAND_WIDTH_MM),
              "all shown, the Distribution band is exactly its authored BAND_WIDTH_MM");
        CHECK(near(all.widthMm, 247.66f), "which is 247.66 mm");
        bool authored = true;
        for (int i = 0; i < DB::kColCount; ++i)
            if (!near(all.slots[i].xMm, DB::COL_GROUP_X[i])) authored = false;
        CHECK(authored, "and every group lands on its authored x");

        // The mod jacks are the prize: 8 columns from 100 to the editor at 164, so 64 mm.
        const ColumnLayout noJacks = layoutColumnGroups(groups(true, true, false),
                                                        DB::COL_BOUND_MM);
        CHECK(near(all.widthMm - noJacks.widthMm, DB::EDITOR_X0 - DB::JACK_X0),
              "hiding the mod jacks gives back the span from the jack columns to the editor");
        CHECK(near(all.widthMm - noJacks.widthMm, 64.f), "which is 64 mm, about 12.6 HP");
        CHECK(near(noJacks.slots[DB::kColEditor].xMm, DB::EDITOR_X0 - 64.f),
              "and the editor slides left by exactly that");

        // The knobs are 80 mm (20 -> 100).
        const ColumnLayout noKnobs = layoutColumnGroups(groups(true, false, true),
                                                        DB::COL_BOUND_MM);
        CHECK(near(all.widthMm - noKnobs.widthMm, DB::JACK_X0 - DB::KNOB_X0),
              "hiding the parameter knobs gives back the span to the jack columns");

        // Everything hideable off: the editor's span alone, and it slides to the origin.
        const ColumnLayout bare = layoutColumnGroups(groups(false, false, false),
                                                     DB::COL_BOUND_MM);
        CHECK(near(bare.widthMm, DB::COL_BOUND_MM - DB::EDITOR_X0),
              "with focus, knobs and jacks hidden only the editor's span remains");
        CHECK(near(bare.slots[DB::kColEditor].xMm, DB::ORIGIN_MM),
              "and it sits at the band's origin");

        // A multi-column group's last column is inside its own span, so a group moves as one
        // block. 8 knob columns at 10 mm pitch is 70 mm inside an 80 mm span; 8 jack columns at
        // 8.4 is 58.8 inside 64.
        CHECK(near(DB::colGroupLastMemberRelMm(DB::kColKnobs), 70.f),
              "the knob group's last column is 70 mm from its first");
        CHECK(near(DB::colGroupLastMemberRelMm(DB::kColModJacks), 58.8f),
              "the jack group's last column is 58.8 mm from its first");
        CHECK(DB::colGroupLastMemberRelMm(DB::kColKnobs) < DB::JACK_X0 - DB::KNOB_X0,
              "and both fit inside their own groups");

        // All 56 mod inputs belong to the jack columns, so hiding that group is the one that
        // can drop cables -- and the only one that asks the guard.
        int inJacks = 0;
        for (int i = 0; i < DB::MOD_IN_COUNT; ++i)
            if (DB::inputColGroup(i) == DB::kColModJacks) ++inJacks;
        CHECK(inJacks == DB::MOD_IN_COUNT, "all 56 mod inputs are the jack columns'");
        CHECK(DB::inputColGroup(DB::MOD_IN_COUNT) == -1, "and nothing past them is");
    }

    // 14. THE EAST HOST BAND'S COLUMNS. Ten groups. The oracle is gen_east_clean.py's own
    //     column x, transcribed here, the same way AUTHORED_X mirrors Macro's generator.
    //
    //     East is NOT Macro with different numbers, and these checks are where that shows:
    //     it has a delegation-mod column Macro has no equivalent of, its owner column carries
    //     real widgets, and its dir-mod and prob-out sit further right because of the
    //     delegation column. The reserved "CRV" column is deliberately NOT a group.
    {
        namespace EH = redDot::sandsEastHost;
        static const float EAST_X[EH::kColCount] = {
            6.f,     // JACK_X[0]   — 4 CV jack columns at 6/15/24/33
            43.f,    // ATTEN_X[0]  — 4 attenuverter columns at 43/52/61/70
            80.f,    // SPREAD_X
            88.f,    // WLEVEL_X
            97.f,    // ED_X        — always on
            214.f,   // OWNER_X     — real OwnerCell widgets, unlike Macro's painted block
            221.f,   // DIR_X
            238.f,   // DELEG_MOD_X — East only
            246.f,   // DIR_MOD_X   — Macro's is at 238
            254.f,   // PROB_OUT_X  — Macro's is at 248
        };
        bool match = true;
        for (int i = 0; i < EH::kColCount; ++i)
            if (!near(EH::COL_GROUP_X[i], EAST_X[i])) match = false;
        CHECK(match, "every East group x matches gen_east_clean.py's authored column");

        auto groups = [&](int hide) {
            std::vector<ColumnGroup> g;
            for (int i = 0; i < EH::kColCount; ++i)
                g.push_back({i, EH::COL_GROUP_X[i], i != hide, i == EH::kColEditor});
            return g;
        };
        const ColumnLayout all = layoutColumnGroups(groups(-1), EH::COL_BOUND_MM);
        CHECK(near(all.widthMm, EH::BAND_WIDTH_MM + EH::LOR_JACK_R_MM),
              "all shown, East's band is its centre-to-centre width plus one jack radius");
        CHECK(near(all.widthMm, 251.9f), "which is 251.9 mm (6 -> 257.9)");

        // THE DIRECTION GROUP IS 17 MM, not the 8 its neighbours get, because the reserved
        // CRV column's 9 mm falls inside it. This is the asymmetry a reader would "fix".
        CHECK(near(columnGroupWidthMm(groups(-1), (std::size_t)EH::kColDir, EH::COL_BOUND_MM),
                   17.f),
              "the Direction group spans 17 mm -- the unused CRV column is inside it");
        CHECK(near(columnGroupWidthMm(groups(-1), (std::size_t)EH::kColOwner, EH::COL_BOUND_MM),
                   7.f),
              "while Owner, its neighbour, gets 7");
        CHECK(EH::WARPEDIT_X > EH::DIR_X && EH::WARPEDIT_X < EH::DELEG_MOD_X,
              "and the reserved column really does lie inside the Direction span");

        // Hiding the delegation column -- the one Macro does not have at all.
        const ColumnLayout noDeleg = layoutColumnGroups(groups(EH::kColDelegMod),
                                                        EH::COL_BOUND_MM);
        CHECK(near(all.widthMm - noDeleg.widthMm, EH::DIR_MOD_X - EH::DELEG_MOD_X),
              "hiding the delegation mod column gives back the span to the dir-mod column");
        CHECK(near(all.widthMm - noDeleg.widthMm, 8.f), "which is 8 mm");

        // The editor survives everything else being hidden, and slides to the origin.
        std::vector<ColumnGroup> bare;
        for (int i = 0; i < EH::kColCount; ++i)
            bare.push_back({i, EH::COL_GROUP_X[i], false, i == EH::kColEditor});
        const ColumnLayout L = layoutColumnGroups(bare, EH::COL_BOUND_MM);
        CHECK(near(L.slots[EH::kColEditor].xMm, EH::ORIGIN_MM),
              "with everything hideable hidden the editor sits at the band's origin");
        CHECK(near(L.widthMm, EH::OWNER_X - EH::ED_X),
              "and the band is the editor group's span wide");

        // The port partition: 47 inputs across three jack-bearing groups, nothing elsewhere.
        int jacks = 0, dirMod = 0, delegMod = 0, other = 0;
        for (int i = 0; i < EH::HOST_IN_COUNT; ++i) {
            const int g = EH::inputColGroup(i);
            if      (g == EH::kColJacks)    ++jacks;
            else if (g == EH::kColDirMod)   ++dirMod;
            else if (g == EH::kColDelegMod) ++delegMod;
            else                            ++other;
        }
        CHECK(jacks == 31,    "31 inputs in the CV jack columns: 28 lane CVs + the strip's 3");
        CHECK(dirMod == 8,    "8 in the dir-mod column: 7 lanes + the strip's one");
        CHECK(delegMod == 8,  "8 in the deleg-mod column: 7 lanes + the strip's one");
        CHECK(other == 0,     "and none anywhere else");
        CHECK(jacks + dirMod + delegMod == EH::HOST_IN_COUNT, "which accounts for all 47");

        // East's well, like Macro's: 1.5 mm to WLEVEL_X + 6 = 94 with all four showing.
        const EH::WellSpan w = EH::wellSpan(all);
        CHECK(w.any && near(w.leftMm + EH::ORIGIN_MM, 1.5f),
              "East's well starts at the generator's 1.5 mm");
        CHECK(near(w.rightMm + EH::ORIGIN_MM, 94.f), "and ends at its 94 mm");
    }

    // 15. THE SENDS BAND'S COLUMNS. Three groups: 4 mix-in sends, 2 PRE/POST taps, 8
    //     distribution-parameter sends. 98 knobs, NO PORTS -- so this is the one band where no
    //     column can drop a cable and the removal guard never applies.
    //
    //     IT IS ALSO THE ONLY BAND WITH NO ALWAYS-ON GROUP. The two hosts keep their lane
    //     editor and the Distribution band its curve-editor span, because other bands' knobs
    //     read against them. Nothing here is needed by another band, so all three are
    //     hideable and this band alone can show nothing while still enabled.
    {
        namespace SB = redDot::sandsSends;
        static const float SENDS_X[SB::kColCount] = { 20.f, 58.f, 78.f };
        bool match = true;
        for (int i = 0; i < SB::kColCount; ++i)
            if (!near(SB::COL_GROUP_X[i], SENDS_X[i])) match = false;
        CHECK(match, "every Sends group x matches gen_sands_macro_send.py's authored column");

        auto groups = [&](bool sends, bool taps, bool dist) {
            const bool vis[SB::kColCount] = { sends, taps, dist };
            std::vector<ColumnGroup> g;
            for (int i = 0; i < SB::kColCount; ++i)
                g.push_back({i, SB::COL_GROUP_X[i], vis[i], false});   // no always-on
            return g;
        };

        const ColumnLayout all = layoutColumnGroups(groups(true, true, true), SB::COL_BOUND_MM);
        CHECK(near(all.widthMm, SB::BAND_WIDTH_MM),
              "all shown, the Sends band is exactly its authored BAND_WIDTH_MM");
        CHECK(near(all.widthMm, 127.f), "which is 127 mm");

        // Each group gives back its own span: 38, 20, 69.
        CHECK(near(all.widthMm - layoutColumnGroups(groups(false, true, true),
                                                    SB::COL_BOUND_MM).widthMm, 38.f),
              "hiding the mix-in sends gives back 38 mm");
        CHECK(near(all.widthMm - layoutColumnGroups(groups(true, false, true),
                                                    SB::COL_BOUND_MM).widthMm, 20.f),
              "hiding the PRE/POST taps gives back 20 mm");
        CHECK(near(all.widthMm - layoutColumnGroups(groups(true, true, false),
                                                    SB::COL_BOUND_MM).widthMm, 69.f),
              "hiding the distribution sends gives back 69 mm -- the biggest block");

        // THE CASE NO OTHER BAND CAN REACH: everything hidden, nothing always-on.
        const ColumnLayout none = layoutColumnGroups(groups(false, false, false),
                                                     SB::COL_BOUND_MM);
        CHECK(near(none.widthMm, 0.f),
              "with all three hidden the Sends band contributes ZERO width");
        int shown = 0;
        for (const ColumnSlot& s : none.slots) if (s.shown) ++shown;
        CHECK(shown == 0, "and shows nothing at all");
        // Restoring any one group brings its span back, so zero is not a trap.
        CHECK(near(layoutColumnGroups(groups(false, false, true), SB::COL_BOUND_MM).widthMm, 69.f),
              "showing one group again gives that group's span, from zero");

        // Multi-column groups keep their internal spacing: 4, 2 and 8 columns at 9 mm.
        CHECK(near(SB::colGroupLastMemberRelMm(SB::kColSends), 27.f),
              "the mix-in group's last column is 27 mm from its first");
        CHECK(near(SB::colGroupLastMemberRelMm(SB::kColTaps), 9.f),
              "the tap group's is 9 mm");
        CHECK(near(SB::colGroupLastMemberRelMm(SB::kColDistSends), 63.f),
              "the distribution group's is 63 mm");
    }

    if (g_fail == 0) std::printf("  OK\n");
    else             std::printf("  %d FAILURE(S)\n", g_fail);
    return g_fail ? 1 : 0;
}
