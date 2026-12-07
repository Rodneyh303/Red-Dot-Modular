# CC prompt — Macro's lane LOR gets its own authority (option C)

Task 1 of the Macro/East unification. Fixes the "lane window stuck at 16" bug.
Task 2, the feed collapse and the shared inert gate, follows and is not this.

Background, read first: `MACRO_EAST_DIVERGENCE_REVIEW.md` for why, and
`MACRO_EAST_UNIFICATION.md` for what Rodney ruled on 2026-12-07.

## §0 Branch — this goes to master, not the arc

This is an engine fix, and CLAUDE.md puts engine fixes on `master` even while the fold/panel
arc is open: "A fix should not wait behind the arc."

```
git checkout master
git pull --ff-only
git checkout -b feat/macro-lane-lor-authority
```

Three of the four files this touches are byte-identical on `master` and on
`feat/sands-step2-fixup` today — `SandsEditorFeed.hpp`, `SequencerEngine.hpp` and
`Monsoon.cpp`. The fourth, `SandsMacroVisualBuild.hpp`, has +275 lines on the arc from step
2 and **this task does not touch it**. So there is nothing to conflict with. §5 explains why
the branch choice is also the test.

## §1 The bug, restated — do not re-derive it

`feedMacroEditor` reads `effectiveLaneLor(slot(macroLaneRepVoice() + 1), ...)`.
`macroLaneRepVoice()` starts at `v = 1` and falls back to `1`, so the resolved slot is never
the mono row. The only writer of those rows under Macro is the populate loop gated on
`topo.config == MACRO_SOLE` and bounded by `effPolyVoices`, and `numPolyVoices` defaults to
0 (`SequencerEngine.hpp:228`, "0 = mono only", set only by `MonsoonStraitsExpander.cpp:321`
and `StraitsBase.cpp:715`).

With no Straits attached nothing writes that row and the editor shows its seed forever.

Everything downstream of the commit already handles 32 — the grid geometry, all six
`lorDragReduce` call sites, `setGlobalLor`, `publishGlobal`, both `polyLenERef` writers, and
`lorRowClamp_`, which has no upper bound. Do not look there again.

## §2 Mirror the range row

Macro's voice-range strip already works the right way and has none of these gates:

| | the range row |
|---|---|
| store | `Monsoon editor.voiceLorMacro` |
| push | `engine.pushVoiceLorEditor(...)` — `Monsoon.cpp:2053`, once per control block, **ungated**; "the ONE engine reach" (`Monsoon.hpp:1162`) |
| base | `SequencerEngine::macroVoiceLor_[LOR_ITEMS]` (`:890`) |
| cv delta | `SequencerEngine::voiceLorCvMacro_` (`:1163`) |
| accessor | `effectiveMacroRowLor(L, O, R, d)` (`:1302`) |

Build the lane-level twin of exactly that:

| | the lane rows |
|---|---|
| store | `editor.globalLor[21]` — **UNCHANGED**. It stays the authored store and stays persisted. Do not move it and do not add a second one. |
| push | a new ungated per-block push beside `pushVoiceLorEditor` in `Monsoon::process()`. One call, no gate, no topology test. |
| base | `macroLaneLor_[POLY_LANES][LOR_ITEMS]` |
| cv delta | `laneLorCvMacro_[POLY_LANES][LOR_ITEMS]`, fed from the same macro CV `publishGlobal` already resolves |
| accessor | `effectiveMacroLaneLor(lane, L, O, R, d)`, composed and clamped exactly as `effectiveMacroRowLor` is |

`effectiveMacroRowLor` applies a phrase-window branch before `lorRowClamp_`. Say whether that
applies at lane level and why you chose as you did.

Then point `feedMacroEditor`'s per-lane window and preview at the new accessor instead of
`effectiveLaneLor(repSlot, ...)`.

**Leave the populate loop alone.** It keeps fanning the authored value into the per-voice
rows for PLAYBACK. It is no longer in the display path, which is the point.

## §3 One fresh-state default

Three exist today:

