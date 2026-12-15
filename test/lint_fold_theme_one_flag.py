#!/usr/bin/env python3
"""The fold's theme is one flag on the container, and something must actually write it.

A fold is a container, so light/dark is a container-level property: fold::ContainerWidget owns
themeLight_, the bands read it (the Distribution curve editor's isLight, the direction buttons,
FoldBand's clipped art), and the host supplies the value through hostLightTheme() because WHERE
the theme lives is plugin business -- a Sands fold reads Monsoon::lightTheme.

THE BUG THIS EXISTS FOR (found 2026-12-15). themeLight_ was declared on SandsBandHostWidget and
read in two places and NEVER ASSIGNED ANYWHERE. It sat false for the life of every patch, so
light theme did nothing at all in a fold -- the curve editor and direction buttons always drew
dark -- while every standalone panel set its own copy in its own step(). Nothing caught it: the
flag existed, the readers compiled, and a declared-and-read-but-never-written field is invisible
to the compiler and to every other gate here.

So this gate asserts the three things that made it silent:

  1. Inside the fold hierarchy themeLight_ is declared on the container and nowhere else, apart
     from FoldBand's documented per-band cache (draw() takes no host, so the band copies the flag
     at step time). A host-level copy shadows nothing and is what went wrong -- the readers bound
     to a field no writer could reach. Standalone panels each keep their own themeLight_ and are
     out of scope: they are separate widgets, not part of a container.
  2. Something ASSIGNS it. A flag only ever read is a flag that does nothing.
  3. The Sands host overrides hostLightTheme(). Without an override the base returns false and
     the container is permanently dark, which is the original bug wearing the new structure.

Comments are stripped before matching: this file's prose names every pattern it scans for.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

FLAG = "themeLight_"
HOOK = "hostLightTheme"
CONTAINER = "src/ui/FoldContainer.hpp"
SANDS_HOST = "src/ui/SandsBandHost.hpp"
# The fold hierarchy. A standalone panel's own themeLight_ is its own business.
FOLD_FILES = (CONTAINER, SANDS_HOST, "src/ui/FoldBand.hpp")
# FoldBand caches the container's flag because draw() is const and takes no host.
CACHE_OK = "src/ui/FoldBand.hpp"

_LINE_COMMENT_RE = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

_DECL_RE = re.compile(r"\bbool\s+%s\b" % FLAG)
_ASSIGN_RE = re.compile(r"\b%s\s*=(?!=)" % FLAG)


def _code(src):
    src = _BLOCK_COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), src)
    return _LINE_COMMENT_RE.sub("", src)


def main():
    bad = []
    decls, assigns = [], []
    for rel in FOLD_FILES:
        path = ROOT / rel
        if not path.exists():
            bad.append(("%s is missing" % rel, "the scan list names a file that is gone"))
            continue
        for i, line in enumerate(_code(path.read_text(encoding="utf-8", errors="replace")).split("\n"), 1):
            if _DECL_RE.search(line) and rel != CACHE_OK:
                decls.append((rel, i))
            # Not the declaration's own `= false` initialiser -- that is the thing being
            # written to, not a write, and counting it let the real writer be deleted silently.
            if _ASSIGN_RE.search(line) and not _DECL_RE.search(line):
                assigns.append((rel, i))

    # 1. one declaration, and it is the container's
    if len(decls) != 1:
        bad.append(("%d declaration(s) of %s: %s" % (len(decls), FLAG,
                    ", ".join("%s:%d" % d for d in decls) or "none"),
                    "inside the fold hierarchy it is ONE flag, on fold::ContainerWidget (plus "
                    "FoldBand's per-band cache) -- a host-level copy is what the readers bound "
                    "to while no writer could reach it"))
    elif decls[0][0] != CONTAINER:
        bad.append(("%s is declared in %s, not %s" % (FLAG, decls[0][0], CONTAINER),
                    "the container owns the fold's theme; bands and hosts read it"))

    # 2. the OWNER writes it. FoldBand assigns its own cache from the container's value, so
    # "something somewhere assigns it" is satisfied by that copy even when the container never
    # sets the thing being copied -- which is the bug exactly. The write must be the container's.
    if not [a for a in assigns if a[0] == CONTAINER]:
        bad.append(("%s never assigns %s (writers elsewhere: %s)"
                    % (CONTAINER, FLAG, ", ".join("%s:%d" % a for a in assigns) or "none"),
                    "a flag only ever read does nothing -- that was the bug: declared, read in "
                    "two places, never written, so a fold was always dark. A band caching it "
                    "does not count; the container has to set it."))

    # 3. the Sands host supplies a value
    host = ROOT / SANDS_HOST
    if not host.exists():
        bad.append(("%s is missing" % SANDS_HOST, "the scan list names a file that is gone"))
    else:
        text = _code(host.read_text(encoding="utf-8", errors="replace"))
        if not re.search(r"\bbool\s+%s\s*\(\s*\)\s*const\s+override" % HOOK, text):
            bad.append(("%s does not override %s()" % (SANDS_HOST, HOOK),
                        "without the override the base returns false and a Sands fold is "
                        "permanently dark -- the original bug in the new structure"))

    if bad:
        print("lint_fold_theme_one_flag: FAIL")
        for what, why in bad:
            print("  %s" % what)
            print("      -> %s" % why)
        return 1

    print("lint_fold_theme_one_flag: OK - %s declared once on the container, %d writer(s), "
          "Sands host supplies it" % (FLAG, len(assigns)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
