# Delegation and time

**Status: thought experiment. Nothing here is implemented.** Recorded 2026-11-29 so the
reasoning is not lost; the conclusions are Rodney's, the measurements and the code citations
are from this session.

The question: when a probability lane is delegated to Macro, what exactly does it take from
Macro? Today it takes the *values* and keeps its voice's *time*. That split is what this doc
is about.

---

## 1. What prompted it

A Macro-delegated probability lane inside an East-owned voice is animated on the Macro panel
by Macro's frame and on the East panel by the voice's frame. Two views of one lane, and only
one of them is what you hear — the East one, because that is where the engine takes the lane's
tick from.

Three things were established on the way, each worth keeping:

- **The asymmetry predates the voice base mode.** `laneSeed`'s `Poly` arm has seeded lanes from
  `frameT0[v]` with `voiceLorIdentity(v)` since `4f712f0d` (14 Nov). So an East-owned voice with
  a Macro-delegated lane already hung that lane off the East voice's frame. The base mode only
  widened the disagreement from *different window values* to *a different time regime*.
- **The display already assumes owner-routing.** When the macro lane holder was retired in
  `af5065bf`, the recorded decision was option (a): "the macro ROW's own frame is the canonical
  macro position", with no per-voice pick. The Macro panel draws on the macro frame today.
- **So the defect is precise**: a delegated lane takes its values from one row and its time from
  another. Everything else follows from that one inconsistency.

## 2. The ownership state that exists today

| Switch | Granularity | Where |
|---|---|---|
| `voiceLorLocalEast_[v]` | per voice | engine — the voice LOR row, and (new) the base mode |
| `maskLocalEast_[v]` | per voice | engine — the output mask |
| `varlegLocalEast_[v][lane]` | per voice **and lane**, but only 2 lanes (VAR, LEG) | engine — see §2.1, it is not an instance of the general case |
| `ownerIsEast(v, lane)` | per voice **and lane** (all 7) | editor state, resolved at the control tier |

The general case is `ownerIsEast(v, lane)`: all seven lanes, delegating to Macro, resolved at
the control tier into the per-voice value stores. Position always comes from the voice. What
per-lane delegation does *not* carry today is time.

Two things about this table, settled 2026-11-30 (the reasoning is in the addendum to
`SANDS_TOPOLOGY_RESOLVER_PLAN.md`):

**The four switches address three lane TYPES, and only one type is on the lane axis.** Probability
lanes carry LOR, probability, spread and per-step values, and are owned per (voice, lane). The
voice lane carries LOR, direction and cycle mode, one per voice. The mask carries a painted
pattern and a kind, one per voice, and owns no L/O/R — it borrows timing. The mask's stores have
the voice row's shape (voice × item, plus one scalar set for the Macro tier), not the probability
lanes' (voice × lane × item), so it was built on the voice row's shape all along. This is why four
separate passes at unifying voices and lanes never touched the voice lane: they ranged over the
lane index, which is pinned at seven members in four places, and a store with no lane index cannot
be reached that way.

**`maskLocalEast_` does not govern mask timing.** The voice lane's LOR delegation does, through the
one abs1 window read in `outputMaskPasses`. `maskLocalEast_` governs the pattern and the kind only.
That keeps the `CC_DIRECTIVE_MASK_AND_VOICELOR` ruling — the abs1 sound region *is* the voice's
range — rather than overriding it. Follow-R, which once read a rotation through
`maskLocalEast_`, was retired on 2026-11-21 and deleted on 2026-11-30; it had been unreachable
behind a compile-time false the whole time.

### 2.1 The VAR/LEG residue — unify the structure

`varlegLocalEast_[v][2]` looks at first like a precedent for per-lane delegation inside the
engine. It is not. It is a residue of VAR and LEG being added to delegation later
(EAST_EXTRA_LANES §4d), and it differs from the general case in three ways:

- **Shape.** Two lanes with their own array, where all seven lanes are delegable.
- **Target.** It delegates to **mono / V1**, not to Macro. So the codebase currently has two
  different delegation targets with no shared vocabulary.
