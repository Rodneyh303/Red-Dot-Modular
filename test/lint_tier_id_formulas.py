#!/usr/bin/env python3
"""Gate: the Sands tier id formulas have ONE home, src/SandsTierIds.hpp.

WHY. StraitsMacroVisualIds and StraitsEastVisualIds each spelled out `base + lane*4 + col`
for their CV/atten/send jacks, and SandsMacroIds / SandsEastIds each spelled out the band-
union mapper. Rodney's note (CC_PROMPT_SHARED_TIER_IDS): "SandsFold maps its jacks as
kMacroHostInBase + macroCvId(...). East's band will need kEastHostInBase + East's cvId(...) --
the same START + lane*4 + col, written separately in each header. Share the formulas before
East's band or surface lands, or the container ends up mapping two tiers through two sets of
arithmetic." The formulas now live once in SandsTierIds.hpp; this gate is what stops a second
copy coming back -- most likely by East's forthcoming host band re-inlining cvId, which is the
exact shape that existed before this task.

Two shapes are policed, both comment-stripped and both exempt only in the shared header:

  1. the lane/column id formula  <IDENT>_START + <w>*4 + ...   (laneColId)
  2. the band-union mapper       ... ? -1 : <w> + <w>          (bandLocalToGlobal)

SCOPE, stated so it is not mistaken for a hole: the plain per-lane `BASE + lane` (laneId) is
NOT policed. `base + index` is the universal port-addressing idiom -- every module writes it,
configInput(TRIG_START + k, ...) and so on -- so a global ban is impossible and a scoped one
would fire on legitimate ids that are not tier formulas (ownerLightId, PROB_OUT_START + l, the
enum bases). The two shapes above are distinctive to the tier formulas and do not collide with
anything else in src/. The `*4` column stride is the duplication Rodney named; that is the one
that must not fork.

Run: python3 test/lint_tier_id_formulas.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
SRC = os.path.join(REPO, "src")
SHARED_REL = os.path.join("src", "SandsTierIds.hpp")

# <IDENT> + <word> * 4 + ...  -- the lane/column jack formula. The trailing '+' keeps
# enum bases like `CV_START + POLY_LANES * 4,` (no `+ col`) out, and `\w+` (no '::') keeps the
# namespaced `CV_START + dotModular::SandsGrid::POLY_LANES * 4` out too.
#
# THE BASE IS ANY IDENTIFIER, not just <IDENT>_START. The first version required the base to
# end in _START, which matched today's call sites (CV_START, ATTEN_START, SEND_DISP_START) but
# NOT the one the prompt exists to prevent: Rodney's named risk is "SandsFold maps its jacks as
# kMacroHostInBase + macroCvId(...). East's band will need kEastHostInBase + East's cvId(...)",
# and neither of those ends in _START (kEastHostInBase is real, SandsEastIds.hpp:47). A probe
# file spelling `kEastHostInBase + lane*4 + col` passed the gate clean -- the exact shape it was
# written to catch. Dropping the suffix costs nothing: the base-agnostic pattern has ZERO other
# hits across src/ (238 files), so the restriction bought no noise reduction, only the hole.
LANECOL_RE = re.compile(r"\b[A-Za-z_][A-Za-z0-9_]*\s*\+\s*\w+\s*\*\s*4\s*\+")
# ... ? -1 : <word> + <word>  -- the band mapper's guarded return. `? -1 : +1` / `? -1 : deg`
# and the other sentinel ternaries in src/ do not have an addition on the right.
MAPPER_RE = re.compile(r"\?\s*-1\s*:\s*\w+\s*\+\s*\w+")
# the shared header must still define both, or a rename makes this gate pass vacuously.
DEFINES = ("laneColId", "bandLocalToGlobal")

fails = []


def read_text(p):
    return open(p, encoding="utf-8", errors="replace").read()


def strip_cpp_comments(s):
    """Blank out C++ comments, keeping line numbering (// examples of the formula abound)."""
    s = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def line_of(text, pos):
    return text[:pos].count("\n") + 1


def main():
    shared = os.path.join(REPO, SHARED_REL)
    if not os.path.exists(shared):
        print("tier id formulas: FAILED -- %s is missing" % SHARED_REL)
        return 1
    shared_text = read_text(shared)
    for name in DEFINES:
        if name not in shared_text:
            fails.append(
                "%s no longer defines `%s` -- this gate has nothing to anchor on"
                % (SHARED_REL, name)
            )

    scanned = 0
    for root, _dirs, files in os.walk(SRC):
        for fn in sorted(files):
            if not fn.endswith((".hpp", ".cpp")):
                continue
            path = os.path.join(root, fn)
            rel = os.path.relpath(path, REPO)
            if rel == SHARED_REL:
                continue
            text = strip_cpp_comments(read_text(path))
            scanned += 1
            for m in LANECOL_RE.finditer(text):
                fails.append(
                    "%s:%d spells the lane/column id formula (base + lane*4 + col) by hand -- "
                    "call redDot::sandsTierIds::laneColId(base, lane, col) instead"
                    % (rel, line_of(text, m.start()))
                )
            for m in MAPPER_RE.finditer(text):
                fails.append(
                    "%s:%d re-inlines the band-union mapper (? -1 : base + localId) -- call "
                    "redDot::sandsTierIds::bandLocalToGlobal(base, count, localId) instead"
                    % (rel, line_of(text, m.start()))
                )

    if fails:
        print("tier id formulas: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    print(
        "tier id formulas: OK (one copy in %s; %d src file(s) scanned, no second copy of the "
        "lane*4+col formula or the band mapper)" % (SHARED_REL, scanned)
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
