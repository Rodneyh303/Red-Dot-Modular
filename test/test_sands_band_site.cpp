// test_sands_band_site.cpp — the Distribution fold band's coordinate transform, pinned
// rack-free (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b, §3).
//
// test_control_site proves siteFromBand's ARITHMETIC against arbitrary numbers. This proves
// the Distribution BAND wires that arithmetic correctly from its REAL parts: the column table
// in SandsDistributionBandGeometry.hpp, the one name->group map (sandsDist::colGroupOfAnchor),
// and the group-shift / shown reads off FoldColumnGroupCore. It is what a Rack feel-test would
// show as "knobs land where they should and a hidden column takes the others left with it" —
// but mechanical, so a shift that drifts fails here rather than only on the panel.
//
// WHY A SEPARATE TEST, not a case in test_control_site: that test must stay rack-free of any
// panel's real table (it drives the seam with a fake). This one is allowed to know the
// Distribution table, because it is the Distribution band it pins.
//
// THE BAND'S place() builds the site exactly as below: panelSite from the standalone SVG, the
// group transform from the live column layout, originMm = x0Px/kMmPx - ORIGIN_MM so the band's
// authored origin lands at the container-given x0. Here the panel anchors are a fake map, so
// the only thing under test is what the band ADDS to a panel centre — never the SVG read.
//
// Compile: see test/run_all.sh ("test_sands_band_site").
#include <cstdio>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "ui/ControlSite.hpp"
#include "ui/FoldColumnGroupCore.hpp"
#include "SandsDistributionBandGeometry.hpp"

using redDot::ControlSite;
using redDot::Px;
using redDot::fold::mmToPx;
using redDot::fold::kMmPx;
using redDot::fold::ColumnGroup;
using redDot::fold::ColumnLayout;
using redDot::fold::layoutColumnGroups;
using redDot::fold::columnSlotById;
namespace DB = redDot::sandsDist;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)
static bool nearf(float a, float b) { return std::fabs(a - b) < 1e-3f; }

// A fake standalone-panel site: every anchor at an authored (mm) centre, returned in px the
// same way the real kit's centerOf would (mm * kMmPx). The member layout WITHIN a group is the
// SVG's job and rides through unchanged, so the exact per-anchor mm here is arbitrary — what
// matters is the group each name belongs to and the shift the band adds on top.
struct FakePanel {
    std::map<std::string, Px> anchors;
    ControlSite site() const {
        auto a = anchors;   // by value: the lambda outlives this call
        return ControlSite{
            [a](const std::string& n, Px& out) {
                auto it = a.find(n);
                if (it == a.end()) return false;
                out = it->second;
                return true;
            }, 0, 0};
    }
};

// The band builds its site from the live column layout — the SAME call the band's place() makes.
static ControlSite bandSite(const ControlSite& panel, const ColumnLayout& layout, float x0Px) {
    const float originMm = x0Px / kMmPx - DB::ORIGIN_MM;
    return redDot::siteFromBand(
        panel, &DB::colGroupOfAnchor,
        [layout](int g) { return columnSlotById(layout, g).xMm - DB::COL_GROUP_X[g]; },
        [layout](int g) { return columnSlotById(layout, g).shown; },
        originMm, DB::MOD_IN_COUNT /*an arbitrary non-zero inBase, like the real group's slice*/, 0);
}

// The three toggleable groups + the always-on editor, as the band holds them.
static std::vector<ColumnGroup> groups(bool focus, bool knobs, bool jacks) {
    const bool vis[DB::kColCount] = { focus, knobs, jacks, true };
    std::vector<ColumnGroup> g;
    for (int i = 0; i < DB::kColCount; ++i)
        g.push_back({i, DB::COL_GROUP_X[i], vis[i], i == DB::kColEditor});
    return g;
}

