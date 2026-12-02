#!/usr/bin/env python3
"""Gate: the fold core's mm->px and px-per-HP match the Rack SDK's own numbers.

WHY. FoldPanelWidthCore is deliberately Rack-free, so it restates two of Rack's constants
as literals: kGridPx (px per HP) and the mm->px factor. Restated constants drift, and this
pair did: the factor read `96.f / 25.4f` with the comment "Rack's mm→px factor (96 dpi)"
while Rack is 75 dpi. Every mm->px conversion in the core was 28% too large for however
long, and SandsFold's minimum width came out 38 HP where its content needs 30.

The unit test now checks the HP identity (5.08 mm must carry onto 15 px), which catches a
wrong factor without consulting Rack. This gate is the other half: it reads the SDK and
would catch Rack itself changing, which a hardcoded 75 would not.

Reads from $RACK_DIR/include:
    window/Svg.hpp   SVG_DPI, MM_PER_IN     -> mm2px factor
    app/common.hpp   RACK_GRID_WIDTH        -> px per HP

Run: RACK_DIR=/path/to/Rack-SDK python3 test/lint_fold_dpi.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
CORE = os.path.join(REPO, "src", "ui", "FoldPanelWidthCore.hpp")

TOL = 1e-4


def read(p):
    return open(p, encoding="utf-8", errors="replace").read()


def strip_cpp_comments(s):
    s = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def grab(text, name):
    """The float a `... <name> = <literal>;` line assigns, or None."""
    m = re.search(r"\b%s\s*=\s*(-?[0-9]+(?:\.[0-9]*)?)f?\s*;" % re.escape(name), text)
    return float(m.group(1)) if m else None


def main():
    rack = os.environ.get("RACK_DIR", "")
    svg = os.path.join(rack, "include", "window", "Svg.hpp")
    common = os.path.join(rack, "include", "app", "common.hpp")
    if not rack or not os.path.exists(svg) or not os.path.exists(common):
        # Loud, not silent: a gate that quietly passes when it cannot check is the thing
        # this gate exists to prevent.
        print(
            "fold dpi vs SDK: SKIPPED (RACK_DIR not set or headers missing: %s)"
            % (svg if rack else "RACK_DIR unset")
        )
        return 0

    sdk_svg = strip_cpp_comments(read(svg))
    sdk_common = strip_cpp_comments(read(common))
    core = strip_cpp_comments(read(CORE))

    fails = []
    dpi = grab(sdk_svg, "SVG_DPI")
    mm_per_in = grab(sdk_svg, "MM_PER_IN")
    grid_sdk = grab(sdk_common, "RACK_GRID_WIDTH")
    grid_core = grab(core, "kGridPx")
    mm_per_hp = grab(core, "kMmPerHp")

    missing = [
        n
        for n, v in (
            ("SVG_DPI (SDK)", dpi),
            ("MM_PER_IN (SDK)", mm_per_in),
            ("RACK_GRID_WIDTH (SDK)", grid_sdk),
            ("kGridPx (core)", grid_core),
            ("kMmPerHp (core)", mm_per_hp),
        )
        if v is None
    ]
    if missing:
        print(
            "fold dpi vs SDK: FAILED -- could not read %s, so nothing was compared"
            % ", ".join(missing)
        )
        return 1

    # 1. px per HP must match the SDK.
    if abs(grid_core - grid_sdk) > TOL:
        fails.append(
            "kGridPx = %g but RACK_GRID_WIDTH = %g (app/common.hpp)" % (grid_core, grid_sdk)
        )

    # 2. the derived mm->px factor must match Rack's mm2px.
    core_factor = grid_core / mm_per_hp
    sdk_factor = dpi / mm_per_in
    if abs(core_factor - sdk_factor) > TOL:
        fails.append(
            "the core's mm->px is kGridPx/kMmPerHp = %g/%g = %g, but Rack's mm2px is "
            "SVG_DPI/MM_PER_IN = %g/%g = %g (window/Svg.hpp) -- a %.1f%% error on every "
            "mm conversion"
            % (
                grid_core,
                mm_per_hp,
                core_factor,
                dpi,
                mm_per_in,
                sdk_factor,
                abs(core_factor / sdk_factor - 1.0) * 100.0,
            )
        )

    # 3. and the HP identity, stated against the SDK rather than the core's own numbers.
    if abs(mm_per_hp * sdk_factor - grid_sdk) > 1e-3:
        fails.append(
            "kMmPerHp = %g mm does not convert to one HP at Rack's factor: %g * %g = %g, "
            "want RACK_GRID_WIDTH = %g"
            % (mm_per_hp, mm_per_hp, sdk_factor, mm_per_hp * sdk_factor, grid_sdk)
        )

    if fails:
        print("fold dpi vs SDK: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    print(
        "fold dpi vs SDK: OK (SVG_DPI=%g MM_PER_IN=%g -> %.6f px/mm; core kGridPx=%g "
        "kMmPerHp=%g -> %.6f px/mm; one HP = %g px)"
        % (dpi, mm_per_in, sdk_factor, grid_core, mm_per_hp, core_factor, grid_sdk)
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
