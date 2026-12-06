# CC PROMPT — step 2 fixup: the duplicate editor, and five visual bugs

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`. This comes **before** step 3 (the
EastTierSurface retype). Fixing the duplication now costs one panel; after East it costs two,
because East would become the third copy.

Work branch: `feat/sands-step2-fixup`, cut from `feat/fold-panel-arc`. PRs target the arc.
Commit and push, then stop — do not open the PR. Your report becomes the PR body.

On Windows run the suite from the MSYS2 shell (CLAUDE.md says why).

---

## 1. The duplicate editor — do this first

The shared builder `src/ui/SandsMacroVisualBuild.hpp` places **zero** editors. The standalone
builds one at `StraitsSandsMacroVisual.cpp:174`; the band builds another at
`SandsMacroHostBand.hpp:105`. They are the same code:

| | standalone | band |
|---|---|---|
| construct | `new SandsVisualEditorV4(POLY)` | same |
| `setLaneCount` | `POLY_LANES` | same |
| `box.pos` | `mm2px(Vec(ED_X, ED_Y))` | `Vec(editorX0Px, mm2px(ED_Y))` |
| `box.size` | `mm2px(Vec(ED_W, ED_H))` | same |
| padding, `showControlBar`, `rangeLaneH` | | same |
| `onRangeEdit` | `[this]` | `[resolveMon]`, same body |

It differs in exactly the two things this arc already solved generically: **x placement**
(`ControlSite`) and **Monsoon resolution** (`resolveMon`). It escaped because Part One
extracted the eleven `bind*` families and the editor is not a `bind*` site, so it stayed in the
constructor and the band wrote its own. Nothing catches it — the wiring golden covers only
bind-call-site families, and `lint_band_editor_feed.py` checks that a feed *exists*, not that
two constructions agree. They have already drifted: the band's copy dropped the standalone's
addressing comments in the commit that created it.

**Move the construction into the shared builder**, taking the site and the resolver like
everything else. `placeEditor` then comes off `FoldBandDescriptor` and East inherits one
implementation instead of writing a third.

The editor's x is the one real difference: the standalone uses an authored `ED_X`, the band a
placed `editorX0Px`. That is what `ControlSite::locate` is for — give the editor an anchor name
and let it resolve like a control, or pass its x through the site. Either way, one construction.

**Add a gate.** The two copies compiled, passed 213 test files and 20 gates, and were found by
reading. Extend `lint_band_editor_feed.py`, or add a lint beside it: `new SandsVisualEditorV4`
may appear in exactly ONE place in `src/` outside `SandsVisualEditorV4.hpp` itself. A second
construction should fail the suite, not wait for someone to notice.

## 2. The 16-column probability lane cap — affects the SHIPPED standalone too

Reported 2026-12-05 and still open: the probability lanes display 16 columns and cannot be
extended, on **both** Sands Macro standalone and the Macro fold band. Same bug, one cause.

**What I eliminated, so you do not redo it:**

- `SandsVisualEditorV4::STEP_COUNT` is `kPatternLengthCap` = **32**, with a `static_assert`
  (`SandsVisualEditorV4.hpp:39-40`). Every drag, clamp and draw in the editor uses `STEP_COUNT`.
  The editor is not the cap.
- `kLaneLengthMax == kPatternLengthCap == 32` (`PatternEngine.hpp:69,78`). The constants agree.
- `SequencerEngine::effectiveLaneLor` (`:1651`) **always writes** `L` — it is not a stale
  default surviving from the caller.
- `Monsoon::setVoiceLorMacro` (`Monsoon.hpp:1189`) writes the store **unclamped**.

**What is left, and where I would look:**

- `src/dsp/SandsModifierResolver.hpp:375` says in its own comment that "the voice-LOR CV fold
  keeps the recorded **{1,16}/{0,15}** calibration" — a 1..16 range named explicitly, next to
  lane sites that use `{1,kLaneLengthMax}` (32). That asymmetry is deliberate per the comment,
  so establish whether the range strip's authored length rides this fold before changing it.
- Literal `16` fallbacks still in the LOR path: `SandsEditorFeed.hpp:70` (`ownLen = 16`) and
  `:162` (`cvLen = 16`) are defaults before `effectiveLaneLor` overwrites them, which is safe
  today but would mask a failure to write; `MonsoonExpanderManager.cpp:485` uses `16.f` as a
  null-module fallback inside a clamp whose bound is `kLaneLengthMax`.

**Prove it with a test that fails before and passes after.** The engine side is Rack-free, so a
unit test asserting that a lane length of 32 survives the write/read round trip is possible
without Rack. Do not fix this by eye.

## 3. Re-enabling a band shows only part of it — three symptoms, one chain

Reported with screenshots: with Distribution shown the fold is correct; untick and it correctly
disappears; **re-tick and only a small part of Distribution appears**; then tick/untick any
column group and **more of it appears**. The module is visibly narrower after the re-tick than
on first show.

That last detail is the tell — the container resized too small, so this is a width computation,
not a draw bug. The chain, which I traced but did not instrument:

```
ContainerWidget::toggleBand            FoldContainer.hpp:547
  → m->setBandEnabled(id, on)                 :195   (mutates enabledBands, re-clamps panelHp)
  → resizeWithHistory(m->minContentHp())      :550   ← resizes to the MINIMUM
  → rebuildLayout()                           :551
