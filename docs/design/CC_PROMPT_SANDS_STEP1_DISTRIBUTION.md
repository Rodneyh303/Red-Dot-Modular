# CC PROMPT — Sands step 1: Distribution onto ControlSite

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`, then
`docs/design/CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE.md` end to end. That file is the spec;
this one is step 1 only. Where they disagree, this file is newer.

Work branch: `feat/sands-dist-controlsite`, cut from `feat/fold-panel-arc`.
PRs target `feat/fold-panel-arc`.

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b feat/sands-dist-controlsite
```

Build and test:
```
RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh
```
`test/run_all.sh` contains non-UTF-8 bytes. Edit it with Python in **bytes mode** only.

**Handing off: commit and push, then stop. Do not try to open the PR.** You have no `gh`
here and the push credentials are not yours, so opening one costs a round trip and produces
a script nobody runs. Push the branch and write your report; the PR is opened from the Claude
session that gave you this prompt. Your report is what goes in the PR body, so put in it what
a reviewer needs: what landed, which gate held and how you checked it, what surprised you,
and anything you decided that the prompt did not settle. If the push itself fails on
credentials, say so plainly in the report and leave the commit local — do not write a helper
script for it.

---

## 1. Where things stand

Step 0 merged as #460. On the arc now:

- **`src/ui/ControlSite.hpp`** — `struct Px {float x, y;}`, `struct ControlSite
  {std::function<bool(const std::string&, Px&)> locate; int inBase, outBase;}`, and two
  factories: `siteFromPanel(Kit* kit)` and `siteFromBand(panelSite, groupOf, groupShiftMm,
  groupShown, originMm, inBase, outBase)`. A band resolves names through the standalone's SVG
  — `siteFromBand` wraps `siteFromPanel` and adds the transform. `locate` returning false
  means "this panel does not show that control", which is how a hidden group places nothing.
- **The wiring recorder** — `audit_anchor_bind.py --emit-wiring` / `--check-wiring`, run in the
  suite as the "panel wiring goldens + pairs" gate (`test/run_all.sh:754`).
- **Six goldens** in `test/goldens/wiring_*.txt`, recorded from untouched source.
- **The whole container model survives**: `FoldContainer.hpp` (with `IFoldBand`),
  `FoldPlacementCore`, `FoldColumnGroupCore`, `FoldBandSetCore`, `FoldPortPlanCore`,
  `FoldPanelWidthCore`, `SandsEditorFeed.hpp`, `SandsGrid.hpp`, `SandsMacroIds.hpp`.
- **Deleted in step 0**: the four band files, their four `*BandGeometry.hpp`, and **both fold
  models** (`SandsFold`, `SandsEastFold`). There is no band and no fold host right now. That
  changes what step 1 means — see §2.

## 2. Step 1 is two PRs, not one

The spec's §8 says "point the band at it" after the standalone. There is no band to point, and
no container registered to host one, so the band half now means recreating both on the new
shape. That is too much for one reviewable change. Split it, and **stop between**.

### Step 1a — the shared builder and the standalone (this PR)

1. Extract the panel build out of `SandsDistributionExpanderWidget`'s constructor
   (`src/SandsDistributionExpander.cpp:434`, running to about `:620`, where `step()` begins)
   into one free function:

   ```cpp
   void buildSandsDistribution(rack::ModuleWidget* host, Monsoon* mon, rack::Module* m,
                               const redDot::ControlSite& site,
                               std::vector<rack::Widget*>& placed);
   ```

   Follow `src/ui/SandsEditorFeed.hpp` for the shape: a free function over host-owned state,
   no engine pointer, nothing polled. One function, no class. The four bind sites are loops —
   the knob loop near `:475`, the mod-jack loop at `:560`, the focus-button loop at `:567` —
   and they stay loops.

2. Point the standalone at it with `siteFromPanel`. Its 120 anchors keep their names, ids and
   accessors. `inBase`/`outBase` are 0 for a standalone.

