# CC prompt — the fold's Distribution mod jacks have no reader

Rodney, 2026-12-13, feel-testing the fold: "Folds macro - no sign of distribution modulation
having any effect at all." Same session he confirmed the standalone is fixed: "tested with
sands macro - clock seem steady again", so #512/#515 landed correctly and this is not a
regression from them.

He is right, and the cause is not a bug in a line. **Nothing reads those jacks.**

## The diagnosis, verified against the tree 2026-12-13

`SandsDistributionExpander.cpp` is the ONLY code in the tree that ever writes
`distGlobalDelta` or `distOwnDelta` — lines 198, 221, 246 and 262, and nowhere else. It reads
its OWN `inputs[]` by the STANDALONE's local ids:

```cpp
// publishMacroSends, SandsDistributionExpander.cpp:189-199
const int   id = ID::modInputId(l, p);   // one stride: lane * PARAMS_PER_LANE + p -> 0..55
const float d  = inputs[id].isConnected() ? inputs[id].getVoltage() * 0.1f : 0.f;
```

In a fold there is no such module. Distribution is a widget BAND inside `SandsFold`, and its
jacks live on `SandsFold`'s `inputs[]` at `kDistInBase + localId` — 39..94 of the frozen
95-input union.

`ContainerModule` derives from `rack::engine::Module` (`ui/FoldContainer.hpp:133`), so Rack
would call `process()` on `SandsFold` quite happily. **There is no `process()` to call.** Zero
occurrences of `process(` in either `ui/FoldContainer.hpp` or `SandsFold.hpp`.

So the 56 jacks are declared, they draw, cables connect to them, and the voltages go nowhere.

## How the Macro band's jacks DO work on a fold — the pattern to copy

This is already solved one tier over, and the answer is not a container `process()`:

- `SandsFold` implements `MacroTierSurface` (`src/dsp/MacroTierSurface.hpp`, 107 lines, three
  pure virtuals). Its `macroCvPort(lane, param)` and `macroVoiceLorCvPort(item)` map the
  standalone's local id to the container's global id through
  `redDot::sandsMacro::globalInput(bandId, localId)`, which returns −1 out of range.
- The READER is `MonsoonSandsManager`, running inside **Monsoon's** `process()` —
  `macroCvConnected` at `MonsoonSandsManager.cpp:598, 704, 733, 754, 822, 858`.
- It runs at `Rate::Control`, through a declared RateManager producer:
  `publishGlobalProduce_` (`:691`) with `publishGlobalCompare_` (`:798`) — the S4 extraction.
- ONE reader, TWO surfaces: the standalone widget (`StraitsSandsMacroVisual.hpp:444, 450`) and
  the fold.

Distribution needs the same shape. It has no surface, and its publish lives in a `process()`
that a fold does not have.

## **THE TRAP — read this before you write a line**

The obvious fix is to give `SandsFold` a `process()` that reads its own jacks and publishes.
**Do not.** That creates a SECOND distribution publisher — one for the standalone, one for the
container — and they will drift. They always do.

This session closed three instances of exactly that pattern, all in this family:

