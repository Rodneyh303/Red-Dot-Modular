#!/usr/bin/env python3
"""lint_sends_band_geometry — the Sends band's stations against its own panel art.

Modelled on lint_dist_band_geometry.py and for the same reason. The ladder itself is checked
in test_sands_band_ladder.cpp, which can now reach the band's constants because they live in
SandsSendsBandGeometry.hpp (Rack-free). What a C++ test CANNOT reach is the panel: this reads
panel_src/gen_sands_macro_send.py's own ROW_TOP/ROW_PITCH and column stations and compares
them with the band's.

The band deliberately diverges from the panel vertically: it follows SandsGrid's shared ladder
so its taps line up with the Distribution band's knobs, while the subpanel art still has
27.0/12.6. That divergence is PINNED below rather than tolerated silently -- regenerate the
subpanel on the shared ladder and the pin goes to 0.

Horizontally the two must agree exactly: there is no shared authority for x, so the band's
columns ARE the panel's.
"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BAND = os.path.join(ROOT, "src", "SandsSendsBandGeometry.hpp")
GEN  = os.path.join(ROOT, "panel_src", "gen_sands_macro_send.py")
GRID = os.path.join(ROOT, "src", "ui", "SandsGrid.hpp")

# How far the band's rows may sit from the subpanel art they were lifted from. Non-zero on
# purpose: the band follows SandsGrid (25.5 / 13.0), the panel still has 27.0 / 12.6, and the
# worst lane is 1.5 mm apart. Same situation and same pin as the Distribution band's.
PANEL_LADDER_DRIFT_MM = 1.6
TOL = 1e-3

fails = []
def check(ok, msg):
    if not ok:
        fails.append(msg)

def floats(path, names):
    """Pull `constexpr float NAME = <literal>;` and `NAME = <literal>` assignments."""
    src = open(path).read()
    out = {}
    for n in names:
        m = re.search(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)\b" % re.escape(n), src)
        if m:
            out[n] = float(m.group(1))
    return out

def grid_ladder():
    src = open(GRID).read()
    def c(name):
        m = re.search(r"\b%s\s*=\s*([0-9]+(?:\.[0-9]*)?)" % name, src)
        if not m:
            sys.exit("lint_sends_band_geometry: could not read %s from SandsGrid.hpp" % name)
        return float(m.group(1))
    lane_top, range_h, lane_h = c("LANE_TOP"), c("RANGE_LANE_H"), c("LANE_H")
    lanes = int(c("POLY_LANES"))
    return [lane_top + range_h + (l + 0.5) * lane_h for l in range(lanes)], lanes

for path in (BAND, GEN, GRID):
    if not os.path.exists(path):
        sys.exit("lint_sends_band_geometry: missing %s" % path)

band = floats(BAND, ["SEND_X0", "TAP_X0", "DIST_X0", "COL_DX", "NITEM", "NTAP", "NPAR"])
gen  = floats(GEN,  ["SEND_X0", "TAP_X0", "DIST_X0", "ROW_TOP", "ROW_PITCH", "LANES",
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

# ── y: the band is on the ladder, the panel is not, and the gap is pinned ──
ladder, lanes = grid_ladder()
if "ROW_TOP" in gen and "ROW_PITCH" in gen:
    panel_rows = [gen["ROW_TOP"] + l * gen["ROW_PITCH"] for l in range(lanes)]
    drift = max(abs(p - q) for p, q in zip(panel_rows, ladder))
    check(drift <= PANEL_LADDER_DRIFT_MM + TOL,
          "the band's rows are now %.3f mm from the subpanel art's, over the %.1f mm this "
          "divergence is pinned at. Either the panel moved or the ladder did; if the subpanel "
          "was regenerated on the shared ladder, drop PANEL_LADDER_DRIFT_MM to 0"
          % (drift, PANEL_LADDER_DRIFT_MM))
    # And the band must NOT have quietly gone back to the panel's ladder: that is the bug this
    # whole change fixed, and it is the one a careless revert would reintroduce.
    src = open(BAND).read()
    check("SandsGrid::laneRowY(0)" in src,
          "ROW_TOP no longer reads SandsGrid::laneRowY(0) -- the band is back on its own "
          "panel's ladder, which put its taps up to 1.5 mm off the Distribution band's")
    check("SandsGrid::LANE_H" in src,
          "ROW_PITCH no longer reads SandsGrid::LANE_H")
else:
    check(False, "could not read ROW_TOP/ROW_PITCH from gen_sands_macro_send.py")

if fails:
    print("sends band geometry:")
    for f in fails:
        print("  FAIL: %s" % f)
    sys.exit(1)
print("sends band geometry: OK (x matches the subpanel exactly; rows on SandsGrid's ladder, "
      "%.1f mm from the panel art, pinned at %.1f)"
      % (max(abs(p - q) for p, q in zip([gen["ROW_TOP"] + l * gen["ROW_PITCH"]
                                         for l in range(lanes)], ladder)),
         PANEL_LADDER_DRIFT_MM))