3. **The gate: `test/goldens/wiring_sands_distribution.txt` must be UNCHANGED.** Not
   re-recorded. If it changes, the refactor altered the panel's wiring and the change is wrong
   until you can say which line moved and why.

   **Know what that golden actually pins, because it is weaker than its own header says.** It
   holds **three content lines for 120 controls** — one per bind-call-site family, not one per
   control, despite the header reading "One line per bound control" (fix that header line in
   this PR). For Distribution the three are `input_dexpmod_`, `param_dexp_` and
   `param_dfocus_`, each with its widget type, its id expression as source text, and the union
   of accessor names the family touches.

   So it catches a family vanishing, a widget type changing, an id expression changing, and the
   accessor set changing. It does **not** catch a remapping *within* a family: the 56 knobs are
   7 lanes × 8 params behind one `switch`, and transposing two params leaves the accessor set
   identical and the golden unchanged. `audit_anchor_bind.py`'s per-family counts pin the
   counts, not the mapping. PAIRS does not help — it compares control sets between two panels.

   **So for this step the accessor switch moves BYTE-IDENTICALLY.** It is a relocation, not a
   rewrite: no reordering, no reindenting, no "while I'm here" tidying. Show it in the PR with
   `git diff -M --find-copies-harder` demonstrating the lines as pure movement. If you think a
   line must change, stop and say which and why before changing it.

4. Run the suite. Open the PR. **Stop.** The human feel-tests the Distribution standalone in
   Rack before 1b starts.

### Step 1b — the band and a host (the next PR, after the feel-test)

Do not start this until the human says 1a feels right.

1. **First, restore `FoldColumnGroupCore`'s test.** It has none: `test_fold_column_groups.cpp`
   was deleted with the band code in step 0. It was never registered in `TESTS[]`, so deleting
   it changed no coverage — but the core survives and `siteFromBand`'s transform depends on it,
   so 1b would be built on an untested core. Recover it from
   `git show 3d5b3a59^:test/test_fold_column_groups.cpp` (or any commit before the deletion).
   Its sections 1-10 are **60 checks** driving the core against the file's own transcribed
   `AUTHORED_X` table and a stateless `oracleWidth()` — they need none of the deleted headers.
   Sections 11-15 are **34 checks** reading `MH::`/`DB::`/`EH::`/`SB::` from the deleted
   geometry headers; leave those out, and bring back the Distribution ones (section 13) with
   the descriptor in this step. Register it in `TESTS[]` — `lint_test_registration.py` now
   fails the suite if you forget.

2. Build the `FoldBand` class and the Distribution descriptor, per §2 of the spec: **one class
   holding a descriptor, not a class per panel.** Every one of `IFoldBand`'s 17 virtuals is
   data or a function pointer — 15 are pure data, `step()` is a `int Monsoon::*viewVoice` plus
   a feed function pointer, and `draw()` is the art (§2 again: try the clipped-SVG approach on
   Distribution first, since it hand-drew nothing, and show the human before Macro or East).

3. Restore one fold model to host it, with its `plugin.json` entry. Same slug as before
   (`SandsFold`). No backward compatibility for saved patches, per CLAUDE.md.

4. Suite green, goldens unchanged, PR, feel-test.

## 3. The no-impact rule applies to every step

From the spec's RULE section, and it is the reason touching a working standalone is acceptable
at all: **record the wiring before the change, assert it after.** For Distribution the golden
already exists, recorded from untouched source in step 0, so there is nothing to record — just
do not let it change. Any edit to a committed golden is its own commit naming every line that
moved and why. A step is not done because it compiles and the suite is green; it is done when
the golden is unchanged and the human has said the panel feels right.

What the golden does not cover: how the panel LOOKS. The art is outside it and needs the
human's eye.

## 4. Carried over from #460's review

