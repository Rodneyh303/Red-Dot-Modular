# CC PROMPT — Sands step 2: the shared ladder, then the Macro host band

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`, then
`docs/design/CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE.md` (the spec). Steps 0, 1a and 1b are
merged (#460, #462, #464). This file is step 2. Where it disagrees with an older prompt, this
one is newer.

Work branch: `feat/sands-macro-band`, cut from `feat/fold-panel-arc`. PRs target the arc.

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b feat/sands-macro-band
```

Build and test:
```
RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh
```
`test/run_all.sh` contains non-UTF-8 bytes. Edit it with Python in **bytes mode** only.

**Handing off: commit and push, then stop. Do not try to open the PR.** You have no `gh` here
and the push credentials are not yours. Push the branch and write your report; the PR is
opened from the Claude session that gave you this prompt, and **your report becomes the PR
body** — so put in it what a reviewer needs: what landed, which gate held and how you checked
it, what surprised you, and anything you decided that this prompt did not settle. If the push
fails on credentials, say so and leave the commit local; do not write a helper script.

---

## PART ONE — the ladder, then the Macro builder (one PR, two commits)

Parts 2a and 2b below go in the **same push**, as **two separate commits**: the ladder fix,
then the builder extraction. They touch different panels, so a problem in one does not confuse
the other, and separate commits keep a bisect possible.

Push once, write your report, stop. The human feel-tests both before Part Two.

### 2a — close the ladder drift

Do this commit first: the Macro band in Part Two sits beside Distribution, and until this
lands their rows are up to 1.5 mm apart.

`SandsDistributionBandGeometry.hpp:44` already explains the problem in its own words: the
standalone's ladder is `27.0`/`12.6`, SandsGrid's is `25.5`/`13.0`, and side by side *"the two
drifted by up to 1.5 mm across the lanes — a knob row not quite level with the lane it belongs
to. Which is the exact thing SandsGrid was written to stop."* It sets `ROW_TOP`/`ROW_PITCH` to
SandsGrid's values and `static_assert`s every lane against `SandsGrid::laneRowY`.

But since step 1a a band gets its y from the **panel SVG**, through `siteFromPanel`. The SVG is
the 52 HP standalone panel, still drawn on `27.0`/`12.6`. So those constants and their assert
now describe something the band does not use, and `lint_dist_band_geometry.py:60` tolerates the
gap on purpose with `PANEL_LADDER_DRIFT_MM = 1.6`.

Harmless while Distribution is the only band. The moment the Macro host band sits beside it in
2c, rows are off by up to 1.5 mm from the lanes they belong to.

The fix is two numbers:

1. `panel_src/gen_sands_distribution.py:43-44` — `ROW_TOP = 27.0` → `25.5`,
   `ROW_PITCH = 12.6` → `13.0`. Take them from SandsGrid rather than retyping literals if the
   generator can import it; a third copy of the ladder is how this started.
2. Regenerate the panel SVG.
3. `test/lint_dist_band_geometry.py:60` — `PANEL_LADDER_DRIFT_MM = 1.6` → `0`, and fix its
   comment, which currently explains why the drift is expected.

**Say this plainly in your report: it moves the Distribution STANDALONE's rows.** Lane 0 goes
up 1.5 mm and the pitch widens by 0.4 mm per lane. That is a visible change to a module that
ships and has been feel-tested, and it is the point — the standalone and the band now read one
panel on one ladder. The human needs to look at the standalone, not just the fold.

The wiring golden records anchor names, kinds, ids and accessors, not coordinates, so it should
**not** move. If it does, something other than geometry changed and you should stop.

### 2b — the Macro builder and the standalone

Second commit, same push. Mirrors step 1a, which worked. `src/StraitsSandsMacroVisual.cpp` is 1388 lines with 11 bind
sites; the build lives in the widget constructor.

1. Extract it into one free function in `src/ui/SandsMacroVisualBuild.hpp`:

   ```cpp
   template <class W, class Mod>
   void buildSandsMacroControls(W* w, Mod* mod, const ControlSite& site, /* see §2b.3 */);
   ```

   One function, no class. Follow `src/ui/SandsDistributionBuild.hpp`, which is the worked
   example, and `SandsEditorFeed.hpp` for the free-function-over-host-state shape.

