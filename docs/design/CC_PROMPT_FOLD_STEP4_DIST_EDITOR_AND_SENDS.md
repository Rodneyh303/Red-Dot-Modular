# CC prompt — fold step 4: the Distribution editor, and the Sends band

Rodney, 2026-12-07: "currently folds sands reverted to just being a Distribution module
(without a distribution display yet). maybe thats just this branch. would be good to see it
with the sands macro style controls and sends and distribution editor."

**It is just that branch, and nothing reverted.** `feat/lane-identity-and-mod-arcs` is cut
from `master`, and on `master` `SandsFold` has exactly one band:

```cpp
redDot::FoldBand distribution{ redDot::kSandsDistributionDescriptor, 0, 0 };   // master
```

On `feat/fold-panel-arc` it has two — `macroHost` and `distribution`. The Macro host band,
its controls and its editor are step 2 work and live only on the arc. So of the three things
Rodney wants to see, **the Macro-style controls are already built**; this task is the other
two.

Branch off the arc, per CLAUDE.md's one exception:

```
git checkout feat/fold-panel-arc
git pull --ff-only
git checkout -b feat/fold-step4-dist-editor-and-sends
```

## §1 The Distribution editor

`SandsDistributionBand.hpp:76-77` is explicit about what is missing:

```cpp
/*place*/        &buildSandsDistributionControls<SandsBandHostWidget>,
/*feed*/         nullptr,
/*draw*/         nullptr,
```

with the header note "feed/draw are null — the editor and band art are deferred (§4)". The
band places its 120 controls and has no editor and no art. That is the "distribution display"
Rodney is missing.

**THE TRAP, read this before you write a line.** The editor already exists:
`WarpCurveEditor` in `ui/WarpCurvePopup.hpp`. It has TWO construction sites today —
`SandsDistributionExpander.cpp:467` and `SandsPhaseDistSubpanel.cpp:359`. A third one for the
band is exactly the duplication step 2 §1 spent a day removing for `SandsVisualEditorV4`,
and `lint_single_editor_construction.py` exists because of it.

So: extract the construction into one shared builder the way §1 did —
`buildSandsDistributionEditor<W>(...)` beside `buildSandsDistributionControls`, resolving its
`Monsoon*` through a `std::function` rather than capturing a widget. The band and BOTH
existing callers take the result through an attach hook. Then extend
`lint_single_editor_construction.py` (or add its sibling) so `new WarpCurveEditor` may appear
in exactly one place, with the same named-exception mechanism it already uses for East.

Report the count before and after.

The feed is the second half: a `feedDistributionEditor(ed, m, viewVoice)` in
`ui/SandsEditorFeed.hpp` beside `feedMacroEditor`, and the descriptor's `/*feed*/` pointed at
the band's wrapper. Note what `feedMacroEditor` taught us — the standalone's live feed was an
inline block that did not call the shared function at all, so the two drifted. Do not repeat
that: make the standalone call the shared feed too, and say in your report whether it already
did.

Gate: the six wiring goldens unchanged, `audit_anchor_bind.py` passing, and the editor-count
lint failing against a second `new WarpCurveEditor`.

## §2 The Sends band

The port plan already reserves it (`SandsMacroIds.hpp`):

```cpp
kSends        = 1,                                  // band id, PERSISTED in FoldState
kSendsIn      = 0,    // "the Sends subpanel is 98 store-backed knobs and no jacks"
kSendsOut     = 0,
kSendsInBase  = kMacroHostInBase + kMacroHostIn;    // 39
```

So the band id and the (empty) port slice exist; the band does not. `run_all.sh`'s
gates-pending-restore block names what to bring back:

> sends band geometry (restores: step 4 (the Sends band). `lint_sends_band_geometry.py` was
> deleted with the Sends band in step 0; recreate it from `3e86b85c^` and re-wire the block
> when `SandsSendsBand` returns.)

Recreate that lint from `3e86b85c^` as the spec says, re-wire its block, and build
`SandsSendsBand` on the `kSandsMacroHostDescriptor` pattern. 98 store-backed knobs, no jacks,
so `configPorts` stays null and the band consumes no port id — confirm that the union count
is unchanged and say so.

Both bands are jackless-or-fixed, so `lint_container_port_config.py` must still report the
same union. State the before and after numbers.

## §3 What this is not

Do not touch the lane work on `feat/lane-identity-and-mod-arcs` or its parents (#479, #480) —
they are engine fixes queued for master and they reach the arc by merge, not by edit.

Do not start the East host band. The id formulas must be shared first
(`CC_PROMPT_SHARED_TIER_IDS.md`), or the container ends up mapping its two tiers through two
sets of arithmetic.

## §4 Order

1. §1's editor extraction, with the lint, before the feed — the lint is what stops the third
   copy appearing while you work.
2. §1's feed.
3. §2's Sends band and its restored geometry lint.

Each of the three is its own commit. Commit, push, write your report, stop — don't open the
PR.
