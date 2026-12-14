// test_fold_visibility_undo — a fold gesture that changes what is SHOWN owes an undo entry.
//
// Reproduce-first. The old predicate was implicit in resizeWithHistory:
//
//     if (m->panelHp == before) return false;   // "a no-op choice gets no history entry"
//
// i.e. `oldHp != newHp`. oracleOldPredicate below is that rule, kept so the tests can show
// exactly which cases it got wrong. The two it fails are not corner cases -- they are hiding a
// band and hiding a column group when the width does not happen to move.
//
// Compile: see test/run_all.sh (Rack-free; FoldVisibilityCore.hpp only).
#include <cstdio>
#include <vector>

#include "ui/FoldVisibilityCore.hpp"

using redDot::fold::FoldVisibility;
using redDot::fold::HiddenGroup;
using redDot::fold::normalisedVisibility;
using redDot::fold::shouldPushLayoutAction;
using redDot::fold::visibilityChanged;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        ++checks;                                                             \
        if (!(cond)) { std::printf("  FAIL: %s\n", (msg)); ++failures; }      \
    } while (0)

// The rule as it stood before 2026-12-14: width only.
static bool oracleOldPredicate(int oldHp, int newHp, const FoldVisibility&, const FoldVisibility&) {
    return oldHp != newHp;
}

static FoldVisibility vis(std::vector<int> bands, std::vector<HiddenGroup> hidden = {}) {
    FoldVisibility v;
    v.enabledBands = std::move(bands);
    v.hiddenGroups = std::move(hidden);
    return v;
}

int main() {
    std::printf("test_fold_visibility_undo\n");

    // ── the two cases the old predicate got wrong ────────────────────────────────────────
    {
        // Hiding a band whose extent does not move the min-content floor. The width is
        // unchanged, so the old rule pushed NOTHING and the band vanished with no undo.
        const FoldVisibility before = vis({0, 1, 2});
        const FoldVisibility after  = vis({0, 2});
        CHECK(shouldPushLayoutAction(40, 40, before, after),
              "hiding a band at unchanged width must earn an undo entry");
        CHECK(!oracleOldPredicate(40, 40, before, after),
              "reproduce-first: the old width-only predicate missed it");
    }
    {
        // Same for a column group.
        const FoldVisibility before = vis({0, 1});
        const FoldVisibility after  = vis({0, 1}, {{1, 2}});
        CHECK(shouldPushLayoutAction(52, 52, before, after),
              "hiding a column group at unchanged width must earn an undo entry");
        CHECK(!oracleOldPredicate(52, 52, before, after),
              "reproduce-first: the old width-only predicate missed it too");
    }

    // ── what the old predicate got RIGHT, and must keep getting right ────────────────────
    {
        const FoldVisibility same = vis({0, 1, 2});
        CHECK(shouldPushLayoutAction(40, 52, same, same),
              "a pure width change still earns an entry");
        CHECK(!shouldPushLayoutAction(40, 40, same, same),
              "a gesture that changed NOTHING still earns none");
    }
    {
        // The common case: hiding a band DOES move the floor. Both agree; the point is that the
        // new rule does not double-push or change behaviour here.
        const FoldVisibility before = vis({0, 1, 2});
        const FoldVisibility after  = vis({0, 1});
        CHECK(shouldPushLayoutAction(52, 40, before, after), "width AND visibility: one entry");
        CHECK(oracleOldPredicate(52, 40, before, after), "the old rule agreed on this one");
    }

    // ── snapshots compare by VALUE, with hiddenGroups normalised ─────────────────────────
    {
        // Walk order must not invent a change. Two captures of one state, groups seen in
        // different orders, are the same state.
        const FoldVisibility a = vis({0, 1}, {{1, 2}, {0, 0}});
        const FoldVisibility b = vis({0, 1}, {{0, 0}, {1, 2}});
        CHECK(!visibilityChanged(a, b), "hiddenGroups is a SET: walk order is not a change");
        CHECK(normalisedVisibility(a) == normalisedVisibility(b), "normalising gives one spelling");
    }
    {
        // A duplicate entry is not a change either.
        const FoldVisibility a = vis({0}, {{0, 1}});
        const FoldVisibility b = vis({0}, {{0, 1}, {0, 1}});
        CHECK(!visibilityChanged(a, b), "a duplicated hidden group is the same state");
    }
    {
        // enabledBands keeps its ORDER, because the order is the layout order.
        CHECK(visibilityChanged(vis({0, 1, 2}), vis({0, 2, 1})),
              "reordering bands IS a visible change");
    }
    {
        CHECK(visibilityChanged(vis({0, 1}), vis({0, 1}, {{1, 0}})),
              "hiding a group changes the state");
        CHECK(visibilityChanged(vis({0, 1}, {{1, 0}}), vis({0, 1}, {{1, 1}})),
              "a DIFFERENT group hidden is a different state");
        CHECK(visibilityChanged(vis({0, 1}, {{0, 0}}), vis({0, 1}, {{1, 0}})),
              "same group index on a different band is a different state");
    }

    // ── an empty fold is a legitimate state, not a sentinel ──────────────────────────────
    {
        CHECK(visibilityChanged(vis({0}), vis({})), "hiding the last band is a change");
        CHECK(!visibilityChanged(vis({}), vis({})), "two empty folds are the same state");
    }

    std::printf("%s: %d passed, %d failed\n",
                failures ? "FAILED" : "ok", checks - failures, failures);
    return failures ? 1 : 0;
}