- `SandsLaneWindowCore::length = kPatternLengthCap` (32)
- the engine rows at `kDefaultPatternLen` (16, `SequencerEngine.cpp:212`)
- `globalLor[21] = {0}`

Make them one value, `kDefaultPatternLen`, matching East. Do **not** move it to the cap —
that is the deferred round recorded at `SequencerEngine.cpp:189` and it is Rodney's call,
not this task's.

## §4 The gate — build it in this order

Three fixes have now been written against tests that changed alongside them. This order makes
that impossible.

1. **First, add the seam with its CURRENT behaviour.** `macroLaneDisplayLor(eng, lane, L, O,
   R, d)`, delegating to today's `effectiveLaneLor(repSlot, ...)`. Point `feedMacroEditor` at
   it. No behaviour change. Commit this on its own.
2. **Then write `test_macro_lane_authority.cpp` against that seam.** With `numPolyVoices = 0`
   and no poly expander: author a lane length of 32 through the store and the push, then
   assert `macroLaneDisplayLor` returns 32. **Run it and report the failure** — it must read
   16.
3. **Only then change the seam's body** to the new accessor, and watch the same unmodified
   test pass.

Report both runs. If you find yourself editing the test in step 3, stop and say so.

Register the test in `test/run_all.sh` (`TESTS[]` is the source of truth; edit `run_all.sh`
with Python in bytes mode only). The six wiring goldens must be unchanged — say so
explicitly.

**Needs a Rack feel-test**, state it in the report: a lane window extends past 16 on the
standalone Sands Macro, with no Straits attached.

## §5 The fold arc is in flight, and that makes this a test of it

Rodney, 2026-12-07: "note any issues related to unifying east and macro while macro folds is
in flight. It should be a good test that folds is not violating dry odr."

It is, and the answer so far is that the fold work is clean.

### What was checked

- **The feed.** `SandsMacroHostBand.hpp:101` calls `redDot::feedMacroEditor(ed, m,
  viewVoice)` — the same function the standalone calls. The comment at `:82` states the
  intent: "The feed and the standalone share feedMacroEditor, so the fold and the panel
  cannot drift."
- **The editor and the tabs.** One `new SandsVisualEditorV4` and one `new TabButtonGroup`
  serve both the standalone and the band, both in `SandsMacroVisualBuild.hpp` (`:203`,
  `:189`), since step 2 §1. `lint_single_editor_construction.py` holds it.

So the standalone and the band construct nothing separately. The remaining copies of the
editor and the tabs are **East's** (`StraitsEastSandsVisual.cpp:244`, `:238`) — the named
exception in that lint until East's retype, and an East/Macro problem rather than a fold one.

### The test this task performs

Land this on `master`. The standalone Macro is fixed. Then merge `master` into
`feat/fold-panel-arc`.

**If the Sands Fold Macro band is also fixed, with zero additional changes, the fold band is
genuinely sharing the feed and folds is not violating DRY.** If it needs a second change,
something in the band path is a copy, and that is a finding worth more than this bug.

Report which happened.

### The one place folds is about to duplicate something

`SandsFold` maps its band's jacks as `kMacroHostInBase + StraitsMacroVisualIds::macroCvId(...)`.
When East's host band and `EastTierSurface` land, they will need
`kEastHostInBase + East's cvId(...)`. Both formulas are `START + lane*4 + col`, written out
separately in each module's header today (Tier 3 of the audit in
`MACRO_EAST_UNIFICATION.md`).

**Share the id formulas before East's band or surface lands**, or the fold will have
institutionalised two copies of one formula and the container will map the two tiers through
two sets of arithmetic instead of one.

### Sequencing notes

- Task 2 (the feed collapse and the shared inert gate) touches
  `SandsMacroVisualBuild.hpp`, which is the one shared file that has diverged on the arc
  (+275 lines from step 2). Do task 2 after #474 merges, or do it on the arc.
- Step 3's `EastTierSurface` retype is unchanged by any of this and still stands.

Commit, push, write your report, stop — don't open the PR.