int main() {
    std::printf("test_sands_band_site: the Distribution band's real coordinate transform\n");

    // Authored anchor centres (mm -> px). A focus dot, two knobs in different lanes, two jacks.
    FakePanel panel;
    auto putMm = [&](const std::string& n, float xMm, float yMm) {
        panel.anchors[n] = Px{mmToPx(xMm), mmToPx(yMm)};
    };
    putMm("param_dfocus_0",     DB::FOCUS_X,            DB::rowY(0));
    putMm("param_dexp_0_0",     DB::KNOB_X0,            DB::rowY(0));   // lane 0, p0
    putMm("param_dexp_3_5",     DB::KNOB_X0 + 70.f,     DB::rowY(3));   // a far knob column
    putMm("input_dexpmod_0_0",  DB::JACK_X0,            DB::rowY(0));   // lane 0 mod jack
    putMm("input_dexpmod_6_7",  DB::JACK_X0 + 58.8f,    DB::rowY(6));   // last jack column
    const ControlSite ps = panel.site();

    const float x0Px = mmToPx(123.4f);   // an arbitrary container-given band origin in px

    // ── 1. groupOf: the name map is the band's three families, nothing else ──
    CHECK(DB::colGroupOfAnchor("param_dfocus_2")    == DB::kColFocus,    "focus name -> focus group");
    CHECK(DB::colGroupOfAnchor("param_dexp_4_6")    == DB::kColKnobs,    "knob name -> knob group");
    CHECK(DB::colGroupOfAnchor("input_dexpmod_1_3") == DB::kColModJacks, "jack name -> jack group");
    CHECK(DB::colGroupOfAnchor("light_connect")     == -1,              "a name the band does not place -> -1");
    CHECK(DB::colGroupOfAnchor("param_dexp_")       == DB::kColKnobs,   "prefix match, not exact");

    // ── 2. ALL SHOWN: every control is x0 + its authored band-relative offset, y untouched ──
    // band x == x0Px + (authoredMm - ORIGIN_MM) * kMmPx; shift is 0 because nothing is hidden.
    {
        const ColumnLayout L = layoutColumnGroups(groups(true, true, true), DB::COL_BOUND_MM);
        const ControlSite b = bandSite(ps, L, x0Px);
        auto wantAllShown = [&](const std::string& n, float authoredMm, float authoredYmm) {
            Px v{-1.f, -1.f};
            const bool ok = b.locate(n, v);
            const float wantX = x0Px + mmToPx(authoredMm - DB::ORIGIN_MM);
            CHECK(ok && nearf(v.x, wantX), (n + ": lands at x0 + (authored - origin)").c_str());
            CHECK(ok && nearf(v.y, mmToPx(authoredYmm)), (n + ": y is the SVG's, untouched").c_str());
        };
        wantAllShown("param_dfocus_0",    DB::FOCUS_X,        DB::rowY(0));
        wantAllShown("param_dexp_0_0",    DB::KNOB_X0,        DB::rowY(0));
        wantAllShown("param_dexp_3_5",    DB::KNOB_X0 + 70.f, DB::rowY(3));
        wantAllShown("input_dexpmod_0_0", DB::JACK_X0,        DB::rowY(0));
        // The first (focus) column sits exactly at x0: FOCUS_X == ORIGIN_MM, so its offset is 0.
        Px v{-1.f, -1.f};
        CHECK(b.locate("param_dfocus_0", v) && nearf(v.x, x0Px),
              "the focus column sits exactly at the band's x0 (FOCUS_X is the origin)");
    }

    // ── 3. HIDE THE MOD JACKS: the jack names place nothing; the groups left of them are unmoved ──
    {
        const ColumnLayout L = layoutColumnGroups(groups(true, true, /*jacks=*/false), DB::COL_BOUND_MM);
        const ControlSite b = bandSite(ps, L, x0Px);
        Px v{-1.f, -1.f};
        CHECK(!b.locate("input_dexpmod_0_0", v), "a hidden jack column places nothing (locate false)");
        CHECK(!b.locate("input_dexpmod_6_7", v), "and so does its last column");
        // Focus and knobs are left of the jacks, so they do not move.
        CHECK(b.locate("param_dexp_0_0", v) && nearf(v.x, x0Px + mmToPx(DB::KNOB_X0 - DB::ORIGIN_MM)),
              "a knob left of the hidden jacks does not move");
    }

    // ── 4. HIDE THE KNOBS: the knob names place nothing; the JACKS (right of them) slide left
    //        by exactly the knob group's span, JACK_X0 - KNOB_X0 ──
    {
        const ColumnLayout L = layoutColumnGroups(groups(true, /*knobs=*/false, true), DB::COL_BOUND_MM);
        const ControlSite b = bandSite(ps, L, x0Px);
        Px v{-1.f, -1.f};
        CHECK(!b.locate("param_dexp_0_0", v), "a hidden knob column places nothing");
        const float span = DB::JACK_X0 - DB::KNOB_X0;   // 80 mm
        const float wantX = x0Px + mmToPx((DB::JACK_X0 - span) - DB::ORIGIN_MM);
        CHECK(b.locate("input_dexpmod_0_0", v) && nearf(v.x, wantX),
              "the mod jacks slide left by the hidden knob group's 80 mm span");
    }

    // ── 5. HIDE THE FOCUS COLUMN: the knobs (right of it) slide left by KNOB_X0 - FOCUS_X ──
    {
        const ColumnLayout L = layoutColumnGroups(groups(/*focus=*/false, true, true), DB::COL_BOUND_MM);
        const ControlSite b = bandSite(ps, L, x0Px);
        Px v{-1.f, -1.f};
        CHECK(!b.locate("param_dfocus_0", v), "a hidden focus column places nothing");
        const float span = DB::KNOB_X0 - DB::FOCUS_X;   // 7.5 mm
        const float wantX = x0Px + mmToPx((DB::KNOB_X0 - span) - DB::ORIGIN_MM);
        CHECK(b.locate("param_dexp_0_0", v) && nearf(v.x, wantX),
              "the knobs slide left by the hidden focus column's span");
    }

    // ── 6. The editor group is always-on, so it never hides; and an anchor absent from the
    //        panel SVG stays false through the band site (the P3 contract, band edition) ──
    {
        const ColumnLayout L = layoutColumnGroups(groups(true, true, true), DB::COL_BOUND_MM);
        const ControlSite b = bandSite(ps, L, x0Px);
        CHECK(columnSlotById(L, DB::kColEditor).shown, "the editor column is shown (always-on)");
        Px v{-1.f, -1.f};
        CHECK(!b.locate("param_dexp_9_9", v), "an anchor the fake panel does not hold -> false");
    }

    if (g_fail == 0) std::printf("  OK\n");
    else             std::printf("  %d FAILURE(S)\n", g_fail);
    return g_fail ? 1 : 0;
}
