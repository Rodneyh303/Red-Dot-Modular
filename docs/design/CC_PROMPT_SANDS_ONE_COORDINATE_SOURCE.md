# CC PROMPT — Sands lift and shift: one coordinate source per panel

Work branch: `feat/sands-controlsite`, cut from `feat/fold-panel-arc`.
PRs target `feat/fold-panel-arc` (CLAUDE.md: the fold/panel arc is the one exception to
master-is-default).

Build and test:
```
RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh
```
`test/run_all.sh` contains non-UTF-8 bytes. Edit it with Python in **bytes mode** only.

---

## 1. What went wrong, in one sentence

`test/audit_anchor_bind.py` asserts that every anchor a generated panel emits has a bind in
its widget, and that every bind resolves to an anchor, with per-family counts pinned (28
`input_cv_`, 28 `param_atten_`, 7 `output_prob_`, 7 `param_dir_`, 3 `input_vlor_cv_`, …).
Its own header says it turns "a control is missing" into a build failure instead of a
hover-discovery. It passes today across 14 modules, and it is already counting the panels
this migration starts with: `sands_distribution` 120 anchors all bound, `sands_macro` 99,
`sands_macro_send` 99, `sands_east` 116. That is the control enumeration, already written
down and already enforced — for the standalones.

The bands place controls by mm arithmetic, so they have no anchors, so they
are invisible to that audit — and every bug the human found in Rack was an omission the
audit would have caught: an editor placed but never fed, `onLorCommit` never wired, the
curve editor never placed, the fold never registered as the Macro visual.

The bands did not only re-derive the panels. They left the one check that catches an
omission. Fixing the four bugs one at a time does not fix that.

## THE RULE ON EVERY STEP: refactoring an existing module is gated on proving no impact

Rodney 2026-12-05: *"Any change refactoring of existing module gated on no impact."*

Every standalone named here ships and has been feel-tested. Moving one onto a shared builder
buys the user nothing, so the only acceptable outcome is that it behaves identically. "I read
the diff and it looks equivalent" is not the gate — that is the reasoning that produced the four
bugs. **Record the panel's wiring before the change, and assert it afterwards.**

### The mechanism already exists in this repo. Use it, do not invent a second one.

- `test/test_stage2b_pregates.cpp:601` is the pattern: `<bin> --record` writes the oracle once at
  the pre-change tip, every run after verifies against it, and the failure message tells you to
  record at the tip if it is missing. The file lands in `test/goldens/`.
- `test/audit_anchor_bind.py` already has the parser: `read_binds(widget_paths)` with
  `_BIND_SITE_RE` and `_args_after()` pull every bind call site and its arguments out of the
  widget source. `emit_port_gate()` is the precedent for emitting a derived artefact from it.

So this is a new **output mode** on `audit_anchor_bind.py`, not a new tool.

### What the golden records, per control

One line per bound control, sorted, for each module being refactored:

- the anchor name
- the bind kind (`param` / `input` / `output` / `widget` / `light`)
- the widget type
- the id expression as source text
- **the store field the accessor touches** (`s.tilt`, `s.atomLevel`, `getGlobalAtten(l, c)` …)

Record the *field*, not the whole lambda, wherever it can be extracted. The field is the
behaviour; the variable name around it is not. That distinction is what lets the phase pair's
`ch` → `set` rename pass a gate that a byte-compare would fail for the wrong reason.

### Order of operations, per step

1. On the branch, before touching the panel: run the recorder, commit the golden. It describes
   the module as it ships today.
2. Make the change.
3. The suite must show the golden unchanged. Not re-recorded — unchanged.
4. Only then hand it over for the Rack feel-test.

A golden that has to change is not automatically wrong, but it stops being a gate the moment it
is re-recorded silently. Any edit to a committed golden is its own commit, naming every line
that moved and why.

### Two cheaper gates that come free

- **`git diff --stat res/panels/` must be empty** for any step not meant to move art. For the
  phase pair's one-generator collapse, the two emitted SVGs must be byte-identical to what the
  two old scripts produced — that is the strongest available proof that the collapse changed
  nothing, and it costs one command.
- `audit_anchor_bind.py`'s existing per-family counts already fail if a control is lost or
  gained. Keep them passing at every step, not just at the end.

