# CC PROMPT — Sands step 1b: the FoldBand class, the Distribution descriptor, and a host

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`, then
`docs/design/CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE.md` (the spec) and
`docs/design/CC_PROMPT_SANDS_STEP1_DISTRIBUTION.md` (step 1a, done). This file is step 1b
only. Where it disagrees with an older one, this file is newer.

Work branch: `feat/sands-foldband`, cut from `feat/fold-panel-arc`. PRs target the arc.

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b feat/sands-foldband
```

Build and test:
```
RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh
```
`test/run_all.sh` contains non-UTF-8 bytes. Edit it with Python in **bytes mode** only.

**Handing off: commit and push, then stop. Do not try to open the PR.** You have no `gh`
here and the push credentials are not yours. Push the branch and write your report; the PR
is opened from the Claude session that gave you this prompt, and **your report becomes the
PR body** — so put in it what a reviewer needs: what landed, which gate held and how you
checked it, what surprised you, and anything you decided that this prompt did not settle.
If the push fails on credentials, say so and leave the commit local; do not write a helper
script for it.

---

## 1. Where things stand

Step 0 (#460) and step 1a (#462) are merged. On the arc:

- `src/ui/ControlSite.hpp` — `Px`, `ControlSite{locate, inBase, outBase}`, `siteFromPanel`,
  `siteFromBand`. A band resolves names through the standalone's SVG: `siteFromBand` wraps
  `siteFromPanel` and adds the transform. `locate` returning false means "not shown here".
- `src/ui/SvgPanelKit.hpp` — `kitResolve(name, out)`, the one seam every `bind*` goes
  through. `siteActive = false` by default, so untouched modules behave exactly as before.
- `src/ui/SandsDistributionBuild.hpp` — `buildSandsDistribution(host, mon, m, site, placed)`,
  the panel build extracted from the standalone's constructor. **This is what the band will
  call.** It already works: the standalone runs on it and has been feel-tested in Rack.
- The whole container model survives: `FoldContainer.hpp` (with `IFoldBand`),
  `FoldPlacementCore`, `FoldColumnGroupCore`, `FoldBandSetCore`, `FoldPortPlanCore`,
  `FoldPanelWidthCore`, `SandsEditorFeed.hpp`, `SandsGrid.hpp`, `SandsMacroIds.hpp`.
- **There is no band and no fold model.** Step 0 deleted all four band files and both fold
  models. Everything deleted there is recoverable at **`3e86b85c^`** — use it for reference,
  not for restoration by copy. `src/SandsDistributionBand.hpp` was 324 lines,
  `src/SandsFold.cpp` 97, `src/SandsFold.hpp` 183.

## 2. Do this first: `FoldColumnGroupCore` has no test

`test/test_fold_column_groups.cpp` went with the band code in step 0. It had never been
registered in `TESTS[]`, so deleting it changed no coverage — but the core survives, and
`siteFromBand`'s transform is built on it. Everything below would sit on an untested core.

```
git show 3e86b85c^:test/test_fold_column_groups.cpp > test/test_fold_column_groups.cpp
```

That file has 94 checks in 15 sections. **Sections 1-10 are 60 checks** driving the core
against the file's own transcribed `AUTHORED_X` table and a stateless `oracleWidth()` — they
need none of the deleted headers. Keep those. **Sections 11-15 are 34 checks** reading
`MH::`/`DB::`/`EH::`/`SB::` from the deleted geometry headers; drop them, except section 13
(Distribution), which you can bring back against the descriptor you write below.

Register it in `TESTS[]`. `lint_test_registration.py` fails the suite if you forget.

## 3. One `FoldBand` class, four descriptors — not a class per panel

`IFoldBand` has **22 virtual members** (count it yourself; an earlier prompt said 17 and was
wrong). They divide:

- **13 are pure data** — `bandId`, `title`, `contentExtentPx`, `isJackPanel`, `flexible`,
  `edge`, `rank`, `inCount`, `outCount`, `alwaysOn`, `columnGroupCount`, `columnGroupName`,
  `columnGroupAlwaysOn`.
- **2 are per-instance state over the table** — `columnGroupVisible`,
  `setColumnGroupVisible`.
- **6 carry behaviour** — `declarePorts`, `columnGroupPorts`, `place`, `draw`,
  `releasePlaced`, `step`. Of those, `declarePorts`, `columnGroupPorts` and `releasePlaced`
  are mechanical over the table and the placed vector, so they belong on the shared class.
  That leaves three fields in the descriptor: a builder function pointer (`place` →
  `buildSandsDistribution`), `step`'s pair (`int Monsoon::*viewVoice` plus a feed function
  pointer — Macro and East differ only in those two), and the art (`draw`).

So: **one `FoldBand` holding a descriptor, plus one `constexpr` descriptor per panel.** A new
panel is a table, not a subclass. That is also what stops the next band re-deriving anything:
there is no subclass to put a second implementation in.

