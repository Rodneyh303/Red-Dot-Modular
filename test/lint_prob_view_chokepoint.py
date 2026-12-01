#!/usr/bin/env python3
"""
lint_prob_view_chokepoint.py — only SandsProbView may compose a probability.

WHY (CONCEPT_ODR_AUDIT.md CA6 and the case found with it, Rodney 2026-12-01). The
probability a Sands strip displays and the probability its OUT jack carries are the same
question: the GENERATED value after spread, warp, LOR, slew, scrub and Change Alley, plus
their modulation. They diverged twice, both times because a consumer picked its own way in:

  - East's ch0 read effectiveProbability under Macro's lens, so it showed neither spread nor
    warp with East alone, while ch1+ showed both.
  - East's ch1..ch15 read polyLaneProbability -> pe.warpRow, the CONSUMPTION mirror, and
    disagreed with the bars beside them on 105 of 112 cells.

SandsProbView fixes that by construction: mint-only, so a call site cannot name a lens, and
one view per module means the bars and the out read the same number. That only holds while
the view is the ONLY way in. This lint is what keeps it the only way in.

WHAT IT FORBIDS. The module layer (src/*.cpp — the widgets and modules) may not call the
composing accessors directly. They stay public because the test suites drive them, and
because SandsProbView itself calls effectiveProbability.

  effectiveProbability     the composition
  laneProbability          the retired per-voice dispatch (CA6's actual mechanism)
  laneProbabilityAtStep    Macro's old out seam
  polyLaneProbability      the consumption-mirror read

Comments are exempt: the history is worth keeping and the audit entries quote these names.

Run:  python3 test/lint_prob_view_chokepoint.py    (exit 0 = clean, 1 = a bypass appeared)
"""
import os, re, sys, glob

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC  = os.path.join(REPO, "src")

FORBIDDEN = [
    ("effectiveProbability",  "the composition itself"),
    ("laneProbability",       "the retired per-voice dispatch — CA6's mechanism"),
    ("laneProbabilityAtStep", "Macro's old out seam"),
    ("polyLaneProbability",   "the consumption-mirror read, not the generated probability"),
]

# Only SandsProbView composes. Everything else in the module layer goes through it.
ALLOWED_FILES = {
    os.path.join(SRC, "dsp", "SandsProbView.hpp"),
}

def strip_comments(text):
    """Remove // and /* */ comments so a quoted name in prose is not a hit."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)

def main():
    # The module layer: the widgets and modules at src/*.cpp, plus their headers.
    targets = sorted(glob.glob(os.path.join(SRC, "*.cpp")) + glob.glob(os.path.join(SRC, "*.hpp")))
    hits = []

    for path in targets:
        if path in ALLOWED_FILES:
            continue
        raw = open(path, encoding="utf-8", errors="replace").read()
        code = strip_comments(raw)
        # Re-align line numbers by counting newlines up to each match in the stripped text
        # is unreliable; report the file and the offending call instead, which is enough to
        # find it, and keep the lint simple.
        for name, why in FORBIDDEN:
            for m in re.finditer(r"\b" + name + r"\s*\(", code):
                snippet = code[max(0, m.start() - 40):m.end() + 20].strip().replace("\n", " ")
                hits.append((os.path.relpath(path, REPO), name, why, snippet))

    if hits:
        print("lint_prob_view_chokepoint: FAIL — a consumer composes its own probability")
        for path, name, why, snippet in hits:
            print(f"  - {path}: {name}() — {why}")
            print(f"      ...{snippet}...")
        print("  Use dotModular::SandsProbView::forEast(eng) or ::forMacro(eng) and read")
        print("  .at(voice, lane, step) or .sampleNow(voiceNumber, lane) through it, so the")
        print("  bars and the OUT jack cannot report different numbers for one cell.")
        return 1

    print("  \033[32m✓\033[0m  lint_prob_view_chokepoint: SandsProbView is the only way "
          "the module layer composes a probability")
    return 0

if __name__ == "__main__":
    sys.exit(main())
