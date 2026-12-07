# Macro and East: where the two surfaces diverge, and why Macro's lane window sticks at 16

Rodney, 2026-12-07: "Given how similar they are ... are the macro and east classes too
dissimilar? ... Should we do a review of the two classes + widgets to see if they differ in
aspects they shouldn't?"

Yes. They differ in one place that matters, and it is the cause of the lane-length bug.

This review is Rack-free: every claim below is a line of code, and the one inference from
the Rack log is marked as an inference.

## The short version

East reads the mono arrays on the V1 tab and the per-voice arrays on a V2+ tab, and refuses
to draw a V2+ tab when there is no poly expander. Macro does none of that. Macro always
reads a per-voice row, including on V1, because `macroLaneRepVoice()` cannot return the mono
slot. With no poly expander in the patch, nothing writes that row, so the Macro editor shows
the row's seed — `kDefaultPatternLen`, which is 16 — and keeps showing it no matter what is
dragged or committed.

East cannot have this bug. Its read and its write are the same cell.

## Finding 1 — Macro's editor reads a row nothing writes

`SandsEditorFeed.hpp:111` says it outright, in a comment written when the East feed was
split out:

> NOT Macro's with a different lens. East has TWO full paths -- the V1/mono tab reads the
> mono arrays (effectiveMonoLaneLor, laneTick_, laneSign_) and a V2+ tab reads the per-voice
> ones (effectiveLaneLor, laneTickV_, polyLaneSign) -- and an INERT state Macro has no
> equivalent of: without a poly expander a V2+ tab has no voice to show, so the surface says
> so instead of drawing an empty grid.

East acts on that:

```cpp
const bool polyAvailable = m->expanderManager.cachedPolyVoiceExpander != nullptr
                           && eng.numPolyVoices >= 1;
if (!polyAvailable && viewVoice >= 1) { ed->inert = true; ... return; }
```

`feedMacroEditor` has no branch and no guard. It reads one row for every lane:

```cpp
const int  repVoice = eng.macroLaneRepVoice();
const auto repSlot  = dotModular::VoiceResolver::slot(repVoice + 1);
eng.effectiveLaneLor(repSlot, eng.strandLaneId(l), ownLen, ownOff, ownRot, ownDir);
```

and `macroLaneRepVoice()` (`SequencerEngine.hpp`) starts its search at `v = 1` and falls back
to `1`:

```cpp
int macroLaneRepVoice() const {
    for (int v = 1; v < kVoiceSlots; ++v)
        if (!eastOwnsElement(v, dotModular::Element::voiceLane())) return v;
    return 1;
}
```

`VoiceResolver::slot(1).v == 0` is the mono row, so `slot(repVoice + 1)` has `.v >= 1`
always. **The Macro editor can never display the mono row.**

Meanwhile the only writer of those per-voice rows under Macro is the populate loop inside
`if (topo.config == MACRO_SOLE)` at `MonsoonExpanderManager.cpp:960`, which runs

```cpp
for (int v = 1; v <= effPolyVoices; ++v)
    engine.polyLenERef(VoiceResolver::slot(v + 1), LaneId{lane}) = ...
```

with `effPolyVoices = clamp(engine.numPolyVoices, 0, polyOutCap)`
(`MonsoonSandsManager.cpp:160`). At `numPolyVoices == 0` the loop body never executes and
row `.v = 1` keeps whatever it was seeded with at `SequencerEngine.cpp:212` —
`kDefaultPatternLen`, 16.

Macro's authored value does reach the engine in that config, but it goes to the **mono
strand**, via `setStrand(StrandWriter::MACRO, STRND[lane], ...)` in the same block. The
editor does not read the mono strand. So the value is written to one cell and read from
another, by construction, in any patch without a poly expander.

### The inference from the log

The 2026-12-06 diagnostic run shows `publish lane=N base=0 cv=0 macroBase=0.0` for all seven
lanes, with `hasMacro` true by then, and the feed reporting `ownLen=16` throughout.

If the populate loop had executed it would have written
`clamp(round(0.0), 1, kLaneLengthMax) == 1` into the row, and the editor would have shown a
one-step window. It showed 16. So the loop did not execute, which means `effPolyVoices == 0`
in that patch.

One probe confirms it: print `engine.numPolyVoices` and `effPolyVoices` once per publish.

## Finding 2 — Macro has two stores where East has one, and the second is never seeded

East's LOR is per-voice. Its commit writes `setLorBase(slot, bank, c, v)` and its feed reads
the same array. One cell, seeded at `SequencerEngine.cpp:212`.