### What this does NOT prove, stated so nobody claims it does

The golden covers the panel's wiring: which controls exist, what they are, and what data each
one touches. It says nothing about how the panel LOOKS. So the art change (drawing clipped SVG
instead of hand-rolled nvg) is outside it entirely and needs the human's eye — which is why that
step is ordered onto Distribution and Sends first, and why it carries a fallback.

It also says nothing about engine behaviour. Where a step touches anything past the panel, that
needs its own test that fails before and passes after, per CLAUDE.md.

## 2. The target shape, and the budget

**One new type for the whole migration.** Not one per panel, not an interface hierarchy.

Every `bind*` in `src/ui/SvgPanelKit.hpp` (`bindParam` :156, `bindWidget` :168, `bindInput`
:179, `bindOutput` :186, `bindLight` :193) does the same three things: `findNamed(name)` →
`NSVGshape*`, `centerOf(shape)` → px, then `mw()->addParam/addInput/addChild`. The first
two are the only seam. Make them pluggable and nothing else in a bind has to change.

```cpp
// src/ui/ControlSite.hpp — the ONLY new type in this migration.
namespace redDot {
struct ControlSite {
    // name -> centre in px. false means "this panel does not show that control",
    // which is how a hidden column group places nothing.
    std::function<bool(const std::string&, rack::math::Vec&)> locate;
    int inBase  = 0;   // 0 for a standalone; the band's slice base for a band
    int outBase = 0;
};

ControlSite siteFromPanel(/* the SvgPanelKit self */);        // wraps findNamed + centerOf
ControlSite siteFromBand(const BandColumns&, float originMm); // see §5
}
```

Budget, and it is a hard limit for this branch: **one new header, one new struct, two
factory functions.** No `IPlacement`, no `AnchorPlacement`/`BandPlacement` pair, no builder
class, no per-panel class. If you find yourself adding a second type, stop and write down
why in the PR instead of adding it.

### The four band classes go entirely

Not hollowed out — deleted. `IFoldBand` has 17 virtuals and every one of them is data or a
function pointer, checked one at a time:

- **15 are pure data**: `bandId`, `title`, `contentExtentPx`, `isJackPanel`, `flexible`,
  `edge`, `rank`, `inCount`, `outCount`, `alwaysOn`, and the six column-group accessors.
- **`step()` is two fields.** The Macro and East bodies are the same code; they differ only
  in which member they read (`m->macroViewVoice` vs `m->eastViewVoice`) and which feed they
  call (`feedMacroEditor` vs `feedEastEditor`). Distribution and Sends define no `step()`.
  So: `int Monsoon::*viewVoice` plus a feed function pointer.
- **`draw()` is the art** — see below.

So: **one `FoldBand` class holding a descriptor, and four `constexpr` descriptors.** The
descriptor carries identity and layout flags, port counts, the column table, the name →
column-group map, a builder function pointer, and `step`'s two fields. A new panel becomes a
table, not a class. That is also what stops the next band from re-deriving anything: there is
no subclass to put a second implementation in.

### The art is a third copy, and probably should not exist either

`src/SandsMacroHostBand.hpp` makes 55 nvg calls, `SandsEastHostBand.hpp` 45,
`SandsSendsBand.hpp` 11, `SandsDistributionBand.hpp` 0. The control well, the editor recess,
the owner block. The standalone gets all of it from its panel SVG background — 12 rects and
19 paths in `StraitsSandsMacroVisual_48HP.svg`, unnamed, since only anchors need ids.

So the art is a second set of coordinates beside the control stations, and deleting the
station tables while keeping hand-drawn art leaves the duplication half-fixed.

**Preferred approach, needs a Rack feel-test.** Draw the panel's own art, clipped per visible
column group and shifted by the same transform the controls use. `svgDraw(NVGcontext*,
NSVGimage*)` is in the SDK (`include/window/Svg.hpp:62`) and `nvgIntersectScissor` does the
clip, so the mechanism exists. Per visible group: scissor to the group's authored x-span,
translate by `gx(group) - authoredGroupLeft(group)`, `svgDraw`. Hiding a group then removes
its art with no extra code.

What I cannot check without Rack is whether that looks right — in particular how the panel's
own outer border behaves once it is clipped to interior spans. **Try it on Distribution
first, which hand-draws nothing, then on Sends, which draws 11.** Show the human before
touching Macro or East.

