#!/usr/bin/env python3
"""Every effect a standalone Sands panel has each frame must also reach the fold band.

WHY THIS EXISTS. SandsFold is not a container that holds the standalone panels -- there is no
contained module to hold. It is a REFACTOR: the panel code is being pulled out into shared
builders and feeds (SandsMacroVisualBuild.hpp, SandsEditorFeed.hpp, SandsLaneGridBuild.hpp) that
two placements call -- the standalone widget and the fold band. While that extraction is
incomplete, every element still sitting inline in a standalone's step() / process() / draw()
simply DOES NOTHING in the fold.

That failure mode is the problem. An incomplete extraction fails OPEN: the fold does not break,
it quietly omits one feature, and the omission only shows up in a Rack feel-test, one feature at
a time, looking like an unrelated bug each time. Between 2026-12-05 and 2026-12-14 that produced
the Macro editor extraction's standalone half, a range strip with two bodies, 31 slow jacks,
half-undoable visibility, dead distribution jacks, a voice selection stuck on the mono slot, and
-- still open -- theming, the voice tab's active count, the LOR edit values and the whole module
side. Each cost a feel-test to find.

This gate makes it fail CLOSED. Every effectful statement in a scanned body must be one of:

  1. A call into shared code -- a redDot:: feed/flush/build entry point the fold band also calls.
     Add new ones to SHARED_ENTRY below when you extract something.
  2. Marked `// STANDALONE-ONLY(<why>)`, on the line or the line above, because the effect
     genuinely cannot apply to a band (it drives guest MODULES, or it is dev tooling).
  3. Listed in the BASELINE below: a known, not-yet-extracted divergence.

New work hits case 1 or 2. Case 3 only shrinks. The same shape as lint_array_guard's allowlist:
the baseline is the remaining extraction, enumerated, and burning it down to empty is what
"the refactor is finished" means. When it is empty this gate and most of the seven fold/standalone
agreement gates have nothing left to guard and should be deleted, which is the point --
they are scaffolding for a transition, not permanent infrastructure.

Comments are stripped before matching: this file's own prose names the patterns it scans for.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# ── the bodies that must stay in parity, and the fold band that mirrors each ──
# East is listed but not yet scanned: its fold band does not exist (Rodney: "later east for its
# version"). Adding it is a one-line change here once that band lands.
SCAN = [
    ("src/StraitsSandsMacroVisual.cpp", "StraitsSandsMacroVisualWidget::step", "feedSandsMacroBand"),
    ("src/StraitsSandsMacroVisual.cpp", "StraitsSandsMacroVisual::process", "MonsoonSandsManager producer"),
    ("src/SandsMacroSendSubpanel.cpp", "SandsMacroSendSubpanelWidget::step", "feedSandsSendsBand"),
    ("src/SandsMacroSendSubpanel.cpp", "SandsMacroSendSubpanelWidget::draw", "kSandsSendsDescriptor draw"),
    ("src/SandsDistributionExpander.cpp", "SandsDistributionExpanderWidget::step", "feedSandsDistributionBand"),
    ("src/SandsDistributionExpander.cpp", "SandsDistributionExpanderWidget::draw", "kSandsDistributionDescriptor draw"),
]

# Shared entry points: calling one of these means the fold band gets the same effect, because the
# band's feed/place calls it too. Grow this list as the extraction proceeds.
SHARED_ENTRY = (
    "feedMacroEditor", "feedMacroRangeStrip", "feedEastEditor", "feedDistributionEditor",
    "flushSandsMacroSpreadArcs", "refreshDistKindWindows", "buildSandsLaneGrid",
    "buildSandsDistributionControls", "buildSandsSendsControls", "buildWarpCurveEditor",
    "setMacroViewVoice", "distCurF", "distCurStages", "distCurW", "distOwnRow", "distSendRow",
)

MARKER = "STANDALONE-ONLY"

# Effectful shapes: a call through a receiver, or a write to one. A bare read is not an effect.
_CALL_RE = re.compile(r"\b([A-Za-z_][\w:]*)\s*(?:->|\.)\s*([A-Za-z_]\w*)\s*\(")
_WRITE_RE = re.compile(r"\b[A-Za-z_][\w:]*\s*(?:->|\.)\s*[A-Za-z_]\w*\s*(?:\[[^\]]*\])?\s*=(?!=)")
_FREEFN_RE = re.compile(r"\bredDot::([A-Za-z_]\w*)\s*\(")

# Receiver methods that only READ. A call to one of these changes nothing, so it needs no parity.
READ_ONLY = {
    "getSelectedTab", "isConnected", "getVoltage", "getPolyVoltage", "getChannels", "size",
    "empty", "begin", "end", "c_str", "count", "find", "at", "data", "load", "get", "getValue",
    "getParam", "getInput", "getOutput", "laneDragLive", "activeVoiceCount", "slot", "mono",
    "getGlobalLor", "getMacroSend", "getDistSend", "getMacroTap", "getGlobalDir",
    "getVoiceLorMacroDir", "getGlobalWarpF", "getWarpF", "sendVoice", "displayedVoice",
    "effectiveProbability", "warpDelegated", "owner", "str", "length", "compare", "contains",
}

_LINE_COMMENT_RE = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)


def _blank_comments(src):
    """Comment bodies blanked, newlines kept so line numbers stay true."""
    src = _BLOCK_COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), src)
    return _LINE_COMMENT_RE.sub(lambda m: " " * len(m.group(0)), src)


def _body(path, text, fn):
    """The line range of `fn`'s body, as (start, end) 1-indexed inclusive, or None."""
    short = fn.split("::")[-1]
    if "::" in fn and not fn.startswith("Straits") and not fn.startswith("Sands"):
        pats = [r"\b%s\s*\(" % re.escape(short)]
    else:
        owner = fn.split("::")[0]
        pats = [r"\b%s::%s\s*\(" % (re.escape(owner), re.escape(short)),
                r"\b%s\s*\(\s*(?:const\s+DrawArgs|)\s*[^)]*\)\s*(?:override\s*)?\{" % re.escape(short),
                r"\b%s\s*\(\s*\)\s*override\s*\{" % re.escape(short)]
    lines = text.split("\n")
    for pat in pats:
        rx = re.compile(pat)
        for i, ln in enumerate(lines):
            if not rx.search(ln):
                continue
            depth = 0
            started = False
            for j in range(i, len(lines)):
                depth += lines[j].count("{") - lines[j].count("}")
                if "{" in lines[j]:
                    started = True
                if started and depth <= 0:
                    return (i + 1, j + 1)
    return None


