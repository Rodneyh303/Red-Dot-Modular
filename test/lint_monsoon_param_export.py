#!/usr/bin/env python3
"""Monsoon and Straits must not export param slots they never configure.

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

STRAITS HAD THE SAME BUG, measured 2026-12-04: StraitsIds::ParamIds opened with
VOICE_COUNT_PARAM = MonsoonIds::NUM_PARAMS and otherwise borrowed Monsoon's ids, so Straits
sized params[] to 140 and configured 81 -- 59 more nameless slots. Same cause exactly: two
modules sharing one id enum, each configuring a different subset, each sizing its array to the
whole thing. Straits has its own contiguous 81-slot space now, and the second half of this
lint keeps it contiguous and fully configured.

It also checks the ONE cross-module contract that renumbering created: Monsoon's engine reads
the poly knobs off the EXPANDER's array by id (MonsoonParameterManager's five getters), so
those reads must use StraitsIds' bases. Pointed at Monsoon's old ids they would still compile
and still be in range -- and would read the wrong knob, silently.

Run: python3 test/lint_monsoon_param_export.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
HEADER = REPO / "src" / "Monsoon.hpp"
CONFIGURATOR = REPO / "src" / "dsp" / "managers" / "MonsoonConfigurator.cpp"
STRAITS_HDR  = REPO / "src" / "MonsoonStraitsExpander.hpp"
PARAM_MGR    = REPO / "src" / "dsp" / "managers" / "MonsoonParameterManager.cpp"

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
                         r'(?:[A-Za-z_][A-Za-z0-9_]*::)?([A-Za-z_][A-Za-z0-9_]*)', t):
        out.add(m.group(1))
    return out


def straits_param_ids() -> list[str]:
    """StraitsIds::ParamIds in declaration order, SLOTS only.

    The _LAST entries are aliases (POLY_REST_PARAM_LAST = POLY_REST_PARAM_1 + 14), not slots:
    they name the end of a family so the contiguity static_assert can be written. Counting
    them would double-count the family's last id."""
    t = STRAITS_HDR.read_text(encoding="utf-8", errors="replace")
    i = t.find("enum ParamIds")
    if i < 0:
        raise SystemExit("could not find `enum ParamIds` in src/MonsoonStraitsExpander.hpp")
    j = t.find("        NUM_PARAMS", i)
    if j < 0:
        raise SystemExit("could not find NUM_PARAMS terminating StraitsIds::ParamIds")
    seg = strip_comments(t[i:j])
    seg = seg[seg.index("{") + 1:]
    out = []
    for tok in seg.split(","):
        name = tok.strip().split("=")[0].strip()
        if re.fullmatch(r'[A-Z][A-Z0-9_]*', name) and not name.endswith("_LAST"):
            out.append(name)
    return out


def check_straits() -> None:
    """Straits' space is contiguous and every slot is configured, so NUM_PARAMS is the count."""
    names = straits_param_ids()
    hdr = strip_comments(STRAITS_HDR.read_text(encoding="utf-8", errors="replace"))

    # Every named slot must be configured. The poly families are configured in a loop over
    # base + i, so only the base appears literally -- which is exactly what is named here.
    configured = configured_by(STRAITS_HDR)
    missing = [n for n in names if n not in configured]
    if missing:
        fails.append(
            f"{len(missing)} Straits param id(s) are declared but never configured, so Straits "
            f"exports them as nameless DAW slots: {', '.join(missing[:12])}"
            + (" ..." if len(missing) > 12 else ""))

    # The declared SLOT count must be 5 mono + 5 families x POLY_VOICES + the voice count.
    m = re.search(r'POLY_VOICES\s*=\s*(\d+)', hdr)
    voices = int(m.group(1)) if m else -1
    if voices < 1:
        fails.append("could not read StraitsIds::POLY_VOICES")
    else:
        mono = [n for n in names if n.startswith("MONO_")]
        poly = [n for n in names if n.startswith("POLY_") and n.endswith("_PARAM_1")]
        expect = len(mono) + len(poly) * voices + 1          # +1 = VOICE_COUNT_PARAM
        if not re.search(r'NUM_PARAMS\s*==\s*%d' % expect, hdr):
            fails.append(
                f"StraitsIds declares {len(mono)} mono mirror(s) and {len(poly)} poly "
                f"family/ies of {voices}, so NUM_PARAMS should be {expect} and the header "
                f"should static_assert it. Every declared slot is exported whether configured "
                f"or not, so the count is the budget")

    # Straits must size config() to its OWN NUM_PARAMS, never to Monsoon's namespace.
    if not re.search(r'config\s*\(\s*StraitsIds::NUM_PARAMS\b', hdr):
        fails.append("the Straits base does not call config(StraitsIds::NUM_PARAMS, ...)")
    if re.search(r'VOICE_COUNT_PARAM\s*=\s*MonsoonIds::', hdr):
        fails.append(
            "StraitsIds::VOICE_COUNT_PARAM is defined from MonsoonIds again. That is what made "
            "Straits size params[] across Monsoon's whole namespace and export 59 nameless "
            "slots; its ids must be its own")

    # THE CROSS-MODULE CONTRACT. Monsoon's engine reads the poly knobs off the expander's
    # array. Pointed at MonsoonIds' old ids these reads stay in range and read the WRONG knob.
    mgr = strip_comments(PARAM_MGR.read_text(encoding="utf-8", errors="replace"))
    for fam in ("REST", "ACCENT", "QMIX", "VARIATION", "LEGATO"):
        want = "StraitsIds::POLY_%s_PARAM_1" % fam
        if want not in mgr:
            stray = re.search(r'paramId\s*=\s*(?:MonsoonIds::)?POLY_%s_PARAM_1' % fam, mgr)
            fails.append(
                f"MonsoonParameterManager reads the poly {fam.lower()} knob "
                + ("off Monsoon's old id" if stray else "but not via " + want)
                + f". It indexes the EXPANDER's params[], so it must use {want} -- the old id "
                  "is still in range and would read a different knob, silently")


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

    check_straits()

    if fails:
        print(f"FAIL: {len(fails)} problem(s) with the exported param range")
        for f in fails:
            print(f"  - {f}")
        return 1

    straits_n = len(straits_param_ids())
    print(f"PASS: Monsoon exports {own} param slot(s) of {len(ids)} declared "
          f"({len(ids) - own - 1} shared expander ids kept above the marker, "
          "so the DAW never sees them); Straits' space is its own and fully configured "
          f"({straits_n} named slots)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