- **What it delegates.** Not values — **position**. `varlegDelegated` gates early returns that
  hand back mono's lane step outright:

  ```cpp
  if (varlegDelegated(bank, 0)) return getVariationStep();   // MONO's variation step
  if (varlegDelegated(bank, 1)) return getLegatoStep();      // MONO's legato step
  ```

  That is the very thing the general case does *not* do, and the thing this doc is about.

**It is live, not dead.** Worth stating, because "vestigial" invites the assumption that it can
be deleted freely. Rodney's reading of the origin is right — the target is mono, the store
`varlegDeleg[30]` is 15 poly voices × 2 lanes with no mono slice, and its comment says "mono
cannot delegate to itself", which only means something when mono was its own Sands module. But
the mechanism runs every block: the push is `getVarlegDeleg(v, lane) > 0.5f || ownerIsEast(v,
PL_VARIATION)` (the `mmOwn` guard beside it is the module itself, so it is effectively always
true), both inputs default to off, so `varlegDelegated` is **true by default** and every poly
voice mirrors V1's VAR/LEG position. `varlegDeleg` is also user-facing, written from the East
visual. So unifying this changes default behaviour for VAR and LEG on every poly voice; it is
not a cleanup that can ride along silently, and it needs a feel-test of its own.

**Why it exists, from Rodney (history, not a constraint).** VAR and LEG were mono-only to begin
with: they were not part of the polyphonic picture in the Vermona MeloDicer inspiration and its
MEX3 poly expander. The worry about making them poly was chaos, and correlation and spread
solved that. The mono delegation is the residue of the intermediate state between mono-only and
full poly; the intermediate state itself is history. So **nothing is being protected** — there
is no hidden purpose to find a new home for before the structure is replaced. What is left is
only the behaviour change noted above, and the question of what the default should be once VAR
and LEG are ordinary lanes (most likely the same as the other five: each voice its own, with
ownership switchable, rather than mirror-mono).

**Note to act on, independent of anything else here:** unify these into one per-(voice, lane)
delegation structure covering all seven lanes, with the target named explicitly rather than
implied by which array it lives in. Two benefits beyond tidiness. VAR and LEG stop being
special, so a reader stops inferring a general rule from them — which is exactly the mistake
made while writing this doc, citing VAR/LEG as the precedent when it is the leftover. And if the
model in §3 is ever built, position-routing has one home instead of landing beside an older
mechanism that already routes position for two lanes to a different row.

---

## 3. The model: lane delegation only

Set voice-lane delegation aside, so each voice has its own voice lane and only the probability
lanes are ownable. A lane then takes **everything** from its owner.

| What the lane uses | Macro-delegated lane | East-owned lane |
|---|---|---|
| L / O / R | Macro's | the voice's own |
| Spread | Macro's | the voice's own |
| Warp | Macro's | the voice's own |
| Modulation (CV) | Macro's | the voice's own |
| Lane direction | Macro's | the voice's own |
| Frame it walks in | Macro's voice lane | that voice's voice lane |
| Base mode governing that frame | Macro's | that voice's |
| Rotation it aligns to | Macro's voice-lane rotation | that voice's voice-lane rotation |
| Edge its modulation commits at | Macro's | that voice's |
| Step advance it rides | Macro's | that voice's (`advanceOffset_[v]`) |
| Drawn identically on both panels | yes | yes |

### The rules, stated carefully

1. Every probability lane has exactly one owner: Macro, or its East voice.
2. A lane takes all of the above from that owner. One source, no composition.
3. **Rotation alignment holds within an owner, and what "align" means depends on that owner's
   base mode** — see §4. It is not a single per-lap guarantee.
4. A lane's modulation commits at its owner's rotation, so a voice with mixed ownership has two
   modulation cadences.
5. **A lane rides its owner's step advance.** Not "no advance": a Macro-delegated lane rides
   Macro's, an East-owned lane rides its voice's. Under the current plumbing Macro's is the
   transport's, and `advanceOffset_[0] ≡ 0` by the mono-slot invariant, so today that reads as
   zero — but the rule is "the owner's", and it stays correct if Macro ever gains one.
