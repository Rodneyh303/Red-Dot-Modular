#!/usr/bin/env python3
"""
lint_test_registration.py — a test file that is not in TESTS[] does not run.

WHY: CLAUDE.md already says run_all.sh is the source of truth for the TESTS[] registry
and that per-file "Compile:" headers are not to be trusted. Nothing enforced it. On
2026-12-05 the fold/panel arc was found to carry EIGHT test_*.cpp files that were never
registered: test_fold_placement, test_fold_port_plan, test_fold_band_origin,
test_fold_column_groups, test_sands_band_ladder, test_sands_macro_ports,
test_sands_east_ports, test_store_param_probe. All eight compiled and passed when run by
hand, so nothing was broken -- they simply guarded nothing, for weeks, while being cited
as coverage. test_fold_placement's own header says "Compile: see run_all.sh", and
run_all.sh did not mention it.

That is the worst shape a test can have. A broken test fails and gets fixed. A test that
does not run looks exactly like a passing one.

GATE 1  every test/*.cpp is registered in TESTS[], or allowlisted with a reason
GATE 2  every name in TESTS[] has a file, so a rename cannot leave a dead registration

Files named diag_* or _probe* are diagnostics by convention, kept for hand-running, and
are skipped. Anything else needs a line in test/lint_test_registration_allowlist.txt.

Compile: none, this is a lint. Run: python3 test/lint_test_registration.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RUN_ALL = os.path.join(HERE, "run_all.sh")
ALLOWLIST = os.path.join(HERE, "lint_test_registration_allowlist.txt")

DIAGNOSTIC_PREFIXES = ("diag_", "_probe")


def load_allowlist():
    """stem -> reason. Blank lines and # comments ignored; 'stem: reason' per line."""
    out = {}
    if not os.path.exists(ALLOWLIST):
        return out
    with open(ALLOWLIST, "r", encoding="utf-8") as fh:
        for raw in fh:
            line = raw.strip()
            if not line or line.startswith("#"):
                continue
            stem, _, reason = line.partition(":")
            out[stem.strip()] = reason.strip()
    return out


# run_all.sh carries non-UTF-8 bytes. Read bytes, decode permissively, never rewrite
# this file from decoded text.
with open(RUN_ALL, "rb") as fh:
    sh = fh.read().decode("utf-8", "replace")

# Collect names line by line and skip COMMENTED-OUT entries. A line whose first
# non-whitespace character is '#' is not an array element -- bash never adds it -- so the
# test does not run. Commenting an entry out is the usual way to disable a test, and a
# regex over the whole file reads the quoted name either way, which is how the first
# version of this lint passed a mutation that disabled test_fold_placement. A trailing
# '# comment' after an entry on the same line still counts as registered.
registered = set()
for line in sh.split("\n"):
    if line.lstrip().startswith("#"):
        continue
    registered.update(re.findall(r'"\s*(\w+)\s*\|', line))
on_disk = sorted(
    f[:-4] for f in os.listdir(HERE)
    if f.endswith(".cpp") and not f.startswith(DIAGNOSTIC_PREFIXES)
)
allowed = load_allowlist()

errors = []

# ---- GATE 1: on disk and not running ------------------------------------------
unregistered = [s for s in on_disk if s not in registered and s not in allowed]
for s in unregistered:
    errors.append(
        "test/%s.cpp is not in TESTS[] in run_all.sh, so it never runs. Register it, or "
        "add '%s: <reason>' to test/lint_test_registration_allowlist.txt." % (s, s)
    )

# An allowlist entry needs a reason, or it is just a way to hide a test.
for s, reason in sorted(allowed.items()):
    if not reason:
        errors.append("allowlist entry '%s' has no reason after the colon" % s)

# An allowlisted test that someone later registered should leave the allowlist, so the
# file does not accumulate stale exemptions.
for s in sorted(set(allowed) & registered):
    errors.append(
        "'%s' is both registered in TESTS[] and allowlisted — remove it from "
        "test/lint_test_registration_allowlist.txt" % s
    )

# An allowlisted name whose file is gone is also stale.
for s in sorted(set(allowed) - set(on_disk)):
    errors.append(
        "allowlist entry '%s' has no test/%s.cpp — remove the entry" % (s, s)
    )

# ---- GATE 2: registered and not on disk --------------------------------------
# Only consider names that look like test binaries, since TESTS[] shares its quoting
# style with other arrays in the script.
for s in sorted(registered):
    if not s.startswith("test_"):
        continue
    if s not in on_disk and not os.path.exists(os.path.join(HERE, s + ".sh")):
        errors.append(
            "TESTS[] registers '%s' but there is no test/%s.cpp or test/%s.sh — a rename "
            "left a dead registration" % (s, s, s)
        )

if errors:
    print("FAIL: test registration")
    for e in errors:
        print("   %s" % e)
    sys.exit(1)

print(
    "PASS: %d test file(s) all registered in TESTS[] (%d allowlisted with a reason, "
    "diagnostics skipped by prefix)" % (len(on_disk), len(allowed))
)
