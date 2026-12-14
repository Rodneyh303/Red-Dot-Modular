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

2. THE PRODUCER PIN. The distribution publish must be a producer declared at Rate::Control.
   CC_PROMPT_FOLD_DIST_MOD_NO_READER moved it OFF SandsDistributionExpander (which had no
   process() a fold could call) and onto MonsoonSandsManager as a declared Control producer
   (publishDistProduce_). This pins the publish at Control in its new home, and fails if it is
   ever declared at another tier -- the specific regression (per-sample distribution work) that
   cost a person a Rack session, now guarded at the manager.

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

# The distribution publish's new home (CC_PROMPT_FOLD_DIST_MOD_NO_READER): the manager's
# declared Control producer, not the expander's process().
PUB_CPP = "src/dsp/managers/MonsoonSandsManager.cpp"
# The dist producer's own produce fn -- the thing that marks WHICH declareProducer call is the
# distribution one (the same file also declares the Macro producer). The tier is read off the
# ENCLOSING declareProducer's first argument (see dist_producer_tier_is_control below), so a
# change of tier (Control -> Sample/etc.) is caught even though the Macro producer stays Control.
DIST_PRODUCE_FN = "publishDistProduce_"


def dist_producer_tier_is_control(cpp: str) -> bool:
    """True iff the declareProducer call that contains publishDistProduce_ opens at Rate::Control.

    Comment-stripped text is passed in. The lambda bodies contain `;`, so a single
    `declareProducer(Rate::Control[^;]*publishDistProduce_` regex cannot span the call. Instead
    find publishDistProduce_, walk back to the nearest `declareProducer(`, and read its first
    argument -- so the check targets THIS producer (not the Macro one) and fails if its tier
    moves off Control.
    """
    # Split into declareProducer CALL segments (one declareProducer to the next). The function
    # DEFINITION `void ...::publishDistProduce_(` sits BEFORE the first declareProducer, so it is
    # outside every segment and cannot be mistaken for the call. The segment that mentions
    # publishDistProduce_ is the distribution producer's; read its opening Rate.
    starts = [m.start() for m in re.finditer(r"\bdeclareProducer\b", cpp)]
    if not starts:
        return False
    bounds = starts + [len(cpp)]
    for a, b in zip(bounds, bounds[1:]):
        seg = cpp[a:b]
        if DIST_PRODUCE_FN in seg:
            return re.match(r"declareProducer\s*\(\s*redDot::Rate::Control\b", seg) is not None
    return False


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

    # ── 2. the producer pin ───────────────────────────────────────────────────────────
    if not (root / PUB_CPP).is_file():
        problems.append(f"{PUB_CPP} is missing -- retarget this gate, do not delete it")
    else:
        cpp = "\n".join(strip_comments((root / PUB_CPP).read_text(encoding="utf-8", errors="replace")))
        if not dist_producer_tier_is_control(cpp):
            problems.append("the distribution publish (publishDistProduce_) is not declared at "
                            f"Rate::Control in {PUB_CPP} -- its publish is not at the control "
                            "tier (moved off Rate::Control, or the producer is gone)")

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