**Fallback if the clipped art looks wrong.** Keep the art hand-drawn, but as one shared
function over a per-band art table in the descriptor, not four `draw()` overrides. That still
removes the four classes. It does not remove the duplicate coordinates, so record it as a
known second source rather than calling the job done.

### Per panel

Per panel, the builder is **one free function** holding the body that already exists in the
standalone:

```cpp
void buildSandsMacro(ModuleWidget* host, Monsoon* mon, Module* m,
                     const ControlSite& site, std::vector<Widget*>& placed);
```

`src/ui/SandsEditorFeed.hpp` is already this shape — free functions over host-owned state,
no engine pointer, no polling. Copy that pattern; do not invent another.

## 3. The band's coordinates are a transform of the panel's, not a second copy

This is the part that must not be got wrong, because getting it wrong is what produced two
sets of coordinates.

A band must **not** carry per-control coordinates. The band's `locate` looks the name up in
the same panel SVG the standalone uses, then shifts it:

```
px_band(name) = centerOf(svg[name])
                + mm2px( gx(group(name)) - authoredGroupLeft(group(name)) )
                + bandOriginMm
```

`colMemberXRel(authoredX, group)` in the existing geometry headers already computes
`authoredX - authoredGroupLeft(group)`. The y is unchanged: both sides sit on SandsGrid's
ladder, which `test/test_sands_band_ladder.cpp` pins.

So a band needs two things and nothing else:

- a **name → column group** map (prefix-matched: `input_cv_*` → `kColCv`, `param_dir_*` →
  `kColDir`, …), and
- the group-x arithmetic that already exists.

Everything in the geometry headers that restates a control's authored x or y is deleted.
That is what makes "all groups shown reproduces the authored panel" true by construction
rather than by two tables agreeing.

## 4. SALVAGE — already on `feat/fold-panel-arc`, keep untouched

None of this re-derives a panel. Do not refactor it on this branch.

| Keep | Why |
|---|---|
| `src/ui/FoldContainer.hpp` | fold state, width, port union, JSON, menus — the container, not the panel |
| `src/ui/FoldPlacementCore.hpp` + `test_fold_placement.cpp` | places *bands* in the container. Different problem from placing controls. Do not confuse the two. |
| `src/ui/FoldColumnGroupCore.hpp` + `test_fold_column_groups.cpp` | show/hide maths. A group's width is DEFINED as the gap to the next group's left edge; last → the bound. Keep that definition. |
| `src/ui/FoldBandSetCore.hpp`, `FoldBandLayoutCore.hpp`, `FoldPanelWidthCore.hpp`, `FoldPortPlanCore.hpp` | the rest of the container cores, each with an oracle test |
| `src/ui/FoldViewportCore.hpp`, `FoldViewport.hpp`, `test_fold_viewport.cpp` | built, tested, **no consumer yet** — for the Straits fold. Leave parked. |
| `src/SandsMacroIds.hpp`, `src/SandsEastIds.hpp` + `*IdsCheck.cpp` | the frozen union enums. These are what make §2's `inBase` a single integer. |
| `src/ui/SandsEditorFeed.hpp` | the feed, already in the target shape |
| `src/dsp/MacroTierSurface.hpp` | the Macro tier publish path. Independent fix. Its recorded note that `EastTierSurface` is **not** done stays true — see §9. |
| `src/ui/StoreParamQuantity.hpp`, `StoreParamProbeCore.hpp` | the Rack Pro automation-slot fix |
| `src/ui/DexpFocusButton.hpp` | a widget moved out of a .cpp so both hosts draw the same dot. This is the pattern this branch generalises. |
| `src/ui/MonsoonDiscovery.hpp` + `MonsoonExpanderManager` scan set | the `} else break;` lockstep fix |
| `src/SandsSendsBandGeometry.hpp` — the **ladder** only | `ROW_TOP = laneRowY(0)`, `ROW_PITCH = LANE_H`. Keep. Its station coordinates go (§5). |
| every `test/lint_*.py` and `test/test_fold_*`, `test_sands_*_ports`, `test_sands_band_ladder`, `test_store_param_probe` | all of it. `lint_chain_model_lockstep.py` found a sixth occurrence of its bug class on first run. |

