#!/usr/bin/env python3
"""Gate: band content is measured from anchors UNION code-hosted regions.

WHAT THIS CATCHES. Sizing a fold band or a viewport from a param_/input_/output_ anchor
sweep under-reports any panel whose widget is hosted in code rather than anchored in the
SVG. Sands Distribution is the case that caught it: the anchor sweep gives 12.5..158.8 mm
= 28.8 HP, the real content runs to 260.2 mm = 48.8 HP, and the 101.4 mm difference is 20
HP of curve editor that no anchor covers. A band sized from the anchor figure is 20 HP
short, and that reversed a correct conclusion about whether Sands needs a viewport.

So this gate pins three things:
  1. the measurement includes declared code-hosted regions (not just anchors);
  2. BOTH spellings the generators use for a region are read;
  3. the measurement still covers the panel population, so it cannot quietly shrink to a
     handful of panels and keep reporting success.

It also pins the CURRENT set of panels whose code-hosted widget reaches past their
outermost anchor. A new entry is a new band that must be sized from content -- the gate
fails so that gets decided deliberately rather than missed.

Run: python3 test/test_band_content_measure.py
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(REPO, "panel_src"))

import measure_band_content as M  # noqa: E402

TOL = 0.05  # mm
MM_PER_HP = 5.08

# Panels whose code-hosted widget extends past the outermost control anchor, with the mm
# an anchor-only sweep misses. Checked against the generators and the widget code:
#   gen_sands_distribution  EDITOR_X0=164 .. W-4   -> SandsDistributionExpander.cpp:626
#   gen_sands_phase_dist    EDITOR_X0=96  .. W-4   -> the curve editor hosts itself
#   gen_sands_phase_distortion EDITOR_X0=112 .. W-4
#   gen_keppel / gen_woodlands  MIDI_X=8, MIDI_W=W-16 -> app::MidiDisplay created in
#       Keppel.cpp:395 / Woodlands.cpp:154; its anchor id is "midi_display", which is not
#       a param_/input_/output_/light_ id, so the anchor sweep does not see it either.
KNOWN_UNANCHORED = {
    "gen_sands_distribution": 101.36,
    "gen_sands_phase_dist": 80.72,
    "gen_sands_phase_distortion": 65.22,
    "gen_keppel": 21.12,
    "gen_woodlands": 21.12,
}

# Dropping the discovery back to the f-string-only pattern measured 6 of 40 generators
# and reported every one of them clean. The floor is what stops that from passing.
MIN_PANELS = 18

fails = []


def check(cond, msg):
    if not cond:
        fails.append(msg)


def main():
    rows, skipped = M.measure()
    by_gen = {r["generator"]: r for r in rows}

    errored = [r["generator"] + ": " + r["error"] for r in rows if "error" in r]
    check(not errored, "generators could not be measured: " + "; ".join(errored))

    # 1. Coverage. A gate that inspects a handful of panels is worse than none.
    check(
        len(rows) >= MIN_PANELS,
        "measured only %d panels, expected >= %d -- discovery regressed and every "
        "uninspected panel now reports clean" % (len(rows), MIN_PANELS),
    )

    # 2. The union is actually taken: content must include a declared region that
    #    reaches past the anchors. This is the check the original error fails.
    for gen, want_missed in sorted(KNOWN_UNANCHORED.items()):
        r = by_gen.get(gen)
        if r is None or "error" in r:
            fails.append("%s not measured; its code-hosted region is unchecked" % gen)
            continue
        got = r["missed_by_anchors_mm"]
        check(
            abs(got - want_missed) < TOL,
            "%s: anchor sweep misses %.2f mm, expected %.2f mm -- the content span no "
            "longer includes the code-hosted region" % (gen, got, want_missed),
        )
        check(
            got > 0.0,
            "%s: content span equals the anchor span, so a band sized from this is "
            "short by the whole code-hosted widget" % gen,
        )

    # 3. Nothing else may silently join that set. A new entry means a new band whose
    #    width an anchor sweep understates, and that has to be sized from content.
    surprises = sorted(
        r["generator"]
        for r in rows
        if "error" not in r
        and r["missed_by_anchors_mm"] > TOL
        and r["generator"] not in KNOWN_UNANCHORED
    )
    check(
        not surprises,
        "new panels host a widget past their outermost anchor: %s -- size these bands "
        "from content, then add them to KNOWN_UNANCHORED" % ", ".join(surprises),
    )

    # 4. Both region spellings are read.
    #    _X0/_X1 via Distribution, and _X/_W via East -- whose ED_X comes from a TUPLE
    #    assignment (ED_X, ED_Y = 97.0, 14.0), the form the first walker skipped.
    dist = by_gen.get("gen_sands_distribution")
    if dist and "error" not in dist:
        names = {g["name"]: g for g in dist["regions"]}
        check("EDITOR" in names, "gen_sands_distribution: EDITOR_X0/_X1 region not read")
        if "EDITOR" in names:
            # EDITOR_X1 = W - 4.0 with W = HP * 5.08 = 264.16, so 260.16. Pinning the
            # value proves the arithmetic over earlier constants is evaluated, not just
            # that a name was found.
            check(
                abs(names["EDITOR"]["x1_mm"] - 260.16) < TOL,
                "gen_sands_distribution: EDITOR_X1 read as %.2f, expected 260.16 "
                "(= W - 4.0, W = HP * 5.08)" % names["EDITOR"]["x1_mm"],
            )
    east = by_gen.get("gen_east_clean")
    if east and "error" not in east:
        names = {g["name"]: g for g in east["regions"]}
        check(
            "ED" in names,
            "gen_east_clean: ED_X/ED_W region not read -- either the _X/_W spelling or "
            "tuple-assignment parsing regressed",
        )
        if "ED" in names:
            check(
                abs(names["ED"]["x0_mm"] - 97.0) < TOL
                and abs(names["ED"]["x1_mm"] - 208.0) < TOL,
                "gen_east_clean: ED region read as %.2f..%.2f, expected 97.00..208.00"
                % (names["ED"]["x0_mm"], names["ED"]["x1_mm"]),
            )

    # 5. The headline number, so a change to it has to be deliberate: Distribution's
    #    band is ~49 HP of a 52 HP panel, not the ~29 HP an anchor sweep reports.
    if dist and "error" not in dist:
        content_hp = dist["content_span_mm"] / MM_PER_HP
        anchor_hp = dist["anchor_span_mm"] / MM_PER_HP
        check(
            abs(content_hp - 48.75) < 0.05,
            "gen_sands_distribution: content %.2f HP, expected 48.75 HP" % content_hp,
        )
        check(
            abs(anchor_hp - 28.80) < 0.05,
            "gen_sands_distribution: anchor span %.2f HP, expected 28.80 HP" % anchor_hp,
        )

    # 6. Reporting the skips is part of the gate: an unmeasured generator must say why.
    check(
        all(w for _, w in skipped),
        "a skipped generator was reported with no reason",
    )

    if fails:
        print("band-content measure: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    print(
        "band-content measure: OK (%d panels measured, %d with a code-hosted region "
        "past their anchors, %d generators not measured)"
        % (len(rows), len(KNOWN_UNANCHORED), len(skipped))
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