The band's `ControlSite` comes from `siteFromBand` over the Distribution panel's own SVG, with
the name → column-group map and the group-x transform. Take the group table from
`src/SandsDistributionBandGeometry.hpp` at `3e86b85c^` — **the column groups and the bound,
not the per-control stations.** Per-control coordinates come from the SVG now; that is the
whole point. `COL_BOUND_MM` for Distribution is `BAND_RIGHT_MM`, a real content edge.

## 4. The art: try the cheap thing first, show the human

`SandsDistributionBand.hpp` hand-drew **nothing** (0 nvg calls — Macro had 55, East 45, Sends
11). So Distribution is where to test whether a band can draw the panel's own art instead of
hand-rolling it: scissor to the group's authored x-span, translate by
`gx(group) - authoredGroupLeft(group)`, `svgDraw`. `svgDraw(NVGcontext*, NSVGimage*)` is in
the SDK at `include/window/Svg.hpp:62`; `nvgIntersectScissor` does the clip.

Whether it LOOKS right is a Rack feel-test — in particular the panel border once clipped to
interior spans. If it does not look right, say so and leave `draw` empty for Distribution; it
painted nothing before. **Do not** hand-draw art to make it look complete.

## 5. Restore one fold model

Bring back `SandsFold` with its `plugin.json` entry, same slug, hosting Distribution only. Use
`3e86b85c^:src/SandsFold.cpp` and `.hpp` for reference — 97 and 183 lines, mostly container
instantiation plus a band list. No backward compatibility for saved patches, per CLAUDE.md.

Step 0 also removed every woven reference: `addModel`, `plugin.json`, externs, the
expander-walk scan arms and `isSuiteChainModel`. `test/lint_chain_model_lockstep.py` exists
precisely because those two sets drift — it found a sixth occurrence of that bug on its first
run. Put the model back in **both** and let the lint confirm it.

## 6. Gates to bring back

Step 0 pulled four gate blocks from `run_all.sh` when each lost its only subject. Two regain
one here:

- **container port config** — its only `config()`-calling `ContainerModule` subclasses were
  the two fold models. Restoring `SandsFold` gives it a subject again.
- **dist band geometry** — restore with the descriptor.

The other two (**band editor feed**, **sends band geometry**) stay absent until later steps.
Create `test/gates_pending_restore.txt` on the model of
`test/lint_test_registration_allowlist.txt`: one line per removed gate, naming the step that
restores it, with a lint that **prints them on every run** so an absent gate is loud rather
than a comment nobody reads. A gate that quietly stops existing is the same failure as a test
that never runs — which this arc has already had once, with eight of them.

## 7. The gates that apply to everything here

- **The goldens must stay unchanged.** `test/goldens/wiring_*.txt`. Nothing in 1b should
  touch a standalone's wiring. If a golden moves, something is wrong; any edit to one is its
  own commit naming every line that moved and why.
- **Know what the golden does NOT pin**: one line per bind-call-site family, not per control.
  Three lines cover Distribution's 120 controls. The mapping *within* a family is pinned by
  nothing — not the golden, not the audit's counts, not PAIRS. If you move a `switch` that
  maps `(lane, param) → field`, move it verbatim and show it with `git diff -M`; compare arms
  **whitespace-normalised**, not byte-for-byte (a de-nesting move changes indentation and
  that is fine).
- **`asModule()` on a cached surface goes through `redDot::asModuleOrNull(p)`.** Never
  `p->asModule()`. It is pure virtual and `cachedMacroSandsVisual` is null with no Macro in
  the chain, so the bare form segfaults at the call site; `test/lint_as_module_null.py` fails
  the suite on it. This crashed Rack on 2026-12-05 and the guard one line above the bad call
  read `macroVis && …`, which looks like a null check and guards only itself. New band code
  will reach for cached surfaces — use the helper.
- **Register a new gate the current way**: `note_fail "<name>"` where it fails, and nowhere
  else. No declaration, no term in the exit condition, no echo line.
- **A new test goes in `TESTS[]`.** A per-file `Compile:` header is not a registration.

## 8. Non-negotiables from CLAUDE.md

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

## 9. What the human will feel-test

Say in your report which of these you could not check:

1. Drop a `SandsFold` with Distribution shown — it places all 120 controls and reads right.
2. Hide and show the Distribution column groups — the panel reflows and all-shown reproduces
   the authored panel exactly.
3. The art, if you attempted §4.
4. **The Distribution standalone still works.** 1b should not touch it, and the golden will
   say so, but a regression there is the thing that matters most.
5. Open it with no Monsoon and no Macro attached. That is the case that crashed Rack on
   2026-12-05, and a chain with everything present hides it.

## 10. Flag rather than solve

Still open from 1a, and four panels will inherit both — raise them in your report with a
recommendation, do not settle them alone:

- the builder's `Monsoon*` / `rack::Module*` parameter pair: is one always derivable from the
  other?
- whether `placed` wants to be a `std::vector<Widget*>` out-parameter at all, or whether the
  band can find its own widgets another way.

Do not start Macro, East, Sends, or the phase pair. Report what 1b cost and what surprised you.
