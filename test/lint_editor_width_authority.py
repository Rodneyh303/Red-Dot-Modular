#!/usr/bin/env python3
"""Gate: the Sands editor's width and step pitch have ONE authority each.

WHY. ED_W (the lane editor's width, 111 mm) existed as five separate literals -- three in
C++ (ui/SandsGrid.hpp, StraitsSandsMacroVisual.hpp, StraitsEastSandsVisual.hpp) and two in
the panel generators (gen_east_clean.py, gen_macro_mono.py) -- with nothing checking they
agreed. The step pitch was the expression (ED_W - 2*6)/STEP_COUNT written out at six sites.

That matters now because a 64-step grid needs ED_W roughly doubled to keep a clickable cell
(at 32 steps the pitch is (111-12)/32 = 3.09 mm; holding it at 64 steps needs ED_W = 210).
Change four of the five and the widget grid drifts off the painted recess.

The C++ copies are now aliases of dotModular::SandsGrid, so the compiler keeps them in step.
The generators cannot see the C++ constant, so this gate is what keeps THEM in step -- the
same job audit_anchor_bind.py does for anchor positions, for a width instead.

Checks:
  1. every ED_X/ED_W literal in a panel generator equals SandsGrid's value;
  2. no C++ file but ui/SandsGrid.hpp assigns ED_W/ED_X a bare numeric literal;
  3. the step-pitch expression is not written out by hand again;
  4. SandsGrid still defines both, so a rename cannot make this pass vacuously.

Run: python3 test/lint_editor_width_authority.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
GRID = os.path.join(REPO, "src", "ui", "SandsGrid.hpp")
SRC = os.path.join(REPO, "src")
PANEL = os.path.join(REPO, "panel_src")

NAMES = ("ED_X", "ED_W")
AUTHORITY_REL = os.path.join("src", "ui", "SandsGrid.hpp")

# static constexpr float ED_W = 111.f;
CPP_DEF_RE = {
    n: re.compile(r"\bstatic\s+constexpr\s+float\s+%s\s*=\s*([0-9]+(?:\.[0-9]*)?)f?\s*;" % n)
    for n in NAMES
}
# any C++ assignment of a BARE literal (an alias of SandsGrid::ED_W is not one)
CPP_ANY_RE = {
    n: re.compile(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)f?\s*[;,]" % n) for n in NAMES
}
# ED_W = 111.0   /   ED_W=111.;   (any scope -- gen_macro_mono assigns inside a function)
PY_ANY_RE = {n: re.compile(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)" % n) for n in NAMES}
# The hand-rolled pitch: ED_W minus an inset, divided by the step count. Matching the
# division by STEP_COUNT rather than the literal 6 catches a re-spelling through EDGE_MM
# too -- the first version keyed on `* 6` and would have missed `2.f * EDGE_MM`.
HAND_PITCH_RE = re.compile(r"ED_W\s*-\s*2[^;]{0,80}?STEP_COUNT", re.S)

fails = []


def read_text(p):
    return open(p, encoding="utf-8", errors="replace").read()


def strip_py_comments(s):
    """Blank out Python comments, keeping line numbering and string contents.

    Quote-aware on purpose: the generators are full of colour literals like "#ffffff",
    and a naive cut at the first '#' would delete half of every draw call. The first
    version of this lint did not strip comments at all and reported two failures from
    the stale note `columns match SandsMonoVisual, ED_X=88` -- a comment, not an
    assignment.
    """
    out = []
    for line in s.split("\n"):
        q = None
        cut = len(line)
        for i, ch in enumerate(line):
            if q:
                if ch == q:
                    q = None
            elif ch in "\"'":
                q = ch
            elif ch == "#":
                cut = i
                break
        out.append(line[:cut])
    return "\n".join(out)


def strip_cpp_comments(s):
    """Blank out C++ comments, keeping line numbering."""
    s = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def main():
    if not os.path.exists(GRID):
        print("editor width authority: FAILED -- %s is missing" % AUTHORITY_REL)
        return 1
    grid = strip_cpp_comments(read_text(GRID))

    # 4. the authority must still define both, or everything below compares against nothing.
    authority = {}
    for n in NAMES:
        m = CPP_DEF_RE[n].search(grid)
        if not m:
            fails.append(
                "%s no longer defines `static constexpr float %s = <literal>;` -- this gate "
                "has nothing to compare against" % (AUTHORITY_REL, n)
            )
        else:
            authority[n] = float(m.group(1))
    if len(authority) != len(NAMES):
        print("editor width authority: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1

    # 1. the generators must agree with it.
    gens = 0
    for fn in sorted(os.listdir(PANEL)):
        if not (fn.startswith("gen_") and fn.endswith(".py")):
            continue
        text = strip_py_comments(read_text(os.path.join(PANEL, fn)))
        for n in NAMES:
            for m in PY_ANY_RE[n].finditer(text):
                got = float(m.group(1))
                gens += 1
                if abs(got - authority[n]) > 1e-6:
                    line = text[: m.start()].count("\n") + 1
                    fails.append(
                        "panel_src/%s:%d sets %s = %g, but %s says %g -- the generated "
                        "panel and the widget grid would disagree"
                        % (fn, line, n, got, AUTHORITY_REL, authority[n])
                    )

    # 2. no second C++ copy.
    for root, _dirs, files in os.walk(SRC):
        for fn in sorted(files):
            if not fn.endswith((".hpp", ".cpp")):
                continue
            path = os.path.join(root, fn)
            rel = os.path.relpath(path, REPO)
            if rel == AUTHORITY_REL:
                continue
            text = strip_cpp_comments(read_text(path))
            for n in NAMES:
                for m in CPP_ANY_RE[n].finditer(text):
                    line = text[: m.start()].count("\n") + 1
                    fails.append(
                        "%s:%d assigns %s the literal %s -- alias "
                        "dotModular::SandsGrid::%s instead, so doubling it for a 64-step "
                        "grid stays one edit" % (rel, line, n, m.group(1), n)
                    )

            # 3. no hand-rolled step pitch.
            for m in HAND_PITCH_RE.finditer(text):
                line = text[: m.start()].count("\n") + 1
                fails.append(
                    "%s:%d spells the step pitch by hand -- call "
                    "dotModular::SandsGrid::stepWidthMm(stepCount)" % (rel, line)
                )

    if fails:
        print("editor width authority: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    if gens == 0:
        print(
            "editor width authority: FAILED -- no generator mentions ED_X/ED_W, so the "
            "generator check inspected nothing"
        )
        return 1
    print(
        "editor width authority: OK (ED_X=%g ED_W=%g from %s; %d generator literal(s) agree; "
        "no second C++ copy; no hand-rolled step pitch)"
        % (authority["ED_X"], authority["ED_W"], AUTHORITY_REL, gens)
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
