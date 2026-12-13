# Automation, MIDI mapping, and the host param budget

Measured in Bitwig against VCV Rack Pro 2.6.6, 2026-12-03/04, with the automation probe on
Sands Fold. Everything here is a reading or a decision taken from one, not a guess. The
numbers are what make the design fall out, so they come first.

Supersedes nothing; extends `NUM_PARAMS_MIGRATION.md`, which fixed the same class of problem
in 2026 when Monsoon's ~1128 params overflowed the pool.

---

## What was measured

**1. The host param pool is 1024 slots, shared across the Rack instance.**
Bitwig reported "1 of 1024" with only Sands Fold (one declared param) in the patch, and ~140
with Monsoon added. Not per module: Monsoon's own count moved the total.

**2. Overflow is a cliff, not a degradation.** A module past the ceiling exports **nothing**
— not "the extras are dropped". `NUM_PARAMS_MIGRATION.md` records the same failure: five
modules sized to ~1128 "overflow the host parameter pool and export NOTHING".

**3. Rack Pro writes `params[]` WITHOUT going through `ParamQuantity::setValue`.**
This is what the probe existed to settle, and it came back BYPASS: Monsoon attached, Bitwig's
lane sending -0.59, the store still reading 0. `setValue` is virtual and `setImmediateValue`
is not, so a `StoreParamQuantity` that overrides `setValue` never sees the write.

  **Consequence: a store-backed value cannot be reached by DAW automation, however the
  quantity is subclassed.** There is no interception trick. Anything that must be automated
  needs a real declared paramId.

**4. The same limit covers MIDI, and that matters more.**
`engine::ParamHandle` is `{moduleId, paramId, module}`. Every mapping route in Rack —
MIDI-Map, MIDI-CC, Stoermelder's µMAP and MIDI-CAT, Rack's own mapping — resolves through a
ParamHandle, so all of them can only target a **declared paramId**. Store-backed knobs are
invisible to every one of them, and a DAW is only one of them.

**5. `config()` sizes `params[]` AND `paramQuantities[]` together, and Rack Pro exports one
slot per SLOT, not per quantity.** So an id a module reserves but never `configParam`s still
reaches the host, nameless. Monsoon was exporting 90 such blanks — a gap in the middle of the
parameter list between the named controls and the dice/scrub/slew tail. Fixed by
`MONSOON_OWN_PARAMS`; gated by `test/lint_monsoon_param_export.py`.

**6. The counts that decide the design.**

| | params |
|---|---|
| Monsoon, after the 90-slot fix | 49 (was 139 declared) |
| Straits, target: 14 panels x 16 knobs | 224 |
| Straits base | ~10 |
| Sands Fold today | 1 |
| Colonnades (12 degrees): n weights + n cents | 24 |
| Colonnades Duo (24 degrees) | 48 |
| Sikit | not yet costed |

A full Monsoon + Straits rig at all-real-params is **283**. Against 1024 that is 3 rigs, with
the 4th over the cliff — and that is before Causeway, Sands, Shophouse or a Micro.

---

## The decisions

Six, all frozen once built, because `config()` runs once per module and a renumbering moves
every recorded automation lane.

**1. Straits' 16-knob panels are store-backed. All 14, the same way.**
224 of the 234 are these panels, and they are what does not scale. They are also edited on
screen rather than reached for mid-performance. `StraitsSubgatePanel` is already
`config(0, 0, 0, 0)` — the other 13 follow it, so this makes the family consistent rather
than introducing a second model.

**2. The Straits base's ~10 controls stay real params.**
These are the ones that go on a MIDI controller. They keep native automation and mapping with
no indirection.

**3. ONE pool on Monsoon, 64 slots — not a pool per module.**
Every store-backed control in the rig already resolves to Monsoon's `EditorState`: Sands
through `lookupMonsoon` and `m.getMacroSend(...)`, the Straits subgate panels through "the
StoreKnob authoring goes through Monsoon's store via the widget". One pool therefore reaches
all of them, and Monsoon is always present because it is the host they resolve to.

One shared pool at 64 costs the same as two per-module pools at 32, and the 64 are free to go
anywhere: a Sands-heavy patch spends them on Sands instead of stranding half on Straits. East
or any later group gets automation without adding slots.

  **The pool POLLS `params[]`; it does not intercept writes.** Measurement 3 proved
  interception unreliable for the DAW, and MIDI-Map may write the same way. Polling is
  correct whatever the writer does, and it is the pattern `StraitsBase.cpp:734` already runs.
  `StoreParamQuantity` is not needed for this.

