#!/usr/bin/env python3
"""FoldBand::place pushes onto placed_ only the editor IT built, never the shared slot's value.

THE BUG THIS PINS (a double-free that shipped on feat/sands-step2-fixup). bandEditor_ and
bandTabs_ are ONE shared pair of slots on the SandsBandHostWidget -- "one band per container
hosts an editor" -- not per band, and FoldContainer::rebuildLayout releases EVERY band and then
places EVERY band. The §1 editor tail read the slots unconditionally:

    if (host->bandEditor_) placed_.push_back(host->bandEditor_);   // the shape that shipped
    if (host->bandTabs_)   placed_.push_back(host->bandTabs_);

Macro places first and the builder sets the slots, so Macro's placed_ gets the editor + tabs.
Distribution places next on the SAME host, builds no editor, and this tail -- finding the slots
still set by Macro -- pushes Macro's editor + tabs into DISTRIBUTION's placed_ as well. On the
next re-layout releasePlaced runs delete on both bands' placed_: the second delete frees an
already-freed widget (removeChild dereferences host->parent on freed memory first). That is the
SIGSEGV on unticking Distribution.

THE FIX, and what this lint requires: snapshot each slot BEFORE d_.place and push only when
place() CHANGED it -- the same before/after diff the kit binds use fourteen lines up. A band that
builds no editor changes neither slot and pushes nothing.

This cannot be a C++ test: FoldBand is a Rack widget (placed_ holds rack::widget::Widget*,
releasePlaced calls removeChild/delete), so the crash path only links in Rack. What it CAN be is
a check on the SHAPE of the tail -- that it compares against a pre-place snapshot and is not an
unconditional read of the shared slots.

MUTATIONS IT CATCHES
  * the exact shipped shape -- `if (host->bandEditor_) placed_.push_back(host->bandEditor_);`
    (a push guarded by truthiness, no `!=` against a snapshot): FAIL.
  * dropping the `edBefore`/`tabsBefore` snapshot read: FAIL (the push has nothing to diff).
  * diffing the editor but leaving the tabs push unconditional (or vice-versa): FAIL.
  * the forbidden "fix" of nulling the slots at the top of place() (which would wipe an earlier
    band's editor and starve the feed): FAIL.

Run: python3 test/lint_band_editor_ownership.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
FOLDBAND = REPO / "src" / "ui" / "FoldBand.hpp"

SLOTS = ("bandEditor_", "bandTabs_")


def place_body(text: str) -> str | None:
    """The body of FoldBand::place, delimited by the next method (draw) after it. A text window
    is enough -- the checks below are over statements, not an AST."""
    start = text.find("void place(rack::app::ModuleWidget* hostMW")
    if start < 0:
        return None
    end = text.find("void draw(", start)
    return text[start:end] if end > start else text[start:]


def main() -> int:
    if not FOLDBAND.exists():
        print(f"FAIL: {FOLDBAND.relative_to(REPO)} is missing -- the band's place() lives there")
        return 1

    text = FOLDBAND.read_text(encoding="utf-8", errors="replace")
    body = place_body(text)
    if body is None:
        print("FAIL: FoldBand::place not found -- has the signature changed? This lint keys on it")
        return 1

    fails: list[str] = []

    for slot in SLOTS:
        # the push statement + its guard (the tail is a one-line `if (cond) placed_.push_back(..)`)
        push = re.search(r"if\s*\(([^)]*)\)\s*placed_\.push_back\(\s*host->%s\s*\)" % re.escape(slot),
                         body)
        if not push:
            fails.append(f"no guarded `placed_.push_back(host->{slot})` in place() -- the tail "
                         f"that hands {slot} to releasePlaced for teardown is gone; a hosted "
                         "editor would then leak or be drawn after its band re-placed")
            continue
        cond = push.group(1)

        # the pre-place snapshot read: `<var> = host->SLOT;` (slot on the RIGHT -- a read, not the
        # nulling assignment which has the slot on the LEFT).
        snap = re.search(r"(\w+)\s*=\s*host->%s\s*;" % re.escape(slot), body)
        if not snap:
            fails.append(f"no pre-place snapshot of host->{slot} (e.g. `edBefore = host->{slot};`) "
                         "-- without it the push cannot tell the editor THIS band built from one "
                         "an earlier band in the same pass already set")
            continue
        snapvar = snap.group(1)

        # the guard must DIFF against that snapshot, not merely test the slot for truthiness.
        if "!=" not in cond or snapvar not in cond:
            fails.append(
                f"the push of host->{slot} is guarded by `{cond.strip()}` -- it must compare the "
                f"slot against its pre-place snapshot ({snapvar}), e.g. "
                f"`host->{slot} && host->{slot} != {snapvar}`. The shape that SHIPPED, "
                f"`if (host->{slot}) placed_.push_back(host->{slot});`, pushes a slot an earlier "
                "band set and releasePlaced then deletes it twice -- the double-free on untick")
            continue

        # the snapshot must come BEFORE the push (a diff against a value read after the fact is no
        # diff at all).
        if snap.start() > push.start():
            fails.append(f"the snapshot of host->{slot} is read after the push -- it must be "
                         "captured before d_.place() so the diff sees what place() changed")

        # the forbidden "fix": nulling the slot inside place() (releasePlaced's null is outside
        # this body). It would wipe an earlier band's editor and the feed would read null.
        if re.search(r"host->%s\s*=\s*nullptr" % re.escape(slot), body):
            fails.append(f"place() sets host->{slot} = nullptr -- do not null the shared slots "
                         "here; Distribution would wipe Macro's editor and the feed would lose "
                         "it. Diff against a snapshot instead")

    if fails:
        print(f"FAIL: {len(fails)} editor-ownership problem(s) in FoldBand::place")
        for f in fails:
            print(f"  - {f}")
        return 1

    print("PASS: FoldBand::place pushes bandEditor_/bandTabs_ onto placed_ only when a pre-place "
          "snapshot diff shows this band built them (no unconditional read of the shared slots)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