6. With no East attached, everything is Macro's and shares Macro's frame. Nothing to reconcile.
7. Mixed ownership inside a voice is a usable configuration. Its lanes align per owner, not per
   voice. Rodney: "I asked for it WITHIN ONE OWNER … delegated lanes would no longer follow the
   east voice playhead; rather the macro voice playhead. That's OK because it would be
   understood."

## 4. What "aligns" means, per base mode

Rule 3 is not one guarantee. Each mode aligns differently, and Drift barely aligns at all.

| Owner's base mode | When that owner's lanes sit on their rotation cells |
|---|---|
| **Phrase** | every lap, when the owner's voice lane is on its rotation |
| **Custom** | every lap of the owner's authored cycle, same law |
| **Drift** | at reset only. Afterwards the lanes free-run and recoincide by arithmetic at the lcm of their lengths |

Measured for Drift (transport 10@2, lane A len 7 rot 2, lane B len 5 rot 3): both lanes sit on
their rotations at t = 1, 36 and 71 — that is reset, then every lcm(7,5) = 35. Between those
points they are on their own rotations at their own periods (A every 7, B every 5) and not
together.

So a mixed-ownership voice whose Macro is in Drift and whose own mode is Phrase has delegated
lanes that align once at reset and then drift, beside owned lanes that re-align every lap. Both
correct, visibly different.

## 5. Lane-delegation-only: pros and cons

| For | Against |
|---|---|
| One owner per lane, values and time from the same place. The inconsistency in §1 disappears by construction. | Mixed ownership inside a voice means two time regimes in that voice. Playheads within it do not line up with each other. |
| "Delegated to Macro" regains its old meaning: plays like Macro, identical on both panels. | Two modulation cadences inside one voice — a delegated lane latches at Macro's edge, its sibling at the voice's. Likely to read as a timing fault before it reads as a feature. |
| Degenerates correctly: no East attached, everything Macro's, one frame. | A voice's note stream and some of its lanes can sit in different modes (Drift voice, Phrase-delegated lanes). Expressible, but hard to explain. |
| The Macro panel stops contradicting the engine — the display already routes by owner. | Needs a macro-side lane anchor path again. The retirement removed the parallel *tracker*; `macroFrameT0_` (hpp:497) survives, so this is routing rather than rebuilding. |
| Per-lane granularity already exists at the editor level (`ownerIsEast(v, lane)`, all seven lanes), so the user-facing concept is not new. | Three things must be routed per lane instead of per voice: the frame value, the identity test, and the commit gate. All three are currently per voice by construction. |
| | It would land beside the VAR/LEG mechanism (§2.1), which already routes position for two lanes to a different target. Unify that first or the engine ends up with two position-delegation systems. |
| Each lane becomes independently reasonable: look at its owner and you know everything about it. | More independent timing sources means more ways for a patch to sound wrong without an obvious cause. |

---

## 6. Voice-lane delegation — what it means and what it buys

**Ruled 2026-11-30 (Rodney).** Voice-lane delegation stays: an East voice's voice lane may
follow Macro. There are **no voice-to-voice references** — Macro is the only shared frame. And
the mixed case (§6.3) is a configuration to support, not to discourage.

### 6.1 What it means

The voice's own read — its note stream — uses Macro's voice lane: window, rotation, direction
and base mode, instead of its own. Because an East-owned lane walks *its voice's* frame, and
that frame is now Macro's, the voice's own lanes come along. So delegating the voice lane makes
the whole voice Macro-timed; what stays per-voice is the *values* of its East-owned lanes.

| Voice lane | Lane | Time it walks | Values it uses |
|---|---|---|---|
| East's own | East | the voice's | East's |
| East's own | Macro | **Macro's** | Macro's |
| Macro | East | Macro's | **East's** |
| Macro | Macro | Macro's | Macro's |

Only row 2 produces two times inside one voice. Rows 3 and 4 are uniformly Macro-timed, row 1
uniformly voice-timed. Rows 3 and 4 also need no display work: East draws a voice from its
EFFECTIVE voice row, which under delegation already returns Macro's values, so a delegated
voice is drawn on Macro's window on both panels today. Row 2 is the only one the display has
to change for.

