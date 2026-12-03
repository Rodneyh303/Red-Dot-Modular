#!/usr/bin/env python3
"""Gate: the Distribution band's mm geometry reproduces its panel's authored anchors.

WHY. SandsDistributionExpander places controls by ANCHOR LOOKUP in its own panel SVG. A band
hosted in a fold container cannot: the panel on screen is the container's, which has none of
those anchors, so the band places by mm arithmetic from the x the container hands it
(src/SandsDistributionBandGeometry.hpp). Those mm constants are mirrored from
panel_src/gen_sands_distribution.py, which means nothing stops them drifting from the art
that was actually generated.

This reads the header's constants and res/panels/SandsDistribution_dark.svg and checks that
the formulas land on every authored anchor, to 0.01 mm. A drift here would place the band's
knobs off their painted recesses -- the kind of defect that only shows up in a screenshot.

It also pins the band's ORIGIN against the art: ORIGIN_MM must equal the leftmost authored
anchor. Get that wrong and the container counts the inset twice, which is the 42 HP defect
the Sends band shipped with.

Run: python3 test/lint_dist_band_geometry.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
HEADER = os.path.join(REPO, "src", "SandsDistributionBandGeometry.hpp")
SVG = os.path.join(REPO, "res", "panels", "SandsDistribution_dark.svg")

MM_PER_UNIT = 25.4 / 75.0   # Rack authors panel SVGs at SVG_DPI = 75
MM_PER_HP = 5.08
TOL = 0.01                  # mm

ANCHOR_RE = re.compile(
    r'id="((?:param_|input_|output_|light_)[^"]*)"[^>]*?\bcx="([0-9.]+)"[^>]*?\bcy="([0-9.]+)"'
)
WIDTH_RE = re.compile(r'\bwidth="([0-9.]+)(mm)?"')

fails = []


def check(cond, msg):
    if not cond:
        fails.append(msg)


def strip_cpp_comments(s):
    s = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


CONSTEXPR_RE = re.compile(
    r"\bconstexpr\s+(?:int|float)\s+([A-Za-z_]\w*)\s*=\s*([^;]+);"
)
SAFE_EXPR = re.compile(r"^[A-Za-z_0-9_.+\-*/() ]+$")


def constants(text):
    """Every module-scope constexpr scalar in the header, resolved in file order.

    The header chains them -- ORIGIN_MM = FOCUS_X, EDITOR_X1 = PANEL_W_MM - 4.f -- which is
    the point: the dependency is visible in the source. So this resolves references to
    earlier names and simple arithmetic rather than only reading literals. The first version
    read literals only and reported "could not read ORIGIN_MM", which was the right failure
    but the wrong reason.
    """
    vals = {}
    for m in CONSTEXPR_RE.finditer(text):
        name, expr = m.group(1), m.group(2).strip()
        expr = re.sub(r"(?<=[0-9.])f\b", "", expr)      # 5.08f -> 5.08
        if not SAFE_EXPR.match(expr):
            continue                                     # a function body or a cast: skip
        try:
            vals[name] = float(eval(expr, {"__builtins__": {}}, dict(vals)))
        except Exception:
            continue                                     # forward reference or not scalar
    return vals


def main():
    for p in (HEADER, SVG):
        if not os.path.exists(p):
            print("dist band geometry: FAILED -- %s is missing" % os.path.relpath(p, REPO))
            return 1

    text = strip_cpp_comments(open(HEADER, encoding="utf-8", errors="replace").read())
    names = ("LANES", "NPAR", "PANEL_HP", "FOCUS_X", "KNOB_X0", "KNOB_DX",
             "JACK_X0", "JACK_DX", "EDITOR_X0", "ORIGIN_MM", "ROW_TOP", "ROW_PITCH")
    resolved = constants(text)
    c = {n: resolved.get(n) for n in names}
    missing = [n for n in names if c[n] is None]
    if missing:
        print("dist band geometry: FAILED -- could not read %s from the header, so nothing "
              "was compared" % ", ".join(missing))
        return 1
    lanes, npar = int(c["LANES"]), int(c["NPAR"])

    svg = open(SVG, encoding="utf-8", errors="replace").read()
    anchors = [(n, float(x) * MM_PER_UNIT, float(y) * MM_PER_UNIT)
               for n, x, y in ANCHOR_RE.findall(svg)]
    if not anchors:
        print("dist band geometry: FAILED -- no anchors parsed from the panel, so the "
              "comparison inspected nothing")
        return 1

    def family(prefix):
        return [a for a in anchors if a[0].startswith(prefix)]

    knobs = family("param_dexp")
    jacks = family("input_dexpmod")
    focus = family("param_dfocus")

    # ── counts come from the grid, so a lane or param change shows up here first ──
    check(len(knobs) == lanes * npar,
          "param_dexp: %d anchors, the header's grid says %d x %d = %d"
          % (len(knobs), lanes, npar, lanes * npar))
    check(len(jacks) == lanes * npar,
          "input_dexpmod: %d anchors, the header's grid says %d" % (len(jacks), lanes * npar))
    check(len(focus) == lanes,
          "param_dfocus: %d anchors, one per lane would be %d" % (len(focus), lanes))

    # ── every column position must be hit by the formula ──
    def columns(fam, x0, dx, label):
        want = [x0 + k * dx for k in range(npar)]
        got = sorted({round(a[1], 4) for a in fam})
        if len(got) != npar:
            fails.append("%s: %d distinct x positions, expected %d columns"
                         % (label, len(got), npar))
            return
        for w, g in zip(want, got):
            if abs(w - g) > TOL:
                fails.append("%s: column at %.3f mm, the formula gives %.3f mm "
                             "(x0=%.3f dx=%.3f)" % (label, g, w, x0, dx))

    columns(knobs, c["KNOB_X0"], c["KNOB_DX"], "param_dexp")
    columns(jacks, c["JACK_X0"], c["JACK_DX"], "input_dexpmod")

    for a in focus:
        check(abs(a[1] - c["FOCUS_X"]) <= TOL,
              "param_dfocus %s at %.3f mm, FOCUS_X says %.3f" % (a[0], a[1], c["FOCUS_X"]))

    # ── the row grid ──
    rows = sorted({round(a[2], 3) for a in knobs})
    check(len(rows) == lanes,
          "param_dexp spans %d distinct rows, the header's LANES is %d" % (len(rows), lanes))
    if len(rows) == lanes:
        for lane, got in enumerate(rows):
            want = c["ROW_TOP"] + lane * c["ROW_PITCH"]
            check(abs(want - got) <= TOL,
                  "lane %d row at %.3f mm, rowY() gives %.3f (ROW_TOP=%.2f PITCH=%.2f)"
                  % (lane, got, want, c["ROW_TOP"], c["ROW_PITCH"]))

    # ── the band's origin, against the art ──
    leftmost = min(a[1] for a in anchors)
    check(abs(c["ORIGIN_MM"] - leftmost) <= TOL,
          "ORIGIN_MM is %.3f mm but the leftmost authored anchor is at %.3f mm -- a band "
          "whose origin is not its leftmost content makes the container count the inset "
          "twice (the 42 HP defect)" % (c["ORIGIN_MM"], leftmost))

    # ── the panel width the stations were authored against ──
    m = WIDTH_RE.search(svg)
    if m:
        panel_mm = float(m.group(1)) * (1.0 if m.group(2) else MM_PER_UNIT)
        check(abs(panel_mm / MM_PER_HP - c["PANEL_HP"]) <= 0.01,
              "the panel is %.2f HP but the header's PANEL_HP is %.2f, so EDITOR_X1 "
              "(PANEL_W_MM - 4) is computed against the wrong width"
              % (panel_mm / MM_PER_HP, c["PANEL_HP"]))

    # ── the editor has NO anchor, which is the whole reason band width is not an anchor sweep ──
    rightmost = max(a[1] for a in anchors)
    check(c["EDITOR_X0"] > rightmost,
          "EDITOR_X0 (%.1f mm) is not right of the last anchor (%.1f mm); if the editor "
          "region ever gains an anchor this gate's assumption changes"
          % (c["EDITOR_X0"], rightmost))

    if fails:
        print("dist band geometry: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    print("dist band geometry: OK (%d anchors checked: %d knobs, %d mod jacks, %d focus; "
          "origin %.2f mm = leftmost anchor; editor from %.1f mm has no anchor)"
          % (len(anchors), len(knobs), len(jacks), len(focus), c["ORIGIN_MM"], c["EDITOR_X0"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
