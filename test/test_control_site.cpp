// test_control_site.cpp — CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE §13 step 0,
// item 1: the ONE coordinate source, pinned before any panel moves onto it.
//
// The budget the prompt sets: one header, one struct, two factories. This test
// pins all three pieces of behaviour the later steps will lean on:
//
//   P1  siteFromPanel is the kit seam verbatim — findNamed/centerOf through a
//       fake kit (the template is duck-typed: any findNamed(S) -> shape* +
//       centerOf(shape*) -> Vec pair works, which is also why this test needs
//       no NSVG). Unknown name -> false. Bases 0/0.
//   P2  siteFromBand is the §3 TRANSFORM, not a second copy:
//         px_band = centerOf(svg[name]) + mmToPx(groupShiftMm(g) + originMm)
//       with the y untouched (both sides sit on SandsGrid's ladder). Checked
//       bit-exactly against fold::mmToPx over real East geometry numbers
//       (COL_GROUP_X, the authored group lefts), including the case where a
//       hidden earlier group moves a later one.
//   P3  locate's false IS "this panel does not show that control": an anchor
//       absent from the panel SVG, a name the band does not place (groupOf ->
//       -1), and a name whose column group is hidden all return false — a
//       hidden group places nothing, the same nothing the standalone shows.
//   P4  the port-id bases ride the struct (§6: 0/0 for a standalone-style
//       site; Distribution's inBase 39 is the one real shift).
//
// Compile: see test/run_all.sh ("test_control_site").
#include <cstdio>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "ui/ControlSite.hpp"

using redDot::ControlSite;
using redDot::Px;
using redDot::fold::mmToPx;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// ── a fake kit: findNamed -> FakeShape*, centerOf -> Vec ──────────────────────
// siteFromPanel's template only needs these two members, so no NSVG shapes are
// required to prove the seam (the real kit satisfies the same shape).
struct FakeShape { float b[4]; };   // [minx, miny, maxx, maxy], like NSVGshape::bounds

struct FakeKit {
    std::map<std::string, FakeShape> shapes;
    FakeShape* findNamed(const std::string& n) {
        auto it = shapes.find(n);
        return it == shapes.end() ? nullptr : &it->second;
    }
    // Returns a Px — the fake centerOf's result only needs .x/.y, the two fields
    // siteFromPanel reads (the real kit returns a rack::math::Vec, same reads).
    Px centerOf(FakeShape* s) {
        const float* b = s->b;
        return Px{(b[0] + b[2]) / 2.f, (b[1] + b[3]) / 2.f};
    }
};

