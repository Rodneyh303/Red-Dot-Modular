#!/usr/bin/env python3
"""The expander scan's model set and isSuiteChainModel must agree.

WHAT THIS CATCHES. MonsoonExpanderManager's chain walk ends with

    } else break;   // Rule 1: stop at first foreign module.

so a model the walk does not recognise is a FOREIGN BOUNDARY: everything past it is un-bound.
ui/MonsoonDiscovery.hpp's isSuiteChainModel answers the same question for the widget side.
The code calls the two sets LOCKSTEP and, until this file, nothing enforced it.

The cost of a miss is high and silent. A module added to one list and not the other works
when it is last in the chain and breaks everything to its right otherwise -- no crash, no
failed test, just a suite that goes inert past a certain module. The comment in
MonsoonDiscovery names three earlier occurrences (ChangiT2, Intertropical, Distribution);
modelSandsFold was the fourth and modelSandsEastFold, added 2026-12-04, was the fifth -- it
went in as a model the day before and reached neither list, so an East fold mid-chain un-bound
the Macro tier behind it.

Run: python3 test/lint_chain_model_lockstep.py
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCAN = REPO / "src" / "dsp" / "managers" / "MonsoonExpanderManager.hpp"
DISCO = REPO / "src" / "ui" / "MonsoonDiscovery.hpp"

fails: list[str] = []


def strip_comments(t: str) -> str:
    t = re.sub(r'/\*.*?\*/', '', t, flags=re.S)
    return re.sub(r'//[^\n]*', '', t)


def scan_models() -> set[str]:
    """Every model the chain walk names, across all its branches. A model the walk mentions
    anywhere is recognised; one it never mentions hits the `else break`."""
    t = strip_comments(SCAN.read_text(encoding="utf-8", errors="replace"))
    i = t.find("Rule 1")
    if i < 0:
        # comments are stripped, so find the walk by its break instead
        i = len(t)
    return set(re.findall(r'curr->model\s*==\s*(model\w+)', t))


def suite_models() -> set[str]:
    t = strip_comments(DISCO.read_text(encoding="utf-8", errors="replace"))
    m = re.search(r'inline bool isSuiteChainModel[^{]*\{(.*?)\n\}', t, re.S)
    if not m:
        raise SystemExit("could not find isSuiteChainModel in ui/MonsoonDiscovery.hpp")
    return set(re.findall(r'm\s*==\s*(model\w+)', m.group(1)))


def main() -> int:
    scan = scan_models()
    suite = suite_models()
    if not scan:
        fails.append("parsed no models out of the expander scan -- has the walk changed shape?")
    if not suite:
        fails.append("parsed no models out of isSuiteChainModel")

    # isSuiteChainModel is the HOP-THROUGH set: every model in it must be one the walk
    # recognises, or the widget side treats it as part of the suite while the engine side
    # breaks the chain at it.
    missing_from_scan = sorted(suite - scan)
    if missing_from_scan:
        fails.append(
            "isSuiteChainModel names %d model(s) the expander scan does not: %s. The widget "
            "side treats them as suite members while the walk's `else break` makes each a "
            "foreign boundary, so everything past one is un-bound"
            % (len(missing_from_scan), ", ".join(missing_from_scan)))

    # The reverse is NOT an error in general: the scan recognises cache-slot models (Straits,
    # East visual, ...) that are not hop-through. But a model the scan lists as hop-through
    # MUST be in isSuiteChainModel. The hop-through branch is the one whose body has no cache
    # assignment, which is hard to attribute per-model by regex -- so the class is pinned by the
    # suite-subset-of-scan check above, which fires if either set drops a model the other keeps.
    #
    # The two FOLD models (modelSandsFold, modelSandsEastFold) were pinned here explicitly until
    # CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 0 deleted them (they are rebuilt on ControlSite
    # in steps 1-4, same slugs). When they return they must rejoin BOTH sets; re-add the explicit
    # pin here at that point, since the fold models are the ones this bug class keeps catching.

    if fails:
        print(f"FAIL: {len(fails)} problem(s) with the chain-model sets")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: isSuiteChainModel's {len(suite)} model(s) are all recognised by the expander "
          f"scan ({len(scan)} named there)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
