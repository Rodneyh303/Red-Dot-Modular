#!/usr/bin/env python3
"""The lane editor is BUILT and WIRED in ONE place, the shared builder.

CC_PROMPT_SANDS_STEP2_FIXUP §1 and its follow-up. Two invariants, same intent -- the editor's
construction AND its gesture callbacks live only in the shared Macro builder
(src/ui/SandsMacroVisualBuild.hpp), so a host band can never get a drifted or a missing one.

Plus a THIRD, same family (CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §1): the curve-editor
widget (dotModular::WarpCurveEditor) is CONSTRUCTED in one place. It is reused by three features
-- the distribution-warp editor (the Distribution expander + the Distribution fold band) and
phase distortion (the SandsPhaseDist subpanel + the standalone module) -- so unlike the lane
editor its CALLBACKS differ per caller and are not policed; only the `new` is. Every caller
routes through buildWarpCurveEditor (ui/WarpCurveEditorBuild.hpp); the WarpCurvePopup builds its
own inline because it IS the editor's home. So `new WarpCurveEditor` may appear in exactly those
two files and nowhere else -- a fourth copy (the fold band's, had it not gone through the builder)
is the duplication this closes.

  (1) CONSTRUCTION. `new SandsVisualEditorV4` must appear in exactly ONE file under src/ outside
      SandsVisualEditorV4.hpp itself: the builder. The standalone and the Macro fold band each
      built their own before §1, and the two had drifted -- the band's copy never wired
      onLorCommit / lockActiveFn. Both compiled and passed the suite; found only by reading.

  (2) CALLBACK WIRING. An assignment to one of the editor's std::function callbacks
      (onRangeEdit / onRangeCommit / onLorCommit / onRangeRightClick / onLaneRightClick /
      onMaskToggle / onMaskStrokeEnd / laneEditBlockedFn / lockActiveFn) must appear only in the
      builder. §1 moved the CONSTRUCTION but left onRangeRightClick wired in the standalone AFTER
      the builder, so the fold band never got it and a right-click on the band's editor fell
      through to the container menu. A callback is as much a part of "build the editor once" as
      the `new` is -- this is the class of bug §1 was meant to close and did not.

Neither check proves two sites AGREE (there is meant to be one). Each checks there is one, which
is the property that makes agreement moot.

Scope note: this does NOT yet cover East's own editor (StraitsEastSandsVisual.cpp builds AND
wires one). East is retyped onto the shared builder in a later step; until then it is a KNOWN,
NAMED exception (ALLOW_EAST) for both checks -- remove it when East joins the builder, and the
one-place rules hold the line.

Run: python3 test/lint_single_editor_construction.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"

# The one file allowed to construct AND wire the editor (the shared builder).
BUILDER = "ui/SandsMacroVisualBuild.hpp"
# The editor's own header defines the type and DECLARES the callbacks; a `new` or a default-init
# there is not a panel building/wiring one, so it is never counted.
SELF = "ui/SandsVisualEditorV4.hpp"
# East's standalone still builds AND wires its own until the East retype folds it into the
# builder. A temporary, NAMED exception, not a silent one.
ALLOW_EAST = "StraitsEastSandsVisual.cpp"

# Qualifier-tolerant on purpose. `new dotModular::WarpCurveEditor()` is how the shared builder
# actually spells it, and an unqualified-only pattern missed it -- so check (3) was passing on two
# COMMENTS in that file that contain the bare words, while a real qualified construction anywhere
# went unseen. Hence both: the optional `ns::` prefix here, and _code() below.
NEW_RE = re.compile(r"\bnew\s+(?:\w+\s*::\s*)*SandsVisualEditorV4\b")


def _code(line: str) -> str:
    """The line with a trailing // comment removed.

    Checks (1)-(3) scan for construction and callback wiring, which are code events. A comment
    naming `new WarpCurveEditor` is documentation, not a second construction site, and counting
    it let the builder's own check pass without the builder constructing anything. Check (4)
    already stripped comments for exactly this reason; these now do too.
    """
    i = line.find("//")
    return line if i < 0 else line[:i]

# The curve editor (WarpCurveEditor) is constructed in exactly these two files: the shared
# builder every module/subpanel/band routes through, and the popup, which IS the editor's home.
WARP_BUILDER = "ui/WarpCurveEditorBuild.hpp"
WARP_HOME = "ui/WarpCurvePopup.hpp"
WARP_NEW_RE = re.compile(r"\bnew\s+(?:\w+\s*::\s*)*WarpCurveEditor\b")

# ── The SHARED CONTROL GRIDS (added on review, 2026-12-09) ───────────────────────────────
# A band and its standalone subpanel are two fronts over ONE store, so their control grid must
# come from ONE body. Step 4 extracted two: the sends grid and the distribution grid. Nothing
# pinned them. The report cited the wiring golden as proof the sends extraction was
# byte-identical, but that golden records BIND-CALL-SITE FAMILIES with no id-expression -- its
# own header says transposing two params within a family leaves it unchanged -- so it cannot
# tell a shared body from two that merely bind the same accessors. Re-inlining either front
# would leave the whole suite green, which is the drift this extraction closed in the first
# place (the standalone's inline feed block, "the exact feedMacroEditor drift").
#
# The rule: each grid builder is DEFINED once and CALLED from exactly its two fronts.
GRID_BUILDERS = {
    "buildSandsSendsControls": {
        "home": "ui/SandsSendsBuild.hpp",
        "fronts": ("SandsSendsBand.hpp", "SandsMacroSendSubpanel.cpp"),
    },
    "buildSandsDistributionControls": {
        "home": "ui/SandsDistributionBuild.hpp",
        "fronts": ("SandsDistributionBand.hpp", "SandsDistributionExpander.cpp"),
    },
    # Added 2026-12-10. This one is here because its ABSENCE from a front was a live Rack bug,
    # not a hypothetical: the per-kind P1/P2 window refresh lived only in the standalone's
    # step(), so the fold band's P1/P2 kept their construction-time range -- they froze, and the
    # band's curve editor drew the clamped values instead of the authored ones. A shared body
    # only helps if every front actually calls it, which is exactly what this check enforces.
    "refreshDistKindWindows": {
        "home": "ui/SandsDistributionBuild.hpp",
        "fronts": ("SandsDistributionBand.hpp", "SandsDistributionExpander.cpp"),
    },
    # Added 2026-12-12, and here for the same reason as the entry above: its absence from a
    # front was a live Rack bug. The spread mod-arc attach lived only in the standalone
    # widget's ctor, so the fold band placed the trimpots and attached nothing -- "folds has
    # lost mod arcs on LOR display that macro has". The arcs cannot be attached by the
    # builder itself (a radius needs the laid-out knob's box.size), which is exactly why it
    # is a second pass that a front can forget to call.
    "flushSandsMacroSpreadArcs": {
        "home": "ui/SandsMacroVisualBuild.hpp",
        "fronts": ("SandsMacroHostBand.hpp", "StraitsSandsMacroVisual.cpp"),
    },
}

# The editor's gesture callbacks (SandsVisualEditorV4.hpp). An assignment to one -- `ed->onX =`
# or `visualEditor->onX =`, via -> or . -- is editor wiring and belongs in the builder. `==` is
# not an assignment, so it is excluded.
EDITOR_CALLBACKS = (
    "onRangeEdit", "onRangeCommit", "onLorCommit", "onRangeRightClick", "onLaneRightClick",
    "onMaskToggle", "onMaskStrokeEnd", "laneEditBlockedFn", "lockActiveFn",
)
CALLBACK_RE = re.compile(
    r"(?:->|\.)\s*(" + "|".join(EDITOR_CALLBACKS) + r")\s*=(?!=)")


def main() -> int:
    new_hits: list[tuple[str, int]] = []
    cb_hits: list[tuple[str, int, str]] = []
    warp_new_hits: list[tuple[str, int]] = []
    for path in sorted(SRC.rglob("*")):
        if not path.is_file() or path.suffix not in (".hpp", ".cpp"):
            continue
        rel = path.relative_to(SRC).as_posix()
        if rel == SELF:
            continue
        # deprecated/ is dead code -- the plugin build and the TU smoke never compile it
        # (src/*.cpp + src/dsp/*, not src/deprecated). A construction there reaches no module.
        if rel.startswith("deprecated/"):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for i, raw in enumerate(text.splitlines(), 1):
            line = _code(raw)
            if NEW_RE.search(line):
                new_hits.append((rel, i))
            if WARP_NEW_RE.search(line):
                warp_new_hits.append((rel, i))
            for mobj in CALLBACK_RE.finditer(line):
                cb_hits.append((rel, i, mobj.group(1)))

    fails: list[str] = []

    # (1) construction: exactly one builder site, nowhere else (East excepted).
    builder_new = [h for h in new_hits if h[0] == BUILDER]
    east_new    = [h for h in new_hits if h[0] == ALLOW_EAST]
    other_new   = [h for h in new_hits if h[0] not in (BUILDER, ALLOW_EAST)]
    if len(builder_new) == 0:
        fails.append(f"no `new SandsVisualEditorV4` in {BUILDER} -- the shared builder must be "
                     "the one place that constructs the editor")
    for rel, ln in other_new:
        fails.append(f"{rel}:{ln} constructs a SandsVisualEditorV4. The ONLY construction site is "
                     f"{BUILDER}; route this through the shared builder (§1)")

    # (2) wiring: every editor-callback assignment is in the builder, nowhere else (East excepted).
    builder_cb = [h for h in cb_hits if h[0] == BUILDER]
    east_cb     = [h for h in cb_hits if h[0] == ALLOW_EAST]
    other_cb   = [h for h in cb_hits if h[0] not in (BUILDER, ALLOW_EAST)]
    for rel, ln, name in other_cb:
        fails.append(f"{rel}:{ln} wires the editor callback `{name}` outside the builder. Every "
                     f"editor callback is wired in {BUILDER} (buildSandsMacroEditor) so the "
                     "standalone and every host band get the same one -- onRangeRightClick wired "
                     "here after the builder is exactly why the fold band's right-click fell "
                     "through (the §1-class leak)")

    # (3) curve-editor construction: exactly the builder + the popup home, nowhere else.
    warp_builder = [h for h in warp_new_hits if h[0] == WARP_BUILDER]
    warp_home    = [h for h in warp_new_hits if h[0] == WARP_HOME]
    warp_other   = [h for h in warp_new_hits if h[0] not in (WARP_BUILDER, WARP_HOME)]
    if len(warp_builder) == 0:
        fails.append(f"no `new WarpCurveEditor` in {WARP_BUILDER} -- the shared builder "
                     "(buildWarpCurveEditor) must be the one place modules construct the editor")
    for rel, ln in warp_other:
        fails.append(f"{rel}:{ln} constructs a WarpCurveEditor. The only construction sites are "
                     f"{WARP_BUILDER} (the shared builder) and {WARP_HOME} (the editor's home); "
                     "route this through buildWarpCurveEditor (§1)")

    # (4) the shared control grids: defined once, called from exactly their two fronts.
    # Line-scanned with // stripped, matching the checks above -- a comment naming the builder
    # must not read as a third front.
    grid_report = []
    for fn, spec in GRID_BUILDERS.items():
        home, fronts = spec["home"], spec["fronts"]
        name_re = re.compile(r"\b" + fn + r"\b")
        defined = False
        callers: set[str] = set()
        for path in sorted(list(SRC.rglob("*.hpp")) + list(SRC.rglob("*.cpp"))):
            rel = path.relative_to(SRC).as_posix()
            if rel.startswith("deprecated/"):
                continue
            for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
                code = line.split("//", 1)[0]
                if not name_re.search(code):
                    continue
                if rel == home:
                    # the definition: the name followed by a parameter list
                    if re.search(r"\b" + fn + r"\s*\(", code):
                        defined = True
                else:
                    callers.add(rel)
        if not defined:
            fails.append(f"{fn} is not defined in {home} -- the shared grid body must have ONE home")
        for rel in sorted(c for c in callers if Path(c).name not in fronts):
            fails.append(f"{rel} reaches {fn} but is not one of its two fronts "
                         f"({', '.join(fronts)}). A band and its standalone are two fronts over "
                         f"one store; a third means the grid has drifted out of {home}")
        for f in (f for f in fronts if not any(Path(c).name == f for c in callers)):
            fails.append(f"{f} no longer reaches {fn} -- it has stopped using the shared grid "
                         "body, which is the inline drift the extraction closed")
        grid_report.append(f"{fn} has one home ({home}) and {len(callers)} front(s)")

    if fails:
        print(f"FAIL: {len(fails)} editor build/wire problem(s)")
        for f in fails:
            print(f"  - {f}")
        return 1

    new_extra = f", plus {ALLOW_EAST}" if east_new else ""
    cb_extra  = f" (plus {ALLOW_EAST})" if east_cb else ""
    print(f"PASS: SandsVisualEditorV4 is constructed in one place, {BUILDER}{new_extra}; its "
          f"{len(builder_cb)} callback wiring(s) are all in the builder{cb_extra}")
    print(f"PASS: WarpCurveEditor is constructed in one place, {WARP_BUILDER} (plus {WARP_HOME}, "
          f"the editor's home); {len(warp_other)} other construction site(s)")
    for line in grid_report:
        print(f"PASS: {line}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
