#!/usr/bin/env python3
"""
lint_run_all_gates.py — every gate run_all.sh runs must be able to fail the suite.

WHY: a lint that runs but whose result is never captured is worse than no lint. It
prints a red cross, the suite says "all green", and the thing it guards rots. That
happened here: store-axis, probmod and de-param each had a term in the exit condition
and no name in the failure list, so a failure ended the run without saying which gate
broke. The old shape needed a lint registered in three separate places -- a declaration,
a term in one long `||` condition, and an echo line -- and the condition line was a
merge conflict magnet. Resolving it by taking one side silently dropped the other side's
gates, which is a way to weaken the whole suite without a single test turning red.

The shape now: a gate calls note_fail "<name>" where it fails, and that is the only
place it appears. The exit condition is one array check. This lint pins that shape.

GATE 1  every block that runs a python gate registers a failure with note_fail
GATE 2  the exit condition is the array check, with no per-gate terms left in it
GATE 3  no gate name is registered under two spellings, since the list is printed raw
GATE 4  note_fail itself is defined, and de-dupes

Compile: none, this is a lint. Run: python3 test/lint_run_all_gates.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUN_ALL = os.path.join(HERE, "run_all.sh")

# run_all.sh carries non-UTF-8 bytes, so read bytes and decode permissively. Never
# rewrite this file from decoded text.
with open(RUN_ALL, "rb") as fh:
    text = fh.read().decode("utf-8", "replace")

errors = []
lines = text.split("\n")

# Each gate sits in a block opened by the filter test and closed by a column-0 `fi`.
BLOCK_OPEN = re.compile(r'^if \[ -z "\$filter" \] \|\| \[\[ "([\w-]+)" == ')
PY_GATE = re.compile(r'"\$PYBIN" "\$here/([\w.]+)"')
NOTE = re.compile(r'note_fail "([^"]*)"')

blocks = []
for i, line in enumerate(lines):
    m = BLOCK_OPEN.match(line)
    if not m:
        continue
    for j in range(i + 1, len(lines)):
        if lines[j] == "fi":
            blocks.append((m.group(1), i + 1, j + 1, "\n".join(lines[i:j + 1])))
            break
    else:
        errors.append("block '%s' opened at line %d is never closed" % (m.group(1), i + 1))

# ---- GATE 1: a python gate in a block means a note_fail in that block ----------
gated = 0
for tag, start, end, body in blocks:
    scripts = PY_GATE.findall(body)
    if not scripts:
        continue
    gated += 1
    if not NOTE.search(body):
        errors.append(
            "block '%s' (lines %d-%d) runs %s but never calls note_fail, so a failure "
            "there cannot fail the suite" % (tag, start, end, ", ".join(sorted(set(scripts))))
        )

if gated == 0:
    errors.append("found no python gate blocks at all — the block pattern must have changed")

# ---- GATE 2: the exit condition is the array check, nothing per-gate -----------
exit_cond = [l for l in lines if l.startswith("if [ $fail -gt 0 ]")]
if len(exit_cond) != 1:
    errors.append("expected exactly one exit condition line, found %d" % len(exit_cond))
else:
    cond = exit_cond[0]
    if "${#fails[@]}" not in cond:
        errors.append("the exit condition does not check the fails array: %s" % cond)
    stale = re.findall(r"\$(\w+_fail)\b", cond)
    if stale:
        errors.append(
            "per-gate terms are back in the exit condition (%s) — that single line is what "
            "two branches collide on, and resolving it wrongly drops a gate silently"
            % ", ".join(sorted(set(stale)))
        )

# ---- GATE 3: one spelling per gate name ---------------------------------------
names = NOTE.findall(text)
folded = {}
for n in names:
    folded.setdefault(n.strip().lower(), set()).add(n)
for key, spellings in sorted(folded.items()):
    if len(spellings) > 1:
        errors.append("one gate registered under several names: %s" % sorted(spellings))
for n in sorted(set(names)):
    if not n.strip():
        errors.append("a note_fail call has an empty name")

# ---- GATE 4: the helper exists and de-dupes -----------------------------------
helper = re.search(r"^note_fail\(\)\s*\{(.*)$", text, re.M)
if not helper:
    errors.append("note_fail() is not defined")
else:
    if "fails+=" not in helper.group(1):
        errors.append("note_fail() does not append to the fails array")
    if "${fails[*]}" not in helper.group(1):
        errors.append(
            "note_fail() does not check for a name already present — a gate that fails at "
            "two sites would then be printed twice"
        )
if not re.search(r"^fails=\(\)", text, re.M):
    errors.append("the fails array is never initialised")

if errors:
    print("FAIL: run_all.sh gate registration")
    for e in errors:
        print("   %s" % e)
    sys.exit(1)

print(
    "PASS: %d python gate block(s) all register a failure; exit condition is the array "
    "check; %d gate name(s), one spelling each" % (gated, len(set(names)))
)
