#!/usr/bin/env python3
"""
lint_as_module_null.py — asModule() is never called on a bare pointer.

WHY: `redDot::MacroTierSurface::asModule()` is PURE VIRTUAL, and the pointers it gets called
on — `expanderManager.cachedMacroSandsVisual` above all — are null whenever no Macro is in
the chain. `p->asModule()` on null dereferences the vtable and segfaults AT THE CALL SITE,
before the callee's own null check can run. Every consumer already handles a null
`rack::Module*`: `macroSpreadModulatesLane` opens with `if (!macro ...) return false;`. So
passing null is the correct behaviour and crashing is not.

This is a regression that shipped. Before the MacroTierSurface retype these sites passed the
concrete pointer through as a `Module*`, where null was harmless. The retype mechanically
rewrote eleven of them to `->asModule()`. It compiled, passed every suite, and killed Rack
the moment an East Sands Visual was opened with no Macro attached — StraitsEastSandsVisual's
isActive lambda ran it every frame from ModArcOverlay::draw, and Rack died on signal 11 the
instant the module was created from the browser. The line above it read
`macroVis && !eastOwnsLane(lane)`, which looks like a null check and guards only itself.

Ten of the eleven sites happened to be guarded. One was not. That ratio is the reason this
is a lint and not a code review note: the safe and unsafe forms are identical to read.

GATE: no `->asModule()` anywhere in src/, except inside the asModuleOrNull helpers that
define it. Use `redDot::asModuleOrNull(p)`, which returns nullptr for a null surface.

Compile: none, this is a lint. Run: python3 test/lint_as_module_null.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.normpath(os.path.join(HERE, "..", "src"))
HELPER_FILE = "MacroTierSurface.hpp"   # where asModuleOrNull is defined

BARE = re.compile(r"->\s*asModule\s*\(\s*\)")

offenders = []
scanned = 0
for root, _dirs, files in os.walk(SRC):
    for fn in sorted(files):
        if not fn.endswith((".cpp", ".hpp", ".h")):
            continue
        path = os.path.join(root, fn)
        scanned += 1
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            for i, line in enumerate(fh, 1):
                if not BARE.search(line):
                    continue
                if fn == HELPER_FILE:
                    continue          # the helper is where the bare call legitimately lives
                rel = os.path.relpath(path, os.path.dirname(SRC))
                offenders.append((rel, i, line.strip()))

if offenders:
    print("FAIL: asModule() called on a bare pointer")
    for rel, i, text in offenders:
        print("   %s:%d" % (rel, i))
        print("      %s" % text[:120])
    print("   asModule() is pure virtual and these pointers are null with no Macro in the")
    print("   chain, so this segfaults at the call site. Use redDot::asModuleOrNull(p).")
    sys.exit(1)

# The helper must still exist and must still be the null-checking form, or this lint is
# redirecting every call site at something that no longer protects them.
helper_path = None
for root, _dirs, files in os.walk(SRC):
    if HELPER_FILE in files:
        helper_path = os.path.join(root, HELPER_FILE)
        break
if not helper_path:
    print("FAIL: %s not found — asModuleOrNull has no home" % HELPER_FILE)
    sys.exit(1)

with open(helper_path, "r", encoding="utf-8", errors="replace") as fh:
    helper = fh.read()
if "asModuleOrNull" not in helper:
    print("FAIL: asModuleOrNull is gone from %s, but every call site now routes through it"
          % HELPER_FILE)
    sys.exit(1)
for body in re.findall(r"asModuleOrNull\([^)]*\)\s*\{([^}]*)\}", helper):
    if "?" not in body and "if" not in body:
        print("FAIL: an asModuleOrNull overload no longer null-checks: %s" % body.strip())
        sys.exit(1)

print("PASS: no bare ->asModule() in %d src file(s); asModuleOrNull null-checks" % scanned)