**"Macro-timed" means Macro's window law, not an identical position to Macro.** A delegated
voice's frame is Macro's L/O/R/direction/mode evaluated at *that voice's* clock, and the voice's
clock carries its own `advanceOffset_[v]`. So a voice that has stepped independently keeps that
step even while delegated: its read and its East-owned lanes sit at Macro's window offset by its
own advance, while a Macro-owned lane in the same voice sits in Macro's frame proper (Macro's
advance, which is zero) - the rule 5 consequence, seen from the other side. Latent rather than
live today: the per-voice advance plumbing ships locked with every offset at 0
(`advanceOffset_[0] == 0` by the mono-slot invariant, and the decision loops are gated off), so
a delegated voice's frame is currently identical to Macro's. Worth stating because the plumbing
exists and the distinction would appear the day it is unlocked.

### 6.2 What it buys that nothing else does

Two things, and neither is reachable through lane delegation:

1. **A shared authored cycle.** A 12-step window at offset 5, rotated 3, reversed, across every
   voice. Phrase only shares the *transport's* window (L and O from the transport, R and
   direction per voice), and Custom is per-voice, so without voice-lane delegation that row
   would be authored sixteen times and modulated in sixteen places.
2. **Macro's timing with East's content** — row 3. Every voice rhythmically locked while each
   keeps its own LOR, spread, warp, modulation and sends. Delegating the lanes instead would
   bring Macro's values along with Macro's time, so this configuration would be unreachable.
   This is the ensemble case, and it is probably the most used of the four.

### 6.3 The confusing one: East voice lane, Macro-delegated lane (row 2)

Rodney: "what does get confusing is east owned voice lane with macro delegated probability lane
… both are macro LOR but one is macro timing and one east timing. since the probability lane is
delegated it would be the macro version of the visual display that the engine gets."

That is the row to get right in the UI, and building §3 **inverts which panel is wrong**:

| | Today | Under §3 |
|---|---|---|
| What the engine plays | Macro's values on the **voice's** frame | Macro's values on **Macro's** frame |
| Macro panel shows | Macro's values on Macro's frame — *wrong* | Macro's values on Macro's frame — *right* |
| East panel shows | Macro's values on the voice's frame — *right* | Macro's values on the voice's frame — *wrong* |

So the fix is not only in the engine. Once a delegated lane walks Macro's frame, the East panel
must draw that lane on Macro's frame too, or mark it as not being in this voice's time. Each
panel is honest today about a different row; afterwards they must both be honest about the
owner.

Supporting row 2 buys something the other rows cannot: the ensemble axis works **inside** a
voice. A voice whose REST lane is Macro-timed while its MELODY lane runs on its own frame has
its rhythm locked to the ensemble and its pitch content drifting against it.

### 6.4 Timing as an ensemble axis

Rodney's framing. Before the voice lane, voices were connected by *content* — correlation
structure and intensity, warp, spread — and time was common to all of them. Time is now
independently assignable, so the two compose:

| | same content | different content |
|---|---|---|
| **same time** | unison | correlated voices with individual probability fields — the classic ensemble (row 3) |
| **different time** | canon and phasing — the same material entering at different points | full independence |

What is shared, and by which mechanism:

- **Probabilities** — correlated voice to voice at lane level (correlation structure and intensity).
- **Timing** — only through Macro delegation. Not voice to voice.
- **Modulation** — through sends.
- **Possible addition**: voice-lane modulation added to sends, so voice-lane values could be
  shared that way too. Not designed; noted.

### 6.5 Why no voice-to-voice references

A voice pointing at another voice is a pointer with fifteen possible values rather than a
boolean, and the targets may themselves be pointing elsewhere. Chains and cycles become possible
(V5 follows V2 follows V5), so there would have to be detection and a defined behaviour when a
user makes one, and "whose time is this voice in" would stop being answerable from one switch.
The only musical argument for it is a lead voice that others lock to, and Macro's row can be set
to match that voice instead. Macro being the only shared frame is what keeps the rule to one
sentence: *each lane walks the frame of its owner's voice lane.*

