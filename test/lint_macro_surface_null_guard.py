#!/usr/bin/env python3
"""Every `X->asModule()` in src/ must have a null guard on X.

WHY THIS EXISTS (2026-12-11). Rack died with signal 11 the moment a Straits East
Sands Visual was added beside a fold:

    27: ...StraitsEastSandsVisualWidget::flushSpreadArcs()::{lambda#3}::_M_invoke
    26: redDot::ModArcOverlay::draw(...)

The arc's isActive lambda did this:

    auto* macroVis = mon->expanderManager.cachedMacroSandsVisual;
    bool delegated = macroVis && !eastOwnsLane(lane);      // null-tested HERE
    return macroSpreadModulatesLane(macroVis->asModule(), ...);   // deref anyway

cachedMacroSandsVisual is null whenever no STANDALONE Macro visual is in the chain,
and a fold hosting the Macro tier makes that the ordinary case. CLAUDE.md already
says so: "a null surface is the normal case, not an error".

What makes it fatal rather than merely sloppy: MacroTierSurface::asModule() is PURE
VIRTUAL (src/dsp/MacroTierSurface.hpp). A virtual call on null has to load a vtable
pointer from address 0, so it faults every time -- it is not the kind of UB that
happens to work. And macroSpreadModulatesLane already documents "macro may be null
-> false", so the callee was willing to take the null the caller crashed to produce.

The null test one line above the deref is why review missed it: the guard is present,
it just guards the wrong expression. A reader sees `macroVis &&` and moves on. That is
what this lint is for -- it checks the guard protects the DEREFERENCE, not merely that
a null test appears nearby.

ACCEPTED GUARD FORMS, for the receiver X:
  - a ternary or short-circuit before the call on the same line, or a same-line
    `if (X) { ... X->asModule() ... }`
  - a null test on the header of any BLOCK ENCLOSING the call: `if (X) {`,
    `if (auto* X = ...) {`
  - an early-return guard -- `if (!X) return;` / `continue;` -- within EARLY_OUT
    lines above, at the same brace depth

Guard detection is BRACE-AWARE rather than line-distance based. The first version of
this lint used a 14-line lookback and reported two false positives: a same-line
`if (macroVis) { r.mod = macroVis->asModule(); }`, and a correct
`if (auto* macroVis = ...) {` block whose header sat 16 comment-heavy lines above the
call. Line distance is the wrong model -- what matters is whether the deref sits
INSIDE a block the guard opened.

KNOWN LIMIT, deliberate: this is textual and single-identifier. It cannot see a guard
behind a helper, and it does not understand a non-null TOPOLOGY invariant. A site kept
safe by an invariant is opted out IN THE SOURCE, with

    // LINT-OK(macro-surface): <why this cannot be null>

on the call line or within MARKER_LOOKBACK lines above it. In-source and not a table
here for two reasons: the reason belongs where the next reader is, and a table keyed by
line number drifts -- the one invariant site sits at a different line on master than on
the fold arc, so a keyed entry silently stops matching on one of them.
"""
import pathlib
import re
import sys

EARLY_OUT = 14

_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

def _blank_block_comments(src):
    """Block-comment bodies replaced by spaces, NEWLINES KEPT so line numbers do not move.

    This gate already strips `//` per line, and it reads the RAW lines to find its
    `// LINT-OK(macro-surface):` opt-out, so it must NOT have comments removed wholesale or the
    opt-out disappears with them. What it never handled was a BLOCK comment:
    `/* if (sfc) */ sfc->asModule()` read as a guarded call, so an unguarded asModule() passed
    whenever a guard had been commented out beside it -- the signal-11 crash this gate exists
    for. Proven by mutation 2026-12-14, and the fourth gate in this tree found trusting
    documentation (see #519).
    """
    return _BLOCK_COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), src)

MARKER = "LINT-OK(macro-surface)"
MARKER_LOOKBACK = 8

CALL = re.compile(r"(?:(\w+)\s*->|const_cast<[^>]+>\(\s*(\w+)\s*\)\s*->)\s*asModule\s*\(\s*\)")


