# Assignable mod slots, and hiding jacks — a direction to explore

Status: exploration. Nothing decided, no code, no branch. Written 2026-12-13 from a chat
discussion with Rodney so the reasoning and the verified facts survive. Everything marked
VERIFIED was read out of the tree on that date, with the file and line; everything else is a
proposal or an open question and is labelled as such.

Related, and read these first if you pick this up:
- `AUTOMATION_PARAM_BUDGET.md` — the host param pool, measured in Bitwig. Decision 3 (a 64-slot
  pool on Monsoon) is the same addressing problem from the DAW side.
- `CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md` — specced, not built. This direction would change it.
- `FOLD_CONTAINER_ARCHITECTURE.md` — the container and band model that direction B rests on.

---

## The problem

Distribution gives every lane 8 mod jacks: 7 lanes x 8 params = 56 jacks. Rodney's objection
is that nobody modulates all eight params of a lane at once, so most of those jacks are dead in
any given patch while still costing panel width.

The width is real. From `SandsDistributionBandGeometry.hpp`:

| group | span |
|---|---|
| focus | — |
| 8 knob columns | 70 mm between first and last centre, `KNOB_DX = 10` |
| 8 mod-jack columns | 58.8 mm between first and last centre, `JACK_DX = 8.4` |
| editor | `EDITOR_X0 = 164` to `EDITOR_X1 = 260.16` |

Cutting 8 jack columns to 2 recovers 6 x 8.4 = 50.4 mm, which is 9.9 HP.

The same question applies to LOR and spread on the Macro tier (7 lanes x 4 items), where 4 to 3
looks like the sensible cut rather than 4 to 2.

---

## What is verified

**1. East LOR and spread mods are voice-poly today.**
`MonsoonExpanderManager.cpp:231` — `eastVisual->inputs[cvId(r,c)].getPolyVoltage(v) / 10.f`
inside the per-voice loop. Channel v feeds voice v.

**2. East distribution mods are NOT voice-poly today.**
`SandsDistributionExpander.cpp:257` reads `inputs[id].getVoltage()` — channel 0 only — and
`:212` targets `m->engine.pe.displayedVoice().v`, so one voice is modulated at a time and it is
whichever voice is on screen. `CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md` records Rodney's
2026-11-22 ruling that they must be voice-poly, and says the same thing about the current state:
"So today one voice is modulated at a time, from channel 0."

**3. Macro mods are global.** Rodney, this session: Macro mod and controls are global across
lanes and delegated lanes. So the two tiers need different table shapes.

**4. `ModArcOverlay` shows the net modulation, not its source.**
`ui/ModArcOverlay.hpp` has one `color` member and one `getModNorm()` closure, and draws a single
arc from set to modulated. With jack to param fixed, the source is unambiguous because there is
only one jack that could have done it. That stops being true under assignment.

**5. The band geometry is fixed, not derived.**
`SandsDistributionBandGeometry.hpp:41` has `EDITOR_X0 = 164.f` as a literal, and
`COL_GROUP_X[kColCount] = { FOCUS_X, KNOB_X0, JACK_X0, EDITOR_X0 }` fixes every group origin.
Hiding jack columns today leaves a gap; it does not narrow the band.

**6. A store-backed control cannot be automated by a DAW, by any trick.**
`AUTOMATION_PARAM_BUDGET.md` measurement 3: Rack Pro writes `params[]` without going through
`ParamQuantity::setValue`, proven with the Bitwig probe. "Anything that must be automated needs
a real declared paramId."

---

## Direction A — assignable mod slots

Cut the jacks per lane from 8 to N (2 or 3), and let each slot be assigned to any of the 8
params. The model is Surge XT's mod matrix, which uses a handful of CV inputs assignable to any
knob rather than a knob-per-destination.

**Assignment is per voice on East, per lane on Macro.** Rodney's ruling, this session: East mod
is per voice, so the cut is in the number of slots per lane and the assignment is flexible per
voice. That makes East's table `[16][7][N]` of target ids and Macro's `[7][N]`.

This is more expressive than what exists, not a compromise. Eight fixed jacks give every voice
the same eight targets. Three assignable-per-voice slots let one poly cable drive P1 on voice 3
and tilt on voice 7. For an instrument whose point is voices diverging, that is a gain on a
quarter of the jacks.

**The screen cost of per-voice assignment is near zero**, because East's editor is already
voice-scoped — `SandsDistributionExpander.cpp` reads `slotLive()` and `displayedVoice().v`
throughout. The picker shows 7 lanes x N slots for the displayed voice; you change voices the
way you already do. 336 entries of storage at N=3, 21 cells on screen.

**It also makes the unbuilt per-voice spec cheaper.** `CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md`
names its own risk: "Worst case here is 56 jacks x 16 channels = 896 reads per sample, and an
LFO on a poly cable dirties up to 16 voices x 7 lanes = 112 `rebuildWarpMirrorVoiceLane` calls
on every publish — that is the cost that matters." At N=3 that is 21 jacks, and the dirty set is
bounded by what is patched. The control-rate divider from #512/#515 attacks the same cost from
the other end.

### The arc attribution problem

