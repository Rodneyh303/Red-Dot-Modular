#!/usr/bin/env python3
"""lint_sends_band_geometry — the Sends band's stations against its own panel art.

Modelled on lint_dist_band_geometry.py and for the same reason. The ladder itself is checked
in the header's own static_asserts, which can reach the band's constants because they live in
SandsSendsBandGeometry.hpp (Rack-free). What a C++ test CANNOT reach is the panel.

HORIZONTALLY the band's columns ARE the panel's: there is no shared authority for x, so this
reads panel_src/gen_sands_macro_send.py's own SEND_X0/TAP_X0/DIST_X0 + pitches + counts (still
literals) and compares them with the band header's.

VERTICALLY they must also agree, and now do by construction: the generator computes
ROW_TOP/ROW_PITCH FROM SandsGrid (it used to carry its own 27.0/12.6), exactly as
gen_sands_distribution.py does, so the band, the standalone panel and the Macro editor all sit
on one ladder. There is no literal to parse any more, so -- like the Distribution lint -- this
reads the GENERATED SVG's anchor rows and checks they land on SandsGrid's ladder at 0 drift.
Revert the generator to its own ladder and the SVG rows drift, and this fails.
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BAND = os.path.join(ROOT, "src", "SandsSendsBandGeometry.hpp")
GEN  = os.path.join(ROOT, "panel_src", "gen_sands_macro_send.py")
GRID = os.path.join(ROOT, "src", "ui", "SandsGrid.hpp")
SVG  = os.path.join(ROOT, "res", "panels", "SandsMacroSend_dark.svg")

MM_PER_UNIT = 25.4 / 75.0   # Rack authors panel SVGs at SVG_DPI = 75

# How far the SVG's rows may sit from SandsGrid's ladder. ZERO: the generator reads SandsGrid
# (laneRowY(0)=25.5, LANE_H=13.0) exactly as the band header does, so the panel and the band are
# on one ladder. It was 1.6 mm while the panel still carried its own 27.0/12.6; the subpanel was
# regenerated off SandsGrid (gen_sands_distribution.py did the same), so the divergence is gone
# and this holds it gone.
PANEL_LADDER_DRIFT_MM = 0.0
# 0.01 mm, like lint_dist_band_geometry.py: the SVG writes coordinates rounded to 2 decimal
# places (SVG units), so a row read back from the art lands within rounding of its exact mm.
# The x/count comparisons are literal-vs-literal and exact, so this looser tol does not weaken
# them.
TOL = 1e-2

fails = []

_LINE_COMMENT_RE  = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

def _code(src):
    """`src` with comments removed.

    SandsGrid.hpp:13 carries the prose line "A common LANE_H = 13 mm (Option B)", which sits
    ABOVE the real `static constexpr float LANE_H = 13.f;` on line 30. re.search returns the
    FIRST match, so every reader below was pinning the Sends ladder against a number in a
    COMMENT: changing the real constant moved nothing and the y-check could not fail. Proven by
    mutation on 2026-12-14 -- LANE_H set to 20 passed, while editing only the comment produced a
    45.5 mm drift failure.

    Same blindness as lint_single_editor_construction's, fixed in #519: a regex gate that scans
    raw text is satisfied by documentation. Strip first, then match.
    """
    return _LINE_COMMENT_RE.sub("", _BLOCK_COMMENT_RE.sub("", src))

def check(ok, msg):
    if not ok:
        fails.append(msg)

def floats(path, names):
    """Pull `constexpr float NAME = <literal>;` and `NAME = <literal>` assignments."""
    src = _code(open(path).read())
    out = {}
    for n in names:
        m = re.search(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)\b" % re.escape(n), src)
        if m:
            out[n] = float(m.group(1))
    return out

def grid_ladder():
    src = _code(open(GRID).read())
    # Lane-count names are ALIASES now, not literals. There is one lane-count literal in the
    # tree -- dsp/LaneMapping.hpp's POLY_LANE_COUNT -- and SandsGrid's POLY_LANES, EAST_LANES
    # and MONO_LANES are all defined from it, so no change can move one and forget another.
    # This reader used to demand a literal and died on `POLY_LANES = POLY_LANE_COUNT` with
    # "could not read POLY_LANES from SandsGrid.hpp". It now follows one hop into LaneMapping,
    # which is the only direction the include allows (SandsGrid -> LaneMapping, never back).
    lane_src = _code(open(os.path.join(ROOT, "src", "dsp", "LaneMapping.hpp")).read())
    def c(name, _seen=()):
        for text in (src, lane_src):
            m = re.search(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)" % name, text)
            if m:
                return float(m.group(1))
            a = re.search(r"\b%s\s*=\s*([A-Za-z_]\w*)\s*;" % name, text)
            if a and a.group(1) not in _seen:
                return c(a.group(1), _seen + (name,))
        sys.exit("lint_sends_band_geometry: could not read %s from SandsGrid.hpp "
                 "or dsp/LaneMapping.hpp (followed aliases: %s)" % (name, ", ".join(_seen) or "none"))
    lane_top, range_h, lane_h = c("LANE_TOP"), c("RANGE_LANE_H"), c("LANE_H")
    lanes = int(c("POLY_LANES"))
    return [lane_top + range_h + (l + 0.5) * lane_h for l in range(lanes)], lanes

for path in (BAND, GEN, GRID, SVG):
    if not os.path.exists(path):
        sys.exit("lint_sends_band_geometry: missing %s" % path)

band = floats(BAND, ["SEND_X0", "TAP_X0", "DIST_X0", "COL_DX", "NITEM", "NTAP", "NPAR"])
# X and the counts are still literals in the generator; ROW_TOP/ROW_PITCH are computed from
# SandsGrid and are checked against the SVG below, not read here.
gen  = floats(GEN,  ["SEND_X0", "TAP_X0", "DIST_X0",
                     "SEND_DX", "TAP_DX", "DIST_DX", "N_SEND", "N_TAP", "N_DIST"])

# The two files do not use the same NAMES, so the pairs are spelled out. The band collapses
# three column pitches into one COL_DX, which is only legitimate while the generator's three
# agree -- so that is checked too, rather than assumed by reading only one of them.
PAIRS = [("SEND_X0", "SEND_X0"), ("TAP_X0", "TAP_X0"), ("DIST_X0", "DIST_X0"),
         ("COL_DX", "SEND_DX"), ("COL_DX", "TAP_DX"), ("COL_DX", "DIST_DX"),
         ("NITEM", "N_SEND"), ("NTAP", "N_TAP"), ("NPAR", "N_DIST")]

for bk, gk in PAIRS:
    if bk in band and gk in gen:
        check(abs(band[bk] - gen[gk]) <= TOL,
              "the band's %s is %g but the generator's %s is %g -- x and the counts have no "
              "shared authority, so the band's columns ARE the panel's" % (bk, band[bk], gk, gen[gk]))
    else:
        missing = []
        if bk not in band: missing.append("band %s" % bk)
        if gk not in gen:  missing.append("generator %s" % gk)
        check(False, "could not read %s" % " and ".join(missing))

# ── y: the GENERATED SVG's rows must sit on SandsGrid's ladder, at 0 drift ──
ladder, lanes = grid_ladder()
svg = open(SVG, encoding="utf-8", errors="replace").read()
rows = sorted({round(float(cy) * MM_PER_UNIT, 3) for _id, cy in
               re.findall(r'id="(param_m[a-z]+_[0-9]+_[0-9]+)"[^>]*?\bcy="([0-9.]+)"', svg)})
check(len(rows) == lanes,
      "the Sends panel spans %d distinct knob rows, SandsGrid's POLY_LANES is %d"
      % (len(rows), lanes))
drift = None
if len(rows) == lanes:
    drift = max(abs(r - q) for r, q in zip(rows, ladder))
    check(drift <= PANEL_LADDER_DRIFT_MM + TOL,
          "the panel's rows are now %.3f mm from SandsGrid's ladder, over the %.1f mm this is "
          "pinned at -- the generator reads SandsGrid, so this should be 0; revert it to its own "
          "27.0/12.6 and the rows drift" % (drift, PANEL_LADDER_DRIFT_MM))

# And the band header must READ SandsGrid, not a retyped copy of its numbers: that is the bug
# this whole change fixed, and the one a careless edit would reintroduce.
bandsrc = open(BAND).read()
check("SandsGrid::laneRowY(0)" in bandsrc,
      "ROW_TOP no longer reads SandsGrid::laneRowY(0) -- the band is back on a retyped ladder, "
      "which is how its taps drifted up to 1.5 mm off the Distribution band's")
check("SandsGrid::LANE_H" in bandsrc,
      "ROW_PITCH no longer reads SandsGrid::LANE_H")

if fails:
    print("sends band geometry:")
    for f in fails:
        print("  FAIL: %s" % f)
    sys.exit(1)
print("sends band geometry: OK (x matches the subpanel exactly; the SVG's rows sit on "
      "SandsGrid's ladder, %.3f mm drift, pinned at %.1f)"
      % (drift if drift is not None else -1.0, PANEL_LADDER_DRIFT_MM))
