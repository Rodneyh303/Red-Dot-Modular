// test_fold_placement.cpp — ui/FoldPlacementCore.hpp, the composition ContainerWidget used
// to do inline: order the enabled bands, tile them, offset by the chrome, hand each band
// its absolute x.
//
// INDEPENDENT ORACLES ONLY: each property is cross-checked against a from-scratch
// recomputation of the SPEC, never the function under test. Compile: see run_all.sh.
//
// This core exists because that composition was the one fold decision NOT in a core, and
// it is where the bug landed — ids read as indices, so a one-band container placed nothing
// and SandsFold drew with none of its 98 knobs. S1 pins that shape directly.
#include <cstdio>
#include <cmath>
#include <vector>
#include "ui/FoldPlacementCore.hpp"
#include "ui/FoldPanelWidthCore.hpp"

using namespace redDot::fold;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, m) do { if (c) { ++g_pass; } else { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

static FoldBand mk(int id, float extentPx, BandEdge edge = BandEdge::Interior,
                   int rank = 0, bool jack = false) {
    FoldBand b; b.id = id; b.extentPx = extentPx; b.edge = edge; b.rank = rank;
    b.isJackPanel = jack; return b;
}

// ── Independent oracle: the composition restated from scratch ────────────────
// Sort by (edge, rank, id); walk the sorted bands accumulating x from basePx; each band
// takes its own extent, except the LAST, which absorbs whatever is left of the area (the
// 0-flexible fallback FoldBandLayoutCore documents).
struct OraclePlace { int id; double x0, x1; };

static std::vector<OraclePlace> oracle(double totalPx, double basePx,
                                       std::vector<FoldBand> bands) {
    std::vector<OraclePlace> out;
    if (bands.empty()) return out;
    if (!(basePx > 0.0)) basePx = 0.0;
    if (!(totalPx > 0.0)) totalPx = 0.0;
    const double area = (totalPx - basePx) > 0.0 ? (totalPx - basePx) : 0.0;

    std::stable_sort(bands.begin(), bands.end(), [](const FoldBand& a, const FoldBand& b) {
        if (a.edge != b.edge) return (int)a.edge < (int)b.edge;
        if (a.rank != b.rank) return a.rank < b.rank;
        return a.id < b.id;
    });

    double sumOther = 0.0;
    for (std::size_t i = 0; i + 1 < bands.size(); ++i)
        sumOther += bands[i].extentPx > 0.f ? bands[i].extentPx : 0.f;
    const double lastMin = bands.back().extentPx > 0.f ? bands.back().extentPx : 0.f;
    const double lastW   = std::max(lastMin, area - sumOther);

    double x = basePx;
    for (std::size_t i = 0; i < bands.size(); ++i) {
        const double w = (i + 1 == bands.size()) ? lastW
                                                 : (bands[i].extentPx > 0.f ? bands[i].extentPx : 0.f);
        out.push_back(OraclePlace{bands[i].id, x, x + w});
        x += w;
    }
    return out;
}

static bool agrees(const std::vector<BandPlacement>& got, const std::vector<OraclePlace>& want) {
    if (got.size() != want.size()) return false;
    for (std::size_t i = 0; i < want.size(); ++i) {
        if (got[i].id != want[i].id) return false;
        if (std::fabs((double)got[i].x0Px - want[i].x0) > 0.01) return false;
        if (std::fabs((double)got[i].x1Px - want[i].x1) > 0.01) return false;
    }
    return true;
}

int main() {
    std::printf("== FoldPlacement (the composition that had no core) ==\n");

    // ── S1: THE BUG. One band whose id is not a valid index ──────────────────
    // kBandId is 1 and the vector has one element, so the old loop read specs[1]. The
    // placement must name band 1 and sit at the chrome edge — not vanish.
    {
        const std::vector<FoldBand> one = { mk(1, 480.f) };
        const std::vector<BandPlacement> p = placeBands(600.f, 60.f, one);
        CHECK(p.size() == 1, "a single band is placed, not dropped");
        CHECK(p.size() == 1 && p[0].id == 1, "the placement carries the band's ID");
        CHECK(p.size() == 1 && std::fabs(p[0].x0Px - 60.f) < 0.01f,
              "it starts at basePx, the chrome edge");
        CHECK(placementsConsistent(p, 60.f, one), "and the result is self-consistent");

        // ids far outside any index range — the shape that made specs[k] undefined
        const std::vector<FoldBand> big = { mk(97, 100.f), mk(1203, 100.f) };
        const std::vector<BandPlacement> q = placeBands(400.f, 20.f, big);
        CHECK(q.size() == 2, "large ids place fine");
        CHECK(placementsConsistent(q, 20.f, big), "large ids stay consistent");
        bool named = q.size() == 2 && q[0].id == 97 && q[1].id == 1203;
        CHECK(named, "each placement names its own band, whatever the id's magnitude");
    }

    // ── S2: agrees with the oracle across shapes ─────────────────────────────
    {
        const std::vector<std::vector<FoldBand>> cases = {
            { mk(1, 480.f) },
            { mk(2, 100.f), mk(1, 100.f) },
            { mk(5, 60.f, BandEdge::Right, 0, true), mk(1, 200.f),
              mk(3, 50.f, BandEdge::Left, 0, true) },
            { mk(9, 0.f), mk(8, 120.f) },
        };
        bool all = true;
        for (const auto& c : cases)
            for (float base : { 0.f, 20.f, 75.6f })
                all = all && agrees(placeBands(900.f, base, c), oracle(900.0, base, c));
        CHECK(all, "placeBands matches an independently restated composition");
    }

    // ── S3: the chrome offset is applied exactly once ────────────────────────
    // The widget applied it zero times (tiled from 0) and SandsFold cancelled that with an
    // absolute extent. Twice would be just as wrong, so pin the delta.
    {
        const std::vector<FoldBand> b = { mk(1, 200.f), mk(2, 100.f) };
        const std::vector<BandPlacement> at0  = placeBands(600.f, 0.f,  b);
        const std::vector<BandPlacement> at40 = placeBands(640.f, 40.f, b);
        CHECK(at0.size() == 2 && at40.size() == 2, "same band count either way");
        bool shifted = true;
        for (std::size_t i = 0; i < at0.size(); ++i)
            shifted = shifted && std::fabs((at40[i].x0Px - at0[i].x0Px) - 40.f) < 0.01f;
        CHECK(shifted, "every band shifts by exactly basePx, never twice");
    }

    // ── S4: order comes from the band set, jack panels at the edges ──────────
    {
        const std::vector<FoldBand> b = {
            mk(1, 100.f),                                   // interior
            mk(2, 40.f, BandEdge::Right, 0, true),          // right jacks
            mk(3, 40.f, BandEdge::Left,  0, true),          // left jacks
        };
        const std::vector<BandPlacement> p = placeBands(500.f, 10.f, b);
        CHECK(p.size() == 3 && p[0].id == 3 && p[2].id == 2,
              "left jack panel first, right jack panel last");
        CHECK(p.size() == 3 && p[1].id == 1, "the interior band sits between them");
        CHECK(placementsConsistent(p, 10.f, b), "the edge-pinned run still tiles");
    }

    // ── S5: nothing enabled places nothing ───────────────────────────────────
    {
        const std::vector<FoldBand> none;
        const std::vector<BandPlacement> p = placeBands(600.f, 60.f, none);
        CHECK(p.empty(), "no enabled bands, no placements");
        CHECK(placementsConsistent(p, 60.f, none), "and that is consistent, not an error");
    }

    // ── S6: degenerate widths stay finite ────────────────────────────────────
    // A widget box can be 0 before the first layout, and basePx is virtual so a subclass
    // could return anything. None of it may reach a box.pos as NaN.
    {
        const std::vector<FoldBand> b = { mk(1, 200.f) };
        const float nan = std::nanf("");
        for (float total : { 0.f, -5.f, nan, 50.f })
            for (float base : { 0.f, -10.f, nan, 600.f }) {
                const std::vector<BandPlacement> p = placeBands(total, base, b);
                bool finite = true;
                for (const BandPlacement& q : p)
                    finite = finite && std::isfinite(q.x0Px) && std::isfinite(q.x1Px)
                                    && q.x0Px >= 0.f && q.x1Px >= q.x0Px;
                CHECK(finite, "degenerate width/base still yields finite, ordered placements");
            }
        // basePx wider than the panel: the area collapses, the band keeps its min, nothing negative
        const std::vector<BandPlacement> p = placeBands(50.f, 600.f, b);
        CHECK(p.size() == 1 && p[0].x0Px >= 600.f - 0.01f && p[0].x1Px >= p[0].x0Px,
              "chrome wider than the panel does not produce a negative run");
    }

    // ── S7: the dividers are absolute, like the bands ────────────────────────
    // Drawn from the raw rects they landed a chrome-width left of the bands they divide.
    {
        const std::vector<FoldBand> b = { mk(1, 200.f), mk(2, 100.f), mk(3, 100.f) };
        const std::vector<BandPlacement> p = placeBands(500.f, 60.f, b);
        const std::vector<int> xs = placementDividerX(p);
        CHECK(xs.size() == 2, "three bands, two interior dividers");
        CHECK(xs.size() == 2 && xs[0] == (int)std::lround(p[0].x1Px)
                             && xs[1] == (int)std::lround(p[1].x1Px),
              "each divider sits on a band boundary, chrome included");
        CHECK(xs.size() == 2 && xs[0] >= 60, "and none of them is left of the chrome edge");
        CHECK(placementDividerX({}).empty() && placementDividerX({ p[0] }).empty(),
              "fewer than two bands means no interior divider");
    }

    // ── S8: placementsConsistent actually rejects the bad shapes ─────────────
    // A checker that cannot fail is worth nothing — this run has produced two of those
    // already, so prove this one bites.
    {
        const std::vector<FoldBand> b = { mk(1, 100.f), mk(2, 100.f) };
        std::vector<BandPlacement> p = placeBands(400.f, 20.f, b);
        CHECK(placementsConsistent(p, 20.f, b), "the real result passes");

        std::vector<BandPlacement> ghost = p;
        ghost[0].id = 77;                       // an id no enabled band has
        CHECK(!placementsConsistent(ghost, 20.f, b), "an unknown band id is rejected");

        std::vector<BandPlacement> dup = p;
        dup[1].id = dup[0].id;                  // one band placed twice
        CHECK(!placementsConsistent(dup, 20.f, b), "a repeated band id is rejected");

        std::vector<BandPlacement> gap = p;
        gap[1].x0Px += 5.f;                     // a hole between bands
        CHECK(!placementsConsistent(gap, 20.f, b), "a gap between bands is rejected");

        std::vector<BandPlacement> off = p;
        off[0].x0Px = 0.f;                      // the run not starting at the chrome
        CHECK(!placementsConsistent(off, 20.f, b), "a run that ignores basePx is rejected");
    }

    // ── S9: slack goes to the FLEXIBLE band, not whichever sorts last ────────
    // A group with edge-pinned jack panels around a viewport: the last band in layout
    // order is ALWAYS a right-edge jack panel, and layoutBands' "no flexible band -> the
    // LAST one absorbs" fallback handed it every spare pixel. Measured on a Sands-shaped
    // set, 20 HP of extra width went to a 6 HP jack panel — its jacks at the left edge
    // with dead space after them — while the viewport beside it stayed fixed.
    {
        FoldBand left  = mk(1, 90.f,   BandEdge::Left,  0, true);
        FoldBand vp    = mk(2, 600.f,  BandEdge::Interior);
        FoldBand right = mk(3, 90.f,   BandEdge::Right, 0, true);
        vp.flexible = true;                       // only the viewport stretches
        const std::vector<FoldBand> b = { left, vp, right };

        const float base = 30.f, mins = 90.f + 600.f + 90.f;
        const std::vector<BandPlacement> tight = placeBands(base + mins, base, b);
        const std::vector<BandPlacement> wide  = placeBands(base + mins + 300.f, base, b);
        CHECK(tight.size() == 3 && wide.size() == 3, "three bands either way");

        auto widthOf = [](const std::vector<BandPlacement>& p, int id) {
            for (const BandPlacement& q : p) if (q.id == id) return q.x1Px - q.x0Px;
            return -1.f;
        };
        CHECK(std::fabs(widthOf(wide, 1) - 90.f) < 0.01f, "the left jack panel keeps its width");
        CHECK(std::fabs(widthOf(wide, 3) - 90.f) < 0.01f, "the right jack panel keeps its width");
        CHECK(std::fabs(widthOf(wide, 2) - 900.f) < 0.01f,
              "the VIEWPORT absorbs all 300px of slack");
        CHECK(placementsConsistent(wide, base, b), "and the stretched run still tiles");
        CHECK(std::fabs(wide.back().x1Px - (base + mins + 300.f)) < 1.f,
              "the run still reaches the panel's right edge");

        // With nothing flexible the fallback still applies — documented, not accidental.
        std::vector<FoldBand> none = { left, mk(2, 600.f, BandEdge::Interior), right };
        const std::vector<BandPlacement> fb = placeBands(base + mins + 300.f, base, none);
        CHECK(widthOf(fb, 3) > 90.f,
              "with NO flexible band the last one absorbs, which is why a viewport must claim it");
    }

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