## 5. KILL — delete on this branch

**The band control-placement bodies.** 24 point-based call sites in four files:

| File | lines | point-based calls |
|---|---|---|
| `src/SandsMacroHostBand.hpp` | 633 | 8 |
| `src/SandsEastHostBand.hpp` | 523 | 8 |
| `src/SandsDistributionBand.hpp` | 324 | 3 |
| `src/SandsSendsBand.hpp` | 250 | 5 |

All four files go. Their content becomes one `constexpr` descriptor each, consumed by the
single `FoldBand` class (§2). Nothing in them survives as a class.

**The per-control station tables.** In `SandsMacroHostBandGeometry.hpp` (504),
`SandsEastHostBandGeometry.hpp` (424), `SandsDistributionBandGeometry.hpp` (187),
`SandsSendsBandGeometry.hpp` (169): delete `inputStation`, `outputStation`, `PortStation`,
and every constant that restates an authored x or y. Keep the column-group table, the bound
(`COL_BOUND_MM`), the group arithmetic (`gx`, `colMemberXRel`, `wellSpan`), the ladder
constants, and the `static_assert`s that still have a subject.

**The duplicated 8-case getter.** `src/SandsDistributionBand.hpp:215` and `:249` are a
second copy of `src/SandsDistributionExpander.cpp:495` and `:531`. One copy survives, in
the shared builder.

**The point-based entry points, for band code.** `placeStoreKnob` (`src/ui/StoreBound.hpp:334`)
and raw `create{Input,Output,Param,Widget,Light}Centered` must stop being reachable from a
band. This is the gate — see §7.

**Nothing to delete in `docs/`.** An earlier plan,
`docs/design/CC_PROMPT_SANDS_BAND_LIFT_AND_SHIFT.md`, exists only on the abandoned branch
`feat/sands-macro-host-lane-display` and was never merged to the arc. If you see it, you are
on the wrong branch. This file supersedes it.

## 6. The jacks are one integer, not a remapping

The human's worry was that folding moves jacks. Checked against `src/SandsMacroIds.hpp`:

- `kMacroHostInBase = 0`, `kMacroHostOutBase = 0` — the Macro host band's ids **are** the
  standalone's ids. Nothing moves.
- `kSendsIn = 0`, `kSendsOut = 0` — no jacks, so nothing moves. A jackless band must not
  consume an id, and that is asserted.
- `kDistInBase = 39` — Distribution is the only one that shifts.

`SandsMacroHostBand.hpp:67` already takes `(int inBase, int outBase)` and uses `inBase + li`
(`:254`–`:273`). The standalone passes `0, 0`. That is the whole of the port difference, and
it is already a field on `ControlSite`.

## The phase-distortion pair — the same problem, and the intent is on record

Rodney 2026-12-05: *"The two were meant to be thin wrappers over the same thing so we need to
maintain that."* They are not thin wrappers today. `PhaseDistortion` (the standalone signal
processor, `config(0, 8, 8, 0)`) and `SandsPhaseDistSubpanel` (the authoring surface,
`config(0, 0, 0, 0)`) duplicate the same 8-set grid at **five** layers:

1. **The generator.** Two scripts: `panel_src/gen_sands_phase_distortion.py` and
   `panel_src/gen_sands_phase_dist.py`.
2. **The anchor names.** `param_pd_<set>_<p>` / `param_pdfocus_<set>` against
   `param_pds_<set>_<p>` / `param_pdsfocus_<set>`. The prefix is the whole difference.
3. **The id header.** `PARAM_CAPTIONS` appears in `PhaseDistortion.hpp:54` and
   `SandsPhaseDistSubpanel.hpp:54`.
4. **The widget.** `PdFocusButton` (`PhaseDistortion.cpp:63`) and `PdsFocusButton`
   (`SandsPhaseDistSubpanel.cpp:63`) differ in three lines: the class name, `int ch` vs
   `int set`, and `*selected = ch` vs `*selected = set`.
5. **The bind body.** The same 8-case switch over `PhaseDistSet`, the same `WarpCurveEditor` at
   the same `EDITOR_X0/Y0/W/H`, the same `mm2px(Vec(5.4f, 5.4f))`, and the same duplicated
   comment about the audit's bind matcher.