int main() {
    std::printf("test_control_site: the one coordinate source — the kit seam, the band transform, the not-shown contract\n");

    // ═══ P1: siteFromPanel wraps the kit seam verbatim ═══
    {
        FakeKit kit;
        kit.shapes["param_dir_3"]  = FakeShape{10.f, 20.f, 30.f, 24.f};   // centre (20, 22)
        kit.shapes["input_cv_0"]   = FakeShape{0.f, 100.f, 6.f, 108.f};   // centre (3, 104)
        ControlSite site = redDot::siteFromPanel(&kit);
        Px v{0.f, 0.f};
        CHECK(site.locate && "siteFromPanel yields a callable site", "P1: locate is set");
        CHECK(site.locate("param_dir_3", v) && v.x == 20.f && v.y == 22.f,
              "P1: findNamed + centerOf through the site == the kit's own arithmetic");
        CHECK(site.locate("input_cv_0", v) && v.x == 3.f && v.y == 104.f, "P1: a second anchor");
        CHECK(!site.locate("param_dir_99", v), "P1: an anchor absent from the panel -> false");
        CHECK(site.inBase == 0 && site.outBase == 0, "P1: the standalone's bases are 0/0");
    }

    // ═══ P2/P3: siteFromBand — the §3 transform over East's real numbers ═══
    // East's authored group lefts (SandsEastHostBandGeometry.hpp, gen_east_clean.py):
    //   kColJacks 6, kColAtten 43, kColSpread 80, kColWarp 88, kColDir 221 ...
    // A member of the DIRECTION group sits at authored x 221. With everything
    // shown, gx(g) == authoredLeft(g) so the shift is 0 and the band places it
    // at panelCentre + originMm only. With the JACKS+ATTEN+SPREAD+WARP groups
    // hidden, the layout compacts and gx(kColDir) - 221 is a real negative mm.
    {
        FakeKit kit;
        // authored px positions, chosen so the centres are round numbers:
        // the dir column's knob at panel (221mm, 20.5mm) -> px via mmToPx.
        const float dirXpx = mmToPx(221.f), dirYpx = mmToPx(20.5f);
        kit.shapes["param_dir_2"] = FakeShape{dirXpx - 4.f, dirYpx - 4.f, dirXpx + 4.f, dirYpx + 4.f};
        kit.shapes["input_cv_0"]  = FakeShape{6.f, 100.f, 12.f, 106.f};
        ControlSite panel = redDot::siteFromPanel(&kit);

        // The band's groupOf: the East prefix map (§3) — prefix-matched.
        auto groupOf = [](const std::string& n) -> int {
            for (const auto& p : {"input_cv_", "param_atten_", "input_vlor_cv_"}) if (n.rfind(p, 0) == 0) return 0;   // kColJacks
            if (n.rfind("param_dir", 0) == 0)   return 6;    // kColDir
            if (n.rfind("output_prob_", 0) == 0) return 9;   // kColProbOut
            return -1;                                       // the band places nothing else here
        };

        // The band site must equal the PANEL site's centre plus exactly the
        // transform term — assert against what siteFromPanel returns, not against
        // dirXpx, so centerOf's own float arithmetic is on BOTH sides and the only
        // thing under test is the += the band adds (the §3 transform).
        Px panelC{0.f, 0.f};
        CHECK(panel.locate("param_dir_2", panelC), "P2: the panel site resolves the anchor");

        // everything shown: gx(g) == authoredLeft(g), shift 0
        {
            ControlSite band = redDot::siteFromBand(
                panel, groupOf,
                /*groupShiftMm=*/[](int) { return 0.f; },
                /*groupShown=*/[](int) { return true; },
                /*originMm=*/7.5f, /*inBase=*/0, /*outBase=*/0);
            Px v{0.f, 0.f};
            CHECK(band.locate("param_dir_2", v),
                  "P2: a shown group's name resolves");
            const float wantX = panelC.x + mmToPx(0.f + 7.5f);
            CHECK(v.x == wantX && v.y == panelC.y,
                  "P2: shift 0 -> px_band == panel centre + mmToPx(originMm), y untouched");
        }

        // the jacks/atten/spread/warp groups hidden: the dir group's members
        // shift left by the compacted layout (gx(6) - 221mm == -137mm here)
        {
            const float shiftMm = -137.f;
            ControlSite band = redDot::siteFromBand(
                panel, groupOf,
                [shiftMm](int g) { return g == 6 ? shiftMm : 0.f; },
                /*groupShown=*/[](int g) { return g != 0; },   // jacks hidden
                7.5f, 39, 0);
            Px v{999.f, 999.f};
            CHECK(band.locate("param_dir_2", v), "P2: the shifted group's name resolves");
            const float wantX = panelC.x + mmToPx(shiftMm + 7.5f);
            CHECK(v.x == wantX && v.y == panelC.y,
                  "P2: px_band == panel centre + mmToPx(groupShiftMm + originMm) — the §3 law, bit-exact");
            CHECK(band.inBase == 39 && band.outBase == 0,
                  "P4: the band's port-id bases ride the struct (Distribution's 39)");
        }

        // P3: three ways a control is NOT shown
        {
            ControlSite band = redDot::siteFromBand(
                panel, groupOf,
                [](int) { return 0.f; },
                [](int) { return true; },
                0.f, 0, 0);
            Px v{0.f, 0.f};
            CHECK(!band.locate("param_vlor_owner", v),
                  "P3: a name whose groupOf is -1 (the band does not place it) -> false");
            ControlSite bandHidden = redDot::siteFromBand(
                panel, groupOf,
                [](int) { return 0.f; },
                [](int g) { return g != 6; },                  // the dir group hidden
                0.f, 0, 0);
            CHECK(!bandHidden.locate("param_dir_2", v),
                  "P3: a hidden column group places nothing — locate false");
            CHECK(!band.locate("param_dir_99", v),
                  "P3: an anchor absent from the panel SVG stays false through the band site");
        }
    }

    // ═══ P5: locateEditor — the lane editor's x rides the site too (CC_PROMPT_SANDS_STEP2_FIXUP
    //     §1). The editor is not an SVG anchor; it is placed by hand at an authored (xMm, yMm)
    //     that sits in its column group. siteFromPanel is the identity in px (mmToPx); siteFromBand
    //     shifts x by that group's shift + origin and leaves y alone — the SAME §3 transform locate
    //     uses, so the ONE editor construction lands bit-identically on the panel and in a band. ═══
    {
        // standalone: identity in px, whatever the group.
        FakeKit kit;
        ControlSite panel = redDot::siteFromPanel(&kit);
        Px e{0.f, 0.f};
        CHECK(panel.locateEditor && panel.locateEditor(97.f, 14.f, e),
              "P5: siteFromPanel yields a locateEditor");
        CHECK(e.x == mmToPx(97.f) && e.y == mmToPx(14.f),
              "P5: standalone places the editor at mmToPx(xMm, yMm) — the authored position");

        // band: x shifts by groupShiftMm(editorGroup) + originMm, y untouched.
        const int   editorGroup = 4;
        const float shiftMm = -50.f, originMm = 7.5f;
        ControlSite band = redDot::siteFromBand(
            panel, [](const std::string&) { return -1; },
            [shiftMm, editorGroup](int g) { return g == editorGroup ? shiftMm : 0.f; },
            [](int) { return true; },
            originMm, 0, 0, editorGroup);
        Px be{0.f, 0.f};
        CHECK(band.locateEditor && band.locateEditor(97.f, 14.f, be),
              "P5: siteFromBand yields a locateEditor for its editor group");
        CHECK(be.x == mmToPx(97.f + shiftMm + originMm) && be.y == mmToPx(14.f),
              "P5: band shifts the editor x by groupShiftMm(editorGroup)+originMm, y untouched");

        // the editor group hidden, or no editor group at all -> false (nothing placed).
        ControlSite bandHidden = redDot::siteFromBand(
            panel, [](const std::string&) { return -1; },
            [](int) { return 0.f; }, [editorGroup](int g) { return g != editorGroup; },
            originMm, 0, 0, editorGroup);
        CHECK(!bandHidden.locateEditor(97.f, 14.f, be),
              "P5: a hidden editor group places no editor — locateEditor false");
        ControlSite bandNoEd = redDot::siteFromBand(
            panel, [](const std::string&) { return -1; },
            [](int) { return 0.f; }, [](int) { return true; },
            originMm, 0, 0 /*editorGroup defaults to -1*/);
        CHECK(!bandNoEd.locateEditor(97.f, 14.f, be),
              "P5: editorGroup < 0 (a band hosting no editor) -> locateEditor false");
    }

    if (g_fail == 0) std::printf("all green\n");
    else std::printf("%d FAILED\n", g_fail);
    return g_fail ? 1 : 0;
}
