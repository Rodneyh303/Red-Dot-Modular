# Tessera source notes — zip-verified mechanics for the fold arc

Status: COMPLEMENT. The classification authority is GROUP_PANEL_INVENTORY.md (Rodney's
2026-11-22 rulings: 1:1 association folds, 1:many is an island) and the rulings live in
SEAMLESS_FOLD_PLAN.md (one ModuleWidget grows; old modules kept as models alongside;
declare-everything-up-front ports; packed-poly + mono-breakout, SUM combine). This doc
does NOT re-classify. It records what the actual Tessera source
(`res/tessera-main.zip`, read 2026-11-27) verifies about the mechanics those rulings
assume, plus a first pass of the port counts the inventory defers to freeze time.

(An earlier draft of this file re-derived a classification from plugin.json/source; it
is superseded by GROUP_PANEL_INVENTORY.md — notably it mis-classed Lantern as a fold
pane, where the 1:many ruling correctly makes it an island: a free-aimed VIEW.)

## 1. The resize mechanics, verified in Tessera's source

SEAMLESS_FOLD_PLAN rules "one ModuleWidget grows." Tessera's implementation of exactly
that, for reference when the spike hardens (file: `src/ui/TesseraWidget.cpp`):

- `applyWidth(int hp)`: `box.size.x = hp * RACK_GRID_WIDTH`; right screws repositioned
  to `width - 2*RACK_GRID_WIDTH`; the editor region fills `width - controlsWidth`
  (controls stay put at the left); extension/editor widgets toggled `visible` on wide.
- Row collision is one public call: `APP->scene->rack->setModulePosForce(mw, mw->box.pos)`
  after the size change — Rack shoves the neighbours; no private API.
- A `PanelResizeHandle` strip at the right edge drags the width; snap-closed below the
  midpoint between `kPanelMinHp = 24` (controls alone) and the editor minimum; clamped
  to `kPanelMaxHp = 160`.
- Persistence: `panelHp` in the module JSON, CLAMPED on load (never trust the saved
  value), kept under a `ui` sub-object that survives preset save/load selectively.

## 2. The second surface Tessera has and we haven't discussed

Besides the widened panel, Tessera has `EditorWindow`: a full-Rack-window overlay
(`OpaqueWidget` + an explicit event policy — every key/mouse inside is consumed so the
rack never pans or fires shortcuts behind it; only save/open/quit/fullscreen pass).
One open at a time; it closes itself if its module is deleted. Both surfaces host the
SAME pane stack (`EditorHost`), so the overlay is nearly free once panes exist.
Optional for us (Sands authoring is the plausible customer); independent of the fold.

## 3. Where Tessera differs from our rulings (deliberately, ours stand)

Tessera's editor surfaces carry NO jacks — its IO lives on small fixed breakout
modules. Our ruling is different and already made: ALL ports declared up front on the
group module, the pop-out merely reveals already-declared port widgets, packed-poly on
the main + mono-per-jack breakout on the pop-out, SUM combine. Recording the divergence
so nobody later "fixes" us toward Tessera: our way keeps cables valid across open/close
by construction, which is the stronger property for a patching instrument.

## 4. License

Tessera is GPL-3.0-or-later. Ruling (Rodney 2026-11-27): dot.modular WILL be open
source, license to be decided; no wholesale copying either way. Everything in §1–2 is
public Rack SDK usage (patterns, not code), so nothing above depends on the license
choice. `plugin.json` still says `"proprietary"` — update it when the license is chosen.

## 5. Port counts — EXPANDED (the freeze-time check GROUP_PANEL_INVENTORY deferred)

Done for the Straits/Sands fold group (2026-12-02). Two independent sources, made to
agree, because either one alone has been wrong:

- **declared** — `NUM_INPUTS` / `NUM_OUTPUTS` read off the compiler, not off the page,
  with `template <int N> struct Show; Show<Ids::NUM_INPUTS> x;` and the value taken from
  the incomplete-type error. The enums are arithmetic over constants in several headers;
  reading them by eye is how `SG_NUM_MOD_INPUTS` came to claim 8 ports for a loop that
  would write 10.
