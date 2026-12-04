# Sands fold bands: lift and shift, not re-derive

Rodney, 2026-12-04: *"This is meant to be a lift and shift not piece meal error prone."*
Written the same night, after four bug reports in one session.

## 1. What went wrong, once

Every fault found on 2026-12-04 has the same cause. Not four oversights — one method.

| Reported | Cause |
|---|---|
| "the visual editor displays nothing, no playhead" (both folds) | the band created the editor and never fed it |
| "lane lengths can't be changed from 16" (fold) | the band never wired `onLorCommit` |
| "spread knobs have no effect" (both versions) | the fold never registered as the Macro visual, so nothing published |
| "new panels don't display distribution editor" | the curve editor was never placed |

I built each band by reading the standalone panel and re-deriving what it does, piece by
piece, then shipped whatever subset I had reached. Each missing piece is invisible to the
compiler and to the whole test suite, and shows up only when someone opens Rack. That puts
the cost of the method on the feel-test, which is the wrong way round.

It is worse than missing pieces. The pieces that DID get built were duplicated. The
standalone Distribution expander builds its 56 knobs with one 8-case getter that branches on
role; the band has a **second copy** of that switch. Two implementations of the same getter,
free to drift, and nothing comparing them.

## 2. What stays, what goes

A restart here does **not** mean throwing away the fold work. Measured:

**KEEP — 3,733 lines, method-independent and tested**
- the Rack-free cores: `FoldBandSetCore`, `FoldBandLayoutCore`, `FoldPanelWidthCore`,
  `FoldPlacementCore`, `FoldPortPlanCore`, `FoldColumnGroupCore`, `FoldViewportCore`
- `FoldContainer` (the container module + widget, fold state, port union, resize/undo)
- the four geometry headers and their static_asserts (`Sands*BandGeometry.hpp`) — the column
  tables, the port station tables, the well spans, the ladder checks
- `MacroTierSurface`, `SandsEditorFeed`
- 20 test files and 3 lints (`test_fold_*`, `test_sands_*`, `lint_band_editor_feed`,
  `lint_chain_model_lockstep`, `lint_fold_dpi`)

**REPLACE — 1,730 lines, the hand-derived band bodies**
- `SandsMacroHostBand.hpp` (633), `SandsEastHostBand.hpp` (523),
  `SandsDistributionBand.hpp` (324), `SandsSendsBand.hpp` (250)

These duplicate 4,462 lines of standalone panel code
(`StraitsSandsMacroVisual.cpp`, `StraitsEastSandsVisual.cpp`,
`SandsDistributionExpander.cpp`, `SandsMacroSendSubpanel.cpp`).

## 3. The one real difference between a panel and a band

Worth stating precisely, because everything else follows from it.

A standalone panel places a control by **looking up a named anchor in its own SVG**
(`bindStoreKnob(this, "param_dexp_3_5", ...)`). A band is handed an x by its container and
places by **mm arithmetic** from it. That is the whole difference.

Not different: the lo/hi/def table, the getters, the setters and their rebuild scopes, the
captions, the editor's view objects, the per-frame feed, the dirty check, the gesture
callbacks. All of it is host-independent and all of it is currently written twice.

## 4. The target shape

One builder per panel, taking a **placement strategy**. One feed per panel over a state
struct the **host owns**. The band becomes a thin host that answers *where*.

```
ui/SandsDistributionPanelBuild.hpp
    struct Placement {                      // injected: the ONE host-specific thing
        std::function<void(Widget*, int lane, int param)> place;
    };
    struct EditorState { ... };             // the four view objects + the last*_ fields
    void buildDistributionControls(host, module, role, Placement&);
    void refreshDistributionEditor(EditorState&, module, role, int lane);
    bool distributionEditorDirty(const EditorState&, module, role, int lane);
```

- `SandsDistributionExpander` passes a placement that resolves an anchor name.
- `SandsDistributionBand` passes one that computes mm from its column layout.
- Neither owns a getter, a caption or a feed.

**Why this closes the bug class.** With one implementation the band and the panel agree by
construction — there is no second copy to be missing a piece. A re-derived band can be
missing anything; a thin host can only be missing its placement, which is one function and is
visible the moment nothing appears.

## 5. The gate

One implementation is the main guard. Two more, cheap:

- **a lint per panel**, in the shape of `lint_band_editor_feed.py`: the band's `place()` must
  call the shared builder and its `step()` the shared feed. That lint already caught its own
  bug class on first run, and the editor-feed one caught the exact fault reported today.
- **the pure-virtual trick**, as used by `MacroTierSurface`: make the placement strategy an
  abstract member rather than a settable field, so a host that forgets it does not compile.

## 6. Order, and where the risk sits

The risk is real and worth stating plainly: this edits 4,462 lines of **working,
feel-tested** standalone code. That is one concentrated risk, taken deliberately, instead of
N faults discovered one per Rack session. But it is not zero, and the standalones need a
feel-test after each step.

Recommended sequencing — one panel at a time, each step ending with ONE implementation and a
feel-test of BOTH hosts before the next begins:

1. **Distribution** first. Smallest standalone (757 lines), the bug in front of us, and the
   only band whose editor was never placed at all. Extract the build + the editor feed; point
   the expander and the band at it. Feel-test: the standalone expander behaves exactly as
   before; the band shows the curve editor.
2. **Macro host**. Extract its knob build and fold the existing `SandsEditorFeed` into the
   same unit. Feel-test both.
3. **East host**. Same, plus the `EastTierSurface` work already recorded as not-done in
   `dsp/MacroTierSurface.hpp` — a fold-hosted East still registers as nothing.
4. **Sends**. Smallest (98 knobs, no ports, no editor); last because it is the least likely
   to teach anything.

Stop after step 1 and judge. If the extraction reads worse than the two copies did, that is
real information and the remaining steps are not owed.

## 7. Do not repeat these

Found the hard way in this session; each cost a Rack session or a revert.

- **The editor is a surface.** `SandsVisualEditorV4` holds no engine pointer and polls
  nothing. Placing it is half the job; the per-frame push is the other half.
- **A hop-through module can still host a tier.** The expander scan's `} else break;` makes
  an unlisted model a foreign boundary that un-binds everything past it. A new model must
  join BOTH `MonsoonExpanderManager`'s set and `isSuiteChainModel` — the code calls them
  LOCKSTEP and nothing enforced it until `lint_chain_model_lockstep.py`.
- **Enumerate the members before retyping a cache.** The East tier retype was scoped by
  grepping three variable names, reported 2 member reads, and then broke five files on port
  families and three `lorGesture*` members the grep had missed. It was backed out.
- **Check who writes a field before assuming it must be duplicated.** `macroBase` and friends
  looked like panel-computed data; the manager writes them
  (`MonsoonSandsManager.cpp:770`). That one check turned a feared re-implementation into a
  type change.

## 8. Open

- **Does the standalone migrate, or only the band?** Migrating both is the fix and needs the
  standalones re-tested. Pointing only the bands at the shared unit risks nothing today and
  leaves two copies — which is how today happened. Recommendation: migrate both.
- **The Straits group (§4 of GROUP_PANEL_INVENTORY)** is unstarted and its viewport core is
  built and unused. It should be built on the shape above from the start, not re-derived.
- **The container chrome collision** (`CC_FIX_FOLD_CONTAINER_CHROME_COLLIDES_WITH_BAND_ART.md`)
  is still a layout call and is independent of this.
