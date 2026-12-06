#!/usr/bin/env python3
"""The lane editor has ONE construction site, in the shared builder.

CC_PROMPT_SANDS_STEP2_FIXUP §1. `new SandsVisualEditorV4` must appear in exactly ONE file under
src/ outside SandsVisualEditorV4.hpp itself: the shared Macro builder
(src/ui/SandsMacroVisualBuild.hpp). The standalone (StraitsSandsMacroVisual.cpp) and the Macro
fold band (SandsMacroHostBand.hpp) each built their own before this, and the two had already
drifted -- the band's copy dropped the standalone's voice-range addressing comments and never
wired onLorCommit / lockActiveFn. Both compiled, passed 213 test files and 20 gates, and were
found only by reading. A second construction fails the suite now.

This cannot check that the two constructions AGREE (there is only meant to be one). It checks
there is only one, which is the property that makes agreement moot.

Scope note: this does NOT yet cover East's own editor (StraitsEastSandsVisual.cpp builds one).
East is retyped onto the shared builder in a later step; when it is, its construction folds into
the same builder and this lint's count stays at one. Until then East is listed as a KNOWN second
site so the lint passes without pretending East does not exist -- remove it from ALLOW_EAST when
East joins the builder, and the count rule alone will hold the line.

Run: python3 test/lint_single_editor_construction.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"

# The one file allowed to construct the editor (the shared builder).
BUILDER = "ui/SandsMacroVisualBuild.hpp"
# The editor's own header defines the type; a `new` there (e.g. a self-test) is not a panel
# building one, so it is never counted.
SELF = "ui/SandsVisualEditorV4.hpp"
# East's standalone still builds its own until the East retype step folds it into the builder.
# A temporary, NAMED exception, not a silent one.
ALLOW_EAST = "StraitsEastSandsVisual.cpp"

NEW_RE = re.compile(r"\bnew\s+SandsVisualEditorV4\b")


def main() -> int:
    hits: list[tuple[str, int]] = []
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
        for i, line in enumerate(text.splitlines(), 1):
            if NEW_RE.search(line):
                hits.append((rel, i))

    builder_hits = [h for h in hits if h[0] == BUILDER]
    east_hits    = [h for h in hits if h[0] == ALLOW_EAST]
    other_hits   = [h for h in hits if h[0] not in (BUILDER, ALLOW_EAST)]

    fails: list[str] = []
    if len(builder_hits) == 0:
        fails.append(f"no `new SandsVisualEditorV4` in {BUILDER} -- the shared builder must be "
                     "the one place that constructs the editor")
    if other_hits:
        for rel, ln in other_hits:
            fails.append(f"{rel}:{ln} constructs a SandsVisualEditorV4. The ONLY construction "
                         f"site is {BUILDER}; route this through the shared builder (§1)")

    if fails:
        print(f"FAIL: {len(fails)} editor-construction problem(s)")
        for f in fails:
            print(f"  - {f}")
        return 1

    extra = f", plus {ALLOW_EAST} (the named East exception, folds in at the East retype)" \
            if east_hits else ""
    print(f"PASS: SandsVisualEditorV4 is constructed in one place, {BUILDER}{extra}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
