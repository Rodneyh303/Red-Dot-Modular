#!/usr/bin/env python3
"""Arming gates are detected in ONE place, and that place is before the advance.

A gate that ARMS something -- a direction cycle, a delegation flip, a dice action, the reverse
flip -- does not land where it is detected. The value goes into a LatchedControl and commits at a
musical boundary (laneFlipQuant, Phrase by default). So the thing that has to be consistent is
WHERE the edge is seen relative to mc.executeMode, not how often it is looked for.

THE BUG THIS EXISTS FOR (2026-12-15). Four families detected four different ways:

  G4 reverse      sample rate, Monsoon::process, BEFORE mc.executeMode  -> lands on that wrap
  Raffles dice    control rate, Monsoon::process, AFTER it              -> waits a whole phrase
  Macro dir-mod   sample rate, the expander's own process, immediate    -> ordering undefined
  East dir-mod    sample rate, counted, applied from the widget's step  -> frame-rate apply

A gate arriving on the sample a phrase wrapped got a different answer depending only on which jack
it was patched to. Matching the RATES would not have fixed it: a scan sitting after the advance
misses that wrap however often it runs.

This gate is the part the unit tests cannot reach. dsp/ArmingGateScan.hpp's detection is pure and
pinned by test_arming_gate_scan; the LatchedControl commit is pinned by the phrase-latch tests.
What neither can see is the ORDERING inside Monsoon::process, because that needs Rack ports. So it
is pinned structurally here:

  1. scanArmingGates() is called, and the call comes BEFORE the first mc.executeMode.
  2. tickClocks() comes before the scan, or the scan reads the PREVIOUS sample's Control tick.
  3. The per-family Schmitt triggers are gone, so nothing detects an arming gate on its own.
  4. The scan reads the rate from kArmingScanRate -- one line to flip Control <-> Sample.

Comments are stripped before matching: this file's prose names every symbol it searches for.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
MONSOON_CPP = ROOT / "src" / "Monsoon.cpp"
MONSOON_HPP = ROOT / "src" / "Monsoon.hpp"

# Per-family detectors that must NOT come back, per file. Each was its own edge detector at its
# own rate: G4 per sample, Raffles at control rate after the advance, Macro per sample in the
# expander's process, East at /8 on its own Sample tier.
RETIRED = {
    "src/Monsoon.cpp":                 ("gate4Trig", "rafflesGateTrig"),
    "src/Monsoon.hpp":                 ("gate4Trig", "rafflesGateTrig"),
    "src/StraitsSandsMacroVisual.hpp": ("dirModPrev", "vlorDirModPrev"),
    "src/StraitsEastSandsVisual.hpp":  ("gateModDiv", "GATE_MOD_DIV", "dirModEdges", "delegModEdges"),
}

# Every MacroTierSurface implementor must OVERRIDE the dir-mod accessors. They are non-pure so a
# header merge cannot break an implementor on an in-flight branch, which means the default
# returns nullptr and a missing override fails OPEN -- a placement whose jacks silently do
# nothing, which is the exact bug this whole change is fixing. This check does the compiler's
# job on purpose.
SURFACE_ACCESSORS = ("macroDirModPort", "macroVoiceLorDirModPort")

_LINE_COMMENT_RE = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)


def _code(src):
    """`src` with comments blanked, newlines kept so line numbers stay true."""
    src = _BLOCK_COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), src)
    return _LINE_COMMENT_RE.sub(lambda m: " " * len(m.group(0)), src)


def _first(pattern, text):
    m = re.search(pattern, text)
    return (text[:m.start()].count("\n") + 1) if m else None


def main():
    bad = []
    if not MONSOON_CPP.exists() or not MONSOON_HPP.exists():
        print("lint_arming_gate_one_scan: FAIL")
        print("  src/Monsoon.cpp or src/Monsoon.hpp is missing")
        return 1

    cpp = _code(MONSOON_CPP.read_text(encoding="utf-8", errors="replace"))
    hpp = _code(MONSOON_HPP.read_text(encoding="utf-8", errors="replace"))

    scan_call = _first(r"^\s+scanArmingGates\s*\(\s*\)\s*;", cpp)
    if scan_call is None:
        scan_call = _first(r"\bscanArmingGates\s*\(\s*\)\s*;", cpp)
    advance = _first(r"\bmc\.executeMode\s*\(", cpp)
    ticks = _first(r"\brateManager\.tickClocks\s*\(\s*\)\s*;", cpp)

    # 1. the scan exists and runs before the advance
    if scan_call is None:
        bad.append(("scanArmingGates() is never called in Monsoon::process",
                    "it is the one place arming gates are detected"))
    elif advance is None:
        bad.append(("mc.executeMode( not found in Monsoon.cpp",
                    "this gate anchors the ordering on it; find the new advance site"))
    elif scan_call > advance:
        bad.append(("scanArmingGates() at line %d comes AFTER mc.executeMode at line %d"
                    % (scan_call, advance),
                    "a scan after the advance misses the wrap it should have armed -- that is "
                    "exactly what Raffles did, and no rate fixes it"))

    # 2. the clocks are ticked before the scan, or the Control tick is a sample stale
    if scan_call is not None:
        if ticks is None:
            bad.append(("rateManager.tickClocks() not found",
                        "the scan gates on ticked(kArmingScanRate); without the tick it never runs"))
        elif ticks > scan_call:
            bad.append(("tickClocks() at line %d comes AFTER the scan at line %d"
                        % (ticks, scan_call),
                        "the scan would read the PREVIOUS sample's Control tick"))

    # 3. no family detects on its own any more
    for rel, names in RETIRED.items():
        f = ROOT / rel
        if not f.exists():
            continue
        txt = _code(f.read_text(encoding="utf-8", errors="replace"))
        for name in names:
            if re.search(r"\b%s\b" % re.escape(name), txt):
                bad.append(("%s is back in %s" % (name, rel),
                            "per-family edge detection is what made the four answers differ; "
                            "the scan feeds ArmingJack counters instead"))

    # 3b. every surface implementor overrides the dir-mod accessors
    impls = []
    for f in sorted((ROOT / "src").rglob("*")):
        if f.suffix not in (".hpp", ".cpp") or not f.is_file():
            continue
        if "deprecated" in f.parts:
            continue
        txt = _code(f.read_text(encoding="utf-8", errors="replace"))
        # An actual base-class list, not a cast or a member declaration: the struct keyword,
        # a name, then a base list containing MacroTierSurface before the opening brace.
        if re.search(r"\b(?:struct|class)\s+\w+\s*:[^{;]*\bMacroTierSurface\b[^{;]*\{", txt):
            impls.append((f.relative_to(ROOT).as_posix(), txt))
    for rel, txt in impls:
        for acc in SURFACE_ACCESSORS:
            if not re.search(r"\b%s\s*\([^)]*\)\s*override" % re.escape(acc), txt):
                bad.append(("%s hosts MacroTierSurface but never overrides %s" % (rel, acc),
                            "the default returns nullptr, so its dir-mod jacks would silently "
                            "do nothing -- the bug this change exists to fix"))
    if not impls:
        bad.append(("no MacroTierSurface implementor found",
                    "the scan reaches the Macro tier's jacks through the surface; with no "
                    "implementor it scans nothing"))

    # 4. the rate stays one line to change
    if "kArmingScanRate" not in hpp:
        bad.append(("kArmingScanRate is gone from Monsoon.hpp",
                    "the scan rate is deliberately ONE constant: Control is on trial and "
                    "Rate::Sample must stay a one-line revert"))
    elif not re.search(r"ticked\s*\(\s*kArmingScanRate\s*\)", cpp):
        bad.append(("the scan does not gate on kArmingScanRate",
                    "a hard-coded rate in the scan body makes the constant a lie"))

    if bad:
        print("lint_arming_gate_one_scan: FAIL")
        for what, why in bad:
            print("  %s" % what)
            print("      -> %s" % why)
        return 1

    print("lint_arming_gate_one_scan: OK - scan at line %s, before mc.executeMode at %s, "
          "clocks ticked at %s" % (scan_call, advance, ticks))
    return 0


if __name__ == "__main__":
    sys.exit(main())
