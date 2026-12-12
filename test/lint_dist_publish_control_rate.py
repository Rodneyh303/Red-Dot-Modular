#!/usr/bin/env python3
"""The distribution mod publish must run at CONTROL rate, never per sample.

WHY THIS EXISTS (2026-12-12). Rack calls Module::process() once per SAMPLE. A module only
gets a coarser cadence by dividing, and SandsDistributionExpander never did -- while every
comment in it said "per block", which is not a thing a Rack module has.

The cost of that: a mod CV moving more than kPubEps (1 mV after the volts/10 scale) marks
its lane dirty, and a dirty lane calls rebuildWarpMirrorLane -- 16 voices x 32 steps = 512
cells, each a full warpMixCell -> resolveWarpCell -> foldDistDeltas -> invCDF chain. Seven
lanes moving is ~3,584 cell evaluations per sample on the audio thread, which starves the
engine and drags the transport with it (an external clock slows too, because the engine is
falling behind real time rather than being retuned).

Nobody needed that freshness, and the repo already said so in three places:
  - CC_PROMPT_CADENCE_C1/C1b/C4: modulation commits on a CADENCE, not per sample.
  - For probability specifically, the engine consumes at STEP rate and the display reads at
    FRAME rate (Rodney, 2026-12-12).
  - Both Sands visuals already run their probability CV OUTPUTS at /32, commented "CONTROL
    rate (~1.5 kHz @48k)". The mod INPUT was the one probability path left at audio rate.

And it was already found once: CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md:49-53 flagged it --
"I saw no divider ... VERIFY what actually runs per sample today ... that is the cost that
matters" -- and left the divider as its open "Q3. Control-rate divider value N". That
question sat open long enough for a person to hit it in Rack. Hence a gate rather than a
comment: a specified-but-unbuilt cadence is exactly what regresses quietly.

WHAT IS CHECKED, deliberately narrow: that this one module's process() is divider-gated and
that the divider is wired to the sample rate. A blanket "no mirror rebuild from process()"
rule would be wrong -- Monsoon::process legitimately rebuilds on EDIT events while running
per sample -- so the rule names the publisher instead of guessing at the shape.
"""
import pathlib
import re
import sys

CPP = "src/SandsDistributionExpander.cpp"
HPP = "src/SandsDistributionExpander.hpp"

# A divider gate: `if (!someDiv.process()) return;` as the publish's first act.
GATE = re.compile(r"if\s*\(\s*!\s*\w*[Dd]iv\w*\.process\s*\(\s*\)\s*\)\s*return\s*;")


def body_of_process(text: str) -> str | None:
    """The text of SandsDistributionExpander::process, to the next top-level definition."""
    m = re.search(r"void\s+SandsDistributionExpander::process\s*\([^)]*\)\s*\{", text)
    if not m:
        return None
    rest = text[m.end():]
    nxt = re.search(r"\n(?:[A-Za-z_][\w:<>,\s*&]*\s+)?\w+::\w+\s*\(", rest)
    return rest[: nxt.start()] if nxt else rest


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    problems: list[str] = []

    cpp_path, hpp_path = root / CPP, root / HPP
    for p in (cpp_path, hpp_path):
        if not p.is_file():
            print(f"lint_dist_publish_control_rate: FAIL - {p.relative_to(root)} is missing")
            print("  If the module was renamed, retarget this gate; do not delete it.")
            return 1

    cpp = cpp_path.read_text(encoding="utf-8", errors="replace")
    hpp = hpp_path.read_text(encoding="utf-8", errors="replace")

    body = body_of_process(cpp)
    if body is None:
        problems.append(
            "could not find SandsDistributionExpander::process -- retarget this gate")
    else:
        code = "\n".join(ln.split("//", 1)[0] for ln in body.splitlines())
        if not GATE.search(code):
            problems.append(
                "process() has no control-rate divider gate "
                "(expected `if (!controlDiv_.process()) return;`)")
        else:
            # The gate must come before the publish, not after it.
            gate_at = GATE.search(code).start()
            pub = re.search(r"publish(MacroSends|OwnMods)\s*\(", code)
            if pub and pub.start() < gate_at:
                problems.append("the divider gate sits AFTER the publish call")

    hcode = "\n".join(ln.split("//", 1)[0] for ln in hpp.splitlines())
    if "ClockDivider" not in hcode:
        problems.append("the header declares no rack::dsp::ClockDivider")
    if not re.search(r"void\s+setControlRate\s*\(", hcode):
        problems.append("the header has no setControlRate(sr) -- the division must follow "
                        "the sample rate, as Keppel and Woodlands do")
    if "onSampleRateChange" not in hcode:
        problems.append("setControlRate is not wired to onSampleRateChange, so the cadence "
                        "would be wrong after a sample-rate change")

    if problems:
        print("lint_dist_publish_control_rate: FAIL")
        for p in problems:
            print(f"  - {p}")
        print()
        print("  Rack calls process() PER SAMPLE. This publish rebuilds the warp mirror, up to")
        print("  16 voices x 32 steps per dirty lane, so undivided it costs thousands of warp-cell")
        print("  evaluations per sample and starves the engine -- the transport slows with it.")
        print("  Its consumers are the engine at STEP rate and the display at FRAME rate.")
        print("  See the note at controlDiv_ in the header, and CC_PROMPT_CADENCE_C1/C1b/C4.")
        return 1

    print("lint_dist_publish_control_rate: OK - the mod publish is control-rate divided "
          "and sample-rate aware")
    return 0


if __name__ == "__main__":
    sys.exit(main())