- **Four gates were removed from `run_all.sh` in step 0** — band editor feed, container port
  config, dist band geometry, sends band geometry — each having lost its only subject. A
  comment is the only thing scheduling their return, and `lint_run_all_gates.py` checks
  registered gates, not absent ones. In 1b, bring back the two that regain a subject (container
  port config once a fold model calls `config()`, dist band geometry with the descriptor). For
  the other two, add a `test/gates_pending_restore.txt` on the model of
  `test/lint_test_registration_allowlist.txt`: one line per removed gate, with the step that
  restores it, and a lint that prints them on every run so the absence is loud rather than a
  comment nobody reads.
- **The within-family mapping is ungated on EVERY panel, not just the phase pair.** I first
  wrote this up as a step 5 problem: the phase pair's 64 knobs read through
  `const PhaseDistSet& s = …; s.tilt`, so the recorder cannot name the field and records `-`.
  Looking at the goldens as written, it is broader than that. Because a golden line covers a
  bind-call-site family rather than a control, no panel's `(lane, param) → field` mapping is
  pinned anywhere: not by the golden, not by the audit's counts, not by PAIRS. Transposing two
  params inside any of these switches passes the whole suite.

  Step 1 handles it by moving the switch byte-identically (§2). That works for a relocation and
  not for step 5, which genuinely merges two switches into one. Before step 5, one of these has
  to exist: a per-control wiring golden that resolves one level of local alias (`const T& s =
  <expr>;` then `s.field` → `<expr>.field`), or a unit test over every `(index, param)` pair
  once the switch is an extractable function. The second is cheaper and stronger. Recorded here
  so it is not assumed away — and so nobody reads "the golden is green" as "the mapping is
  pinned".
- **One pre-existing red on the human's MinGW machine**, not caused by this work: the
  `declared-vs-bound ports` gate fails with `M_PI`/`M_SQRT2` undeclared, because the SDK headers
  want `_USE_MATH_DEFINES`. It passes on the house SDK. Worth one `-D_USE_MATH_DEFINES` on that
  gate's compile line, as its own small commit to master — a permanently red local check trains
  everyone to ignore reds.

## 5. Non-negotiables from CLAUDE.md

- Verify against code and tests, never a plausible narrative. If you fix behaviour, prove it
  with a test that FAILS before and PASSES after. When in doubt, read the code.
- You cannot verify Rack or behavioural things. Give yourself tested, mechanical tasks and say
  "needs Rack feel-test" for what you cannot run.
- No backward compatibility for saved patches, and never shape a design around one.
- Plain, direct writing. No "load-bearing", "delve", "crucial", "underscore", "navigate",
  "landscape", "foster", "pivotal". No construction metaphors for abstract ideas. No
  "it's not X — it's Y". Short sentences.
- `test/run_all.sh` is the source of truth for the `TESTS[]` registry. A per-file
  "Compile:" header is not. Eight tests on this arc said `Compile: see run_all.sh` and were
  never registered, so they never ran — that is what `lint_test_registration.py` now prevents.
- Register a new gate the current way: `note_fail "<name>"` where it fails, and nowhere else.
  No declaration, no term in the exit condition, no echo line.

Commits end with:
```
Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```
PR bodies end with:
```
🤖 Generated with [Claude Code](https://claude.com/claude-code)

https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```

## 6. Flag rather than solve

Two things worth a sentence in the PR instead of a decision:

- Whether the extracted builder wants the `Monsoon*` and the `rack::Module*` separately, or
  whether one of them is always derivable from the other. Four panels will use this signature
  and it is cheaper to settle now than at step 3.
- Whether `placed` should be a `std::vector<Widget*>` out-parameter at all, or whether the band
  can find its own widgets another way. It exists so a band can show and hide a column group;
  if there is a cleaner seam, say so before three more panels depend on this one.

Do not start Macro, East, Sends, or the phase pair. Report what 1a cost and what surprised you.