2. Point the standalone at it with `siteFromPanel`. **`test/goldens/wiring_sands_macro.txt`
   must be UNCHANGED** — not re-recorded. Its 11 content lines cover 99 controls.

   Know what that golden does and does not pin: one line per **bind-call-site family**, not per
   control. It catches a family vanishing, a widget type changing, an id expression changing,
   the accessor set changing. It does **not** catch a remapping within a family. So if you move
   a `switch` that maps an index to a field, move it VERBATIM, and show it in your report with
   `git diff -M`. Compare arms **whitespace-normalised**, not byte-for-byte — a de-nesting move
   changes indentation and that is fine and expected.

3. **Settle the two couplings now, before three more panels inherit them.** Both were raised by
   the last session and agreed; the role half is already done (#464 moved it to the descriptor
   as a `std::function<bool()>` because the standalone's role changes live while a band's does
   not).
   - **`resolveMon`.** The Distribution builder still resolves Monsoon by calling
     `redDot::lookupMonsoon(mod)` inside its lambdas, which forces `mod` to be a chain module.
     Pass the resolver in explicitly, the way the role now is. Apply it to BOTH builders in this
     PR so they do not diverge.
   - **`placed` as an out-parameter.** Recommended dropped: `FoldBand::place` already diffs the
     kit's bound-key set before and after, so an out-param duplicates the ownership signal and
     invites the two to disagree. Drop it unless you find a reason it is needed, and say so
     either way.

4. Suite green, both goldens unchanged, push **both commits together**, and stop.

## PART TWO — the descriptor, the editor feed, and the art (a second PR)