The matching line numbers in 3 and 4 are what they look like: one file was copied from the
other. Nothing in the divergence is semantic — `ch` and `set` are the same index into
`PhaseDistStore::sets_`, and both already read one shared store and one shared
`PhaseDistCore`. What is duplicated is the front, not the maths.

**The fix is this branch's shape applied to a second pair.** One builder over `PhaseDistStore`,
two `ControlSite`s: the standalone's adds the 16 jacks, the subpanel's adds
`light_pd_connect`. Along the way: one anchor prefix (`pd_`, dropping `pds_`), one
`PARAM_CAPTIONS`, one focus-button class with one index name, and **one generator emitting both
panels** with the jack column or the connect light as its only variant. Two generators is how
the anchors drifted; one makes a divergence impossible rather than detectable.

Keep both modules. Each does something the other cannot: the standalone distorts phase from any
source through cables, the subpanel authors with no cable at all and is read in-process by
Monsoon (`Monsoon.cpp:1885`), which is why it exists. Collapsing the front is what makes
keeping both nearly free.

## 7. The gate: what makes a second copy impossible

Three things, all in step 0, before any panel moves.

1. **Delete the point-based path from band reach.** A band that cannot call
   `placeStoreKnob(point, …)` cannot place a control the audit can't see. This is stronger
   than a lint, because it is a compile error rather than a check someone can forget to run.
2. **Extend `test/audit_anchor_bind.py` to accept a band as a module.** A band's "panel" is
   the same SVG; its binds are the builder's names. Once a band is in `MODULES`, a missing
   control is a suite failure. Add each band to `UNMIGRATED` with a reason until its step
   lands, which is the convention that file already uses.
3. **One implementation per panel, enforced by the type.** The builder takes
   `const ControlSite&` by reference and there is no default. A caller must supply one, so a
   panel cannot be built "the other way" by accident.
4. **Parity between declared wrapper pairs.** Two fronts over one store must carry the same
   controls, and the audit as it stands cannot say so: `MODULES` checks each module against its
   own panel, so a control missing from BOTH a front and its SVG passes. Add a `PAIRS` concept —
   two module keys plus an explicit allowed-difference list — and assert the control families
   match outside that list. Declare: `phase_distortion` ↔ `sands_phase_dist` (difference: 16
   jacks vs `light_pd_connect`). The Sands bands need no `PAIRS` entry once they read their
   standalone's SVG, because sharing one panel gives parity by construction; add one for any
   pair that keeps two SVGs.

   Where a pair can share **one generator**, do that instead and skip the lint for it. A check
   finds a divergence; one generator prevents it.

## 8. Order

Step 0 is the gate (§7) plus `ControlSite` plus the no-impact recorder (the RULE section above).
No panel moves until the suite is green with the point-based path gone, the audit extended, and
the recorder able to emit a golden for a module that has not been touched yet.

Then, per panel: **record the golden first**, move the standalone's body into the shared builder,
point the standalone at it with `siteFromPanel`, run the suite and show the golden unchanged,
then **stop and let the human feel-test the standalone**. Only after that, point the band at it
with `siteFromBand` and let the human feel-test the band.

A step is not done because it compiles and the suite is green. It is done when the golden is
unchanged and the human has said the panel feels right.

Panel order: **Distribution, Macro, East, Sends.**

Distribution first — not because it is lowest-risk but because it is the only panel where
the two consumers differ in both dimensions at once: anchor vs transform, and `inBase` 0 vs
39. Macro's band base is 0, so doing Macro first would leave the offset path untested
against a real value.

Stop after Distribution and report. Do not start Macro until the human has said the
Distribution standalone and the Distribution band both feel right.

**Step 5, after the four panels: the phase pair** (its own section above). It has no band and no
fold group work — it is two standalone fronts over one store, collapsed onto the same
`ControlSite` unit. Listed last because it is independent of the fold container: if the branch
is getting long, it can move to its own PR against master without blocking anything here.

## 9. Not in scope on this branch

