#!/usr/bin/env python3
"""Measure how wide a panel's content really is, for sizing fold bands and viewports.

WHY THIS EXISTS. A band contributes the controls it re-hosts, not the standalone
module's HP: the container draws the title, margins and screw columns once instead of
once per band. So a viewport has to be sized from band CONTENT. The obvious way to
measure content is to sweep the panel SVG for param_/input_/output_/light_ anchors and
take the span. That under-measures, silently, whenever a widget is hosted in CODE
rather than anchored in the SVG.

Sands Distribution is the case that caught it. Its generator reserves

    EDITOR_X0 = 164.0      # permanent curve-editor region (the widget hosts itself)
    EDITOR_X1 = W - 4.0

and SandsDistributionExpander.cpp places the editor there directly. No anchor covers
it. An anchor sweep reports 12.5..158.8 mm = 28.8 HP; the real content runs to 260.2 mm
= 48.8 HP. The 101.4 mm difference is 20 HP of interactive surface that an anchor sweep
cannot see, and sizing a band from the anchor figure understates it by that much.

So content = the union of (anchored controls) and (regions the generator declares for a
code-hosted widget). The anchor census is a LOWER BOUND on band width, never the width.

A declared region is any module constant pair <NAME>_X0 / <NAME>_X1, which is how the
generators already spell "the widget hosts itself here". Adding another such pair to a
generator makes this tool account for it with no change here.

Usage:
    python3 panel_src/measure_band_content.py            # table
    python3 panel_src/measure_band_content.py --json     # machine-readable
"""

import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PANELS = os.path.join(REPO, "res", "panels")

MM_PER_HP = 5.08
# VCV Rack panel SVGs are authored at 75 DPI, so one user unit is 25.4/75 mm.
# Checked against the generators' own constants: SandsDistribution's leftmost anchor
# reads 12.5 mm at this scale, which is exactly its FOCUS_X.
MM_PER_UNIT = 25.4 / 75.0

ANCHOR_RE = re.compile(
    r'id="(?:param_|input_|output_|light_)[^"]*"[^>]*?\bc?x="([0-9.]+)"'
)
WIDTH_RE = re.compile(r'\bwidth="([0-9.]+)(mm)?"')

# Generators name their output two ways, and both have to be followed or this tool
# silently covers a handful of panels and reports a clean result for the rest:
#   f"SandsDistribution_{suffix}.svg"   -> try _dark then _light
#   "Causeway_panel_dark.svg"           -> that file
FSTR_RE = re.compile(r'f"([A-Za-z0-9_]+)_\{suffix\}\.svg"')
LIT_RE = re.compile(r'"([A-Za-z0-9_][A-Za-z0-9_.\-]*\.svg)"')


def candidate_svgs(src):
    """Panel SVG filenames a generator's source names, most specific first."""
    cands = []
    for stem in FSTR_RE.findall(src):
        cands += [stem + "_dark.svg", stem + "_light.svg", stem + ".svg"]
    for lit in LIT_RE.findall(src):
        if "{" not in lit:
            cands.append(lit)
    seen, out = set(), []
    for c in cands:
        if c not in seen:
            seen.add(c)
            out.append(c)
    return out


def generator_modules():
    """(module_name, svg_path) for each generator whose panel SVG is on disk.

    Also returns the generators that were skipped and why, so coverage is visible
    rather than assumed. A check that quietly inspects six of forty panels and reports
    success is worse than no check.
    """
    found, skipped = [], []
    for fn in sorted(os.listdir(HERE)):
        if not fn.startswith("gen_") or not fn.endswith(".py"):
            continue
        mod = fn[:-3]
        src = open(os.path.join(HERE, fn), encoding="utf-8", errors="replace").read()
        cands = candidate_svgs(src)
        if not cands:
            skipped.append((mod, "names no .svg output"))
            continue
        hit = next(
            (c for c in cands if os.path.exists(os.path.join(PANELS, c))), None
        )
        if hit is None:
            skipped.append((mod, "no named SVG on disk (%s)" % cands[0]))
            continue
        found.append((mod, os.path.join(PANELS, hit)))
    return found, skipped


def generator_constants(mod_name):
    """Module-level numeric constants of a generator, read WITHOUT importing it.

    Importing is not an option: gen_east_clean and gen_monsoon_clean write their SVGs at
    module scope with no __main__ guard, so importing them to measure them would
    regenerate panels as a side effect of running a test. Reading the AST also means a
    generator that cannot be imported at all is still measured.

    Handles the arithmetic the generators actually use for these constants: literals,
    references to earlier constants, unary minus, and + - * /. Anything else (a call, a
    list, an f-string) is skipped, which costs nothing as long as the region bounds stay
    simple -- and EDITOR_X1 = W - 4.0 with W = HP * 5.08 is the shape in use.
    """
    import ast

    path = os.path.join(HERE, mod_name + ".py")
    src = open(path, encoding="utf-8", errors="replace").read()
    tree = ast.parse(src)
    vals = {}

    def ev(node):
        if isinstance(node, ast.Constant) and isinstance(node.value, (int, float)):
            return float(node.value)
        if isinstance(node, ast.Name):
            return vals.get(node.id)
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            v = ev(node.operand)
            return None if v is None else -v
        if isinstance(node, ast.BinOp):
            a, b = ev(node.left), ev(node.right)
            if a is None or b is None:
                return None
            if isinstance(node.op, ast.Add):
                return a + b
            if isinstance(node.op, ast.Sub):
                return a - b
            if isinstance(node.op, ast.Mult):
                return a * b
            if isinstance(node.op, ast.Div):
                return a / b if b else None
        return None

    for stmt in tree.body:  # module scope only; nothing inside a function or an if
        if not isinstance(stmt, ast.Assign):
            continue
        for tgt in stmt.targets:
            if isinstance(tgt, ast.Name):
                v = ev(stmt.value)
                if v is not None:
                    vals[tgt.id] = v
            # East writes  ED_X, ED_Y = 97.0, 14.0  -- a tuple assignment, which is how
            # ED_X escaped the first version of this walker.
            elif isinstance(tgt, ast.Tuple) and isinstance(stmt.value, ast.Tuple):
                if len(tgt.elts) != len(stmt.value.elts):
                    continue
                for t_el, v_el in zip(tgt.elts, stmt.value.elts):
                    if isinstance(t_el, ast.Name):
                        v = ev(v_el)
                        if v is not None:
                            vals[t_el.id] = v
    return vals


