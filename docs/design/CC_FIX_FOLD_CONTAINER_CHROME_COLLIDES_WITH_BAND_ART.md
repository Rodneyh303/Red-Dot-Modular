# The container's chrome and the Macro band's art occupy the same millimetres

Measured 2026-12-04 on `feat/sands-macro-host-lane-display`, after the Macro host band
started painting its own panel. Not fixed here: every option is a layout call, and the
instruction was to get the thing working and iterate.

## What changed underneath the chrome

`ContainerWidget` draws a header rule at `fold::kHeaderMm` = 24 mm, a footer rule 8 mm from
the bottom, and `SandsFoldWidget::drawChrome` writes "SENDS · FOLD" at y = 12 mm. All of that
was written when the bands painted nothing, so the top 24 mm was the container's to use.

The Macro host band now paints from 3 mm to 113 mm.

## The three overlaps, in panel mm

| | span |
|---|---|
| container header rule | y = 24.0 |
| container title text | 10.8 .. 13.2 (y = 12, font 2.4, middle-aligned) |
| band: voice tab band | 3.0 .. 13.0 |
| band: editor tab-band strip | 8.0 .. 13.0 |
| band: editor recess | 14.0 .. 110.0 |
| band: left control well | 11.4 .. 113.0 |
| band: lane 0's direction cell | 19.6 .. 31.4 |
| band: LOR strip jacks (r 3.9) | 12.6 .. 20.4 |

**1. The container title is half painted over.** It spans 10.8..13.2; the control well's top
edge is 11.4 and the well is an opaque fill drawn after `drawChrome`. The lower 1.8 mm of a
2.4 mm line of text goes under it. Not hidden — clipped, which looks worse than absent.

**2. The header rule crosses lane 0's direction cell.** The rule is drawn before the band art,
so the well (1.5..94 mm x) and the editor recess (97..208) paint over it. The right-hand strip
— direction, dir-mod and prob-out columns, roughly 208..248 mm — has no painted backing, by
design: it has none on the standalone panel either. So the rule stays visible there and runs
straight through the first direction cell at 19.6..31.4.

**3. The title and the voice tabs share the band.** Different x today (title at 4 mm, tabs from
97 mm), so they do not touch. Worth knowing before anything moves horizontally.

## What is NOT wrong

The band dividers run from `headerPx()` to the footer and are drawn after the band art, but
they sit at band BOUNDARIES, so they do not cross a band's own content. `placementDividerX`
is doing the right thing.

## Options, none picked

- **Shrink `kHeaderMm` to 0 for this container and move its title.** The bands own the top of
  the panel now. There is no room at the top for container chrome, and pretending there is
  produces exactly the two overlaps above. The question is where the title goes: 113..128.5 mm
  is the only free strip and the Sands helix is in it (113.5..128).
- **Shift the bands down by the header.** Breaks the convention all three band geometries
  state deliberately — "vertical is NOT origin-relative, y is panel mm throughout" — and moves
  the lane ladder away from the standalone panels it is shared with. The ladder is the one
  thing that must not move.
- **Reclaim height from the artwork**, which was the direction suggested: move or shrink the
  helix and the Sands mark on the new container panel. That frees the bottom strip, which
  helps the title but not the header rule.
- **Draw the header rule in segments**, skipping any band whose content reaches above it. Fixes
  overlap 2 only, and if every band reaches above 24 mm the rule disappears entirely — which
  may be the correct answer, but it is still a layout decision rather than a bug fix.

## Measurement

`kHeaderMm` and `kFooterMm` are in `src/ui/FoldBandLayoutCore.hpp`. The band spans are
`WELL_TOP_MM`, `WELL_BOT_MM`, `TAB_TOP`, `LANE_TOP`, `ED_H`, `laneCentreY`, `RANGE_ROW_Y` and
`LOR_JACK_R_MM` in `src/SandsMacroHostBandGeometry.hpp`; the title's position is in
`SandsFoldWidget::drawChrome` (`src/SandsFold.cpp`).