- **Phase distortion is not a Sands panel, despite the name.** `SandsPhaseDistSubpanel` (audit
  key `sands_phase_dist`, 73 anchors) belongs to the **Monsoon** group if it ever folds — Rodney
  2026-12-05, recorded in `GROUP_PANEL_INVENTORY.md` §1. The association is 1:1 and runs to
  Monsoon: the panel owns the eight-set `PhaseDistStore` (`Monsoon.hpp:685`) and Monsoon reads it
  (`Monsoon.cpp:1885`). Phase distortion modifies transport, and transport is Monsoon's. The
  "Sands" prefix only records that the panel borrows the Sands Distribution grid layout.
  It is a candidate, not a band today — in no band enum, "hop-only (never a boundary, never a
  host)" in the expander walk. **Do not migrate it, do not add it to any Sands band list, and do
  not read `sands_phase_dist` as one of the Sands panels.** A rename is queued against the
  decision to fold it, not against this branch.

- **`EastTierSurface`.** A fold-hosted East still registers as nothing. The not-done note in
  `src/dsp/MacroTierSurface.hpp` stays. A previous attempt at this retype was scoped by
  grepping three variable names, broke five files on port families and three `lorGesture*`
  members the grep missed, and was reverted. If you take it on, enumerate by compiling, not
  by grepping.
- **The container chrome collision.** `docs/design/CC_FIX_FOLD_CONTAINER_CHROME_COLLIDES_WITH_BAND_ART.md`
  has three measured overlaps and four options. It is a layout call only the human makes.
- **The Straits fold** (§4 of `GROUP_PANEL_INVENTORY.md`). Build it on this shape afterwards,
  not by re-deriving it.
- **Regenerating the Distribution and Sends panels** onto the shared ladder to drop both
  `PANEL_LADDER_DRIFT_MM` pins to 0.

## 10. Traps that already cost this project time

- **A vertical constant used as a horizontal pitch.** `LANE_H` is 13mm of row pitch. It was
  used as a column pitch in the well's right edge. It compiled and was wrong. Any new mm
  arithmetic gets a test before it gets a draw call.
- **A test that covers two of three things is how the third keeps its bug.** The Sends band
  stayed on the old 27.0/12.6 ladder because its constants lived behind `#include <rack.hpp>`
  where the ladder test could not reach them.
- **Two sources for one question.** `bandPortCount` asked the band while `cabledPortCount`
  asked the plan. The silent direction was "declared 0, planned 6, six cables". One question,
  one source.
- **A second name for one thing.** A `bandName()` was added beside the pure-virtual `title()`
  that had no consumer. Give the existing name its consumer instead of adding a name.
- **Mutate every new oracle check.** A `wHidden <= wFull` check was written and deleted
  because it was implied arithmetically and never fired alone. An `xs.front()`/`xs.back()`
  mutation in the divider dedup survived every case because every empty band sat right after
  the first.

## 11. Non-negotiables from CLAUDE.md that bear on this

- Verify against code and tests, never a plausible narrative. If you fix behaviour, prove it
  with a test that FAILS before and PASSES after. When in doubt, read the code.
- You cannot verify Rack or behavioural things. Give yourself tested, mechanical tasks and
  say "needs Rack feel-test" for anything you cannot run. The human feel-tests in Rack.
- No backward compatibility for saved patches, and never shape a design around one.
- Plain, direct writing. No "load-bearing", "delve", "crucial", "underscore", "navigate",
  "landscape", "foster", "pivotal". No construction metaphors for abstract ideas. No
  "it's not X — it's Y". Short sentences.

Commits end with:
```
Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```

## 12. Decided, 2026-12-05

**The standalones migrate too, not only the bands.** Rodney: *"Assuming we migrate standalone
too."* Pointing only the bands at the shared unit would risk nothing today and leave two
copies, which is how this happened.

**And every such migration is gated on proving no impact** — see the RULE section near the top.
That is what makes migrating a working, feel-tested standalone acceptable: not care, a golden.

Nothing in this prompt is waiting on a decision. Start at step 0.

## 13. How to start — step 0, and nothing past it

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b feat/sands-controlsite
```

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`, then this file end to end before writing
anything.