def declared_regions(vals):
    """Regions the generator reserves for a widget it hosts in code.

    The generators spell a region two ways, and both are followed:
        <NAME>_X0 / <NAME>_X1   (Sands Distribution, Sands Phase Distortion)
        <NAME>_X  / <NAME>_W    (East's ED_X / ED_W)
    East's editor sits inside its anchor span, so missing the second spelling would not
    have changed a number today -- which is exactly why it is worth adding now, while
    that is still true and the omission is invisible.

    Returns [(name, x0_mm, x1_mm)].
    """
    out = []
    for name in sorted(vals):
        x0 = vals[name]
        if name.endswith("_X0"):
            stem = name[:-3]
            x1 = vals.get(stem + "_X1")
        elif name.endswith("_X"):
            stem = name[:-2]
            w = vals.get(stem + "_W")
            x1 = None if w is None else x0 + w
        else:
            continue
        if x1 is not None and x1 > x0:
            out.append((stem, float(x0), float(x1)))
    return out


def anchor_span(svg_path):
    """(lo_mm, hi_mm, count) over the panel's control anchors, or None if it has none."""
    s = open(svg_path, encoding="utf-8", errors="replace").read()
    xs = [float(x) for x in ANCHOR_RE.findall(s)]
    if not xs:
        return None
    return min(xs) * MM_PER_UNIT, max(xs) * MM_PER_UNIT, len(xs)


def panel_width_mm(svg_path):
    s = open(svg_path, encoding="utf-8", errors="replace").read()
    m = WIDTH_RE.search(s)
    if not m:
        return None
    return float(m.group(1)) * (1.0 if m.group(2) else MM_PER_UNIT)


def measure():
    """(rows, skipped) — one row per generator whose panel SVG is on disk and anchored."""
    rows = []
    found, skipped = generator_modules()
    for mod_name, svg in found:
        span = anchor_span(svg)
        if span is None:
            skipped.append((mod_name, "panel has no control anchors"))
            continue
        a_lo, a_hi, n = span
        try:
            regions = declared_regions(generator_constants(mod_name))
        except Exception as exc:  # a generator that cannot be parsed is reported, not skipped
            rows.append(
                {"generator": mod_name, "svg": os.path.basename(svg), "error": str(exc)}
            )
            continue
        c_lo, c_hi = a_lo, a_hi
        for _, x0, x1 in regions:
            c_lo, c_hi = min(c_lo, x0), max(c_hi, x1)
        rows.append(
            {
                "generator": mod_name,
                "svg": os.path.basename(svg),
                "panel_mm": panel_width_mm(svg),
                "anchors": n,
                "anchor_lo_mm": a_lo,
                "anchor_hi_mm": a_hi,
                "anchor_span_mm": a_hi - a_lo,
                "regions": [
                    {"name": nm, "x0_mm": x0, "x1_mm": x1} for nm, x0, x1 in regions
                ],
                "content_lo_mm": c_lo,
                "content_hi_mm": c_hi,
                "content_span_mm": c_hi - c_lo,
                # What an anchor-only sweep would have missed. Nonzero means a
                # code-hosted widget extends past the outermost anchor.
                "missed_by_anchors_mm": (c_hi - c_lo) - (a_hi - a_lo),
            }
        )
    return rows, skipped


def hp(mm):
    return mm / MM_PER_HP


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--json", action="store_true", help="machine-readable output")
    args = ap.parse_args()

    rows, skipped = measure()
    if args.json:
        print(
            json.dumps(
                {"panels": rows, "skipped": [{"generator": g, "why": w} for g, w in skipped]},
                indent=2,
                sort_keys=True,
            )
        )
        return 0

    print("%-28s %10s %18s %18s %10s" % ("panel", "panel HP", "anchors only", "content", "missed"))
    print("-" * 90)
    for r in rows:
        if "error" in r:
            print("%-28s  ERROR: %s" % (r["generator"], r["error"]))
            continue
        print(
            "%-28s %9.1f %7.1f..%-6.1f%4.1fHP %7.1f..%-6.1f%4.1fHP %6.1fHP%s"
            % (
                r["svg"][:-4],
                hp(r["panel_mm"]),
                r["anchor_lo_mm"],
                r["anchor_hi_mm"],
                hp(r["anchor_span_mm"]),
                r["content_lo_mm"],
                r["content_hi_mm"],
                hp(r["content_span_mm"]),
                hp(r["missed_by_anchors_mm"]),
                "  <- code-hosted widget" if r["missed_by_anchors_mm"] > 0.05 else "",
            )
        )
    print()
    print("content = anchored controls UNION regions the generator reserves for a")
    print("widget it hosts in code. Size bands and viewports from content, never from")
    print("the anchor span: the anchor census is a lower bound on band width.")
    print()
    print("measured %d panels; %d generators not measured:" % (len(rows), len(skipped)))
    for g, w in skipped:
        print("    %-34s %s" % (g, w))
    return 0


if __name__ == "__main__":
    sys.exit(main())
