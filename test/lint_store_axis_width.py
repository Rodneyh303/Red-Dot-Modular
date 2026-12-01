#!/usr/bin/env python3
"""
lint_store_axis_width.py — the editor store's per-voice arrays must be as wide as the
lane axis they are indexed by.

WHY (CONCEPT_ODR_AUDIT.md CA7, found 2026-12-01): the lane axis went from 6 to 7 lanes
with the sands consolidation (STRAND_LEGATO = 6, NUM_STRANDS = 7, "was 6"). The loops
that read and write these stores were widened to 7 — correctly, and one of them even
documents deleting its old `l < POLY_LANES` arm as dead code. But
Monsoon::editor.laneDir kept the 6-wide declaration AND the `v*6 + lane` stride, and
neither getLaneDir nor setLaneDir bounds-checks. So lane 6 (LEGATO) resolves to
`laneDir[(v+1)*6 + 0]` — the NEXT voice's lane-0 cell — and at v = 15 it is
`laneDir[96]`, one element past a 96-float array.

Its neighbour in the same struct, eastOwns[112], IS 16 x 7. One array in the pair got
the migration and the other did not, which is why nothing caught it: every loop looked
right and the aliased read returned a plausible value.

WHAT THIS CHECKS. For each store accessor of the form

    TYPE getNAME(int v, int lane) const { return editor.ARRAY[v*STRIDE + lane]; }

the stride must equal the lane-axis constant that accessor's callers iterate, and the
array's declared length must be kVoiceSlots * stride. A mismatch means some caller can
index out of its row.

This is a width check, not a convention check. The row CONVENTION of laneDir is a
separate open problem (CA7): its declaration comment says poly-bank (v = 15 -> V1)
while the accessor comment says row 0 = V1, and live writers disagree with each other.
A lint cannot settle which is intended; that is a design decision.

Run:  python3 test/lint_store_axis_width.py     (exit 0 = clean, 1 = a width mismatch)
"""
import os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The lane axis every per-lane store is indexed by. Read from the source so this lint
# cannot drift away from the constant it enforces.
def lane_axis():
    p = os.path.join(REPO, "src", "dsp", "LaneMapping.hpp")
    m = re.search(r"NUM_STRANDS\s*=\s*(\d+)", open(p, encoding="utf-8", errors="replace").read())
    if not m:
        print("lint_store_axis_width: cannot read NUM_STRANDS from src/dsp/LaneMapping.hpp")
        sys.exit(1)
    return int(m.group(1))

def voice_slots():
    p = os.path.join(REPO, "src", "dsp", "VoiceResolver.hpp")
    m = re.search(r"kVoiceSlots\s*=\s*(\d+)", open(p, encoding="utf-8", errors="replace").read())
    return int(m.group(1)) if m else 16

# Accessors to check: (array name, accessor name, the axis its lane argument ranges over).
# "lanes" = NUM_STRANDS. Add an entry when a new per-(voice, lane) editor store appears.
CHECKED = [
    ("laneDir",  "getLaneDir",  "lanes"),
    ("eastOwns", "eastOwns",    "lanes"),   # declared 16 x 7; indexed v*7 + lane
]

def main():
    LANES = lane_axis()
    SLOTS = voice_slots()
    src = open(os.path.join(REPO, "src", "Monsoon.hpp"), encoding="utf-8", errors="replace").read()
    bad = []

    for array, accessor, axis in CHECKED:
        want = LANES if axis == "lanes" else None
        if want is None:
            continue

        decl = re.search(r"\b(?:float|bool|int)\s+" + array + r"\s*\[\s*(\d+)\s*\]", src)
        if not decl:
            bad.append(f"{array}: no declaration found in src/Monsoon.hpp — "
                       f"update this lint if the store moved")
            continue
        length = int(decl.group(1))

        strides = set(int(m) for m in re.findall(
            r"editor\." + array + r"\s*\[\s*v\s*\*\s*(\d+)\s*\+\s*lane\s*\]", src))
        if not strides:
            # Not an obvious (v, lane) accessor — skip rather than guess.
            continue
        if len(strides) > 1:
            bad.append(f"{array}: more than one stride in use {sorted(strides)} — "
                       f"the index math must live in one place")
            continue
        stride = strides.pop()

        if stride != want:
            bad.append(
                f"{array}: stride is v*{stride} but its lane argument ranges over "
                f"{want} lanes (NUM_STRANDS). lane {want - 1} resolves to "
                f"[(v+1)*{stride}], the NEXT voice's lane-0 cell, and at v={SLOTS - 1} "
                f"to [{(SLOTS - 1) * stride + want - 1}] — past the array. "
                f"Widen the store to {SLOTS} x {want} and migrate the persisted copy.")
        if length != SLOTS * stride:
            bad.append(
                f"{array}: declared [{length}] but its own stride implies "
                f"{SLOTS} x {stride} = {SLOTS * stride}")

    if bad:
        print("lint_store_axis_width: FAIL")
        for b in bad:
            print("  - " + b)
        return 1
    print(f"  \033[32m✓\033[0m  lint_store_axis_width: per-(voice, lane) editor stores "
          f"are {SLOTS} x {LANES}")
    return 0

if __name__ == "__main__":
    sys.exit(main())
