# Probability-lane indexing — one index, and it is the UI order

Rodney, 2026-12-09: *"It would be nice if we could unify probability lane indexing and move
to a single index everywhere, reflecting the ui order which is the key one we need."*

## The short answer

That index already exists, and it already is the UI order.

```
0 MELODY   1 OCTAVE   2 QMIX   3 REST   4 ACCENT   5 VARIATION   6 LEGATO
```

`LaneMapping.hpp` declares it (`SandsLaneNames::EDITOR_LONG`), it is exactly what the editor
shows top to bottom, and `PL_*` / `STRAND_*` / the editor lane are all the same number. The
lane/strand identity law is stated in that header and guarded by `static_assert`s on
`lorStoreBank` plus `test_lane_strand_identity`.

Every live store is seven wide and indexed by this lane directly, checked rather than assumed:

| store | shape | indexing |
|---|---|---|
| `editor.globalLor` | 7 × 3 | `lane` |
| `editor.globalSpread[7]` | 7 | `lane` (`Monsoon.hpp:1160`) |
| `editor.macroAtten[448]` | 16 × 7 × 4 | `v*28 + lane*4 + col` |
| `editor.eastOwns[112]` | 16 × 7 | `v*7 + lane` |
| `lorStore_` | 16 × 7 × 3 | `[voiceSlot][editorLane][item]` |

So the work is not a migration. It is **finishing**: three things still disagree, and only
one of them is live.

---

## 1. The source of truth misdescribed itself — FIXED

`LaneMapping.hpp`'s opening comment still said *"There are two intentionally-different
orderings in play"* and then listed **four**, including a six-lane editor order from before
q-mix. Its own body, twenty lines further down, says the opposite: the bridge tables were
deleted *because they were identity*, and `lorStoreBank` is `return editorLane`.

The header that exists to settle this question was the loudest remaining voice for the old
orders. Rewritten to state the one index, with the four retired orders recorded as history so
a reader meeting one in the wild recognises it as a remnant.

---

## 2. Dead old-order code in live headers — DELETE (safe, mechanical)

`StraitsSandsMacroVisual.hpp` carries a param-id space in the **old** order that reads as
current. Every item below is verified to have no live caller.

**`SpreadParamId::SPREAD_*`** (line 97) — `SPREAD_REST = 0, SPREAD_MELODY, SPREAD_OCTAVE,
SPREAD_ACCENT, SPREAD_QMIX`. Old order, five wide, no VAR/LEG.

**`sprId(lane)`** (line 203) — maps a `PL_*` lane to those slots, and ends
`return SPREAD_ACCENT;` so **PL_VARIATION and PL_LEGATO both resolve to ACCENT's slot**.
Dead: the only references are in the retired `MonsoonSandsVisualExpander` and one comment in
`SpreadResolver.hpp`. Macro's spread is store-backed in `globalSpread[7]`, identity-indexed.

**`globalDnaId(lane, c)`** (line 122) — four blocks for seven lanes, in the old layout
(REST 0, MEL 3, OCT 6, ACC 9), with **PL_QMIX, PL_VARIATION and PL_LEGATO all falling through
to OCTAVE's block**. Dead: the 12 ids are store-backed and never `configParam`'d (the comment
at line 319 says so), and Macro's global LOR lives in `editor.globalLor`.

**`lorId(lane, c)`** (line 197) — wraps `globalDnaId`. Its only callers are in
`src/deprecated/StraitsWestSandsVisual.cpp`.

**`DIR_DISP_START`** is commented "4 lanes (MEL/OCT/REST/ACC)" while `dirDispId` uses
`sandsTierIds::laneId` over all seven. The comment is stale; check the reserved span is seven.

None of this can fire today. It is dangerous for the reason the STRND table was: it is
plausible, it is in a live header, and it encodes an order nobody uses. The enum slots were
kept because "renumbering the enum would shift every later id" — true, and the reason to do
it as one deliberate change with the golden wiring files as the check.

---

## 3. `arcLane` — the one live hybrid (RODNEY'S CALL)

`StraitsLaneExpander.hpp:69`, `int arcLane; // 0=REST, 1=ACCENT, 2=QMIX`:

| lane | `arcLane` | `PL_*` | agree? |
|---|---|---|---|
| REST | 0 | 3 | **no** |
| ACCENT | 1 | 4 | **no** |
| QMIX | 2 | 2 | yes |
| VARIATION | 5 | 5 | yes |
| LEGATO | 6 | 6 | yes |

Three of five carry `PL_*`; two carry a legacy private order. A five-wide set widened by
appending the new two in the NEW order while the originals kept the OLD one — the STRND
signature exactly.

Not a fault: its only consumers are the mod-arc switches in `StraitsLaneExpander.cpp:134,154`
and `MonsoonStraitsExpander.cpp:98`, which use the same hybrid, and the panel sort comparators
in `StraitsBase.cpp:925,999`, which only order. A hazard, though: three of five matching makes
the ids look like `PL_*`, so passing `PL_MELODY` (0) silently returns REST's value.

**Why it cannot just be renumbered.** `StraitsBase` sorts the lane panels by `arcLane`, so
`PL_*` numbering changes the physical left-to-right order from REST/ACCENT/QMIX/VAR/LEG to
QMIX/REST/ACCENT/VAR/LEG. That is a visible layout change.

Three options:

1. **Renumber to `PL_*`, accept the reorder.** Removes the hazard outright. The new order is
   also the UI order, so the Straits panels would then read left-to-right in the same order
   the editor reads top-to-bottom — arguably the point of this whole exercise. Needs a Rack
   look.
2. **Split the field.** Explicit `sortRank` for panel order, `arcLane` becomes `PL_*`. No
   visible change; two fields where there was one.
3. **Rename only.** `arcLane` → `straitsLaneIdx`, switches typed to it. Hazard becomes hard
   to trip; the hybrid stays.

Option 1 is the one that actually reaches "a single index everywhere". Option 2 reaches it in
code while keeping the panels where they are.

---

## Also blocking a clean sweep

- **`MonsoonSandsVisualExpander`** — retired (model `nullptr` at `plugin.cpp:122`, never
  registered), and the last live-looking reference to `sprId`. Deleting it removes a whole
  five-lane id space.
- **`src/deprecated/StraitsWestSandsVisual.cpp`** — cannot compile (includes
  `dsp/managers/PolyVoiceSandsParameterManager.hpp`, which no longer exists) and holds the
  only `lorId` callers. The plugin-TU smoke skips `src/deprecated/`, so nothing catches it.

Deleting both first makes items 2 and 3 smaller, because several of the dead ids lose their
last references.

## Suggested order

1. Delete `src/deprecated/StraitsWestSandsVisual.cpp` and `MonsoonSandsVisualExpander`
   (Rodney's call, both already retired).
2. Delete the dead old-order ids in `StraitsSandsMacroVisual.hpp`, in one change, with the six
   wiring goldens unchanged as the proof no live id moved.
3. Decide `arcLane`.

After those, "one index everywhere" is true without qualification, and a lint forbidding any
lane ternary that maps one order to another could pin it — the shape being
`(lane == 0) ? 3 : (lane == 1) ? 6 : ...`, which `globalDnaId` is the last live example of.