### Ways to cut the complexity

| Option | What it does | Cost |
|---|---|---|
| **A. One principle, per element** | Stop calling it two levels. There is one rule — each element takes everything from its owner — and eight ownable elements per voice (the voice lane plus seven probability lanes). The voice lane is just the element that happens to define the voice's own read. | None in the model; the switch *count* stays the same, only the explanation gets simpler. |
| **B. Default-inherit** | A voice's lanes default to the voice lane's owner. Per-lane ownership becomes an override rather than an independent choice. The common case is one switch. | A lane's effective owner is then derived, so the UI must show the inherited value distinctly from an explicit one. |
| **C. Forbid the mixed case** | A Macro-delegated lane inside an East-owned voice lane is disallowed, or warned about. | Removes capability, including the case Rodney just said he wants usable. Probably wrong for that reason. |
| **D. Show the frame, not just the owner** | Keep the model and fix legibility: tint or mark each lane's playhead by the frame it walks in, so a mixed voice reads as mixed instead of broken. | UI work only. Does not reduce the state space, just stops it being invisible. |
| **E. Grey what is inert** | A delegated voice's base-mode entries and a Drift row's L/O/R do nothing today and still look live. Grey them. | UI work only; already on the list from this session. |

B with D and E looks like the practical combination: one switch in the common case, overrides
where wanted, and the mixed case legible rather than mysterious. A is free and worth adopting as
the way the whole thing is described — with §6 settled, "two levels of delegation" is a
misdescription: there is one rule and eight ownable elements per voice.

---

## 7. If it is ever built

**Correction, 2026-11-30.** An earlier version of this section, and a claim made in chat,
said the engine has no per-lane ownership and that the model would need new plumbing to carry
it. Both were wrong, and for the same reason: I searched the engine instead of reading
`SANDS_TOPOLOGY_RESOLVER_PLAN.md`. `SandsTopology` is the named authority for "who owns a
(voice, lane)", it is built, and it is consumed at 13 sites. `SandsModifierResolver` says so in
its own membership rule — "the delegation CONTROL itself … is SandsTopology's job: this
resolver CONSUMES the resolved `delegated` boolean and never re-derives it."

What topology does *not* answer is whose **timeline** a lane reads. Its four questions (OWNS,
EDITABLE, LOCKED, WRITES_ENGINE) are about values and editor permissions. So the prerequisite
for this model is not new plumbing but a fifth question on an existing authority —
`TIME(voice, lane) → Role` — plus the voice lane becoming an ownable element so
`owner()` can answer for it. See the 2026-11-30 review at the top of the topology plan.

That also explains §2.1 properly: `varlegLocalEast_` survived every consolidation pass because
it is not an answer to any of the four questions. Naming the fifth makes it an ordinary instance
to migrate rather than a special case to unpick.

Routing, not new machinery:

- `laneSeed` (SequencerEngine.cpp ~1200) chooses `frameValue` and `identity` by the lane's owner
  instead of by voice — `macroFrameT0_` / `macroRowIdentity()` for a delegated lane,
  `frameT0[v]` / `voiceLorIdentity(v)` for an owned one. `advOff` follows the same choice.
- The LOR CV latch gates on the owner's edge rather than `voiceFrameEdgeLive_(v)`, so
  `refreshLaneLatchesForVoice` needs splitting by owner.
- `laneFrameSlide(voice)` becomes `laneFrameSlide(owner)`.
- The lane phase holders are already per voice and lane (`lanePhaseV_`), so they only need
  anchoring differently, not duplicating.

Untouched: the rotation-sync law itself, the commit-at-rotation law, the three base modes, and
every value path (spread, warp, modulation) that already resolves per lane at the control tier.

## 7.1 Where the row state lives (noted 2026-11-29f, not to do now)

Rodney: "we can and should move macro voice code to be associated with macro module … and not
wastefully running and persisting work when macro is not even attached, not to do now but to
note. then we can clean up the UI (meaningless context menu options when macro is not even
attached)."