```

and the minimum comes from each band's extent:

```
FoldBand::contentExtentPx()            FoldBand.hpp:116  = mmToPx(columnLayout().widthMm)
  → columnLayout()                             :251  builds its groups from colVisible_
  → colVisible_                                :110  assign(colCount, 1) at construction
```

So `minContentHp()` is under-reporting when a band is re-enabled, and a subsequent column
toggle recomputes something that fixes it. The column-visibility state feeding
`columnLayout().widthMm` is the first place to look: a band's extent is only right if
`colVisible_` is right at the moment `minContentHp()` runs.

**This is reproducible without Rack.** `FoldBandSetCore`, `FoldPanelWidthCore` and
`FoldColumnGroupCore` are pure and already have tests. Write a failing unit test first —
enable a band, disable it, re-enable it, and assert the extent and min-content width match the
first-enable values. If that test passes while Rack still shows the bug, the fault is in the
widget path instead and you have narrowed it for free. Either way the test is the deliverable,
because this is a state bug and a state bug without a test comes back.

## 4. Overlap at the Distribution/Macro boundary

Visible in the screenshots at Distribution's left edge against the Macro band's right edge.
Likely the same stale-width chain as §3 — a band placed against a width that has since changed
— so re-check it once §3 is fixed before chasing it separately. If it survives, it is band
origin arithmetic: `FoldPlacementCore` hands each band an absolute x, and `siteFromBand`
displaces controls by `gx(group) - authoredGroupLeft(group)` from there.

## 5. "Visual distribution not yet showing" — not a bug

`kSandsDistributionDescriptor` has `/*feed*/ nullptr` and `/*placeEditor*/ nullptr`
(`SandsDistributionBand.hpp:76,84`). The Distribution curve editor was never placed in the
band — step 1b deferred it deliberately and recorded it. So there is nothing to show yet.

Decide whether it comes back here or later, and say which in your report. If here: it goes
through the same single construction §1 creates, not a second copy.

## The gates, unchanged

- **The six wiring goldens must stay UNCHANGED.** §1 moves an editor construction, which is not
  a `bind*` site, so it should not touch them. If a golden moves, something else changed.
- **`redDot::asModuleOrNull(p)`, never `p->asModule()`** — pure virtual, null with no Macro in
  the chain, crashed Rack on 2026-12-05. `lint_as_module_null.py` enforces it.
- **Register a new gate the current way**: `note_fail "<name>"` where it fails, nowhere else.
- **A new test goes in `TESTS[]`** — a `Compile:` header is not a registration.

## Non-negotiables from CLAUDE.md

- Verify against code and tests, never a plausible narrative. If you fix behaviour, prove it
  with a test that FAILS before and PASSES after. When in doubt, read the code.
- You cannot verify Rack things. Say "needs Rack feel-test" for what you cannot run.
- No backward compatibility for saved patches.
- Plain, direct writing. No "load-bearing", "delve", "crucial", "underscore", "navigate",
  "landscape", "foster", "pivotal". No construction metaphors. No "it's not X — it's Y".

Commits end with:
```
Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```

## What the human will feel-test

1. The Macro **standalone**, unchanged after §1 — its editor is the one being moved.
2. Lane lengths past 16 on the standalone **and** the fold band (§2).
3. The tick/untick/re-tick Distribution sequence from the screenshots (§3), and the boundary
   (§4).
4. No Monsoon and no Macro attached — the 2026-12-05 crash case, still worth re-checking after
   any change in this area.