Rodney raised this and it is the strongest objection to direction A. Today the arc answers two
questions at once: where the value actually is, and what moved it. It only answers the second
because the mapping is fixed. Under assignment the arc still shows the net result and cannot
say which slot produced it.

Options, cheapest first:

**Forbid two slots targeting the same param** on a lane, for a voice. Then every arc has exactly
one source by construction and a fixed colour per slot index identifies it. Wanting two cables
on one param is rare and can be mixed externally. This turns a display problem into a constraint
in the picker.

**Lean on the picker.** If the picker shows lane x slot for the displayed voice, "what drives
P1" is a glance rather than an inference. The arc keeps its current job.

**Reverse highlight.** Hover or select a jack and the knobs it drives light up. A filter on
`isActive()`, which is already host-wired, so it is cheap.

**Armed filtering, Surge-style.** Arm a slot and every arc shows only that slot's contribution.
Unambiguous even with overlapping targets, and the interaction Surge users know. Costs a mode
and an arm affordance.

Not recommended: colour-stacked segments on one knob. At `KNOB_DX = 10` the trim knobs are
around 6.5 mm and two or three concentric rings will not read at that diameter.

The scope also helps. A lane's jacks sit in that lane's own row at `ROW_PITCH = 13.0`, so the
question is never "which of 56" but "which of N, in this row".

### An arm control on the port itself

Rodney's objection to Surge's layout, confirmed arithmetically: Surge puts an arm button above
each mod input, and per-row that eats the horizontal saving. Row pitch is 13.0 mm against a
port at roughly 8.7 mm plus a button plus a gap, about 13.7 mm before any label.

The alternative is to make the port its own arm control and indicator, drawing an armed ring on
it. `GoldPolyPort` is the in-house precedent for a port that overrides `draw` and `drawLayer`.

---

## Direction B — hide jacks in folds

Rodney's point, and it is cheaper than direction A by a long way. The fold container already
reserves the port union and gives a band a slice, so a band can simply not build the jack
widgets it does not want. No new addressing, no picker, no arc ambiguity: a hidden jack is just
a jack that is not there, and every remaining jack still means exactly what it means today.

What it costs: the choice is per band rather than per patch, and the ports still exist in the
union. Port ids are not the scarce resource, so that part does not matter.

What it needs: **the band geometry has to derive from the visible jack set.** Today `EDITOR_X0`
is a literal at `SandsDistributionBandGeometry.hpp:41` and `COL_GROUP_X` fixes the group
origins, so hiding columns leaves a gap instead of narrowing the band. Making the group origins
functions of the visible count is the whole job, and the `static_assert`s in that file would
need to follow.

Open: how the band says which jacks it wants. A per-band mask in the fold's JSON is the obvious
answer and nothing about it looks hard.

**The two directions are not exclusive.** B is the cheap way to recover panel width for a band
whose shape is known. A is the way to keep flexibility when it is not. B first costs little and
rules nothing out.

---

## Where this meets the DAW param pool

`AUTOMATION_PARAM_BUDGET.md` decision 3 already specifies a pool of 64 real Rack params on
Monsoon, polled into `EditorState` each block, with an open end: "A slot must address which
control in which group; `EditorState` indices give the addressing, the picker is the work."

That is the same picker direction A needs. A pool slot and a CV slot are the same thing from the
target's side — an external source with a depth — differing only in where the value arrives
from. If both are built, they should share one assignment table and one picker.

That doc also rules out one idea worth not re-proposing: a slot's host label cannot follow its
mapping, because Rack publishes param names at scan time, so the DAW shows "Pool 1..64" rather
than the target. VCV's own Host has the same limitation with its 16 VST parameters. Note that
this particular claim sits in that doc's open-ends rather than its measured list, so it is a
reasoned limitation and not yet a Bitwig reading. It is also the fact that most shapes the
picker, so it is worth a probe before the picker is built.

---

## Consequence for ordering

`CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md` specifies a core taking `volts[LANES][PARAMS][16]` with
jack to param fixed, 56 jacks, channel c = voice c, and a test oracle built on that rule. Under
direction A it becomes `volts[LANES][SLOTS][16]` plus a target table, and the oracle changes
with it.

So the order matters. Building the per-voice spec as written and then reworking it is the
expensive path. Either decide against direction A first, or rewrite that prompt before it is
picked up.

---

## Open questions

1. N per lane on Distribution — 2 or 3. And whether LOR/spread goes 4 to 3 on the same pass.
2. Whether direction B alone is enough. It costs much less and may recover the width that
   prompted this.
3. Which arc-attribution option, if direction A goes ahead. The "one slot per target" constraint
   is cheap and may remove the need for the others.
4. Whether a pool slot and a CV slot really share one table, or only look like they should.
5. The scan-time param naming limitation — worth a Bitwig probe, since it decides how much the
   picker has to carry.
6. Licence. This direction is openly modelled on Surge XT's modulation system. surge-rack is
   GPL-3.0, and `plugin.json` still says `"license": "proprietary"` against the plan to release
   dot.modular open source. Taking the idea is fine; taking code is not, unless the licence
   question is settled first. That needs sorting regardless of this document.
