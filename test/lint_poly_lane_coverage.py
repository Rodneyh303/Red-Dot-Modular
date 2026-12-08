#!/usr/bin/env python3
"""
lint_poly_lane_coverage.py — every poly lane gets the per-voice LOR write.

WHY. MonsoonExpanderManager writes each poly voice's lane window through splitWriteLane.
That call sits in a HAND UNROLL, one block per lane, and the unroll has now been short
three separate times:

  QMIX      "LEN/OFF/ROT via combineLOR (same as REST/MEL/OCT/ACC) -- previously MISSING,
             so editing QMIX LOR on poly voices had no effect (the comment claimed a 'main
             POLY_LANES combineLOR loop above' that never existed; each lane was individual)"
  VAR/LEG   spread: "this was a five-lane unroll, so in MACRO_SOLE the poly voices'
             VARIATION and LEGATO spread came from a cell no publisher wrote ... the two
             lanes that keep being forgotten" (Rodney, 2026-12-01)
  VAR/LEG   LOR: splitWriteLane was called for REST, MELODY, OCTAVE, ACCENT and QMIX only,
             so in EAST_PLUS_MACRO a poly voice's VARIATION and LEGATO windows never took
             the ownership-resolved write. East showed its own window on those two lanes
             and Macro showed its own, while the other five agreed under delegation
             (found 2026-12-07 from Rodney's V3 screenshot).

Each time the fix was to add the missing lane. Nothing ever checked the set, so the next
lane went missing the same way. This is that check.

WHAT IT REQUIRES. The union of PL_* lane constants that appear on a splitWriteLane(...) line
or inside a lane-table initialiser (`..._LANES = { ... }`, C array or std::array) must be all
seven. A lane dropped from the unroll, or from the VAR/LEG table, fails here.

It deliberately does NOT require the unroll to become a loop. A loop would be better, but the
five blocks differ in their enclosing guards and their CV preambles, and converting them is a
behaviour-bearing refactor. This gate makes the unroll safe to keep.

Exit 0 clean, 1 with findings.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = ROOT / "src" / "dsp" / "managers" / "MonsoonExpanderManager.cpp"

LANES = {"PL_MELODY", "PL_OCTAVE", "PL_QMIX", "PL_REST",
         "PL_ACCENT", "PL_VARIATION", "PL_LEGATO"}

CALL = re.compile(r"splitWriteLane\s*\(")
TABLE = re.compile(r"\w*_LANES\s*(?:\[[^\]]*\])?\s*=\s*\{([^}]*)\}", re.S)
PL = re.compile(r"PL_[A-Z]+")

BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.S)
LINE_COMMENT = re.compile(r"//[^\n]*")


def strip_comments(text: str) -> str:
    def blank(m):
        return re.sub(r"[^\n]", " ", m.group(0))
    return LINE_COMMENT.sub(blank, BLOCK_COMMENT.sub(blank, text))


def main() -> int:
    if not TARGET.is_file():
        print(f"  lint_poly_lane_coverage: {TARGET.relative_to(ROOT)} not found", file=sys.stderr)
        return 1

    text = strip_comments(TARGET.read_text(errors="replace"))

    covered = set()
    calls = 0
    for line in text.splitlines():
        if CALL.search(line):
            calls += 1
            covered |= {n for n in PL.findall(line) if n in LANES}
    for m in TABLE.finditer(text):
        covered |= {n for n in PL.findall(m.group(1)) if n in LANES}

    if calls == 0:
        print("  lint_poly_lane_coverage: no splitWriteLane call found at all — the per-voice "
              "LOR write has moved or gone. Re-point this gate at it.")
        return 1

    missing = sorted(LANES - covered)
    if missing:
        print(f"  poly lane(s) with no per-voice LOR write: {', '.join(missing)}")
        print(f"    {TARGET.relative_to(ROOT)} calls splitWriteLane {calls} time(s), covering "
              f"{len(covered)} of {len(LANES)} lanes.")
        print("    Every lane takes the same treatment, delegation included "
              "(Rodney, 2026-12-08). Add the missing lane's block or add it to the lane table.")
        return 1

    print(f"  \033[32mOK\033[0m  all {len(LANES)} poly lanes reach splitWriteLane "
          f"({calls} call site(s))")
    return 0


if __name__ == "__main__":
    sys.exit(main())