Macro's LOR is global. Its commit writes `setGlobalLor(lane, c, v)` into
`Monsoon.hpp:1020`:

```cpp
float globalLor[21] = {0};   // 7 poly lanes x 3
```

Zero — never seeded to a default, so a fresh module holds a length of 0, which is not a legal
length (the minimum everywhere else is 1). The per-voice rows hold 16 at the same moment.
The two are bridged only by `publishGlobal` -> `macroBase` -> the populate loop of Finding 1.

`getGlobalLor` has four readers in `src/` (the publish, a diagnostic, a snapshot, and the
standalone's editor seed at `StraitsSandsMacroVisual.cpp:353`). `getLorBase`/`setLorBase`
have 21. The global store is the thinner path and the one with the gap in it.

Note the standalone's editor seed reads the same zeros:

```cpp
lane.length = std::max(1, (int)std::round(mm->getGlobalLor(l, 0)));   // == 1 on a fresh module
```

## Finding 3 — both commits refresh a field nothing in the gesture path reads

Both `onLorCommit` handlers end by writing the editor's cache:

```cpp
ed->currentState.lanes[lane].length   = std::max(1, L);
ed->currentState.lanes[lane].offset   = O;
ed->currentState.lanes[lane].rotation = R;
```

`SandsLaneWindowCore` keeps two triples: the EDIT values (`length`/`offset`/`rotation`) and
the DISPLAY values (`dispLength`/`dispOffset`/`dispRotation`). The hit test classifies
against `startBar()`/`endBar()`, which are the display pair, and the press seeds the reducer
from the display pair:

```cpp
prs.win[0] = currentState.lanes[lane].dispLength;
```

So the commit's local refresh writes a triple that neither the drawing nor the next press
consults. It is dead on **both** panels, so it is not the Macro/East asymmetry — but it does
mean neither surface can mask a broken store round-trip locally, and Macro's comment claiming
it refreshes "so the display tracks the committed value" is wrong about which pair it sets.

## Finding 4 — Macro silently drops two lanes

```cpp
if (lane < 0 || lane > 4) return;   // SandsMacroVisualBuild.hpp
```

VARIATION and LEGATO never commit on Macro. East bounds at `EAST_LANES` and commits all of
them. This matches the "only MEL/OCT/REST/ACC/QMIX have a global LOR" note, so it may be
intended, but nothing states what a user dragging those two lanes is supposed to see. They
currently drag and the drag is discarded without feedback.

## What is NOT the difference

Four candidates were ruled out by reading, and all four are shared code that East exercises
identically:

- **The END grab zone.** `windowEdgeW` and `classifyWindow` are shared. East extends its
  windows with the same one-cell zone, so the zone cannot be the cause. The widening in
  `d80de65b` is a usability change, not a fix, and should not be counted as one.
- **Offset dependence.** `grabOff` cancels algebraically in `endLen`, so a window at offset
  16 extends exactly like one at offset 0.
- **A stall at the ring edge.** The lane move already uses the unbounded `rawStepIndexAt`
  (bug 13, already fixed).
- **Edit permission.** Macro's `laneEditBlockedFn` returns false unconditionally; East's is
  the restrictive one. Macro is the more permissive surface.

## What to do, in order

1. **Confirm Finding 1 with one probe** — `engine.numPolyVoices` and `effPolyVoices` once per
   publish. Everything below depends on that number being 0.
2. **Decide what the Macro editor should show in a mono patch.** Two options, and this is a
   design call, not a code call:
   - Macro's lane window reads the mono strand when there is no poly voice, mirroring East's
     two-path feed; or
   - Macro declares an inert state the way East does, and says the patch needs a poly
     expander.
   The first keeps Macro usable standalone, which is how it ships today, so it is probably
   the right one — but it should be written down before it is built.
3. **Seed `globalLor` to the same default as the per-voice rows**, or state that 0 means
   "not authored" and make every reader honour that. Right now it is neither.
4. **Decide whether Macro should keep a second store at all.** If the per-voice rows are
   authoritative, the global row is a cache and should not be the commit target.
5. Then re-test the lane drag. Findings 3 and 4 are separate and can follow.

## A note on method

Three fixes have now been made against this bug by surfaces that each tested green: the
store round-trip, the gesture reducer, and the grab zone. None of them was the cause. Each
test was correct about the stage it covered; none of them crossed the boundary where the
write and the read stop being the same cell. The test that would have caught this is one
that drives a commit on Macro and asserts the value the Macro feed reads back, in a patch
with no poly expander.
