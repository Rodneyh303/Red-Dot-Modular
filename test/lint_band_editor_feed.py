#!/usr/bin/env python3
"""A fold band that places a visual editor must FEED it every frame.

WHAT THIS CATCHES, and it is the bug it was written for. Rodney, feel-testing 2026-12-04:
"on both new sands modules the lanes aren't connected to the engine (no playhead) and the
visual editor displays nothing."

Nothing was broken. SandsVisualEditorV4 is a SURFACE: it holds no engine pointer and polls
nothing. Every bar, window, chevron and playhead is PUSHED into it by whoever hosts it. The
Macro and East host bands created an editor, placed it, sized it and wired its gesture
callbacks -- and never fed it. The result compiles, the whole suite passes, and the panel
draws an empty grid with no playhead. Only Rack shows it.

MODEL CHANGE (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE, then step 2, then the step-2 fixup). A Sands
band is no longer a class with its own place()/step(). It is a constexpr FoldBandDescriptor, and
one FoldBand reads it: FoldBand owns step(). CC_PROMPT_SANDS_STEP2_FIXUP §1 then moved the editor
construction OUT of the band and into the shared builder (buildSandsMacroEditor, called by
buildSandsMacroControls) -- there is exactly one construction now (lint_single_editor_construction.py
pins that). So a band no longer does `new SandsVisualEditorV4` itself; it hosts an editor by naming
the editor-building builder in its descriptor's `place` field, and feeds it through `feed`. The
check becomes:

  a band header whose descriptor's place is an EDITOR-BUILDING builder (EDITOR_BUILDERS below) must
    (1) call one of the feed*Editor functions (its feed wrapper does), and
    (2) wire that feed into its descriptor -- `feed` must NOT be nullptr, or the wrapper never
        runs and the editor is placed-but-unfed, the exact 2026-12-04 bug, and
    (3) guard the feed on the EDITOR (or host/module), not on a sibling widget -- a missing tab
        group must not stop the lanes being fed.

This cannot be a C++ test -- the feed reads a live engine and writes a widget, both of which
need Rack. What it can be is a check that the CALL EXISTS and is WIRED, which is the part that
was missing.

Run: python3 test/lint_band_editor_feed.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"
FEED = SRC / "ui" / "SandsEditorFeed.hpp"

# The builders that construct a lane editor (CC_PROMPT_SANDS_STEP2_FIXUP §1). A band naming one of
# these in its descriptor's `place` field hosts a live editor and must feed it. East's builder
# joins this set when the East retype folds its editor into a shared builder.
EDITOR_BUILDERS = ("buildSandsMacroControls",)

fails: list[str] = []


def strip_comments(t: str) -> str:
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def main() -> int:
    if not FEED.exists():
        print(f"FAIL: {FEED.relative_to(REPO)} is missing -- the feeds the bands call live there")
        return 1

    feed_src = strip_comments(FEED.read_text(encoding="utf-8", errors="replace"))
    feeds = set(re.findall(r'\binline\s+void\s+(feed\w*Editor)\s*\(', feed_src))
    if not feeds:
        fails.append(f"{FEED.relative_to(REPO)} declares no feed*Editor function")

    # Every band header that builds an editor, and what it does about feeding it.
    bands = sorted(p for p in SRC.glob("Sands*Band.hpp"))
    if not bands:
        fails.append("no Sands*Band.hpp headers found -- has the naming changed?")

    checked = 0
    for band in bands:
        raw = band.read_text(encoding="utf-8", errors="replace")
        src = strip_comments(raw)
        if not any(b in src for b in EDITOR_BUILDERS):
            continue                      # no editor-building builder on this band, nothing to feed
        checked += 1
        rel = band.relative_to(REPO)

        # (1) it must CALL a feed -- its feed wrapper pushes into the editor.
        called = [f for f in feeds if re.search(r'\b%s\s*\(' % re.escape(f), src)]
        if not called:
            fails.append(
                f"{rel} hosts an editor-building builder but calls none of "
                f"{', '.join(sorted(feeds))}. The editor is a surface -- with nothing pushed "
                "into it each frame it draws an empty grid with no playhead, and this compiles "
                "and the suite passes, so only Rack shows it")
            continue

        # (2) it must WIRE that feed into the descriptor. A `/*feed*/ nullptr` next to an editor
        #     is the placed-but-unfed bug: the wrapper exists but FoldBand never runs it. Checked
        #     on the RAW text, because the designator is a comment strip_comments would remove.
        if re.search(r'/\*\s*feed\s*\*/\s*nullptr', raw):
            fails.append(
                f"{rel} hosts an editor-building builder but its descriptor sets /*feed*/ nullptr. "
                "The feed wrapper then never runs -- FoldBand::step calls the descriptor's feed "
                "field, and a null one feeds nothing. Point it at the wrapper")
            continue

        # (3) guard the feed on the EDITOR, not a sibling. Find the wrapper (the band-local
        #     function that calls a feed) and check its first early return is on the editor,
        #     host or module -- never on the tabs, which is how the first version bailed.
        wrapper = re.search(
            r'\bvoid\s+(feed\w+)\s*\([^{;]*\)\s*\{(.*?)\n\}', src, re.S)
        if wrapper:
            body = wrapper.group(2)
            first_guard = re.search(r'if\s*\(\s*!\s*(\w+)[^)]*\)\s*return\s*;', body)
            if first_guard and first_guard.group(1) not in ("host", "module", "ed", "editor",
                                                             "bandEditor_", "m"):
                fails.append(
                    f"{rel} {wrapper.group(1)}() returns early on !{first_guard.group(1)} before "
                    "the feed. Guard the feed on the EDITOR (or host/module), not a sibling "
                    "widget -- a missing tab group must not stop the lanes being fed")

    if checked == 0:
        fails.append("no band was found hosting an editor-building builder "
                     f"({', '.join(EDITOR_BUILDERS)}) -- the check matched nothing")

    if fails:
        print(f"FAIL: {len(fails)} problem(s) with the bands' editor feed")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: {checked} band(s) host a visual editor, each wires a feed that runs every "
          f"frame ({', '.join(sorted(feeds))})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
