#pragma once
// FoldColumnGroupCore — show/hide WITHIN a band, one level below the band set.
//
// A band is to the container what a column group is to the band: a run of panel columns that
// appear and disappear together, and whose absence gives back width. "Being able to hide/show
// just what you need" (Rodney, 2026-12-04) is what the fold is for, and a band is too coarse a
// unit for it: the Macro host carries 28 CV jacks, 28 attenuverters, 7 spread trimpots, 7 warp
// knobs, 7 direction cells and 7 probability outs, and a person reaching for the attenuverters
// does not want the other five columns' worth of width.
//
// RACK-FREE, like every other core here. The widths are panel mm; the caller converts.
//
// ── WHY A GROUP'S WIDTH IS THE DISTANCE TO THE NEXT GROUP ──
// Each group is given the x of its leftmost column, read off the panel generator. Its width is
// then DEFINED as the gap to the next group's left edge (and for the last group, to the band's
// right edge). That definition is not a convenience: it is what makes the all-visible layout
// reproduce the authored panel EXACTLY, because the laid-out x of group g is
//
//     origin + sum of widths before g  ==  leftMm[g]
//
// by construction. Any other definition (centre-to-centre spans, a measured column pitch plus
// a padding guess) leaves a residue per group, and the residue accumulates: the editor and the
// right-hand jacks would sit a few mm off the panel art they belong to, on a panel where the
// whole point of SandsGrid is that things line up across modules.
//
// It also gives hiding an exact meaning: the band narrows by the hidden group's own span plus
// the gap that followed it, and nothing else moves relative to anything else.

#include <cstddef>
#include <vector>

namespace redDot {
namespace fold {

// One run of columns that shows and hides together.
struct ColumnGroup {
    int   id       = -1;      // stable; the hidden set persists these
    float leftMm   = 0.f;     // leftmost column's x in PANEL mm, from the panel generator
    bool  visible  = true;
    bool  alwaysOn = false;   // listed in the menu, never offered (the editor)
};

// Shown means visible OR always-on, the same rule the band menu applies. Stated once so the
// two cannot drift.
inline bool columnGroupShown(const ColumnGroup& g) { return g.visible || g.alwaysOn; }

struct ColumnSlot {
    int   id    = -1;
    float xMm   = 0.f;     // where to place it, in PANEL mm. Only meaningful when shown.
    bool  shown = false;
};

struct ColumnLayout {
    std::vector<ColumnSlot> slots;      // same order as the input groups
    float widthMm = 0.f;                // the band's content width with this visibility
};

// Is the table usable? Groups must be in ascending leftMm and inside the band. An unsorted or
// out-of-range table makes every width arithmetic below meaningless (negative widths, groups
// laid out behind each other), so it is asked ONCE here rather than guarded at each use.
inline bool columnGroupsWellFormed(const std::vector<ColumnGroup>& groups, float bandRightMm) {
    for (std::size_t i = 0; i < groups.size(); ++i) {
        if (groups[i].leftMm >= bandRightMm) return false;
        if (i > 0 && !(groups[i].leftMm > groups[i - 1].leftMm)) return false;
    }
    return true;
}

// A group's own span: to the next group's left edge, or to the band's right edge if last.
inline float columnGroupWidthMm(const std::vector<ColumnGroup>& groups, std::size_t i,
                                float bandRightMm) {
    if (i >= groups.size()) return 0.f;
    return (i + 1 < groups.size()) ? (groups[i + 1].leftMm - groups[i].leftMm)
                                   : (bandRightMm - groups[i].leftMm);
}

// Lay the shown groups out left to right from the first group's authored x.
//
// A MALFORMED TABLE FAILS SAFE TO THE AUTHORED PANEL: every group shown at its own leftMm,
// full width. That is the deliberate choice. The alternative -- laying out anyway on negative
// widths -- puts columns on top of each other and reads as a panel bug, while this reads as
// "show/hide stopped working", which points at the table that is actually wrong.
inline ColumnLayout layoutColumnGroups(const std::vector<ColumnGroup>& groups,
                                       float bandRightMm) {
    ColumnLayout out;
    out.slots.reserve(groups.size());
    if (groups.empty()) return out;

    if (!columnGroupsWellFormed(groups, bandRightMm)) {
        for (const ColumnGroup& g : groups) out.slots.push_back({g.id, g.leftMm, true});
        out.widthMm = bandRightMm - groups.front().leftMm;
        return out;
    }

    const float origin = groups.front().leftMm;
    float x = origin;
    for (std::size_t i = 0; i < groups.size(); ++i) {
        const bool shown = columnGroupShown(groups[i]);
        out.slots.push_back({groups[i].id, x, shown});
        if (shown) x += columnGroupWidthMm(groups, i, bandRightMm);
    }
    out.widthMm = x - origin;
    return out;
}

// Where one group ended up, by id. Returns a not-shown slot for an unknown id, so a caller
// that places by lookup draws nothing rather than drawing at 0.
inline ColumnSlot columnSlotById(const ColumnLayout& layout, int id) {
    for (const ColumnSlot& s : layout.slots) if (s.id == id) return s;
    return ColumnSlot{};
}

// Hiding a group that owns jacks drops whatever is patched into them, exactly as hiding a band
// does. The condition is FoldBandSetCore::removalNeedsGuard and is not restated here: the
// caller counts the group's ports and asks that one function, so the band menu and the column
// menu cannot come to different answers about the same cable.

}} // namespace redDot::fold
