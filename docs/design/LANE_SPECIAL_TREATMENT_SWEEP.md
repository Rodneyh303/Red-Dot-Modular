# Lane special-treatment sweep — engine and display, probability generation to distribution

Rodney, 2026-12-08: *"With the clear knowledge that on the generation side macro and east
differ only in global vs per voice control and sends direction (mod routing) can you seek out
in the c++ codebase any more special treatment both engine and display for probability
generation all the way to distribution?"*

This is that sweep, run on master at `55183cb8` after the 2026-12-07/08 arc closed out the
STRND permutation, the TAPLANE tables, `monoFinalSrc`, the `lane > 4` guards and the
five-lane loops.

Method: five shapes, each grepped across `src/` (excluding `src/deprecated/`), and every hit
read against the store or enum it indexes rather than judged by its name.

1. loops bounded at 5 over lane data
2. arrays sized 5 in lane contexts
3. `switch (lane)` with fewer than seven cases
4. comments asserting a lane law
5. mono (V1 / slot 0) special-cased in probability generation

---

## Clean — checked and correct

**No five-bounded lane loops remain.** The two `for (… < 5 …)` hits are genuine five-element
things: `MonsoonWidget.cpp:1389` iterates the five CV1 assign modes against a five-name array,
and `WarpCurvePopup.hpp:447` iterates the five warp stage knobs (tilt, level, mass, gap
location, gap size) against a five-element spec. Both match their data.

**No five-wide lane arrays remain.** The `[5]` hits are index-5 accesses — `cv3Lane[5]` is Q
Mix, `big6Lane[5]` is q-mix level, `lorStore_[0][5]` is VARIATION — plus genuine maths
constants: the Gaussian copula's rational-approximation coefficients, `kDepthDetents`,
`kCalSixteenths`.

**`SandsDistributionExpander.cpp:312`'s `glob[5]` is not a lane.** `distGlobalDelta` is
`[LANES][DPARS]` with `LANES = 7` and `DPARS = 8` (`WarpF.hpp:645-751`); the `[5]` indexes a
warp parameter within a lane's row.

**Mono-as-anchor is not special treatment.** The mono path owns `sumZ`,
`cachedRhythmDraw`, `field`, `matches` and `patternRhythmAt`, and the voice path calls into
it. That is the design — `applyPoly` interpolates each voice's draw toward the V1 anchor —
not a lane or voice exception. All seven lanes go through `PhiInv` into z-space; accent,
variation and legato are computed inside `recomputeEffectiveRhythm` because they are in the
rhythm family, not because they are excluded.

---

## FIXED here — two comments that assert a false law

Both were found by shape 4 and verified against the code they describe. Neither changes
behaviour; both were the kind of claim that survives a renumber and misleads the next reader,
which is precisely how the STRND table lasted through two migrations.

### `SequencerEngine.hpp:857` — "VAR/LEG are mono-only"

The unified LOR storage comment read:

> editorLane 0..6 = MEL,OCT,QMIX,REST,ACC,VAR,LEG (**poly uses 0..4; VAR/LEG are mono-only**)

False since the sands consolidation. `MonsoonExpanderManager.cpp:640` writes the per-voice
LOR for `PL_VARIATION` and `PL_LEGATO` through `VARLEG_LANES`, and
`lint_poly_lane_coverage.py` requires every `PL_*` lane to reach `splitWriteLane`.

### `Monsoon.hpp:1627` — "5 lanes → row stride 20"

Self-contradicting. Line 1625 already says "stride POLY_LANES (seven)", then:

> laneCol spans lane*4+col over **5 lanes → row stride 20** for macroAtten (was 16).
> **lane 0..4**, item/col 0..3, v 0..15.

The store is `macroAtten[448]` = 16 × 7 × 4 and the accessors index `v*28 + laneCol`
(`Monsoon.hpp:1004, 1655-1656`). The stride is 28 over seven lanes. A correction had been
added above the old text without removing it.

---

## FOUND, not fixed — `arcLane` is a hybrid numbering (Rodney's call)

`StraitsLaneExpander.hpp:69` declares `int arcLane; // 0=REST, 1=ACCENT, 2=QMIX`. The five
descriptors (`StraitsLaneExpander.cpp:47-72`) set:

| lane | `arcLane` | `PL_*` | agree? |
|---|---|---|---|
| REST | 0 | 3 | **no** |
| ACCENT | 1 | 4 | **no** |
| QMIX | 2 | 2 | yes |
| VARIATION | 5 | 5 | yes |
| LEGATO | 6 | 6 | yes |

Three of five carry `PL_*` ids and two carry a legacy private order. That is the STRND
signature exactly: a five-wide set widened by appending the new two in the NEW order while the
original entries kept the OLD one.

**It is not a live fault.** `arcLane` is consumed only by the mod-arc switches in
`StraitsLaneExpander.cpp:134,154` and `MonsoonStraitsExpander.cpp:98`, which use the same
hybrid mapping, and by the panel sort comparators in `StraitsBase.cpp:925,999`, which only
order. It is internally consistent.

**It is a live hazard.** The ids *look* like `PL_*` because 2, 5 and 6 match, so a reader has
every reason to pass a `PL_*` lane in. Do that and `PL_MELODY` (0) hits `case 0` and silently
returns REST's value — the same class of wrong-but-plausible result the STRND table gave.

**Why I did not change it.** `StraitsBase.cpp` sorts the lane panels by `arcLane`, so
renumbering REST to 3 and ACCENT to 4 changes the physical left-to-right panel order:
currently REST, ACCENT, QMIX, VAR, LEG; under `PL_*` it becomes QMIX, REST, ACCENT, VAR, LEG.
That is a visible layout change, not a refactor, and it is Rodney's call.

Three options when he wants it:

1. **Renumber to `PL_*`** and accept the panel reorder. Removes the hazard outright. Needs a
   Rack look to confirm the new order is wanted.
2. **Keep the order, split the field.** Add an explicit `sortRank` for the panel order and
   move `arcLane` to `PL_*`. No visible change; two fields where there was one.
3. **Keep it and rename.** `arcLane` → `straitsLaneIdx`, with the switches taking that type.
   The hazard becomes hard to trip by accident, and the comment stops implying `PL_*`.

Option 2 is the one that fixes the hazard with no behaviour change. A lint pinning the five
values would freeze the hybrid rather than resolve it, so none is proposed.

---

## Still open from earlier, unchanged by this sweep

- **`MonsoonSandsVisualExpander`** is retired (header says so, model `nullptr` at
  `plugin.cpp:122`, never registered) and carries same-shaped id formulas on a `*3` stride
  against its own grid. CC's tier-ids report reached the same conclusion independently.
  Deleting it outright is still the open question rather than widening its five-lane SPR enum.
- **`src/deprecated/StraitsWestSandsVisual.cpp`** cannot compile at all — it includes
  `dsp/managers/PolyVoiceSandsParameterManager.hpp`, which no longer exists. The plugin-TU
  smoke skips `src/deprecated/`, so nothing catches it. It is dead either way; deleting it
  would make that explicit.