**4. The Micro's weight faders stay real params.**
Already true — `MicroTuning.hpp:107`, `configParam(microTuning::weightParam(i), ...)`. They
are the same control as Monsoon's 12 semitone faders, which are automatable today, so the
Micro is first-class without any change.

**5. The Micro's cents move off params to the store; tuning changes by scene.**
`MicroTuning.hpp:109` declares `centsParam(n, i)` for every degree, so a Micro costs 2n: 12
weights + 12 cents on Colonnades, 24 + 24 on Duo. Moving cents halves that and removes 12-24
meaningless entries per Micro from the host's list.

Rodney's reasoning, and it holds: cents define what the instrument IS. Automating one degree's
cents gives a single note drifting out of tune against the others. The case that looks like a
counterexample — Carlos-style continuous morphs between tunings — supports it, because that is
many degrees moving together, which is one crossfade, not 24 independent lanes. Tuning changes
through Shophouse Micro's scenes: one automatable param selecting a scene. That is also where
the `presets/` tuning families land as a gesture.

**6. Leave one slot for a scene-morph param.**
Stepped scene switching covers the need now. A continuous morph between two scenes is the only
tuning gesture that ever wants a curve, and it is one control.

### The resulting budget

| | per rig |
|---|---|
| Monsoon | 49 |
| Straits base | 10 |
| Sands Fold | 1 |
| pool on Monsoon | 64 |
| Duo, cents moved off | 24 |
| | **~148** |

About 6 rigs before the cliff, against 3 for all-real-params, and the 224 Straits panel knobs
cost nothing per panel.

---

## Why not the alternatives

**All real params, container-owned.** 283 per rig, so the 4th Monsoon exports nothing. This
was the recommendation until the 234 figure and the multiple-Monsoon requirement landed; it
is wrong at that scale. It remains right for a small group that can afford its union.

**A pool per module.** Same total cost as one shared pool at double the size, but the slots
are stranded: a patch that barely touches Straits cannot spend its Straits pool on Sands.

**Intercepting writes with `StoreParamQuantity`.** Measurement 3 killed it. Keep the class for
display and for the right-click/menu path, not as an automation mechanism.

**Per-degree tuning automation.** Decision 5.

---

## What this does not reach, and other open ends

- **Colonnades/Duo degree state lives on the Micro module** (`mod->enabledState`, the cents),
  not in Monsoon's `EditorState`, so a Monsoon pool cannot address it. Accepted: decision 5
  says tuning is not an automation target anyway. A Micro-local pool would be needed if that
  ever changes.
- **Sikit is not costed.** `SikitIds::NUM_PARAMS` needs a look. Small, and it will not change
  the shape.
- **Pool slots show as generic names in the host.** Rack publishes param names at scan time,
  so a slot's label cannot follow its mapping — the DAW shows "Pool 1..64", not "Lane 2 Accent
  V5". VCV's own Host has the same limitation with its 16 VST parameters, so it is precedented,
  but expect it rather than discover it.
- **The mapping UI and its persistence are undesigned.** A slot must address which control in
  which group; `EditorState` indices give the addressing, the picker is the work.
  `MOD_ASSIGNMENT_DIRECTION.md` reaches the same picker from the CV side — assignable mod slots
  in place of fixed per-param jacks. If both get built they should share one table and one
  picker, since a pool slot and a CV slot differ only in where the value arrives from.
- **Moving the Micro's cents off params changes how they persist** — through JSON rather than
  free with `params[]`. Fine under the no-backward-compatibility rule, but it is a real change,
  not a reclassification.
- **The `.dmtune` loader writes cents through `params[]`** and would write to the store
  instead. That is the same code carrying the `enabledState[0]` force recorded in
  `CC_FIX_TUNING_MASK_ROOT_AND_TRANSPOSABLE.md`, so the two land together.

---

## Build order when this starts

1. Sikit's count, so the budget table is complete.
2. The pool on Monsoon: 64 real params, polled into `EditorState` each block. Rack-free core
   for the poll-and-reconcile decision, mutation-proven, before any widget.
3. The mapping UI and its persistence.
4. Convert the 14 Straits panels to store-backed, consistently.
5. The Micro's cents to the store, with the `.dmtune` loader and the `enabledState[0]`
   question in the same change.