**Part One is merged (#466). This is the current task.** Branch `feat/sands-macro-band-2`,
cut from `feat/fold-panel-arc`.

This one stays separate on purpose: the feed, the art decision and the first two-band layout
are all Rack-visible and none of them is mechanically checkable, so bundling them with Part One
would mean attributing any problem across five changes at once — which is the loop that cost
this project a week.

### What Part One changed that this part builds on

Read these before writing the descriptor; two of them change what you were going to write.

- **Both builders now share one signature** and neither takes a module:
  `(W* w, const ControlSite& site, std::function<bool()> macroRoleOf,
  std::function<Monsoon*()> resolveMon)`. `mod` was dropped once `resolveMon` carried the
  resolve and `macroRoleOf` the role — it had no remaining use. So
  `FoldBandDescriptor::place` no longer mentions `fold::ContainerModule` at all
  (`FoldBand.hpp:81`), and `buildSandsMacroControls` already fits that field as written.
- **`FoldBand::place` builds both callables itself** (`FoldBand.hpp:166`): the role from
  `d_.macroRole` by value, the resolver as `lookupMonsoon(host->module)`. The Macro descriptor
  needs no new plumbing for either.
- **`feed` still takes the module**: `void (*feed)(SandsBandHostWidget*, fold::ContainerModule*)`.
  That is the field you are filling in this part.
- **The Distribution panel moved onto SandsGrid's ladder**, so the two bands' rows now agree.
  That was the point of 2a; §4 below is where you find out whether it worked.
- **On Windows, run the suite from the MSYS2 shell.** CLAUDE.md now says so. A previous session
  lost most of a task to four symptoms with one cause — a different `g++` on PATH. Do not patch
  `run_all.sh` for it.

**Report the art decision explicitly** (§3 below) rather than letting it land silently in the
diff. It is the one judgement here that the human should see before it is buried.

1. **The descriptor.** `kSandsMacroHostDescriptor`, on the same `FoldBandDescriptor` shape as
   `kSandsDistributionDescriptor`. Ports: `kMacroHostIn = 39`, `kMacroHostOut = 7`,
   `kMacroHostInBase = 0`, `kMacroHostOutBase = 0` — so for the Macro host band the ids are
   already the standalone's and nothing moves. `macroRole` is **not** a Distribution-only field
   conceptually, but it is only read by the Distribution builder; set it correctly anyway.
   The deleted `SandsMacroHostBandGeometry.hpp` at `3e86b85c^` has the column table and
   `COL_BOUND_MM = PROB_OUT_X + LOR_JACK_R_MM` — take the **column groups and the bound, not the
   per-control stations.** Per-control coordinates come from the SVG now.

2. **The editor feed — this is the one that was missing the first time round.** Macro hosts a
   live lane editor, so `feed` is no longer `nullptr`: point it at `feedMacroEditor`
   (`src/ui/SandsEditorFeed.hpp:40`). The original fold work placed the editor and never fed it,
   which is one of the four bugs that caused this restart. `test/lint_band_editor_feed.py` is
   still on disk and its gate block is listed in `test/gates_pending_restore.txt` as returning
   at "step 2+". **Re-wire that block in this PR and remove the line from the pending file** —
   the lint exists precisely to catch a placed-but-unfed editor.

3. **The art.** The deleted `SandsMacroHostBand.hpp` hand-drew 55 nvg calls; the standalone
   makes 7, because the rest of its art is in the SVG. So the band was re-deriving art the panel
   already had, which is the same disease as the coordinates.

   Try the clipped-SVG approach: per visible column group, scissor to the group's authored
   x-span, translate by `gx(group) - authoredGroupLeft(group)`, `svgDraw`.
   `svgDraw(NVGcontext*, NSVGimage*)` is at `include/window/Svg.hpp:62`; `nvgIntersectScissor`
   does the clip. Distribution deferred this because its band painted nothing; Macro is where it
   pays.

   Whether it LOOKS right is a Rack feel-test — the panel's own border, once clipped to interior
   spans, is where I would expect trouble. If it is wrong, say so and fall back to the 55 nvg
   calls behind a per-band art field, recording in your report that the duplicate coordinates
   are still there. **Do not** quietly hand-draw art to make the fold look finished.

4. Add the band to `SandsFold` alongside Distribution. This is the first two-band container, so
   it is the first real test of `FoldPlacementCore`, the port union and column reflow together.
   `FoldBand::releasePlaced` uses a bound-key diff that step 1b noted "assumes one band per
   container" — check that assumption now that it is false, and fix it if it is wrong.

5. Suite green, goldens unchanged, push, stop.

## Also in scope, small

`declared-vs-bound ports` fails on the human's MinGW machine with `M_PI`/`M_SQRT2` undeclared —
the SDK headers want `_USE_MATH_DEFINES`. It passes on the house SDK, and it is pre-existing,
confirmed on a clean base branch. One `-D_USE_MATH_DEFINES` on that gate's compile line, as its
own commit. A permanently red local check trains everyone to ignore reds.

## The gates that apply throughout

- **Goldens unchanged.** `test/goldens/wiring_*.txt`. Any edit to one is its own commit naming
  every line that moved and why.
- **`redDot::asModuleOrNull(p)`, never `p->asModule()`.** It is pure virtual and
  `cachedMacroSandsVisual` is null with no Macro in the chain, so the bare form segfaults at the
  call site. `test/lint_as_module_null.py` fails the suite on it. This crashed Rack on
  2026-12-05, and Macro band code will reach for cached surfaces.
- **Register a new gate the current way**: `note_fail "<name>"` where it fails, nowhere else.
- **A new test goes in `TESTS[]`.** A per-file `Compile:` header is not a registration —
  eight tests on this arc said `Compile: see run_all.sh` and never ran.
- **The expander-walk scan set and `isSuiteChainModel` are LOCKSTEP.** If you touch model
  registration, `test/lint_chain_model_lockstep.py` is watching.

## Non-negotiables from CLAUDE.md

- Verify against code and tests, never a plausible narrative. If you fix behaviour, prove it
  with a test that FAILS before and PASSES after. When in doubt, read the code.
- You cannot verify Rack or behavioural things. Give yourself tested, mechanical tasks and say
  "needs Rack feel-test" for what you cannot run.
- No backward compatibility for saved patches, and never shape a design around one.
- Plain, direct writing. No "load-bearing", "delve", "crucial", "underscore", "navigate",
  "landscape", "foster", "pivotal". No construction metaphors for abstract ideas. No
  "it's not X — it's Y". Short sentences.

Commits end with:
```
Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```

## What the human will feel-test

Name in your report which you could not check:

**After Part One**, in one Rack session — two panels, neither of them a fold:
- the **Distribution** standalone with its rows moved: the whole panel, not just the knob grid,
  since the generator moved the lane background too. Correctness is already covered by
  `lint_dist_band_geometry.py` with the pin at 0; what needs eyes is whether it still looks
  right.
- the **Macro** standalone, unchanged in every respect. The golden pins the wiring and
  `siteFromPanel` is `findNamed`+`centerOf` verbatim, so there is little left to go wrong — but
  a regression here would matter more than anything else in this step.

**After Part Two:** a `SandsFold` with Macro and Distribution both shown — rows level across the two
bands, which is what 2a was for; the Macro lane editor actually updating, which is what the feed
is for; column hide/show reflow with two bands; and the module opened with no Monsoon and no
Macro attached, which is the case that crashed Rack on 2026-12-05.

Do not start East, Sends, or the phase pair. Report what step 2 cost and what surprised you.
