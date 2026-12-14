#!/usr/bin/env python3
"""The Macro voice selection has two homes; this pins them to one writer.

Monsoon::macroViewVoice persists the Macro strip's voice tab. PatternEngine::sendVoice_ is what
every sends knob resolves its slot from, live, on each read (SandsSendsBuild.hpp's slotLiveFrom
-> getMacroSend / getDistSend). They are two homes for ONE selection, and nothing in the type
system ties them together: write the field alone and the knobs stay on whatever voice sendVoice_
already held.

THE BUG THIS EXISTS FOR (2026-12-14). The publish lived in two places inside
StraitsSandsMacroVisualWidget::step(). A fold never builds that widget -- a band is a widget in
the container, so there is no standalone step() to run -- so in SandsFold sendVoice_ stayed on the
mono slot for the life of the patch. Every LOR/spread send and every distribution send knob read
and wrote VOICE 1's row whatever tab was up. It surfaced as two complaints: the sends knobs did
not follow the voice tab, and voice 1's distribution modulation tracked the send knobs (they were
all landing on its row) while V2..V16 kept the 1.0 identity default and looked fine.

The fix routes every writer through Monsoon::setMacroViewVoice, which writes both. This gate keeps
it that way, so the next panel that selects a voice cannot reintroduce the split.

Comments are stripped before matching. A regex gate that scans raw source is satisfied by
DOCUMENTATION -- this file's own prose names both patterns it searches for, and four gates in this
tree have already shipped blind to exactly that (#519, lint_sends_band_geometry, and the two fixed
in #531 and on the arc).
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

# The one file allowed to touch either home: Monsoon.hpp carries the field, its initializer and
# the setter. PatternEngine.hpp defines setSendVoice itself.
FIELD_HOME = "src/Monsoon.hpp"
PUBLISH_DEFN = "src/dsp/engines/PatternEngine.hpp"
SETTER = "setMacroViewVoice"

_LINE_COMMENT_RE = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

# An assignment to the field, not a read and not the setter's parameter.
_ASSIGN_RE = re.compile(r"\bmacroViewVoice\s*=(?!=)")
# A call to the engine publisher.
_PUBLISH_RE = re.compile(r"\bsetSendVoice\s*\(")


def _code(src):
    """`src` with comments blanked, newlines kept so reported line numbers stay true."""
    src = _BLOCK_COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), src)
    return _LINE_COMMENT_RE.sub("", src)


def main():
    bad = []
    assigns = 0
    publishes = 0

    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".hpp", ".cpp") or not path.is_file():
            continue
        rel = path.relative_to(ROOT).as_posix()
        lines = _code(path.read_text(encoding="utf-8", errors="replace")).splitlines()
        for i, line in enumerate(lines, 1):
            if _ASSIGN_RE.search(line):
                assigns += 1
                if rel != FIELD_HOME:
                    bad.append((rel, i, "assigns macroViewVoice directly",
                                "call Monsoon::%s(v) -- it publishes sendVoice_ too" % SETTER))
            if _PUBLISH_RE.search(line):
                publishes += 1
                if rel not in (FIELD_HOME, PUBLISH_DEFN):
                    bad.append((rel, i, "calls setSendVoice outside Monsoon::%s" % SETTER,
                                "the two homes must move together -- route it through the setter"))

    # The setter has to actually publish, or routing everything through it fixes nothing.
    home_text = _code((ROOT / FIELD_HOME).read_text(encoding="utf-8", errors="replace"))
    m = re.search(r"void\s+%s\s*\(int[^)]*\)\s*\{(.*?)\n    \}" % SETTER, home_text, re.DOTALL)
    if not m:
        bad.append((FIELD_HOME, 0, "Monsoon::%s is missing" % SETTER,
                    "it is the one writer of macroViewVoice + sendVoice_"))
    elif not _PUBLISH_RE.search(m.group(1)):
        bad.append((FIELD_HOME, 0, "Monsoon::%s does not publish sendVoice_" % SETTER,
                    "without the setSendVoice call the sends knobs keep the previous voice"))
    elif not _ASSIGN_RE.search(m.group(1)):
        bad.append((FIELD_HOME, 0, "Monsoon::%s does not write macroViewVoice" % SETTER,
                    "the field is the persisted home; the setter must write it"))

    if bad:
        print("lint_send_voice_one_home: FAIL")
        for rel, line, what, fix in bad:
            where = "%s:%d" % (rel, line) if line else rel
            print("  %s  %s" % (where, what))
            print("      -> %s" % fix)
        print()
        print("  macroViewVoice (persisted) and PatternEngine::sendVoice_ (what every sends knob")
        print("  resolves its slot from) are two homes for one selection. Monsoon::%s" % SETTER)
        print("  writes both. A fold has no standalone step() to publish the second one.")
        return 1

    print("lint_send_voice_one_home: OK - %d macroViewVoice write(s) and %d setSendVoice call(s), "
          "all in Monsoon::%s" % (assigns, publishes, SETTER))
    return 0


if __name__ == "__main__":
    sys.exit(main())
