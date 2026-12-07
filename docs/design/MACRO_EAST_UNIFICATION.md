# Macro and East: one feed, one store model, and the duplication between them

Companion to `MACRO_EAST_DIVERGENCE_REVIEW.md`, which found why Macro's lane window sticks
at 16. This one says what to do about it, and audits what else the two modules duplicate.

Rodney, 2026-12-07: "At this point is it better to deprecate macro and start a new version
by copying east, making per lane stuff global and adding sends?"

## Short answer: no, and here is the measurement

| | lines |
|---|---|
| Macro, its own (`StraitsSandsMacroVisual.{cpp,hpp}`) | 1,699 |
| East, its own (`StraitsEastSandsVisual.{cpp,hpp}`) | 2,580 |
| Already shared (editor, feed, gesture core, window core) | 2,381 |

A rewrite from East re-derives 1,699 lines — 39 ports, 49 knobs, sends, persistence, the
fold band, the shared builders unified in step 2 §1 — to fix an asymmetry that is one
function and one store choice. The divergence feels larger than it is because it cost four
days, not because it is wide.

What it is worth doing instead is making the divergence impossible to reintroduce, because
the reason this bug survived four rounds of fixes is that nobody could see it. Two functions
of the same shape, maintained separately, drift. One function with a scope parameter cannot.

## Part 1 — collapse the two feeds (this is the bug fix)

`feedMacroEditor` and `feedEastEditor` are structurally identical: a bars block, a per-lane
block, a range-strip block, in that order. Everything that differs is a lens and a slot
resolver.

| | Macro | East |
|---|---|---|
| prob lens | `SandsProbView::forMacro` | `forEast` |
| bar voice | `slot(viewVoice + 1)` | `mono()` or `slot(vs + 1)` |
| lane window | `effectiveLaneLor(repSlot, …)` always | `mono ? effectiveMonoLaneLor : effectiveLaneLor` |
| lane preview | `effectiveLanePreview(repSlot, …)` | the matching mono/poly pair |
| playhead | `macroLaneDisplay` | `laneTick_[l]` or `laneTickV_[pv][l]` |
| range strip | `effectiveMacroRowLor` (global row) | `effectiveVoiceLor(viewVoice)` |
| inert gate | **none** | present |
| lane count | `POLY_LANES` | `EAST_LANES` |

Only two of those are real role differences — the lens and the range-strip source. The rest
is Macro missing what East has.

**The fix is one function**, `feedSandsEditor(ed, m, viewVoice, scope)`, where `scope`
supplies the lens, the slot resolver, the range-strip source, the lane count, and whether an
inert state applies. Macro and East become two scope values.

**Inside that collapse, Macro's slot resolver is the bug.** Today Macro reads
`slot(macroLaneRepVoice() + 1)`, and `macroLaneRepVoice()` starts at `v = 1` and falls back
to `1`, so the resolved slot is never the mono row. With no poly expander nothing writes that
row and the editor shows its `kDefaultPatternLen` seed of 16 forever. Macro's resolver must
fall back to the mono row when there is no poly voice, the way East's does.

### DECIDED — Rodney, 2026-12-07

> "On the inert gate they should use the same function with a parameter if necessary. Both
> should default to poly=1 i.e. 1 voice only if no straits is attached. No case for separate
> behaviour on this point. Only difference being macro global lor."
>
> "Both should have same lor defaults in a fresh state."

So:

1. **One inert function, shared.** Not East's copy plus a new Macro one. It keys on the
   voice count, not on the expander pointer:
   `inert when viewVoice >= effectiveVoiceCount`, with
   `effectiveVoiceCount = 1 + numPolyVoices` — one voice (V1/mono) when no Straits is
   attached, 1 + N when it is. Today `numPolyVoices` defaults to 0
   (`SequencerEngine.hpp:228`, "0 = mono only") and is set only by
   `MonsoonStraitsExpander.cpp:321` and `StraitsBase.cpp:715`, so the count arithmetic is
   the thing that changes, not East's observable behaviour.
2. **Macro gets the same gate.** Macro's bars are per-voice (`barVoice = slot(viewVoice+1)`),
   so a V2+ tab with no Straits currently draws bars for a voice that does not exist. Same
   hole as East's, one row down, and it renders as plausible data rather than an empty grid.
3. **Only the global LOR differs between the two tiers.** Everything else in the feed is
   shared.
4. **One fresh-state LOR default.** There are three today:
   `SandsLaneWindowCore::length = kPatternLengthCap` (32), the engine's per-voice rows at
   `kDefaultPatternLen` (16, `SequencerEngine.cpp:212`), and `globalLor[21] = {0}`. They
   become one value. Matching East means `kDefaultPatternLen`; `SequencerEngine.cpp:189`
   records a deferred round to move that to the cap, which is a separate call and not this
   task's to make.

### The test that was missing

Every fix so far tested one stage and passed: the store round-trip, the gesture reducer, the
grab zone. None crossed the boundary where the write and the read stop being the same cell.
The gate here is: **drive a commit on Macro, in a patch with no poly expander, and assert the
value the Macro feed reads back.** It fails today and passes after.

## Part 2 — the store model

### DECIDED — Rodney, 2026-12-07: option C

> "Option c sounds like it better aligns the modules than a or b"

Give Macro's lane LOR the shape Macro's own voice-range row already has. The range strip does
not go through any publish bridge — it reads

