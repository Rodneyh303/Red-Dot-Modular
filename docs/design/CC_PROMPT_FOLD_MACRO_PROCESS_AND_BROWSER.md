# CC prompt — the fold Macro band's dead outputs, and the empty browser panel

Two independent tasks, both found on 2026-12-14, both the same underlying shape as
`CC_PROMPT_FOLD_DIST_MOD_NO_READER.md`: a standalone module does something in `process()` or
with its own `inputs[]`/`outputs[]`, and a fold band has no equivalent. Do them in order; task
2 does not depend on task 1.

Everything marked VERIFIED was read out of the tree on 2026-12-14 with the file and line.
Anything unlabelled is a proposal.

---

## Task 1 — the fold Macro band's prob outs and dir-mod jacks are dead

### VERIFIED

**The fold places 7 probability output jacks.** `kMacroHostOut = 7` at `kMacroHostOutBase = 0`
in the union (`SandsMacroIds.hpp:49, 61`), and the shared builder binds the widgets —
`SandsMacroVisualBuild.hpp:377`, `StraitsMacroVisualIds::PROB_OUT_START + el`.

**Nothing writes them except the standalone's `process()`.** The only writes to
`PROB_OUT_START` in `src/` are `StraitsSandsMacroVisual.cpp:680, 738, 783`, all inside
`StraitsSandsMacroVisual::process` (declared `StraitsSandsMacroVisual.hpp:339`).

**The same `process()` is the only reader of the Macro dir-mod jacks**, edge-scanning
`inputs[dirModId(el)]` with the STANDALONE's local ids. The only other `dirModId` reads in the
tree are East's, on East's own `inputs[]`.

**`SandsFold` has no `process()`.** Zero occurrences of `process(` in `SandsFold.hpp` or
`ui/FoldContainer.hpp`, though `ContainerModule` derives from `rack::engine::Module`
(`ui/FoldContainer.hpp:133`), so Rack would call one.

**`MacroTierSurface` cannot reach either.** It declares exactly three virtuals
(`src/dsp/MacroTierSurface.hpp:46, 52, 56`): `macroCvPort(lane, param)`, `asModule()`,
`macroVoiceLorCvPort(item)`. No output accessor. No dir-mod accessor.

So a folded Macro band emits no probability outputs at all, and its dir-mod jacks do nothing.
Needs a Rack confirmation — patch a fold prob-out to a scope, and wiggle a dir-mod jack — but
the code says it plainly.

### The change

The same three legs as the distribution fix, and for the same reasons:

1. **Widen `MacroTierSurface`** with the two accessors it lacks: the prob-out port by lane, and
   the dir-mod input port by lane. Virtuals, not ids — the band's port numbering is the
   container's, not the standalone's. Base helpers null-check, as the existing ones do.
2. **Implement them on both fronts.** The standalone returns `&outputs[PROB_OUT_START + l]` /
   `&inputs[dirModId(l)]`. `SandsFold` maps through `globalOutput`/`globalInput` for
   `kMacroHost` and returns null out of range, exactly as its `hostInput` already does.
3. **Move the work out of `StraitsSandsMacroVisual::process()`** into a Control-rate producer on
   `MonsoonSandsManager`, beside the distribution one you just added, reading and writing
   through the surface. Retire the standalone's copy; do not leave both.

**THE TRAP, same as last time:** do not give `SandsFold` a `process()`. That is a second
implementation and the two will drift. One body, reached through the surface.

**Judgement call to make and report:** the prob-out write is per-sample audio-rate output today.
If moving it to `Rate::Control` changes what a downstream module sees, say so and propose the
tier rather than silently picking one. The dir-mod EDGE SCAN especially — an edge detector
sampled at control rate can miss a short gate. If that is real, the edge scan may need a
different tier from the output write, and that is a decision worth stating, not burying.

### Gates

- A lint that fails on a second writer of `PROB_OUT_START`, same shape as
  `lint_single_distribution_publisher.py` — qualifier-tolerant, comment-stripped. Mutation-prove
  it both ways.
- Whatever tier you choose, pin it the way `lint_dist_publish_control_rate.py` pins the
  distribution publish, and prove the pin fails when the producer moves off that tier. Note that
  gate pins the producer whose body contains the named produce fn, so test the RIGHT producer —
  mutating a neighbouring one proves nothing.
- Full suite green; all plugin TUs syntax-clean.
- **Run the suite to completion and read its last line.** I opened #522 red by reading a partial
  log while the wiring gate had not run yet.

### Needs Rodney's Rack feel-test

1. A folded Macro band's prob outs produce signal, matching the standalone's for the same patch.
2. A folded dir-mod jack changes lane direction, and still catches short gates.
3. The standalone is unchanged on both.

---

## Task 2 — the fold is an empty black rectangle in the module browser

Rodney, 2026-12-14: "in rack browser folds is still just an empty black rectangle. We need to
work out a default setting and view. Default should be like original macro perhaps without mod
jacks."

### VERIFIED

Rack builds a browser preview by constructing the ModuleWidget with `module == nullptr`.

`SandsFoldWidget`'s ctor (`SandsFold.cpp:20-23`) calls `initChrome()` then `rebuildLayout()`.

- `initChrome()` already handles null: `box.size.x = hpToPx(containerModule() ? panelHp :
  (int)kMinHp)` (`ui/FoldContainer.hpp:386`). So the browser gets a `kMinHp` panel with screws.
- `rebuildLayout()` does not: `ContainerModule* m = containerModule(); if (!m) return;`
  (`ui/FoldContainer.hpp:415-416`). **No bands are placed.** That early return is the whole bug.

### The open question, which is Rodney's to answer and yours to make possible

What the preview should SHOW. His steer: "like original macro perhaps without mod jacks."
That means a default band set and a default width chosen without a module, not just "place
whatever a live fold would."

### The part that needs establishing before any of it

**Can a band place its controls with no module?** This is the real risk and it is not yet known.
The Sands tier is store-backed by the de-param law, so its knobs are `StoreKnob`s reading
Monsoon's `EditorState` through a captured closure, not Rack params. Rack's own
`ParamWidget` tolerates `module == nullptr` and that is why stock modules render in the browser;
a store knob has no such contract.

`StoreKnob::shownValue()` (`ui/StoreBound.hpp`) ends `return getValue ? getValue() : defaultValue;`
so an UNSET `getValue` is safe and falls back. What is NOT established is whether
`bindStoreKnob`'s `getValue` closure null-checks the module it captures. Nothing exercises it,
because `place()` has only ever run with a live module.

**Establish that first, with a test, before building a preview that calls `place()`.** If those
closures deref a null module, a browser preview crashes Rack on hover — much worse than a blank
panel. If they are not safe, the options are to make them safe, or to give the preview a
decorative path that draws the panel art and jack positions without binding stores.

### Suggested order

1. Determine and TEST whether a band can place against a null module. Report the answer before
   building anything on top of it.
2. Give `ContainerModule` a static default band set + default HP that the widget can use when
   `module == nullptr`, so the preview does not invent its own layout. Rodney's steer: the Macro
   band, without the mod jacks.
3. Replace the `if (!m) return;` with the default path. Keep the live path byte-identical.
4. A gate that fails if the preview path is removed again, or asserts the browser layout is
   non-empty.

### Needs Rodney's Rack feel-test

1. The fold shows a recognisable panel in the browser, not a black rectangle.
2. Hovering and dragging it from the browser does not crash.
3. A placed fold is unchanged.
