#!/usr/bin/env python3
"""Exactly two modules derive redDot::MacroTierSurface, and the expander scan claims the Macro
tier by dynamic_cast on the chain module.

CC_PROMPT_SANDS_STEP2_FIXUP step 3, GATE (b) — the arc's no-impact rule, made standing.

cachedMacroSandsVisual is set by `dynamic_cast<redDot::MacroTierSurface*>(curr)` on each module
the expander scan reaches (MonsoonExpanderManager.hpp, the standalone branch and the hop-through
claim block). That cast flips null -> non-null for a module ONLY if its C++ type DERIVES the
surface. So "no other module's hasMacro may flip" is exactly "the set of MacroTierSurface
derivers is unchanged except for the one we added".

This pins that set. It must be EXACTLY:

  - StraitsSandsMacroVisual  (the standalone Macro panel — the original, only, deriver)
  - SandsFold                (the fold container, which presents the surface for its Macro host
                              band since the step-2 fixup)

A NEW deriver fails the gate (some module would start claiming the Macro tier — the no-impact
rule broken, a tie-break question raised that MonsoonExpanderManager answers only by
first-match-wins). A MISSING one fails too (the fold or the standalone stopped presenting it, so
publishGlobalProduce_ would return on its first line again). Add to EXPECTED here only alongside
the engine change that makes the new module answer the surface deliberately.

Run: python3 test/lint_macro_tier_surface_derivers.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SRC = REPO / "src"

# The complete set of module types allowed to derive redDot::MacroTierSurface.
EXPECTED = {"StraitsSandsMacroVisual", "SandsFold"}

# A struct/class whose base-clause (everything between `:` and the opening `{`) names
# MacroTierSurface. The base-clause may span lines (SandsFold's does), so match across newlines
# up to the first brace or semicolon.
DERIVER_RE = re.compile(
    r"\b(?:struct|class)\s+(\w+)\s*:\s*([^{;]*?)\{", re.DOTALL)


def main() -> int:
    found: dict[str, str] = {}   # type name -> "rel:line"
    for path in sorted(SRC.rglob("*")):
        if not path.is_file() or path.suffix not in (".hpp", ".cpp"):
            continue
        rel = path.relative_to(SRC).as_posix()
        if rel.startswith("deprecated/"):
            continue
        text = path.read_text(encoding="utf-8", errors="replace")
        for m in DERIVER_RE.finditer(text):
            name, bases = m.group(1), m.group(2)
            if "MacroTierSurface" not in bases:
                continue
            line = text.count("\n", 0, m.start()) + 1
            found[name] = f"{rel}:{line}"

    found_set = set(found)
    fails: list[str] = []

    for name in sorted(found_set - EXPECTED):
        fails.append(f"{found[name]}: `{name}` derives redDot::MacroTierSurface but is not in the "
                     "allowlist. A new deriver means another module would claim the Macro tier in "
                     "the expander scan (the no-impact rule). If that is intended, add it to "
                     "EXPECTED alongside the engine change that makes it answer the surface")
    for name in sorted(EXPECTED - found_set):
        fails.append(f"expected `{name}` to derive redDot::MacroTierSurface, but no definition "
                     "does. If it stopped presenting the surface, cachedMacroSandsVisual goes null "
                     "for it again and publishGlobalProduce_ returns on its first line")

    if fails:
        print(f"FAIL: {len(fails)} MacroTierSurface-deriver problem(s)")
        for f in fails:
            print(f"  - {f}")
        return 1

    locs = ", ".join(f"{n} ({found[n]})" for n in sorted(found_set))
    print(f"PASS: exactly {len(found_set)} module(s) derive redDot::MacroTierSurface: {locs}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
