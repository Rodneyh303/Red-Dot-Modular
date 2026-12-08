#!/usr/bin/env python3
"""lint_mod_arc_gate_pairing — every mod arc must gate on ITS OWN modulation flag.

`queueModArc` takes two lambdas: one returning the knob's effective VALUE
(`m.qmixMix`) and one returning the per-lane modulation FLAG that decides whether
the arc draws (`m.cv3Lane[5]`). The two must name the same axis. Pair a value with
someone else's flag and you get both halves of a visible bug: the knob trails a
stray arc whenever the OTHER axis is modulated, and its own modulation draws
nothing.

The comments above `big6LaneModulated` and `cv3LaneModulated` in
MonsoonParameterManager.hpp both record this as the bug they were written to fix.
It came back anyway: when CV3 went 5 -> 6 axes for QMIX (Task 4), the array, the
setter, the bound and the fill loop were all widened, and the ARC at
MonsoonWidget.cpp:536 was left gating `qmixMix` on `cv3Lane[4]` — Q Slew's flag.
One consumer missed in a widening, the same shape as the STRND permutation and the
TAPLANE tables.

This lint is mechanical: extract every (value, flag-index) pair and check it
against the index maps the code itself documents. It also checks the bound in
MonsoonParameterManager.hpp still matches each map's size, so widening one axis
without the other fails here rather than silently passing.

Mutation-verified: setting any pair to a neighbour's index makes it fail.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WIDGET = ROOT / "src" / "MonsoonWidget.cpp"
PARAMS = ROOT / "src" / "dsp" / "managers" / "MonsoonParameterManager.hpp"

# The authority for each map is the doc comment on its setter/tester in
# MonsoonParameterManager.hpp. Kept here as data; the bound check below catches
# the case where an axis is added there and not reflected here.
CV3 = {            # setCv3Offset: "0=R Slew, 1=M Slew, 2=R Mix, 3=M Mix, 4=Q Slew, 5=Q Mix"
    "rhythmSlew": 0,
    "melodySlew": 1,
    "rhythmMix": 2,
    "melodyMix": 3,
    "qmixSlew": 4,
    "qmixMix": 5,
}
BIG6 = {           # big6LaneModulated: "0=note,1=variation,2=legato,3=rest,4=accent,5=qmix"
    "noteValue": 0,
    "variation": 1,
    "legato": 2,
    "rest": 3,
    "accent": 4,
    "qmixLevel": 5,
}
MAPS = {"cv3Lane": CV3, "big6Lane": BIG6}

# return m.<value>;} ... return m.<store>[<idx>]   (the two lambdas of one queueModArc)
PAIR = re.compile(
    r"return\s+[mv]\.([A-Za-z0-9_]+)\s*;\s*\}"      # the value lambda
    r".*?"                                           # the arg between them
    r"return\s+[mv]\.(cv3Lane|big6Lane)\[(\d+)\]"    # the gate lambda
)


def main():
    text = WIDGET.read_text(encoding="utf-8", errors="replace")
    bad, checked = [], 0

    for lineno, line in enumerate(text.splitlines(), 1):
        for m in PAIR.finditer(line):
            value, store, idx = m.group(1), m.group(2), int(m.group(3))
            table = MAPS[store]
            if value not in table:
                bad.append(
                    f"MonsoonWidget.cpp:{lineno}: '{value}' gates on {store}[{idx}] "
                    f"but '{value}' is not an axis of {store} — add it to this lint's "
                    f"map, or the arc is reading the wrong store"
                )
                continue
            checked += 1
            want = table[value]
            if idx != want:
                owner = next(k for k, v in table.items() if v == idx)
                bad.append(
                    f"MonsoonWidget.cpp:{lineno}: the '{value}' arc gates on "
                    f"{store}[{idx}], which is '{owner}'. It must gate on "
                    f"{store}[{want}]. As written, '{value}' draws a stray arc when "
                    f"'{owner}' is modulated, and its own modulation draws nothing."
                )

    # Widening guard: the tester's bound must match the map size, so adding an axis
    # on one side without the other is caught here.
    ptext = PARAMS.read_text(encoding="utf-8", errors="replace")
    for fn, store in (("cv3LaneModulated", "cv3Lane"), ("big6LaneModulated", "big6Lane")):
        m = re.search(rf"bool\s+{fn}\(int lane\).*?lane\s*>\s*(\d+)", ptext, re.S)
        if not m:
            bad.append(f"MonsoonParameterManager.hpp: could not read {fn}'s lane bound")
            continue
        top, want_top = int(m.group(1)), len(MAPS[store]) - 1
        if top != want_top:
            bad.append(
                f"MonsoonParameterManager.hpp: {fn} accepts lanes 0..{top} but "
                f"{store} has {len(MAPS[store])} axes (0..{want_top}). An axis was "
                f"added or removed on one side only — update both, and this lint's map."
            )

    if bad:
        print("lint_mod_arc_gate_pairing: FAIL")
        for b in bad:
            print("  " + b)
        return 1

    print(
        f"lint_mod_arc_gate_pairing: OK — {checked} arc(s) gate on their own axis; "
        "cv3Lane and big6Lane bounds match their maps"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