- **bound** — the physical jacks, from `test/audit_anchor_bind.py`'s per-family anchor
  counts (panel SVG anchors cross-checked against the widget's bind sites).

### READ THIS BEFORE USING THE NUMBERS: two namespaces are OFFSETS, not counts

`StraitsIds::NUM_INPUTS` is **95**, and Straits has **9** jacks. The enum opens at
`QUANT_CV_INPUT = MonsoonIds::NUM_INPUTS` (86), because Rack's `config()` may be called
only once per module and the expander reuses the host's input namespace. So the declared
value is an absolute end-index into a shared space. Subtract the base:

    Straits' own inputs = StraitsIds::NUM_INPUTS - MonsoonIds::NUM_INPUTS = 95 - 86 = 9

Taking 95 as a jack count would size a container's union block ten times too big.

### The group

| Module | declared in | declared out | bound in | bound out |
|---|---|---|---|---|
| StraitsBase | 9 (95 − 86) | 5 | 9 | 5 |
| StraitsEastSandsVisual | 47 | 7 | 47 | 7 |
| StraitsSandsMacroVisual | 39 | 7 | 39 | 7 |
| SandsDistributionExpander | 56 | 0 | 56 | 0 |
| MonsoonSandsVisualExpander (retired) | 42 | 7 | — | — |
| StraitsLaneExpander | 0 | 0 | 0 | 0 |
| StraitsSubgatePanel (x8) | 0 | 0 | 0 | 0 |
| StraitsQmixOctPanel | 0 | 0 | 0 | 0 |
| SandsMacroSendSubpanel | 0 | 0 | 0 | 0 |
| SandsPhaseDistSubpanel | 0 | 0 | 0 | 0 |

The five spawned panels declare `config(0, 0, 0, 0)` (Lane: params only) and contain zero
bind sites for ports, so the "they bind no ports of their own" claim holds by construction,
not by inspection.

Breakdowns of the non-obvious ones:

- **StraitsBase 9 in** = 1 quantiser CV + `SubgateKnobs::LEVELS * DECS` subgate mod jacks.
  The 8 is derived now, not spelled (see #430).
- **East 47 in** = 28 (7 lanes x LEN/OFF/ROT/SPR) + 7 dir mod + 7 deleg mod + 3 vlor CV
  + 1 vlor dir mod + 1 vlor deleg mod.
- **Macro 39 in** = 28 + 7 dir mod + 3 vlor CV + 1 vlor dir mod.
- **Distribution 56 in** = `LANES * PARAMS_PER_LANE`, one jack per (lane, param), one
  stride since #432.

### What the count found

Declared and bound disagree nowhere **now**. They disagreed in three places when the
census started, and each was a different shape:

1. `SG_NUM_MOD_INPUTS` was the literal 8 with "= LEVELS(2) x DECS(4)" in a comment, and
   seven sites wrote the index arithmetic out by hand while `lvlDec()` sat unused (#430).
2. East and Macro declared **8** outputs against **7** anchors: `PROB_OUT_START = 0` sat
   ahead of `PROB_OUT_MEL`, so the named lanes ran 1..7 while every consumer indexed
   `START + lane` over 0..6. One jack was reserved and never bound (#431).
3. The Distribution mod-jack ids ran on two strides, 6 then 2, frozen that way so a
   pre-gap patch's cables stayed put — which cost two id helpers and a branch (#432).

### The gap this census does NOT close

Nothing compares declared against bound automatically. `audit_anchor_bind.py` checks
anchors against binds — it knew `output_prob_` was 7 — and the enum said 8, and no check
spanned the two. That is how a dead slot survived.

A gate would need two things it does not have:

- **bind KIND.** `read_binds()` merges `bindParam` / `bindInput` / `bindOutput` into one
  name set, so it cannot total inputs and outputs separately. Anchor-name prefixes are not
  a substitute: StraitsBase's mod jacks are anchored `mod_sbg_{l}_{d}`, bound with
  `bindInput`, and match no `input_` prefix.
- **the base offset per namespace**, per the Straits case above. A plain
  `NUM_INPUTS == bound` assert would read 95 against 9 and fail on a correct module.

Worth building before the union enum is frozen, as its own piece.
