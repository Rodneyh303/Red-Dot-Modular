#!/usr/bin/env python3
"""Monsoon must not export param slots it never configures.

WHAT THIS CATCHES. Rack's config() sizes params[] AND paramQuantities[] together, and Rack
Pro exports one host automation slot per SLOT, not per quantity. So an id Monsoon reserves
but never configParam's still reaches the DAW -- nameless, unusable, and occupying one of the
host's 1024 automation slots.

Monsoon's ParamIds holds two different things:
  * Monsoon's OWN params, which it configures and which have widgets.
  * SHARED ID SPACE -- ids that live in MonsoonIds so an expander can address them over the
    bus, configured by that expander on ITS OWN module (MonsoonStraitsExpander.hpp).

Sized to NUM_PARAMS, Monsoon exported the shared block too: 90 nameless slots, a blank gap in
the middle of the parameter list. Measured in Bitwig on 2026-12-03 -- about 30 named Monsoon
controls, then 90 entries labelled only "dot.modular", then the dice/scrub/slew tail.

The fix was MONSOON_OWN_PARAMS: Monsoon's own ids first, the marker, then the shared block,
and config(MONSOON_OWN_PARAMS, ...). This lint keeps that true, because the failure is silent
-- the plugin builds, the suite passes, and the damage only shows up in someone's DAW.

Run: python3 test/lint_monsoon_param_export.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
HEADER = REPO / "src" / "Monsoon.hpp"
CONFIGURATOR = REPO / "src" / "dsp" / "managers" / "MonsoonConfigurator.cpp"

fails: list[str] = []


def strip_comments(t: str) -> str:
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def param_ids() -> list[str]:
    """MonsoonIds::ParamIds in declaration order. Split on commas, not lines -- the enum
    puts several ids on one line, and a line-anchored regex silently drops the rest."""
    t = HEADER.read_text(encoding="utf-8", errors="replace")
    i = t.find("enum ParamIds")
    if i < 0:
        raise SystemExit("could not find `enum ParamIds` in src/Monsoon.hpp")
    j = t.find("        NUM_PARAMS", i)
    if j < 0:
        raise SystemExit("could not find NUM_PARAMS terminating MonsoonIds::ParamIds")
    seg = strip_comments(t[i:j])
    seg = seg[seg.index("{") + 1:]
    out = []
    for tok in seg.split(","):
        name = tok.strip().split("=")[0].strip()
        if re.fullmatch(r'[A-Z][A-Z0-9_]*', name):
            out.append(name)
    return out


def configured_by(path: Path) -> set[str]:
    """Bare ids handed to a configParam-family call in `path`."""
    t = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
    out = set()
    for m in re.finditer(r'\bconfig(?:Param|Switch|Button)\s*(?:<[^>()]*>)?\s*\(\s*'
                         r'(?:MonsoonIds::)?([A-Za-z_][A-Za-z0-9_]*)', t):
        out.add(m.group(1))
    return out


def main() -> int:
    ids = param_ids()
    pos = {n: k for k, n in enumerate(ids)}

    if "MONSOON_OWN_PARAMS" not in pos:
        print("FAIL: MonsoonIds::ParamIds has no MONSOON_OWN_PARAMS marker.\n"
              "  Monsoon must size config() to its own params, not to NUM_PARAMS, or every\n"
              "  shared-id slot it reserves is exported to the DAW as a nameless entry.")
        return 1
    own = pos["MONSOON_OWN_PARAMS"]

    # 1. the configurator must size to the marker, not the whole namespace
    cfg_text = CONFIGURATOR.read_text(encoding="utf-8", errors="replace")
    if not re.search(r'->\s*config\s*\(\s*MONSOON_OWN_PARAMS\b', strip_comments(cfg_text)):
        fails.append(
            f"{CONFIGURATOR.relative_to(REPO)} does not call config(MONSOON_OWN_PARAMS, ...). "
            "Sized to NUM_PARAMS, Monsoon exports every shared id as a nameless host "
            "automation slot")

    # 2. everything Monsoon configures must be BELOW the marker, or it is unreachable
    configured = configured_by(CONFIGURATOR)
    for name in sorted(configured):
        if name not in pos:
            continue                      # an id from another enum, or a local constant
        if pos[name] >= own:
            fails.append(
                f"{name} is at index {pos[name]}, at or past MONSOON_OWN_PARAMS ({own}), but "
                "MonsoonConfigurator configures it. config() never sizes params[] that far, "
                "so configParam's assert fires. Move the id above the marker")

    # 3. nothing below the marker may be left unconfigured, or it exports as a blank
    #    (this is the 90-slot regression itself)
    blanks = [n for n in ids[:own] if n not in configured and not re.fullmatch(r'SEMI\d+_PARAM', n)]
    # SEMI1..11 come from a loop over SEMI0_PARAM + i, so only SEMI0 appears literally.
    if "SEMI0_PARAM" not in configured:
        blanks.append("SEMI0_PARAM")
    if blanks:
        fails.append(
            f"{len(blanks)} id(s) below MONSOON_OWN_PARAMS are never configured, so Monsoon "
            f"exports them as nameless DAW slots: {', '.join(blanks[:12])}"
            + (" ..." if len(blanks) > 12 else "")
            + ". Either configure them or move them above the marker with the shared block")

    # 4. the shared block must stay above the marker
    shared = [n for n in ids if n.startswith(("POLY_", "GLOBAL_"))]
    stray = [n for n in shared if pos[n] < own]
    if stray:
        fails.append(
            f"{len(stray)} shared expander id(s) sit below MONSOON_OWN_PARAMS and are "
            f"therefore exported by Monsoon: {', '.join(stray[:8])}"
            + (" ..." if len(stray) > 8 else ""))

    if fails:
        print(f"FAIL: {len(fails)} problem(s) with Monsoon's exported param range")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: Monsoon exports {own} param slot(s) of {len(ids)} declared "
          f"({len(ids) - own - 1} shared expander ids kept above the marker, "
          "so the DAW never sees them)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
