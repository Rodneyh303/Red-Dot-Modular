#!/usr/bin/env python3
"""The Macro voice-range strip has ONE body.

Why this gate exists
--------------------
The strip is four pushes that have to travel together: setRangeState (the committed row),
setRangePreview (the PENDING wireframe -- the LOR mod arc), previewViz (the gate it draws
under) and setRangeMask (the painted output mask).

They were written twice. StraitsSandsMacroVisual::step() pushed all four for the panel;
feedMacroEditor pushed only setRangeState for the fold band. So a folded Macro showed the
committed window and nothing else -- no LOR mod arcs, no mask -- while the same panel
standalone was correct. Rodney found it feel-testing on 2026-12-13.

What let it live is the part worth remembering: SandsMacroHostBand.hpp carried the comment
"The feed and the standalone share feedMacroEditor, so the fold and the panel cannot
[drift]". The invariant was asserted in prose and not held in code -- the standalone never
called feedMacroEditor -- and the comment is exactly why nobody checked. A comment cannot be
a gate. This file is the gate.

The rule
--------
Each of the four pushes appears in ui/SandsEditorFeed.hpp (the home) and nowhere else under
src/, except the EAST tier's own strip, which is a different surface with its own row store
and is allowed its own calls in StraitsEastSandsVisual.cpp.

Comments are stripped before scanning, and the member pattern tolerates a namespace
qualifier -- lint_single_editor_construction.py passed for months on COMMENTS because it did
neither (fixed in #519). Do not repeat that here.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

HOME = "ui/SandsEditorFeed.hpp"
# East keeps its own strip: a per-voice row (voiceLorStore_), not the Macro global row.
ALLOW_EAST = "StraitsEastSandsVisual.cpp"

CALLS = {
    "setRangeState":   re.compile(r"->\s*setRangeState\s*\("),
    "setRangePreview": re.compile(r"->\s*setRangePreview\s*\("),
    "previewViz":      re.compile(r"->\s*previewViz\s*="),
    "setRangeMask":    re.compile(r"->\s*setRangeMask\s*\("),
}


def code(line: str) -> str:
    """The line with a trailing // comment removed."""
    i = line.find("//")
    return line if i < 0 else line[:i]


def main() -> int:
    hits = {name: [] for name in CALLS}
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".hpp") or "deprecated" in path.parts:
            continue
        rel = path.relative_to(SRC).as_posix()
        try:
            text = path.read_text(encoding="utf-8")
        except UnicodeDecodeError:
            continue
        # The editor declares them; it is not a caller.
        if rel == "ui/SandsVisualEditorV4.hpp":
            continue
        for i, raw in enumerate(text.splitlines(), 1):
            line = code(raw)
            for name, rx in CALLS.items():
                if rx.search(line):
                    hits[name].append((rel, i))

    fails = []
    for name, found in CALLS.items():
        sites = hits[name]
        home = [s for s in sites if s[0] == HOME]
        east = [s for s in sites if s[0] == ALLOW_EAST]
        other = [s for s in sites if s[0] not in (HOME, ALLOW_EAST)]
        if not home:
            fails.append(
                f"`{name}` is not pushed in {HOME}. The Macro strip's one body lives there; "
                f"a push that is missing from it is a push the FOLD BAND never makes."
            )
        for rel, ln in other:
            fails.append(
                f"{rel}:{ln} pushes `{name}` outside {HOME}. The Macro strip has one body -- "
                f"call redDot::feedMacroRangeStrip instead, so the panel and the fold cannot "
                f"drift. (East's own strip in {ALLOW_EAST} is the one exception.)"
            )
        del east  # allowed, listed for clarity

    if fails:
        print("FAIL macro range strip one home:")
        for f in fails:
            print(f"  - {f}")
        return 1

    where = ", ".join(f"{n}x{len(hits[n])}" for n in sorted(CALLS))
    print(f"macro range strip: OK (all four pushes home in {HOME}; sites {where})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
