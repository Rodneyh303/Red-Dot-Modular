#!/usr/bin/env python3
"""lint_gates_pending_restore.py — the gates that were removed and are not back yet, made loud.

A gate that quietly stops existing is the same failure as a test that never runs: it prints no
red cross, the suite says "all green", and the thing it guarded rots. CC_PROMPT_SANDS_ONE_
COORDINATE_SOURCE step 0 removed four gate blocks when the band code they checked was deleted;
without a record, the two still-absent ones would be a comment nobody reads.

So test/gates_pending_restore.txt lists them, one line per gate, naming the step that restores
it, and this lint PRINTS every one on every run. It also fails the suite when the record and
run_all.sh disagree:

  GATE 1  every non-comment line is "<name>: <restoring step>" — a bare name (no step) fails,
          because "restore it later" with no "later" is how a gate is forgotten.
  GATE 2  a gate listed here must NOT be wired into run_all.sh — it cannot be both pending and
          running. If its block is back, the line belongs deleted, not left to mislead.

Run: python3 test/lint_gates_pending_restore.py
"""
from __future__ import annotations

import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
PENDING = HERE / "gates_pending_restore.txt"
RUN_ALL = HERE / "run_all.sh"

fails: list[str] = []


def main() -> int:
    if not PENDING.exists():
        print("FAIL: test/gates_pending_restore.txt is missing")
        return 1

    # run_all.sh carries non-UTF-8 bytes; read bytes, decode permissively, never rewrite it here.
    run_all = RUN_ALL.read_bytes().decode("utf-8", "replace") if RUN_ALL.exists() else ""

    pending: list[tuple[str, str]] = []
    for raw in PENDING.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        if ":" not in line:
            fails.append("line %r has no restoring step (want '<name>: <step>')" % line)
            continue
        name, step = line.split(":", 1)
        name, step = name.strip(), step.strip()
        if not name or not step:
            fails.append("line %r is missing a name or a restoring step" % line)
            continue
        pending.append((name, step))

    # GATE 2: a pending gate must not already be running. run_all.sh echoes each gate's name
    # as `echo "<name>:"`, so its presence there means the block is back and the line is stale.
    for name, _ in pending:
        if ('echo "%s:"' % name) in run_all:
            fails.append("gate %r is listed pending but IS wired into run_all.sh — delete its "
                         "line from gates_pending_restore.txt, it is no longer pending" % name)

    print("gates pending restore: %d gate(s) removed in step 0 and not back yet --" % len(pending))
    for name, step in pending:
        print("  - %s  (restores: %s)" % (name, step))

    if fails:
        print("FAIL: %d problem(s) with the pending-gate record" % len(fails))
        for f in fails:
            print("  - %s" % f)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
