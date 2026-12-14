#pragma once
// FoldVisibilityCore — what a fold SHOWS, as a comparable value, and whether a gesture that
// changed it owes the user an undo entry. Rack-free so it can be gated.
//
// WHY THIS EXISTS (2026-12-14). Hiding a band or a column group was only half-undoable, and in
// one case not undoable at all. Both gestures ran the same two steps:
//
//     setBandEnabled / setColumnGroupVisible   <- changed what is shown, recorded NOTHING
//     resizeWithHistory(minContentHp())        <- pushed FoldWidthAction, which carries only HP
//
// So Ctrl+Z restored the panel width and left the band hidden: a state the user never saw. And
// resizeWithHistory opened with `if (m->panelHp == before) return false;` -- "a no-op choice
// gets no history entry" -- which is true of a pure width change and false here, because a
// visibility change that happens not to move the width is not a no-op. Hiding a band whose
// extent did not move the min-content floor vanished with no undo at all.
//
// The failure is in the PREDICATE, which is why it lives here as a pure function:
// `oldHp != newHp` is the wrong question once a gesture can change two things.
//
// The menu makes it matter. Hiding a band warns "removes N patched cables. Show the section
// again to patch it back." Someone who hides, loses cables and reaches for Ctrl+Z got the width
// back, no band and no cables -- and the undo LOOKED like it worked.
#include <algorithm>
#include <utility>
#include <vector>

namespace redDot {
namespace fold {

// One hidden column group, addressed the way the patch JSON addresses it: the owning band's id
// plus the group's index within that band. A group that is alwaysOn is never recorded -- it
// cannot be hidden, so it cannot differ.
struct HiddenGroup {
    int bandId = -1;
    int group  = -1;
};

inline bool operator==(const HiddenGroup& a, const HiddenGroup& b) {
    return a.bandId == b.bandId && a.group == b.group;
}
inline bool operator!=(const HiddenGroup& a, const HiddenGroup& b) { return !(a == b); }

// Orders hidden groups by (bandId, group) so a snapshot has ONE spelling. Without this, two
// snapshots of the same visible state could compare unequal purely because the bands were
// walked in a different order, and the user would get a spurious undo entry.
inline bool hiddenGroupLess(const HiddenGroup& a, const HiddenGroup& b) {
    return a.bandId != b.bandId ? a.bandId < b.bandId : a.group < b.group;
}

// What a container shows, as a value. enabledBands keeps its ORDER, because the order is the
// layout order and reordering is itself a visible change; hiddenGroups is a SET, so it is
// normalised.
struct FoldVisibility {
    std::vector<int>         enabledBands;
    std::vector<HiddenGroup> hiddenGroups;
};

// Sorts hiddenGroups and drops exact duplicates. Call before storing or comparing.
inline FoldVisibility normalisedVisibility(FoldVisibility v) {
    std::sort(v.hiddenGroups.begin(), v.hiddenGroups.end(), hiddenGroupLess);
    v.hiddenGroups.erase(std::unique(v.hiddenGroups.begin(), v.hiddenGroups.end()),
                         v.hiddenGroups.end());
    return v;
}

inline bool operator==(const FoldVisibility& a, const FoldVisibility& b) {
    return a.enabledBands == b.enabledBands && a.hiddenGroups == b.hiddenGroups;
}
inline bool operator!=(const FoldVisibility& a, const FoldVisibility& b) { return !(a == b); }

// True when the two snapshots describe different visible states. Normalises first, so callers
// may pass raw captures.
inline bool visibilityChanged(const FoldVisibility& before, const FoldVisibility& after) {
    return normalisedVisibility(before) != normalisedVisibility(after);
}

// THE PREDICATE THIS HEADER EXISTS FOR. Does this gesture owe the user a history entry?
//
// The old implicit answer was `oldHp != newHp`, which is right for a drag on the width handle
// and wrong for every gesture that can also change what is shown. A gesture earns an entry when
// it changed EITHER the width or the visible set -- and a gesture that changed neither still
// earns none, so a no-op menu click stays out of the undo stack.
inline bool shouldPushLayoutAction(int oldHp, int newHp,
                                   const FoldVisibility& before, const FoldVisibility& after) {
    return oldHp != newHp || visibilityChanged(before, after);
}

}} // namespace redDot::fold