- the Macro lane editor: the standalone built its own inline copy while the shared builder
  existed, the two drifted on the full-lane-complement LOR guard, and the branch stopped
  compiling for a day (#518);
- the Distribution editor feed: the standalone had an inline block that never called the
  shared feed (§1b of `CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS.md` — you closed that one);
- the spread mod-arcs: the standalone still called its own `flushSpreadArcs` member after the
  shared `flushSandsMacroSpreadArcs` existed (#518).

The expander's publisher is to be RETIRED, not joined by a second one. If at the end of this
task two places write `distGlobalDelta`, the task is wrong however well it works in Rack.

## The change

1. **A distribution tier surface**, modelled on `src/dsp/MacroTierSurface.hpp`. Pure virtuals
   for the ports plus `asModule()`; base helpers null-check, because a missing port is not
   connected and a null surface is the normal case, not an error.
2. **Two implementations.** `SandsDistributionExpander` returns `&inputs[localId]` (base 0).
   `SandsFold` maps through `globalInput(redDot::sandsMacro::kDistribution, localId)` and
   returns null on −1, exactly as its `hostInput` already does for the Macro slice.
3. **The publish moves** out of `SandsDistributionExpander::process()` into a Control-rate
   producer beside `publishGlobalProduce_`, reading its ports through the surface.
4. **`MonsoonExpanderManager` resolves and caches the surface** the way it does `macroVis`.
   Today it knows `modelSandsDistributionExpander` only as a hop-through in the chain walk
   (`MonsoonExpanderManager.hpp:285`). This is the one genuinely new piece, and the risky one
   — see below.
5. **Retire the expander's RateManager producer** from #515 and its `controlDiv_`. The new
   producer replaces it. Do not leave both declared.
6. **Decide where the publish shadows live** — `lastGlob_`, `lastOwn_`, `lastDelegated_`,
   `lastOwnSlot_`, `zeroedAny_` are members of the expander today. They have to move to
   wherever the producer lives. Say in your report where you put them and why that lifetime is
   right, because this is the part of the change that is a rewrite rather than a patch if it
   is wrong.

## The dangerous part — read before you write the resolution

A cached pointer can outlive the module it names. That is why `onRemove` bumps the topology
epoch and why `asModuleOrNull` exists (`Monsoon.hpp:658` records the reasoning). In a fold
there is a second way to lose the thing you cached: the container re-lays-out its bands, which
deletes and nulls widgets. `FoldBand` tracks them in `placed_` and nulls them on re-layout for
precisely this reason.

Null-check at every use. A null surface means "no distribution tier attached", which is an
ordinary state, not an error to log or assert on.

None of this shows up in a compile, a lint, or the unit suite. It shows up as a crash in
Rodney's Rack. Put the resolution in its OWN commit so it can be reverted without taking the
rest of the change with it.

## Gates — mutation-prove each, failing first

- **A lint that fails on a second distribution publisher.** The invariant is "exactly one
  place writes `distGlobalDelta`/`distOwnDelta`". Model it on
  `lint_single_editor_construction.py`'s construction check — but note that lint's own bug,
  fixed in #519: its regex was unqualified-only while the real call was
  `new dotModular::WarpCurveEditor()`, and it scanned raw lines so two COMMENTS satisfied the
  "the builder must construct it" test. Make your pattern qualifier-tolerant and strip `//`
  before scanning, or you will write a gate that cannot fail.
- **`lint_dist_publish_control_rate.py` re-pointed at the new home**, still passing, and still
  failing if the publish leaves `Rate::Control`. Prove both directions.
- **Full suite green** (`test/run_all.sh`; on Windows run it from the MSYS2 shell).
- **All plugin TUs syntax-clean** against the real SDK.
- **Report the before/after**: who writes `distGlobalDelta`, and how many places.

## Needs Rodney's Rack feel-test — you cannot run these

Say so plainly in your report rather than implying you verified them:

1. Distribution mod on a FOLD actually moves the distribution. This is the whole point.
2. The clock stays steady while modulating distribution params in a fold — the #512/#515
   property has to survive the move to the new home.
3. The standalone Distribution expander still behaves exactly as before.
4. Unpatching everything returns CPU to its pre-modulation level.
5. Adding and removing bands, and detaching the tier, does not crash — the stale-pointer path.

## Order

1. The surface and its two implementations. Its own commit.
2. The resolution and caching in `MonsoonExpanderManager`. Its own commit, so it can be
   reverted alone.
3. The publish move, the retirement of the old producer, and the shadows. Its own commit.
4. The gates land with the step they guard, not in a batch at the end.

Commit, push, write your report, stop — don't open the PR.

## State of `CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS.md` — audited 2026-12-13

Audited so you do not redo finished work.

**Done, verified:**

- §1's extraction. `WarpCurveEditor` has one construction site plus the popup home. Your note
  that there were four sites and not the two the prompt predicted was correct — two were
  phase-distortion.
- §1's feed. `feedDistributionEditor` has one home (`ui/SandsEditorFeed.hpp`) and exactly two
  callers, the band and the standalone. `SandsDistributionBand.hpp:125` now reads
  `/*feed*/ &feedSandsDistributionBand` where the prompt quoted `nullptr`.
- §2's Sends band. `lint_sends_band_geometry.py` is back and registered in `run_all.sh`,
  `gates_pending_restore.txt` is empty, and the union is unchanged —
  `config(0, unionInCount(), unionOutCount(), 0)` reads identically on the arc and the branch,
  with `lint_container_port_config.py` green on both.
- §3 respected: no East host band anywhere in `src/`.

**Not done:**

- §1's third gate, "the editor-count lint failing against a second `new WarpCurveEditor`", was
  never met. The lint could not fail, for the two reasons above. Fixed in #519 — no `src/`
  change was needed, the extraction itself was sound.
- `/*draw*/` is still `nullptr` at `SandsDistributionBand.hpp:126`. Band art was deferred and
  §1 asked only for the editor and the feed, so this is outstanding by design rather than
  missed. It is not part of this task either.

**Also:** the branch did not compile from 2026-12-12 07:54 UTC until #518. The cause was the
Macro editor extraction — step 2 work, not step 4 — so your own §1/§2 gates were green while
the build was red. Worth knowing for next time: a green gate set is not a green build.
