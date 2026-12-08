# CC prompt — the container owns a band's widget overhang

Small, mechanical, one behaviour change (a 2.7 mm shift). Goes to `feat/fold-panel-arc`:
this is fold container and band work, which CLAUDE.md's one exception sends to the arc.

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b fix/band-left-overhang
```

## The bug

Rodney, in Rack on the Sands fold (2026-12-08): the Distribution band's lane-focus buttons
overlap the Macro host band's probability-out jacks.

Measured, not guessed:

- The focus button is **5.4 mm** wide (`b->box.size = mm2px(Vec(5.4f, 5.4f))`,
  `src/ui/SandsDistributionBuild.hpp` ~line 187) and is placed by its **centre** at
  `FOCUS_X = 12.5`.
- Distribution declares `ORIGIN_MM = FOCUS_X` (`src/SandsDistributionBandGeometry.hpp:58`).
  So **2.7 mm of the button sits left of the band's declared origin**.
- The container tiles bands at their declared widths, so those 2.7 mm land on the Macro
  host's last prob-out jack. That jack is 7.8 mm wide, so the button covers about a third
  of it.

The two bands meet edge-to-centre. Macro's right side is an **edge** —
`COL_BOUND_MM = PROB_OUT_X + LOR_JACK_R_MM` (`src/SandsMacroHostBandGeometry.hpp:71`), with
a comment explaining the choice. Distribution's left side is a **centre**.

## The ruling (Rodney, 2026-12-08)

Two fixes were put to him. He chose the second.

1. Make `ORIGIN_MM` the leftmost content EDGE. Rejected: it fights
   `test/lint_dist_band_geometry.py`, which asserts `ORIGIN_MM` equals the leftmost
   authored **SVG anchor**, plus three `static_assert`s in the geometry header. That lint
   exists to catch the 42 HP defect (a band double-counting its inset) and reads the SVG,
   which is what makes it cheap and reliable. Teaching it every leftmost widget's
   half-width gives that up.

2. **The container accounts for the overhang when tiling.** Bands keep declaring origins as
   anchors, so the SVG stays the authority and the lint and asserts are untouched.

## THE TRAP, read this before you write a line

`FoldPlacementCore.hpp:113` rejects any **gap** between bands:

```cpp
if (p.x1Px < p.x0Px) return false;
if (... && std::fabs(placements[i + 1].x0Px - p.x1Px) > 0.01f) return false;  // a gap or overlap
```

So the overhang **cannot** be inserted as spacing between bands. It has to ride inside the
band's declared width, with the band's content offset right by the same amount. Tiling stays
gapless; the band simply owns 2.7 mm more space and starts its content 2.7 mm in.

A fix that adds a gap will pass a quick look in Rack and fail that check.

## What to do

1. **One copy of the size.** `5.4f` is a literal in `SandsDistributionBuild.hpp`. Put
   `FOCUS_SIZE_MM = 5.4f` (and a `FOCUS_HALF_MM`) in
   `src/SandsDistributionBandGeometry.hpp` and have the builder set `box.size` from it, so
   the geometry and the widget cannot drift. Do NOT change `ORIGIN_MM`.

2. **Declare the overhang.** Add a left-overhang field to `FoldBandDescriptor`, defaulting
   to `0.f`, so every other band is unaffected by construction. Distribution sets
   `FOCUS_HALF_MM`.

3. **Width.** `FoldContainerWidget::enabledSpecs()` (`src/ui/FoldContainer.hpp:152`) fills
   `fb.extentPx = b->contentExtentPx()`. The overhang must be included in what the placement
   core tiles — either inside `contentExtentPx()` or added at that assignment. Pick one and
   say which in the report; do not do both.

4. **Content offset.** `FoldBand::place(hostMW, x0Px)` (`src/ui/FoldBand.hpp:159`) must pass
   `x0Px + overhangPx` as the content origin, so stations still resolve from the leftmost
   anchor. Everything downstream (`siteFromBand`, the clipped SVG art) rides on that one
   origin, so this is the only place it changes.

5. **A gate.** The two rules that make the naive fix wrong are the no-gap assertion and the
   `ORIGIN_MM == leftmost anchor` lint. Add a test that pins them TOGETHER: with
   Distribution's overhang set, assert the placement core still tiles gaplessly AND that
   Macro's `COL_BOUND_MM` no longer falls inside Distribution's first widget. Rack-free —
   it is arithmetic over the two geometry headers. Verify it FAILS with the overhang at 0
   and passes at 2.7, and say so in the report.

## What NOT to do

- Do not change `ORIGIN_MM`, the three `static_assert`s in the geometry header, or
  `lint_dist_band_geometry.py`. Keeping them is the point of the chosen option. If you
  think one must change, stop and say why instead.
- Do not touch `src/SandsMacroHostBandGeometry.hpp`. Macro's bound being an edge while its
  origin is an anchor is the same asymmetry, but on the container's left margin it is
  cosmetic, not a bug. It can follow once this shape is proven.
- Do not add a gap between bands (see THE TRAP).
- No backward compatibility for saved patches — the band width changes and that is fine.

## Verification

- `RACK_DIR=... bash test/run_all.sh` — the full battery, including the new gate.
- `python3 test/audit_anchor_bind.py` and `--check-wiring`: all 14 modules consistent, the
  6 goldens unchanged. No anchor moves here, so a golden change means something went wrong.
- `python3 test/lint_dist_band_geometry.py` must still pass **unchanged**.
- State the before/after numbers: Distribution's declared width, and the gap between Macro's
  `COL_BOUND_MM` and Distribution's first widget's left edge (should go from −2.7 mm to 0).

**Needs Rack feel-test (the human's):** the focus buttons clear the prob-out jacks, and
nothing else on either band moved relative to its own panel art.

## Not in scope

The Distribution band still has no distribution visualiser to edit — that is
`CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS.md`, a separate piece of work. This prompt is
only the overlap.
