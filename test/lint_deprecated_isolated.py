#!/usr/bin/env python3
"""lint_deprecated_isolated — src/deprecated/ is retired code and nothing live may reach it.

It is out of the build only by accident of globbing: the Makefile uses
`$(wildcard src/*.cpp)`, which is non-recursive, and the plugin-TU smoke iterates
`src/*.` the same way. Neither says "not src/deprecated"; they just happen not to
descend. One `src/**/*.cpp` and the tree is back in the build, where it would not
even compile -- src/deprecated/StraitsWestSandsVisual.cpp includes
dsp/managers/PolyVoiceSandsParameterManager.hpp, which no longer exists.

So this gate states the rule the globs only imply, and checks the one thing a glob
cannot: that no live header or TU pulls retired code in by #include. That is how
MonsoonSandsVisualExpander stayed compiled for nine days after plugin.cpp said its
source had moved -- four live TUs included its header while using nothing from it
(2026-12-09).

Comments mentioning src/deprecated/ are fine and useful; an #include is not.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"
MAKEFILE = ROOT / "Makefile"

INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^">]+)[">]')


def main():
    bad = []

    # 1. no live file may #include anything from the retired tree
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".hpp", ".h"):
            continue
        rel = path.relative_to(ROOT).as_posix()
        if rel.startswith("src/deprecated/"):
            continue
        for lineno, line in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            m = INCLUDE.match(line)
            if m and "deprecated/" in m.group(1):
                bad.append(f"{rel}:{lineno}: #include \"{m.group(1)}\" reaches into the retired tree")

    # 2. the build must not glob recursively into it
    mk = MAKEFILE.read_text(encoding="utf-8", errors="replace")
    for lineno, line in enumerate(mk.splitlines(), 1):
        if "SOURCES" not in line or "wildcard" not in line:
            continue
        if "src/deprecated" in line:
            bad.append(f"Makefile:{lineno}: SOURCES names src/deprecated explicitly")
        if "**" in line:
            bad.append(
                f"Makefile:{lineno}: SOURCES globs recursively ({line.strip()}) -- "
                "that pulls src/deprecated/ into the build, and it does not compile"
            )

    if bad:
        print("lint_deprecated_isolated: FAIL")
        for b in bad:
            print("  " + b)
        print()
        print("src/deprecated/ is retired code kept for reference. Nothing live may include")
        print("it and the build must not glob into it. If something there is still needed,")
        print("move that piece back into src/ rather than reaching across.")
        return 1

    print("lint_deprecated_isolated: OK — no live #include reaches src/deprecated/, "
          "and SOURCES does not glob into it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
