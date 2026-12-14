#!/usr/bin/env python3
"""The distribution mod planes are PUBLISHED from exactly ONE place.

CC_PROMPT_FOLD_DIST_MOD_NO_READER. The distribution mod jacks write two WarpBank planes --
distGlobalDelta (the cross-voice / Macro-sent component) and distOwnDelta (the per-voice /
East-local rows). Before this task the publish lived in SandsDistributionExpander::process(),
which read the expander's OWN inputs[]; a fold has no such module and no process(), so a
fold-hosted distribution published nothing. The fix moved the publish into ONE declared
Control producer on MonsoonSandsManager, reading each surface's jacks through
DistributionTierSurface.

THE TRAP this gate guards (the prompt names it): the obvious "fix" is to give a second module
(the fold) its own process() that publishes too. Then two places write the planes and they
drift -- the exact pattern this family closed three times already (the Macro editor, the
distribution editor feed, the spread mod-arcs). So the invariant is: exactly ONE place writes
distGlobalDelta / distOwnDelta.

TWO CHECKS, both qualifier-tolerant and comment-stripped (the #519 lesson: an unqualified-only
regex missed `m->setDistGlobalDelta`, and scanning raw lines let a COMMENT satisfy a "must
write" test -- so match `(->|.)setDist...(` and strip `//` first):

  (1) THE PUBLISH. setDistGlobalDelta / setDistOwnDelta are CALLED from exactly ONE file, the
      publisher (src/dsp/managers/MonsoonSandsManager.cpp). A call anywhere else is a second
      publisher. (The setter DEFINITIONS in Monsoon.hpp are `void setDist...(` with no `->`/`.`
      before the name, so they are not counted -- only call sites are.)

  (2) THE RAW PLANE. distGlobalDelta / distOwnDelta are ASSIGNED (`name[..] =`) only in
      Monsoon.hpp, where the setters and clearers live. A raw assignment to the plane anywhere
      else bypasses the setters and is a second publisher by another name. Reads
      (`... = distOwnDelta[..]`, used by the per-voice publish to zero stale rows) are NOT
      assignments and are not flagged.

Mutation proof (run it both ways): re-add a `m->setDistGlobalDelta(...)` in
SandsDistributionExpander.cpp, or any second file, and check (1) fails; write
`editor.warp.distGlobalDelta[l][p] = x;` outside Monsoon.hpp and check (2) fails.

Run: python3 test/lint_single_distribution_publisher.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"

# The ONE file allowed to CALL the setters (the publisher).
PUBLISHER = "dsp/managers/MonsoonSandsManager.cpp"
# The store's own accessors (setters + clearers) are DEFINED here; the only place allowed to
# assign the raw planes.
STORE = "Monsoon.hpp"

# A setter CALL: `->setDistGlobalDelta(` / `.setDistOwnDelta(`, any qualifier before the object.
# The `->`/`.` prefix excludes the `void setDist...(` definitions in Monsoon.hpp.
SETTER_CALL_RE = re.compile(r"(?:->|\.)\s*(setDistGlobalDelta|setDistOwnDelta)\s*\(")
# A raw plane ASSIGNMENT THROUGH AN INSTANCE: `...warp.distGlobalDelta[..] =` / `->distOwnDelta[..] =`
# (not `==`). The leading `->`/`.` is what makes this an element write on a live bank rather than
# the FIELD DECLARATION in WarpF.hpp (`float distGlobalDelta[...] = {};`, which has a type, not a
# member access, before the name). Reads (`x = ...distOwnDelta[..]`) are not matched.
RAW_WRITE_RE = re.compile(r"(?:->|\.)\s*(distGlobalDelta|distOwnDelta)\b\s*(?:\[[^\]]*\]\s*)+=(?!=)")


def _code(line: str) -> str:
    """The line with a trailing // comment removed (publishing is a code event, not a mention)."""
    i = line.find("//")
    return line if i < 0 else line[:i]


def main() -> int:
    setter_calls: list[tuple[str, int, str]] = []
    raw_writes: list[tuple[str, int, str]] = []
    for path in sorted(SRC.rglob("*")):
        if not path.is_file() or path.suffix not in (".hpp", ".cpp"):
            continue
        rel = path.relative_to(SRC).as_posix()
        if rel.startswith("deprecated/"):
            continue
        for i, raw in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            line = _code(raw)
            for m in SETTER_CALL_RE.finditer(line):
                setter_calls.append((rel, i, m.group(1)))
            if rel != STORE:
                for m in RAW_WRITE_RE.finditer(line):
                    raw_writes.append((rel, i, m.group(1)))

    fails: list[str] = []

    # (1) the publish: every setter call is in the publisher, and at least one is.
    in_pub = [c for c in setter_calls if c[0] == PUBLISHER]
    other = [c for c in setter_calls if c[0] != PUBLISHER]
    if not in_pub:
        fails.append(f"no setDistGlobalDelta/setDistOwnDelta call in {PUBLISHER} -- the one "
                     "distribution publisher must write the planes there")
    for rel, ln, name in other:
        fails.append(f"{rel}:{ln} calls `{name}` -- a SECOND distribution publisher. The only "
                     f"publisher is {PUBLISHER} (the manager's Control producer); route the mod "
                     "jacks through DistributionTierSurface, do not publish here (the TRAP)")

    # (2) the raw plane: assigned only in Monsoon.hpp.
    for rel, ln, name in raw_writes:
        fails.append(f"{rel}:{ln} assigns the raw plane `{name}` outside {STORE}. The planes are "
                     f"written through setDist*/clearDist* (defined in {STORE}) from the one "
                     "publisher; a raw assignment elsewhere is a second publisher")

    if fails:
        print(f"FAIL: {len(fails)} distribution-publisher problem(s)")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: distGlobalDelta/distOwnDelta are published from one place, {PUBLISHER} "
          f"({len(in_pub)} setter call site(s)); no raw plane assignment outside {STORE}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
