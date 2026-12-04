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

So: any band that constructs a SandsVisualEditorV4 must call a feed in its step(). The feeds
live in src/ui/SandsEditorFeed.hpp.

This cannot be a C++ test -- the feed reads a live engine and writes a widget, both of which
need Rack. What it can be is a check that the CALL EXISTS, which is the part that was missing.

Run: python3 test/lint_band_editor_feed.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"
FEED = SRC / "ui" / "SandsEditorFeed.hpp"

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

    # Every band that builds an editor, and what it does about feeding it.
    bands = sorted(p for p in SRC.glob("Sands*Band.hpp"))
    if not bands:
        fails.append("no Sands*Band.hpp headers found -- has the naming changed?")

    checked = 0
    for band in bands:
        raw = band.read_text(encoding="utf-8", errors="replace")
        src = strip_comments(raw)
        if "new SandsVisualEditorV4" not in src:
            continue                      # no editor on this band, nothing to feed
        checked += 1
        rel = band.relative_to(REPO)

        if "void step(" not in src:
            fails.append(
                f"{rel} places a SandsVisualEditorV4 but overrides no step(). The editor is a "
                "surface: with nothing pushed into it each frame it draws an empty grid with "
                "no playhead")
            continue

        called = [f for f in feeds if re.search(r'\b%s\s*\(' % re.escape(f), src)]
        if not called:
            fails.append(
                f"{rel} places a SandsVisualEditorV4 and its step() calls no feed. One of "
                f"{', '.join(sorted(feeds))} must run every frame or the panel is blank -- "
                "this compiles and the suite passes, so only Rack shows it")
            continue

        # The feed has to be reachable on a frame where the band has an editor. A step() that
        # returns early unless the TABS exist would skip the feed on any band without tabs --
        # which is how the first version of this was written.
        m = re.search(r'void\s+step\s*\([^)]*\)[^{]*\{(.*?)\n    \}', src, re.S)
        body = m.group(1) if m else ""
        if body:
            first_guard = re.search(r'if\s*\(\s*!\s*(\w+)[^)]*\)\s*return\s*;', body)
            if first_guard and first_guard.group(1) not in ("host", "module"):
                fails.append(
                    f"{rel} step() returns early on !{first_guard.group(1)} before the feed. "
                    "Guard the feed on the EDITOR, not on a sibling widget -- a missing sibling "
                    "must not stop the lanes being fed")

    if checked == 0:
        fails.append("no band was found placing a SandsVisualEditorV4 -- the check matched nothing")

    if fails:
        print(f"FAIL: {len(fails)} problem(s) with the bands' editor feed")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: {checked} band(s) place a visual editor and each feeds it every frame "
          f"({', '.join(sorted(feeds))})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