# Known, not-yet-extracted divergences: "<file>:<fn-short>:<effect>". Shrinks only.
# Regenerate with:  python3 test/lint_fold_parity.py --emit-baseline
BASELINE = set()
_BL = ROOT / "test" / "goldens" / "fold_parity_baseline.txt"
if _BL.exists():
    for ln in _BL.read_text(encoding="utf-8").split("\n"):
        ln = ln.strip()
        if ln and not ln.startswith("#"):
            BASELINE.add(ln)


def findings(ignore_baseline=False):
    base = set() if ignore_baseline else BASELINE
    out = []
    for rel, fn, _mirror in SCAN:
        p = ROOT / rel
        if not p.exists():
            out.append((rel, 0, fn, "MISSING FILE", "the scan list names a file that is gone"))
            continue
        raw = p.read_text(encoding="utf-8", errors="replace")
        text = _blank_comments(raw)
        span = _body(p, text, fn)
        if not span:
            out.append((rel, 0, fn, "BODY NOT FOUND",
                        "the scan list names a function this gate can no longer locate"))
            continue
        lo, hi = span
        raw_lines = raw.split("\n")
        code_lines = text.split("\n")
        for i in range(lo - 1, min(hi, len(code_lines))):
            code = code_lines[i]
            if not code.strip():
                continue
            # The marker may head a multi-line comment block, so look back over the
            # contiguous comment lines directly above this one, plus the line itself.
            k = i
            while k > 0 and raw_lines[k - 1].strip().startswith("//"):
                k -= 1
            near = " ".join(raw_lines[k:i + 1])
            if MARKER in near:
                continue
            shared = [m.group(1) for m in _FREEFN_RE.finditer(code)]
            shared += [m.group(2) for m in _CALL_RE.finditer(code)]
            if any(s in SHARED_ENTRY for s in shared):
                continue
            effects = []
            for m in _CALL_RE.finditer(code):
                recv, meth = m.group(1), m.group(2)
                if meth in READ_ONLY or meth in SHARED_ENTRY:
                    continue
                if recv in ("std", "rack", "math", "nvg", "dotModular", "redDot"):
                    continue
                effects.append("%s->%s()" % (recv, meth))
            if _WRITE_RE.search(code) and not effects:
                effects.append("write")
            for e in effects:
                key = "%s:%s:%s" % (rel, fn.split("::")[-1], e)
                if key in base:
                    continue
                out.append((rel, i + 1, fn, e, key))
    return out


def main():
    emit = "--emit-baseline" in sys.argv
    f = findings(ignore_baseline=emit)
    if emit:
        _BL.parent.mkdir(parents=True, exist_ok=True)
        keys = sorted({x[4] for x in f if x[3] not in ("MISSING FILE", "BODY NOT FOUND")})
        _BL.write_text(
            "# fold/standalone parity baseline -- the remaining extraction, enumerated.\n"
            "# Each line is an effect that runs in a standalone panel and NOT in its fold band.\n"
            "# Shrinks only: extract it (add the entry point to SHARED_ENTRY) or mark it\n"
            "# // STANDALONE-ONLY(<why>) at its site. Empty file = the refactor is finished.\n"
            + "\n".join(keys) + "\n", encoding="utf-8")
        print("wrote %d baseline entries to %s" % (len(keys), _BL.relative_to(ROOT)))
        return 0
    if f:
        print("lint_fold_parity: FAIL")
        for rel, line, fn, what, key in f:
            print("  %s:%d  in %s  ->  %s" % (rel, line, fn.split("::")[-1], what))
        print()
        print("  Each of these runs in a standalone panel and would NOT run in its fold band.")
        print("  Extract it into shared code and add the entry point to SHARED_ENTRY, or mark the")
        print("  site // STANDALONE-ONLY(<why>) if a band genuinely cannot have that effect.")
        return 1
    print("lint_fold_parity: OK - %d body/bodies in parity (%d baselined divergence(s) left)"
          % (len(SCAN), len(BASELINE)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