def tests_null(recv: str, text: str) -> bool:
    """Does `text` contain a null test on recv (either polarity, or a declaring if)?"""
    r = re.escape(recv)
    pats = [
        rf"if\s*\(\s*!\s*{r}\b",                                     # if (!X)
        rf"if\s*\(\s*{r}\s*\)",                                      # if (X)
        rf"if\s*\(\s*(?:const\s+)?(?:auto|[\w:]+)\s*\*?\s*{r}\s*=",  # if (auto* X = ...)
        rf"\b{r}\s*&&",                                              # X && ...
        rf"\b{r}\s*\?",                                              # X ? ... : ...
    ]
    return any(re.search(p, text) for p in pats)


def guarded_same_line(recv: str, code: str, col: int) -> bool:
    """A guard textually before the deref on its own line."""
    return tests_null(recv, code[:col])


def guarded_by_enclosing_block(recv: str, codes: list[str], idx: int) -> bool:
    """A null test on the header of any block that ENCLOSES the call.

    Walk upward tracking brace depth. Each time the running depth goes above the
    depth at the call site, the line that opened that block encloses the call --
    so test it (and its continuation, for a header split across lines).
    """
    depth = 0
    for j in range(idx - 1, -1, -1):
        line = codes[j]
        # walking upward: a '}' means we are entering a sibling block (deeper),
        # a '{' means we are leaving a block that encloses us (shallower).
        depth += line.count("}") - line.count("{")
        if depth < 0:
            # codes[j] opened a block containing the call. Headers wrap, so join
            # a couple of preceding lines to catch `if (longCondition\n && X)`.
            header = " ".join(codes[max(0, j - 2): j + 1])
            if tests_null(recv, header):
                return True
            depth = 0  # continue outward from this enclosing block
    return False


def guarded_by_early_out(recv: str, codes: list[str], idx: int) -> bool:
    """`if (!X) return;` / `continue;` shortly above, at our own brace depth."""
    depth = 0
    for j in range(idx - 1, max(-1, idx - EARLY_OUT - 1), -1):
        line = codes[j]
        depth += line.count("}") - line.count("{")
        if depth != 0:
            continue  # inside a sibling block, not our straight-line path
        if re.search(rf"if\s*\(\s*!\s*{re.escape(recv)}\b", line) and re.search(
            r"\b(return|continue|break)\b", line
        ):
            return True
    return False


def marked_ok(lines: list[str], idx: int) -> bool:
    """An in-source opt-out on the call line or just above it."""
    lo = max(0, idx - MARKER_LOOKBACK)
    return any(MARKER in lines[j] for j in range(lo, idx + 1))


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    files = sorted(
        p for p in root.joinpath("src").rglob("*")
        if p.suffix in (".cpp", ".hpp") and "deprecated" not in p.parts
    )

    sites = 0
    allowed = 0
    bad: list[tuple[str, int, str, str]] = []

    for path in files:
        rel = path.relative_to(root).as_posix()
        lines = _blank_block_comments(
            path.read_text(encoding="utf-8", errors="replace")).splitlines()
        codes = [ln.split("//", 1)[0] for ln in lines]
        for i, line in enumerate(lines):
            code = codes[i]
            for m in CALL.finditer(code):
                recv = m.group(1) or m.group(2)
                # a definition, not a call through a pointer
                if recv in ("this",) or "override" in code or "virtual" in code:
                    continue
                sites += 1
                lineno = i + 1
                if marked_ok(lines, i):
                    allowed += 1
                    continue
                if guarded_same_line(recv, code, m.start()):
                    continue
                if guarded_by_enclosing_block(recv, codes, i):
                    continue
                if guarded_by_early_out(recv, codes, i):
                    continue
                bad.append((rel, lineno, recv, line.strip()[:100]))

    if bad:
        print("lint_macro_surface_null_guard: FAIL")
        for rel, lineno, recv, text in bad:
            print(f"  {rel}:{lineno}: '{recv}->asModule()' with no null guard on '{recv}'")
            print(f"      {text}")
        print()
        print("  asModule() is PURE VIRTUAL: calling it on null reads a vtable from address 0")
        print("  and segfaults. A null surface is NORMAL (CLAUDE.md) -- a fold can host the")
        print("  Macro tier with no standalone Macro visual present.")
        print("  Pass the null instead of dereferencing to make it:")
        print("      macroSpreadModulatesLane(X ? X->asModule() : nullptr, ...)")
        print(f"  If an invariant makes it safe, say so in source: // {MARKER}: <why>")
        return 1

    print(
        f"lint_macro_surface_null_guard: OK - {sites} asModule() call site(s) guarded "
        f"({allowed} opted out in source with a stated invariant)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
