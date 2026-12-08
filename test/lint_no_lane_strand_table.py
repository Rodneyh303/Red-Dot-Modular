#!/usr/bin/env python3
"""
lint_no_lane_strand_table.py — there is no lane->strand mapping, so there is no table.

WHY. LaneMapping.hpp states the law: "editor lane == strand index (identity)". The strand
renumber (RHYTHM 2->3, ACCENT 3->4, VARIATION 4->5, LEGATO 5->6) exists to make it true, and
the "(was N)" comments there are its receipts. Where the law holds, a lookup table is not a
convenience — it is a second copy of a mapping that is already the identity, and the only
thing it can do is disagree.

WHAT IT COST (Rodney, 2026-12-07). MonsoonExpanderManager carried this, indexed by a PL_* lane,
to write Macro's authored LOR into the mono strands:

    static const int STRND[7] = { STRAND_RHYTHM, STRAND_MELODY, STRAND_OCTAVE,
                                  STRAND_ACCENT, STRAND_QMIX,
                                  STRAND_VARIATION, STRAND_LEGATO };   // = {3,0,1,4,2,5,6}

Five of the seven entries were wrong. A window dragged on MELODY landed on REST, OCTAVE's on
MELODY, QMIX's on OCTAVE, REST's on ACCENT, ACCENT's on QMIX. VARIATION and LEGATO were the
permutation's only fixed points, because they had been appended in the NEW order when the
table was widened 5->7 while the first five kept the old one. In Rack that presented as
"only variation reverses on macro", and it survived both a renumber and a widening because
the comment above it described the stale order as though it were deliberate.

WHAT IT FORBIDS. A braced initialiser in src/ holding two or more STRAND_* constants as
VALUES. The enum that defines them is exempt by construction (its entries carry "="), and
strandLaneId's switch is a switch, not a table, so the one legitimate converter is untouched.

If you need a lane's strand, the lane IS the strand. test_lane_strand_identity pins that
from the value side.

Exit 0 clean, 1 with findings.
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

# A braced initialiser whose contents are NOTHING BUT a comma-separated run of two or more
# STRAND_* constants — an array of strands, which is the table shape. Deliberately narrow:
# a switch whose cases mention several strands is a dispatch, not a mapping table, and
# strandLaneId's switch is the one converter this law wants kept. The enum that binds these
# names carries "= N" per entry and so is not a bare run either.
_STRAND = r"(?:[A-Za-z_][\w:]*::)?STRAND_[A-Z]+"
TABLE = re.compile(r"\{\s*" + _STRAND + r"\s*(?:,\s*" + _STRAND + r"\s*)+,?\s*\}", re.S)

BLOCK_COMMENT = re.compile(r"/\*.*?\*/", re.S)
LINE_COMMENT = re.compile(r"//[^\n]*")


def strip_comments(text: str) -> str:
    """Blank out comments, preserving newlines so line numbers survive."""
    def blank(m):
        return re.sub(r"[^\n]", " ", m.group(0))
    return LINE_COMMENT.sub(blank, BLOCK_COMMENT.sub(blank, text))


def main() -> int:
    if not SRC.is_dir():
        print(f"  lint_no_lane_strand_table: no src/ at {SRC}", file=sys.stderr)
        return 1

    findings = []
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".hpp") or not path.is_file():
            continue
        if "deprecated" in path.parts:
            continue
        text = strip_comments(path.read_text(errors="replace"))
        for m in TABLE.finditer(text):
            line = text.count("\n", 0, m.start()) + 1
            snippet = " ".join(m.group(0).split())
            if len(snippet) > 110:
                snippet = snippet[:107] + "..."
            findings.append((path.relative_to(ROOT), line, snippet))

    if findings:
        print("  lane->strand lookup table found. The mapping is the identity "
              "(LaneMapping.hpp): use the lane index directly.")
        for rel, line, snippet in findings:
            print(f"    {rel}:{line}: {snippet}")
        return 1

    print(f"  \033[32mOK\033[0m  no lane->strand table; the identity law stands")
    return 0


if __name__ == "__main__":
    sys.exit(main())