```cpp
void effectiveMacroRowLor(int& L, int& O, int& R, LaneDir& d) const {
    L = macroVoiceLor_[LOR_LEN] + voiceLorCvMacro_[LOR_LEN];
    ...
    lorRowClamp_(L, O, R);
}
```

an engine-side base, a CV delta, one accessor, no gates, write and read on the same cell.
Macro's lane LOR never got the equivalent. It gets one: a `macroLaneLor_[7][3]` base in the
engine, its CV delta, and `effectiveMacroLaneLor(lane, …)`. The commit writes the base, the
feed reads the accessor, and the populate loop stays where it is, fanning the authored value
out to the per-voice rows **for playback** rather than for display.

This keeps the inheritance property that option B loses (a voice appearing later is fanned to
from the authority) and removes all three gates from the display path. It is not a new
design — it is the pattern already working one row above, inside the same module.

The sharper statement of the bug: Macro's range row and Macro's lane windows are built two
different ways, and only one of them works.

The options as they stood:

"Global" currently means *a second array that everyone reads through a publish bridge*:
`setGlobalLor` writes `editor.globalLor[21]`, the display reads `lorStore_`, and the only
link is `publishGlobal` → `macroBase` → the populate loop gated on `MACRO_SOLE` and bounded
by `effPolyVoices`. `globalLor` is zero-initialised and never seeded, while the per-voice
rows seed at 16, so the two disagree from the first frame.

It could instead mean *a write that fans out to the per-voice rows*:

- `globalLor[21]` disappears, and its zero seed with it.
- The publish bridge disappears, and with it the `MACRO_SOLE` gate and the `effPolyVoices`
  bound — the three things that swallowed the value.
- Macro's read path becomes East's, which makes Part 1 nearly free.
- Persistence loses an array instead of gaining one.
- `NO BACKWARD COMPATIBILITY FOR SAVED PATCHES` means there is no migration to write.

The cost: global LOR CV then applies per voice at the fan-out rather than once at the
publish. That is arguably more correct, but it is a behaviour change and it is Rodney's call.

Do Part 1 first either way. Fix the read before changing the write, so the write can be
watched working.

## Part 3 — the duplication audit

Function-level comparison of the two modules, by normalised body similarity. 41 functions in
Macro, 55 in East, 18 sharing a name.

### Tier 1 — identical, no parameter at all (4)

| function | similarity |
|---|---|
| `rowY` | 100% |
| `onRemove` | 100% |
| `onExpanderChange` | 100% |
| `dataToJson` | 100% |

Pure duplication. One copy, shared.

### Tier 2 — identical but for one constant or type (6)

| function | similarity | the only difference |
|---|---|---|
| `toggleSubpanel` | 86% | `macroSeatingFamily` vs `eastSeatingFamily` |
| `onDragEnd` | 80% | the `dynamic_cast` target type |
| `dataFromJson` | 80% | — |
| `snapState` | 75% | the module type |
| `hasSubpanel` | 75% | the seating family |
| `getMonsoon` | 67% | **one is `const`, the other is not** |

`getMonsoon` is the warning. Two copies of a three-line function that have already drifted
on a qualifier. Every one of these is a template parameter or a constant, not a behaviour.

### Tier 3 — the port id formulas (5, plus one aliased pair)

Both headers define the same arithmetic over their own enums:

```cpp
dirDispId(lane)      -> DIR_DISP_START + lane          // identical in both
dirModId(lane)       -> DIR_MOD_START  + lane          // identical in both
cvId(lane, col)      -> CV_START + lane*4 + col        // identical in both
vlCvId(item)         -> VLOR_CV_START + item           // identical in both
vlorDirModId()       -> VLOR_DIR_MOD                   // identical in both
```

plus `attenId(lane, c)` and `attenDispId(lane, col)` — the same `ATTEN_START + lane*4 + col`
under two names.

This is the duplication class the fold arc exists to remove, and it is about to matter
again: the fold container maps a band's jacks as `kMacroHostInBase + macroCvId(...)`, and
step 3's East surface will need the identical mapping over East's enum. Shared formulas
taking a base make the container's mapping one function for both tiers instead of two.

### Tier 4 — genuinely different, leave alone (2)

| function | similarity |
|---|---|
| `step` | 35% |
| `flushSpreadArcs` | 25% |

These encode the real role split (global vs per-voice, sends source vs receiver). They
should differ.

`appendContextMenu` sits at 52% — partly shared scaffolding, partly role-specific entries.
Worth splitting the shared half out when Tier 1 and 2 are done, not before.

### Totals

15 functions and 5 id formulas are duplicated where a parameter would do. Two functions
differ for real reasons.

## Part 4 — order of work

1. **Part 1, the feed collapse plus Macro's slot-resolver fix.** One task, one fail-then-pass
   test. This is the bug.
2. **Tier 1 and Tier 2 of the audit.** Mechanical, no behaviour change, provable by the
   wiring goldens staying unchanged. Doing it after Part 1 means the shared base already has
   a reason to exist.
3. **Tier 3, the id formulas.** Do this before step 3's East tier surface, so the container
   maps both tiers through one set of formulas rather than two.
4. **Part 2, the store model**, once Rodney has ruled.
5. `appendContextMenu`, and the lanes 5/6 drop recorded as Finding 4 of the review.

## What this does not change

Step 3's `EastTierSurface` retype stands as specced. It is what lets a container present
East's surface, and nothing above alters it. Sends stay Macro-only and are untouched by any
of this.
