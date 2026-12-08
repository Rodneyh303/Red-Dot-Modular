#!/usr/bin/env python3
"""lint_global_lor_single_writer — Macro's global LOR has exactly ONE writer.

Macro's global lane LOR is store-backed: it lives in the store's globalLor[] array,
the engine reads it through getGlobalLor, and it persists as editorGlobalLor. The
header comment on the store calls it "the single source".

It had two writers. `StraitsSandsMacroVisualWidget::saveLOR()` pushed all seven lanes'
EDIT values into the store from step(), every frame, unconditionally -- so the
standalone panel continuously asserted its own local copy over the store. With a Macro
fold band also attached that silently rejected every edit made anywhere else: the band's
onLorCommit wrote the store on drop, and the next frame saveLOR overwrote it with the
standalone's pre-edit values, because the per-frame feed only refreshes the DISPLAY
values and never the edit ones. Whichever widget ran step() last won. Rodney saw the
band's window snap back on drop while the standalone never moved, and confirmed the edit
sticks with the standalone removed (2026-12-08).

The fix deleted saveLOR and made the standalone PULL instead. This keeps it deleted: a
widget that writes globalLor outside the one commit path brings the clobber back, and
the symptom is an edit that works alone and is silently rejected when two surfaces are
open -- which is expensive to diagnose and invisible to every rack-free test.

ALLOWED to call setGlobalLor:
  - src/Monsoon.hpp                     the setter's own definition
  - src/ui/SandsMacroVisualBuild.hpp    onLorCommit, the one commit path

Reading (getGlobalLor) is unrestricted -- the pull direction is the safe one.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

# A WRITE PER LANE, IN A LOOP, is the shape that clobbers: it asserts this widget's whole
# local copy over the store every time it runs. The legitimate writer (onLorCommit) writes
# ONE lane, by the index it was handed. So the gate is the loop, not the file -- the commit
# lives in StraitsSandsMacroVisual.cpp on master and in ui/SandsMacroVisualBuild.hpp on the
# fold arc, and keying on filenames would pass vacuously on one of them.
CALL = re.compile(r"\bsetGlobalLor\s*\(")
LANE_LOOP = re.compile(r"\bfor\s*\([^)]*\b(POLY_LANES|MAX_LANES|laneCount)\b")
LOOKBACK = 8   # lines above a write to search for the loop header


def strip_comments(text):
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i)); i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(c if c == "\n" else " " for c in text[i:j])); i = j
        else:
            out.append(text[i]); i += 1
    return "".join(out)


def main():
    bad, writes = [], 0
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".hpp", ".h"):
            continue
        rel = path.relative_to(ROOT).as_posix()
        if rel.startswith("src/deprecated/") or rel == "src/Monsoon.hpp":
            continue   # the setter's own definition
        lines = strip_comments(path.read_text(encoding="utf-8", errors="replace")).splitlines()
        for i, line in enumerate(lines):
            if not CALL.search(line):
                continue
            writes += 1
            window = "\n".join(lines[max(0, i - LOOKBACK):i])
            if LANE_LOOP.search(window):
                bad.append(f"{rel}:{i + 1}: writes globalLor inside a loop over lanes")

    if bad:
        print("lint_global_lor_single_writer: FAIL — a per-lane push loop writes globalLor")
        for b in bad:
            print("  " + b)
        print()
        print("globalLor is store-backed and has ONE writer: the lane-window COMMIT, which")
        print("writes a single lane by the index it was handed. A loop that writes every lane")
        print("asserts this widget's whole local copy over the store, so whichever surface")
        print("runs last wins and edits made on any other surface are silently rejected.")
        print("Read with getGlobalLor instead, or route the edit through onLorCommit.")
        return 1

    if writes == 0:
        print("lint_global_lor_single_writer: FAIL — no setGlobalLor call found at all; the")
        print("setter was renamed or removed and this gate would pass vacuously.")
        return 1

    print(f"lint_global_lor_single_writer: OK — {writes} setGlobalLor call(s), none in a "
          "per-lane loop; the store is the single source")
    return 0


if __name__ == "__main__":
    sys.exit(main())