**What is true today.** Both voice rows live in the Monsoon module, not in the expanders.
`Monsoon.cpp:1986` pushes `editor.voiceLorMacro` / `voiceLorMacroDir` **and**
`editor.voiceLorEast` / `voiceLorEastDir` / `voiceLorLocalEast` in one call every control block,
gated only on the LOR lock. Both are persisted by the host (`editorVoiceLorMacro`,
`editorVoiceLorEast`). So East is in the same position as Macro — neither is gated on its
expander being present, and the push's own comment says so: "Runs here … so the authoring works
with or without any expander attached."

The lane-level halves differ, which is where the confusion came from: Macro's global **lane**
LOR and spread are published by `publishGlobalProduce_`, which opens `if (!macroVis) return;`.
So with no Macro panel attached, Macro's *voice range* still drives delegated voices while
Macro's *lane* values do not reach the engine at all. That is why the per-lane ownership icons
show the padlock (they read `macroVis && !eastOwnsLane(lane)`) while the voice-range and
base-mode menu entries are offered freely. Both halves of the UI are honest about different
rows; nothing says they are different rows.

**Not a straight win, so it needs deciding rather than just doing.**

| Rows stay in the host (today) | Rows move to the expanders |
|---|---|
| Values survive detaching and re-attaching a panel, and can be pre-configured before the panel exists — a deliberate feature, see the "pre-configure East's values before claiming" alpha-dimming at StraitsEastSandsVisual.cpp:43. | Deleting a panel deletes its rows, which is what a user would expect, and no state exists for a module that is not there. |
| One push per control block of a few small arrays — the CPU cost of the "waste" is negligible; the real cost is conceptual. | The menus can then be honest: no Macro attached means no Macro options, matching the padlocked lane icons. |
| Patches carry rows for panels they do not have. | Adjacency in Rack breaks whenever modules are dragged, so rows would go unreachable (not lost) more often than users expect. |

**The refinement that settles it** (Rodney, same day): the two halves separate. Keep the editor
state in the host, so pre-configuring before a panel exists still works, but do not run or push
the Macro/East voice work when the panel is not attached - with Drift as the default nothing
needs those rows in that state. That is why the default matters here and not only in §3:
Drift needs nothing from the voice lane, Phrase needs rotation and direction, Custom needs
L/O/R and direction, so **Drift is the only mode that is fully defined without a panel to see
or edit the row with**. The product default moved to Drift on 2026-11-29f for that reason.

The UI cleanup is worth doing **either way**, and does not depend on moving the state: annotate
or grey the Macro options when no Macro panel is attached, so a user cannot pick "Follow Macro
(global range)" and then find the East range controls dead with nothing explaining why.

A note on vocabulary, since it caused real confusion in this session: **"Macro" is a row in the
host module; "the Macro panel" is an expander that edits it.** They are not the same thing, and
the row outlives the panel. The same holds for East. Several puzzles in this doc dissolve once
that distinction is held.

## 8. Open

- **Unify the VAR/LEG delegation structure (§2.1).** Worth doing on its own merits, whatever is
  decided about the model here, and worth doing *first* if the model is built.
- **Move the voice rows to their expanders, or decide not to (§7.1).** Noted, not scheduled.
  The UI half of it - annotating or greying Macro options with no Macro panel attached - is
  worth doing on its own and does not wait on the decision.
- ~~Voice-lane delegation's own semantics~~ — settled in §6 on 2026-11-30.
- CANONICAL_CLAIM.md describes axis 1 as "global pattern length + per-lane LOR + direction",
  written when time was common to every voice. If timing becomes an ensemble axis (§6.4) that
  description is narrower than what the instrument does, and the claims are what the demos are
  built from. Worth revisiting when those docs are next touched.
- Whether the mask (`maskLocalEast_`, per voice) should follow the same per-element principle.
- Whether Macro should ever have a step advance of its own, which rule 5 would then carry.
- ~~Why VAR/LEG delegate position at all~~ — answered in §2.1: it is the residue of the
  mono-only era, nothing is protected. Delegation-to-mono should not survive the unification;
  mono becomes an ordinary voice and VAR/LEG ordinary lanes. The remaining question is only the
  default after that, and the feel-test of changing it.
