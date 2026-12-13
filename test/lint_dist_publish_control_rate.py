#!/usr/bin/env python3
"""RateManager owns cadence: no raw divider GATES, and the dist publish is a declared producer.

CC_PROMPT_RATE_MANAGER_SPEC.md states the rule and nothing enforced it:

    ENFORCEMENT: there is NO public "compute now" and NO raw divider. A producer only
    DECLARES (Rate, fn); the manager owns WHEN it runs. "Step work per sample" is
    UN-WRITABLE -- you can't call the heavy fn yourself; you declare it at Step and the
    manager ticks it at Step.

and its migration step 5 is "DELETE the raw dividers + scattered `if (divider.process())`
once all consumers are declarations". A spec nobody can fail is a suggestion, which is how
SandsDistributionExpander ended up publishing PER SAMPLE for months: Rack calls process()
once per sample, the module had no cadence at all, and its own comments said "per block".

WHAT A DIVIDER IS STILL FOR. The spec's Stage 0 wrapper pattern feeds a tier from an
existing edge -- `rateManager.advance(Rate::Control, probOutDiv.process())` -- and that is
CORRECT and must keep working. The violation is using the divider's result as an `if` GATE
around work, because then the module, not the manager, owns when the work runs. So this gate
distinguishes a divider that FEEDS from a divider that GATES, and only forbids the latter.

TWO CHECKS:

1. THE GENERAL LAW (ratchet). No `if (<something>Div*.process())` gate anywhere in src/.
   Two pre-existing sites are allowlisted in lint_rate_manager_allowlist.txt with reasons;
   everything new fails. The allowlist holds the exceptions in one visible place rather than
   scattered through process() bodies, and it distinguishes two kinds: work that belongs at an
   existing tier and has not been converted (debt, should shrink to zero), and work whose
   cadence the Rate enum does not name at all (an open question about the enum, not debt).
   Today both entries are the second kind -- Keppel and Woodlands are MIDI MPE in/out, and
   there is no Midi tier.

2. THE MODULE PIN. SandsDistributionExpander must declare its publish at Rate::Control, feed
   the tier, and hold NO gate of its own -- the specific regression that cost a person a
   Rack session.

WHAT THIS DELIBERATELY DOES NOT CHECK: that a producer is declared at the RIGHT tier. Nothing
textual can know that probability belongs at Control rather than Sample; that lives in the
spec's population table, which is explicitly "populate-from-measurement" and still a TODO.
"""
import pathlib
import re
import sys

ALLOWLIST_FILE = "test/lint_rate_manager_allowlist.txt"

# `if (!fooDiv.process())` / `if (fooDivider.process())` -- the divider as a GATE.
GATE = re.compile(r"if\s*\(\s*!?\s*([A-Za-z_]\w*[Dd]iv\w*)\s*\.process\s*\(\s*\)\s*\)")
# `advance(<tier>, fooDiv.process())` -- the divider as a FEED. Always fine.
FEED = re.compile(r"advance\s*\([^,]+,\s*[A-Za-z_]\w*\s*\.process\s*\(\s*\)\s*\)")

DIST_CPP = "src/SandsDistributionExpander.cpp"
DIST_HPP = "src/SandsDistributionExpander.hpp"


def strip_comments(text: str) -> list[str]:
    """Line-wise, // stripped. Block comments are not used for code in this tree."""
    return [ln.split("//", 1)[0] for ln in text.splitlines()]


def load_allowlist(root: pathlib.Path) -> dict[str, str]:
    p = root / ALLOWLIST_FILE
    out: dict[str, str] = {}
    if not p.is_file():
        return out
    for raw in p.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        # The key is itself `path:dividerName`, so the reason starts at the THIRD field.
        parts = line.split(":", 2)
        if len(parts) < 3:
            continue
        out[f"{parts[0].strip()}:{parts[1].strip()}"] = parts[2].strip()
    return out


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    allow = load_allowlist(root)
    problems: list[str] = []
    gates_found: list[str] = []
    allowed = 0

    # ── 1. the general law ────────────────────────────────────────────────────────────
    for path in sorted(root.joinpath("src").rglob("*")):
        if path.suffix not in (".cpp", ".hpp") or "deprecated" in path.parts:
            continue
        rel = path.relative_to(root).as_posix()
        for i, code in enumerate(strip_comments(path.read_text(encoding="utf-8", errors="replace")), 1):
            if FEED.search(code):
                continue                      # a feed, not a gate
            m = GATE.search(code)
            if not m:
                continue
            key = f"{rel}:{m.group(1)}"       # path:dividerName -- survives line moves
            if key in allow:
                allowed += 1
                continue
            gates_found.append(f"{rel}:{i}: `{code.strip()[:70]}`")

    # ── 2. the module pin ─────────────────────────────────────────────────────────────
    for rel in (DIST_CPP, DIST_HPP):
        if not (root / rel).is_file():
            problems.append(f"{rel} is missing -- retarget this gate, do not delete it")
    if not problems:
        cpp = "\n".join(strip_comments((root / DIST_CPP).read_text(encoding="utf-8", errors="replace")))
        hpp = "\n".join(strip_comments((root / DIST_HPP).read_text(encoding="utf-8", errors="replace")))
        if not re.search(r"declareProducer\s*\(\s*redDot::Rate::Control", hpp + cpp):
            problems.append("SandsDistributionExpander declares no producer at Rate::Control -- "
                            "its publish is not under the manager's cadence")
        if not re.search(r"advance\s*\(\s*redDot::Rate::Control", cpp):
            problems.append("SandsDistributionExpander never feeds the Control tier "
                            "(rateManager.advance(Rate::Control, ...))")
        if not re.search(r"dispatch\s*\(\s*redDot::Rate::Control", cpp):
            problems.append("SandsDistributionExpander never dispatches the Control tier, "
                            "so its declared producer would never run")
        if "RateManager" not in hpp:
            problems.append("SandsDistributionExpander owns no RateManager")

    if gates_found or problems:
        print("lint_dist_publish_control_rate: FAIL")
        for g in gates_found:
            print(f"  raw divider GATE: {g}")
        for p in problems:
            print(f"  - {p}")
        print()
        if gates_found:
            print("  A divider may FEED a tier -- rateManager.advance(Rate::X, div.process()) -- but")
            print("  must not GATE work with an `if`, or the module owns the cadence instead of the")
            print("  manager. Declare the work: rateManager.declareProducer(Rate::X, fingerprint, fn),")
            print("  then advance() + dispatch() that tier and keep process() gate-free.")
            print(f"  A site that genuinely cannot migrate yet goes in {ALLOWLIST_FILE} with a reason.")
        print("  See CC_PROMPT_RATE_MANAGER_SPEC.md (ENFORCEMENT, and migration step 5).")
        return 1

    print(f"lint_dist_publish_control_rate: OK - no raw divider gates "
          f"({allowed} allowlisted), dist publish declared at Rate::Control")
    return 0


if __name__ == "__main__":
    sys.exit(main())