**Registering a new gate in `test/run_all.sh`.** Step 0 adds gates, and the way to do that
changed on 2026-12-05 (#459). A gate now names itself where it fails and appears nowhere else:

```
if [ -z "$filter" ] || [[ "<tag>" == *"$filter"* ]]; then
  echo "<name>:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  <name> SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/<script>.py"; then
    note_fail "<name>"
  fi
  echo "-----"
fi
```

No declaration, no term in the exit condition, no echo line — those three places were a merge
conflict magnet and a careless resolution dropped gates while the suite stayed green.
`test/lint_run_all_gates.py` fails the suite if a block runs a python gate without a
`note_fail`, so a gate you forget to register cannot pass quietly. Keep that lint's block last.

Step 0 is five things and no panel changes:

1. **`src/ui/ControlSite.hpp`** — the one struct and the two factories (§2). `siteFromBand`
   needs the name → column-group map and the group-x transform (§3); take the group tables from
   the existing geometry headers and leave those headers alone for now.
2. **The no-impact recorder** — a new output mode on `test/audit_anchor_bind.py` emitting the
   per-control inventory described in the RULE section. Model it on `emit_port_gate()`; reuse
   `read_binds()`, do not write a second parser.
3. **Record and commit the goldens** for the modules the later steps touch, taken from this
   branch's untouched source: `sands_distribution`, `sands_macro`, `sands_east`,
   `sands_macro_send`, `phase_distortion`, `sands_phase_dist`. These describe the panels as they
   ship. They are the gate for every step after this one.
4. **The `PAIRS` parity concept** in the audit (§7 item 4), with the one entry
   `phase_distortion` ↔ `sands_phase_dist` and its allowed-difference list.
5. **Delete the band code outright** (Rodney, 2026-12-05, superseding the earlier `#if 0`/stub
   answer). No allowlist, no stub: the gate against a second copy is a compile error by removal,
   not a lint. Delete the four band headers (`SandsMacroHostBand.hpp`, `SandsEastHostBand.hpp`,
   `SandsDistributionBand.hpp`, `SandsSendsBand.hpp`), their four `*BandGeometry.hpp` headers (the
   geometry is band placement too — it rebuilds in steps 1-4 with the bands), and the two fold
   models that composed them (`SandsFold.{hpp,cpp}`, `SandsEastFold.{hpp,cpp}`). The blast radius
   is wider than "5 includes": the fold models are woven into the expander triad, so also drop
   their `addModel` lines (`plugin.cpp`), `plugin.json` slug blocks, externs (`Monsoon.hpp`,
   `MonsoonExpanderManager.hpp`, `MonsoonDiscovery.hpp`), the scan/`isSuiteChainModel` arms, the
   `lint_chain_model_lockstep.py` fold-model pin, the `*IdsCheck.cpp` geometry includes + asserts
   (keep the frozen-enum union asserts, §4), and the tests/lints whose only subject was the band
   code: `test_sands_band_ladder.cpp`, `test_fold_column_groups.cpp`, `lint_dist_band_geometry.py`,
   `lint_sends_band_geometry.py`, and the `band editor feed` + `container port config` gates in
   `run_all.sh` (both lose their only subject until the containers return). The slugs come back
   unchanged in steps 1-4 rebuilt on `ControlSite`; CI stays green because nothing references the
   deleted code.

Then: `RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh`
green, open a PR into `feat/fold-panel-arc`, and **stop**.

Do not start Distribution. Do not touch any standalone's placement. Do not add a class per
panel. Do not migrate the phase-distortion modules yet — that is step 5. Report what step 0
cost and what surprised you, and wait.

Two things to flag rather than solve, if you hit them: whether a band's `locate` can resolve
names from the panel SVG without the band owning an SVG handle of its own, and whether the
recorder can extract the store field from every accessor or only most of them. Both change the
shape of later steps and both are cheaper to settle before step 1 than during it.

**Both settled in step 0 (2026-12-05).** (a) `siteFromBand` takes a `panelSite` `ControlSite`
and wraps its `locate` — the band resolves names through the standalone's `siteFromPanel`, so it
needs no SVG handle of its own; the band transform is purely additive on top (`+ mmToPx(groupShift
+ originMm)`). (b) The recorder extracts the store field from `get*`/`set*` accessor calls and
from `].field` subscript reads, which covers most controls honestly; it records `-` for the
remaining case — a local-alias read (`const Set& s = ...; s.tilt`), which is exactly the phase
pair. That `-` is not a hole: the phase pair's coverage is carried by the `PAIRS` entry instead,
which is why both mechanisms exist.
