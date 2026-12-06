// FoldPlacementCore — Rack-free "where does each enabled band actually go" core.
//
// WHY THIS EXISTS. Every other decision in the fold model sits in a core with an oracle
// test: the width clamp (FoldPanelWidthCore), the width from the band set
// (FoldBandSetCore), the band rects (FoldBandLayoutCore), the Straits viewport
// (FoldViewportCore), the port slices (FoldPortPlanCore). The one piece that was NOT in a
// core was ContainerWidget's loop that composes them — order the specs, tile them, offset
// by the chrome, hand each band its x. That loop is where the bug landed:
//
//   for (int k : layoutOrder(specs)) { s.titleId = specs[k].id; ... }
//
// layoutOrder returns band IDS. Read as indices, one band with id 1 in a one-element
// vector reads specs[1] — one past the end — so the title came back as garbage, the band
// lookup found nothing, and SandsFold rendered with none of its 98 knobs while claiming to
// be the behaviour-identical regression pin. Nothing could catch it: the composition lived
// in a widget, and a widget needs Rack.
//
// So the composition is here now, as a pure function over the same three inputs the widget
// has. The widget becomes a loop over the result.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
#include "FoldBandSetCore.hpp"
#include "FoldBandLayoutCore.hpp"

namespace redDot { namespace fold {

// One band's absolute position in the container's pixel space. `id` is a band ID — the
// value FoldState persists and IFoldBand::bandId returns — and is NEVER an index into
// anything. That distinction is the whole bug, so the field is named for what it is.
struct BandPlacement {
    int   id    = -1;
    float x0Px  = 0.f;   // absolute: the chrome offset is already included
    float x1Px  = 0.f;
};

// Order the enabled bands, tile them across the band AREA, and shift the whole run right
// by the container's chrome.
//
// The band area is [basePx, totalPx). basePx is the container's own chrome — the title,
// the lane labels, whatever sits left of the first band — and a band's stations are
// measured from its own origin, so the offset is applied once, here, rather than being
// re-derived by every caller. Before this, layoutBands tiled from 0 and nothing ever added
// basePx, so the width the chrome reserved was never actually left empty.
//
// Non-finite or negative inputs clamp to 0 rather than propagating NaN into a widget's box.
inline std::vector<BandPlacement> placeBands(float totalPx, float basePx,
                                             const std::vector<FoldBand>& enabled) {
    std::vector<BandPlacement> out;
    if (enabled.empty()) return out;

    const float base  = (std::isfinite(basePx)  && basePx  > 0.f) ? basePx  : 0.f;
    const float total = (std::isfinite(totalPx) && totalPx > 0.f) ? totalPx : 0.f;
    const float areaPx = std::max(0.f, total - base);

    // orderedBands, not layoutOrder: this needs each band's extent, and taking the bands
    // themselves means an id can never be mistaken for a position.
    const std::vector<FoldBand> ord = orderedBands(enabled);

    std::vector<BandSpec> lay;
    lay.reserve(ord.size());
    for (const FoldBand& fb : ord) {
        BandSpec s;
        s.titleId    = fb.id;
        s.minWidthPx = fb.extentPx;
        s.flexible   = fb.flexible;   // a viewport band absorbs slack; a knob band must not   // a viewport band absorbs slack; a knob band must not
        lay.push_back(s);
    }

    const std::vector<BandRect> rects = layoutBands(areaPx, lay);
    out.reserve(rects.size());
    for (const BandRect& r : rects) {
        BandPlacement p;
        p.id   = r.titleId;
        p.x0Px = base + r.x0Px;
        p.x1Px = base + r.x1Px;
        out.push_back(p);
    }
    return out;
}

// The interior divider positions in ABSOLUTE pixels, pixel-snapped. The widget drew these
// from the raw rects, which put them a chrome-width left of the bands they divide.
inline std::vector<int> placementDividerX(const std::vector<BandPlacement>& placements) {
    std::vector<int> xs;
    if (placements.size() < 2) return xs;
    xs.reserve(placements.size() - 1);
    for (std::size_t i = 0; i + 1 < placements.size(); ++i)
        xs.push_back((int)std::lround(placements[i].x1Px));
    return xs;
}

// Every placement names a band that was actually enabled, no id appears twice, the run
// starts at the chrome edge and each band begins where the previous one ended. Stated over
// the placements rather than recomputed from the inputs, so it is a real check on the
// output and not the same arithmetic a second time.
inline bool placementsConsistent(const std::vector<BandPlacement>& placements,
                                 float basePx, const std::vector<FoldBand>& enabled) {
    if (placements.empty()) return enabled.empty();
    const float base = (std::isfinite(basePx) && basePx > 0.f) ? basePx : 0.f;
    if (std::fabs(placements.front().x0Px - base) > 0.01f) return false;

    for (std::size_t i = 0; i < placements.size(); ++i) {
        const BandPlacement& p = placements[i];
        bool known = false;
        for (const FoldBand& b : enabled) if (b.id == p.id) { known = true; break; }
        if (!known) return false;                       // a garbage id — the original bug
        for (std::size_t j = i + 1; j < placements.size(); ++j)
            if (placements[j].id == p.id) return false; // one band placed twice
        if (p.x1Px < p.x0Px) return false;
        if (i + 1 < placements.size()
            && std::fabs(placements[i + 1].x0Px - p.x1Px) > 0.01f) return false;  // a gap or overlap
    }
    return true;
}

}} // namespace redDot::fold
