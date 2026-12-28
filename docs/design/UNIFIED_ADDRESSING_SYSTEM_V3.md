# UAS V3 — the resync multiple, and one control per level (design, Rodney 2026-12-16)

Status: DESIGN. Nothing here is built.

Supersedes **UNIFIED_ADDRESSING_SYSTEM_V2.md**'s "MODE CHOICES", "THE 6 MODES" and "CONTROLS"
sections. V2's three-level anchor chain (`V2:6-13`), its free-run phase-origin requirement
(`V2:36-39`), its build notes and its "changes from V1" all still stand.

Every claim below is labelled **[measured]** (run against the real engine this session, harness in
the appendix), **[code]** (read from the source, with the line), or **[design]** (proposed, not yet
tested). The three are not interchangeable and the next session should not inherit the third as the
first.

---

## 1. WHAT THIS REPLACES

V2 proposed two separate mode controls:

- voice lane, three-way: ABSOLUTE / CYCLE / FREE RUN (`V2:16-19`)
- probability lane, two-way: CYCLE / FREE RUN (`V2:20-22`)

V2's own build note already says what the second axis is: *"FREE RUN = CYCLE without the
re-anchor"* (`V2:56`). So CYCLE and FREE RUN are the two endpoints of a count, not two states. V3
makes the count the control.

```
voice lane cell :  Absolute | 1 | 2 | 3 … 8 | ∞        (10 positions)
prob lane cell  :            1 | 2 | 3 … 8 | ∞        ( 9 positions)
```

**Resync N = the row re-anchors to its parent every N parent cycles.** N=1 is V2's CYCLE, N=∞ is
V2's FREE RUN, and 2…8 are states the 6-mode scheme could not reach at all — a lane re-anchoring
every third voice rotation has no mode number in V2.

This is strictly more than V2's six modes, and it keeps the property V2 insists on at `V2:30-34`:
the two levels carry independent values, so "voice floating against the bar while each lane stays
coherent to its voice" is still expressible — it is voice ∞ / prob 1.

### Why Absolute shares the voice control

> **REOPENED 2026-12-22 — the argument below rests on a premise retired on 2026-11-21.** It
> assumes Absolute reads the full global phrase (model A). It does not; it keeps its own window
> walk and only gates the output. So it HAS a period, and resync — and mod sync — can apply to
> it. See "ABSOLUTE IS THE GATE AXIS" below. The conclusion may survive on other grounds; this
> argument for it does not.

Under Absolute the voice has no cycle of its own: it reads the full global phrase and the window
becomes a mask (`V2:17`). So there is no voice period for a resync count to apply to, and
`Absolute + resync 3` is not a meaningful state. A single enumerated control makes it
unrepresentable. A flag beside a number would not. **[design]**

Absolute does not collapse the probability axis: the voice still passes through its rotation cell as
the global sweeps, so the lane's re-anchor event still occurs and V2's modes 1 and 2 stay
distinct. **[design]**

### Why the probability lane has NO Absolute position

RULED OUT, Rodney 2026-12-16, after discussion. It is meaningful in principle — the analogue one
level down would be "track the voice's step, let the lane's LOR mask which voice steps this lane
contributes to" — but it needs machinery that does not exist and semantics nobody has settled:

- There is no per-lane absent path and no per-lane default anywhere in the engine. `outputMaskPasses`
  (`SequencerEngine.hpp:1111`) is voice-only. A cycling lane always reads inside its own window, so
  "outside the window" has never existed for a lane. **[code]**
- A voice can go silent outside its window; a lane cannot, because the voice still needs a value from
  it to sound the note. So the fallback has to be defined, and the candidates differ audibly:
  hold-the-last-value (uniform, no per-lane table, the lane freezes) or fall-back-to-neutral (needs a
  neutral per lane, and REST's neutral is a choice between always-play and always-rest). **[design]**
- Neither candidate is what the voice's Absolute does, so the shared name would mean different
  things at the two levels.

Note for whoever revisits this: **abs2/abs3 are not the same mechanism and are not in V2.** They are
V1's per-step painted play/mute mask (`V1:362+`), an output layer over the pattern. V2's Absolute is
an addressing mode. Do not treat one as the other — this document's first draft did, and it was
wrong.

### Direction multiplies at every tier — RULED 2026-12-16

A row's direction knob is **relative to its parent**, not absolute. Forward means "travel the way my
parent travels", Reverse means "travel against it", and two reversals cancel. The global transport's
direction is part of the same product, and already multiplies in today. Rodney's words, after feel-
testing the boundary law in Rack: *"multiplication stays including global transport which currently
applies"*.

Measured over the full transport x voice x lane product at Lv 8, melody 8, Custom at both tiers: all
eight combinations match the arithmetic sign product of the three knobs. The table is in
`DIRECTION_COMPOSITION_AUDIT.md` §6B. **[measured]**

Two consequences this document depends on:

- **Coinciding playheads are not an invariant.** Voice Reverse x lane Reverse is net forward, so the
  boundary law seats the voice at `R-1` and the lane at `R` — opposite ends of the window, crossing
  in the middle. A lane left Forward under the same reversed voice stays dead in step with it.
  Playheads coincide when directions agree, and not otherwise.
- **There is no absolute-direction mode to design for**, in the same way there is no Absolute
  addressing mode on the probability lane. Both were live options and both are now closed.

### The definition of "sync" this rests on

Resync counts re-anchor events, so it depends on what an anchor *is*. That definition changed on
2026-12-16 (PR #537), and the new one is what makes the count well behaved.

**The anchor is a playhead POSITION, not a step.** The boundary law:

> *Start of R, or end of R−1, is the voice playhead when the global playhead is at the start of its
> first step — any direction.*

R names a **boundary between two cells**, and every row sits on that same boundary at its parent's
first step, taking the side it travels toward: forward, pendulum and pingpong enter R, reverse
enters R−1. The old reading named a **cell** the row is ON ("R is the cell the voice is at when the
global is at its first step, any direction"), which is a different kind of thing — and it forced
reverse onto R along with everything else. **[code]**

Two consequences matter here.

**The re-anchor event is now direction-independent.** It is one boundary, approached from whichever
side the row travels. Under the cell reading, "the row is on R" meant something subtly different per
direction, so an event defined that way was direction-dependent before it was ever counted.

**Reverse became the natural one.** A reverse lap is now the exact retrograde of the forward lap,
measured across six window configurations including non-dividing lengths and non-zero O and R, and it
was in none of them before: **[measured]**

```
L=8 R=0   forward        0 1 2 3 4 5 6 7
          reverse, was   0 7 6 5 4 3 2 1     the retrograde ROTATED BY ONE
          reverse, now   7 6 5 4 3 2 1 0     the retrograde
```

Under the old reading, flipping a row to reverse did not play back what it had played forward — it
played that shifted a cell. That is also why `voice 8 / lane 12 / reverse` now reads
`12 11 10 9 8 7 6 5`, which is what Rodney predicted the boundary reading would give.

**What the count counts: PARENT cycles, not boundary crossings.** This needs saying because the two
differ for a bouncing row. A pendulum crosses its own anchor boundary **twice** per walk period —
once each way — so a count of crossings would re-anchor mid-bounce and N=1 would mean something
different for Pendulum than for Forward. Resync N is N cycles of the level **above**: N global
phrases for the voice row, N voice cycles for a probability lane. The boundary sets the phase origin
at each re-anchor; it does not define the tick. **[design]**

---

## 2. THE THREE EXISTING MODES ARE TWO AXES

`CycleMode` is `{ Phrase, Custom, Follow }` (`src/dsp/CycleModeCore.hpp:41-56`). **[code]**
Measured against the real engine, they decompose:

| mode | voice window | resync |
|---|---|---|
| Phrase | the global's, tracked live | 1 |
| Follow | the global's, tracked live | ∞ |
| Custom | authored | 1 |

**Phrase and Follow differ only in the re-anchor.** Their lane reads are byte-identical for a whole
global phrase and diverge at step 32, which is the re-anchor and nothing else. Checked with voice
R=0 and R=3; identical both times, so R is not a distinguishing axis here either. **[measured]**

```
lane 7 forward, voice window resolved to 32
  Phrase :  … 3 4 5 6 7 1 2 3 4 5 6 7 1 2 3 4 | 1 2 3 4 5 6 7 1
  Follow :  … 3 4 5 6 7 1 2 3 4 5 6 7 1 2 3 4 | 5 6 7 1 2 3 4 5
```

**Follow is resync ∞, not resync Lv.** Follow and Custom-with-Lv=32 agree for a whole phrase then
diverge at step 33: Custom re-anchors, Follow carries on. Setting a finite count equal to Lv would
only postpone the re-anchor. **[measured]**

So Phrase and Follow become one mode plus a resync value. Custom does not fold in with them, because
it is the *other* axis — the only one that authors its own window instead of tracking the global's.

A trap for anyone measuring this: `phraseWindow_` rewrites the voice window to the transport's length
in Phrase and Follow, so an authored Lv of 8 silently resolves to 32 and only Custom uses what you
set. Print the resolved window with `effectiveVoiceLor` before trusting any row. **[measured]**

---

## 3. THE CAP, AND WHAT ROTATION DOES

**A lane longer than its voice window is capped at Lv, and rotation places that window.** Rodney's
rule, 2026-12-16. The traversal covers `Lv` spots; which spots is the rotation's job, and it slides
freely and wraps. **[measured]**

```
voice 8, lane 12, Custom
  forward  rot 0 : 1 2 3 4 5 6 7 8      rot 4 : 5 6 7 8 9 10 11 12
           rot 2 : 3 4 5 6 7 8 9 10     rot 8 : 9 10 11 12 1 2 3 4
```

Most of this already works. The cap is on the traversal (the coordinate is `t mod Lv`) while the
fold still uses the authored length, and forward does not notice because its fold is the identity.

**ONE MISMATCH, not yet fixed.** `voice 8 / lane 12 / rot 0` must behave as `voice 8 / lane 8` in
all four directions. It does for forward, pendulum and pingpong; **reverse does not**: **[measured]**

```
                   voice 8 / lane 8      voice 8 / lane 12 rot 0
  Reverse          8 7 6 5 4 3 2 1       12 11 10 9 8 7 6 5        MISMATCH
```

Reverse's fold wraps against 12 rather than 8, so `−1 mod 12` lands on cell 12 instead of cell 8.
The fix is for the lane's **fold length** to become `min(authoredLen, Lv)`, with rotation still
mapping into the authored window so it keeps selecting spots. `min(3, 8) = 3` leaves short lanes
untouched at every direction. **[design]** — small, and the test writes itself from the table above.

A lane at or under Lv is unaffected by the cap: `voice 8 / lane 3` is byte-identical in all four
directions. **[measured]**

---

## 4. THE DEFAULT: auto

**auto = `ceil(walkPeriod(dir, cappedLen) / Lv)`** — the row takes as many parent cycles as its walk
needs, then re-anchors. **[design]**

Swept over 256 configurations (Lv ∈ {4,8,12,16} × lane 1-16 × four directions), auto against today's
always-1: **[measured]**

```
  identical  172
  changed     84   ->  40 Pendulum, 44 PingPong, ZERO Forward, ZERO Reverse
```

Zero monotone configurations change, and it is structural rather than lucky: after the cap a
monotone lane's period **is** its length (`walkPeriod` returns `L` for Forward and Reverse,
`SequencerEngine.cpp:702-707`), and the cap holds the length at or under Lv, so `ceil` is always 1
for them. Pendulum `2(L−1)` and PingPong `2L` are the only periods that can exceed the length, so
they are the only directions that can need more than one cycle. **[code] + [measured]**

The 84 that move are exactly the bouncing lanes whose walk cannot fit one parent cycle — the ones
that currently collapse to pure forward and so express no direction at all.

With the cap, **auto never exceeds 2**, because a capped lane's worst period is `2·Lv` (pingpong at
the cap). So positions above 2 are expressive, not corrective, and 1-8 covers every corrective case
several times over.

### The same collapse one tier up — the VOICE lane (measured 2026-12-18)

Rodney, 2026-12-18: *"So far I never saw ping pong or pendulum working for voice lane."* Measured on
the #540/#541 engine, voice window authored to 8, Custom at both tiers where applicable:

```
  Phrase  Fwd   1 2 3 4 5 6 7 8 9 10 ...     Rev   32 31 30 29 ...
  Phrase  Pend  1 2 3 4 5 6 7 8 9 10 ...   <- pure forward
  Phrase  PiPo  1 2 3 4 5 6 7 8 9 10 ...   <- pure forward
  Custom  Pend  1 2 3 4 5 6 7 8 7 6 5 4 3 2 1 2   <- correct
  Custom  PiPo  1 2 3 4 5 6 7 8 8 7 6 5 4 3 2 1   <- correct
  Follow  Rev / Pend / PiPo   all read 1 2 3 4 5 6 7 8 9 10 ...   <- direction discarded
```

**Two independent causes, not one.** In Phrase, `phraseWindow_` rewrites the voice window to the
transport's 32, and a bounce over 32 has period 62 or 64, so it cannot complete inside one phrase and
reads as pure forward — the lane-tier argument above, one tier up, and the case `auto = ceil(62/32) =
2` exists for. In Follow, direction is discarded outright: that is **F1**, a separate bug, upstream of
V3.

**CORRECTED 2026-12-28 — the mode is not what decides it.** "Custom is the only mode where a voice
bounce is audible" was measured with the transport window left at its default, which hits
`driverTickAt`'s pass-through arm. **[measured 2026-12-28]** The same Custom voice 8 with Pendulum
turns at transport 16 and 32 (pass-through), is cut exactly AT the turn at transport 8, and turns then
gets cut at transport 12. So audibility depends on where the cut falls relative to the turn, which is a
function of the TRANSPORT WINDOW, not of the mode. A row that "reads pure forward" has not had its
direction discarded — it is truncation where the outward leg happens to equal the window, so the turn
is never reached. See `CC_PROMPT_RESYNC_MULTIPLE.md` for the full table and the re-anchor site.

### The seam

Pingpong at the cap is exact: `2L = 2·Lv`, a perfect two-cycle tile. Pendulum at the cap is
`2(L−1)`, so at Lv=8 it is 14 steps in a 16-step window and the last two replay the start —
`… 2 1 2 | 1 2 3 …`. **[measured]** That is period arithmetic, not a flaw in resync, and it does not
go away by choosing a different count. The alternatives are to accept it, to re-anchor at the lane's
own period instead (which no longer lands on a parent downbeat), or to hold a pendulum's endpoint for
one step at each turn — which makes it period `2L` and therefore a pingpong under another name.

---

## 5. WHAT STILL HAS TO BE SETTLED

**THE UAS ANCHOR LAW — RULED 2026-12-17.** The question that forced this to a decision was
which event the lap count counts, but the law rests on the two reasons below, not on the counting.
Rodney confirmed the count itself on 2026-12-18: *"I agree lap counts should be lane edge."*

> At every tier, the child's playhead is at the start of its ROTATION step (the end of the step
> before) when the parent's playhead is at the parent's RANGE edge — with direction deciding which
> side of each boundary is read.

Rodney's words: *"prob lane playhead is at the start of its rotation step (end of step before) when
voice lane playhead is at its edge… voice lane playhead is at start of its rotation step (end of
step before) when transport is at its edge"*, and for the probability lane, *"I prefer range edge.
same alignment as 1 level up."*

**Why the child's rotation and not its edge.** At each level the alternative leaves the child's
rotation with nothing to do. Aligning the voice's *edge* to the transport's edge makes voice
rotation vestigial; aligning the lane's *range edge* to the voice's sync point makes lane rotation
vestigial. Rotation only means anything if it is the thing being aligned — *"lane edge, rotation has
no role. rotation, rotation can be range edge or elsewhere."*

**Why the parent's range edge and not its rotation edge.** Consistency with the tier above. The
transport has no rotation, so at level 1 the reference is unambiguously its range edge. Level 2 uses
the same reference, now on a parent that does have a rotation.

**Consequence: rotation composes down the tiers.** The voice's rotation moves the lane's anchor.
That is the additive analogue of §6B's multiplicative direction composition — each tier's knob is
relative to its parent and reaches through. Length and offset stay per-tier; rotation and direction
compose.

### What the engine does today, measured against that rule (2026-12-17)

Voice window 8, lane rotation 0, Custom at both tiers. **Two independent gaps**, not one:

**Gap 1 — the anchor moment.** The engine anchors the lane at the voice's LAP edge (t=1, invariant),
not at the voice's RANGE edge (where the voice reads cell 1, which moves with voice rotation). It
shows whenever voice rotation is non-zero:

```
  lane 3, voice Fwd, voiceRot 3   voice:  4 5 6 7 8 1 2 3
                                  ENGINE: 1 2 3 1 2 3 1 2
                                  RULED:  2 3 1 2 3 1 2 3
  lane 4, voice Rev, voiceRot 3   ENGINE: 4 3 2 1 4 3 2 1
                                  RULED:  3 2 1 4 3 2 1 4
```

**Gap 2 — the child's entry side under reverse.** Independent of gap 1. The boundary law is applied
at the voice tier (#537) but not at the lane tier, so a reversed lane does not enter at its `R-1`
unless the lane length divides the voice window:

```
  lane 3, voice Rev, voiceRot 0   ENGINE: 2 1 3 2 1 3 2 1
                                  RULED:  3 2 1 3 2 1 3 2
  lane 5, voice Rev, voiceRot 0   ENGINE: 3 2 1 5 4 3 2 1
                                  RULED:  5 4 3 2 1 5 4 3
  lane 4, voice Rev, voiceRot 0   ENGINE and RULED agree — 4 divides 8
```

The two are separable: `lane 4 / Rev / rot 3` shows gap 1 with gap 2 absent; `lane 3 / Rev / rot 0`
shows gap 2 with gap 1 absent.

**Which boundary SIDE that is, in playhead terms.** Rodney asked (2026-12-18) whether a reversed
lane sits at the right or the left edge of its rotation step. Neither, strictly: it is one instant with
two names. With lane rotation 0 the rotation cell is 1; forward the lap is `1 2 3` and the playhead is at
the LEFT edge of cell 1, reverse the lap is `3 2 1` and the playhead is at the RIGHT edge of cell 3. Cell 3
and cell 1 are adjacent across the wrap, so the playhead has not moved — only the cell read first changes,
which is `Reverse enters R-1`. **[measured 2026-12-18 on the landed #540 engine]**, voice window 8,
lane 3 with its own knob Forward:

```
  voice FWD rot 0: voice 1 2 3 4 5 6 7 8 | lane 1 2 3 1 2 3 1 2
  voice REV rot 0: voice 8 7 6 5 4 3 2 1 | lane 3 2 1 3 2 1 3 2
  voice FWD rot 3: voice 4 5 6 7 8 1 2 3 | lane 1 2 3 1 2 1 2 3
  voice REV rot 3: voice 3 2 1 8 7 6 5 4 | lane 1 3 2 3 2 1 3 2
```

The lane descends under a reversed voice even though its own knob reads Forward — that is §6B direction
multiplication, the lane's knob being relative to its parent.

**Beware the coincidental agreements.** Several configurations match by accident, because the shift
between the lap edge and the range edge happens to be a multiple of the lane length —
`lane 5 / Fwd / voiceRot 3` agrees for exactly that reason (shift 5, length 5). A test battery built
only from agreeing cases would pin nothing. **Every measurement taken before 2026-12-17 used voice
rotation 0**, which is why neither gap has surfaced until now.

### Historical note — why this was not simply inherited

The probability/voice sync point, and the LOR modulation cadence with it, were moved from EDGE to
ROTATION alignment to work around an off-by-one observed in voice reverse. Rodney, 2026-12-17:
*"now by redefining alignment from step to playhead we fix the voice/lane off by 1 misalignment a
better way - it would work equally with edge or rotation alignment. so the reason we switched from
edge to rotation alignment… is now disproven."* The boundary law (#537) removed that off-by-one at
its source — voice Reverse with a forward lane now reads `8 7 6 5 4 3 2 1` at both tiers, dead in
step. So the choice was re-made on merit rather than inherited, the same way `V2:46`'s
saved-patch justification was struck.

### THE LOR MODULATION CADENCE — RULED 2026-12-18

> The modulation commits at the row's own ROTATION POINT, at every tier — the voice lane's mods at
> the voice's rotation point, the probability lanes' mods at theirs. The resync multiple sets the
> RATE: a row with resync N commits every N PARENT laps, not every parent lap.

Rodney's words: *"mod point should be rotation point for both voice and probability lanes. All
probability lane mods sync but possibly at a different time than lane mod moment"*, and *"we could
still make the modulation interval depend on the count knob and sync the mod to the rotation."*

**THERE ARE SEVEN PROBABILITY LANES, NOT FOUR** — Rodney, 2026-12-18: *"melody octave qmix
variation legato rest and accent. The magnificent 7."* `dotModular::NUM_STRANDS == POLY_LANES == 7`
(`LaneMapping.hpp:68`), the roster being `STRAND_MELODY`, `STRAND_OCTAVE`, `STRAND_QMIX`,
`STRAND_VARIATION`, `STRAND_LEGATO`, `STRAND_RHYTHM` and `STRAND_ACCENT`. **Rest is spelled
`STRAND_RHYTHM` in the enum** — the editor's `REST` maps to it by static_assert
(`SandsVisualEditorV4.hpp:80`), which is the one name that does not read across. **[code]**

The cadence has two separable parts, which is what makes it work in Follow:

- **PHASE** — where in the lap the commit lands: the row's rotation point.
- **RATE** — how often it lands: every N PARENT laps, from the resync control.

**Why the row's rotation and not the row's own range edge.** Every lane under one voice re-anchors at
the same instant, because they share the voice's range edge and each is at its rotation step there.
So committing at rotation fires all seven strands together, while committing at each lane's own range
edge staggers them — `lane 3 rot 1` and `lane 5 rot 0` reach their own cell 1 at different ticks.
Rodney chose the synchronised commit. It also preserves the intent behind the 2026-11-29c ruling
(*"better than inexplicable mid-run modulation event time"*), whose stated reason was that the
windows change exactly when the lanes restart their laps. Under the pre-#540 anchor that moment was
the voice's rotation cell; under the anchor law it is the voice's range edge. **The intent survives
the frame change; the landmark does not.** This is the third choice in this area whose justification
moved when the frame moved, after the edge-to-rotation sync switch and the step-vs-playhead reading.

**Why the rate follows the resync multiple.** A row with resync N restarts every N PARENT laps, so "every
lap" stops meaning "restart". Sharper: N >= 2 exists so a figure longer than one lap can complete —
a pendulum over 32 needs 62 steps. A length or rotation mod committing at lap 1 of 2 truncates the
figure the control was added to permit. The knob needs no companion parameter for this: the cadence
is the re-anchor, and the knob already moves the re-anchor.

**Per-lane N is a feature, and it settles the control's SCOPE.** Different N per lane makes the
strands commit on different multiples, so the synchronised commit degrades to every
`lcm(N_1..N_7)` laps — the staggering rejected above, arriving by another route, but chosen
deliberately. Rodney, 2026-12-18: *"That tension is a feature so no worries. Even without pendulum or
pinpong, having different mod rates is another path to polyrhythms."*

**Follow.** A Follow voice's L/O/R are inert (`SequencerEngine.hpp:1329` — the row is a
pass-through), so the voice tier has no rotation point of its own and its commit rides the global
phrase entry, which is what `voiceFrameEdgeLive_`'s identity branch already does
(`pos_.phrasePos() == 0`). The LANE tier is not degenerate the same way: `effectiveLaneLor`
(`:1779`) has no cycle-mode branch at all — no `phraseWindow_`, no identity check — so a lane's
length and rotation stay live in every mode, Phrase's `laneFrameSlide` on the offset being the only
mode-dependent term. **[measured 2026-12-18]** A lane under a Follow voice therefore has its own lap
and its own rotation point, and both phase and rate apply with no voice re-anchor involved. Rodney,
2026-12-18: *"In follow mode the probability lanes don't resync to voice. But we could still make the
modulation interval depend on the count knob and sync the mod to the rotation."* **The mod is the SAME EVENT in both; only the re-seat differs.** Rodney,
2026-12-18: *"Follow lane is intended to get same mod as cycle lanes just not resync."* The commit is
defined on the lane's own coordinate either way — its rotation point, every N laps. Cycle mode
re-seats that coordinate to the voice's range edge; Follow does not, so the lane's rotation point
stops coinciding with the voice's range edge and the commit moments move relative to the phrase.
That displacement IS the absence of resync. It is not a second behaviour to evaluate, and it does not
change the cadence rule — which is why the rule needs no Follow clause at all.

**There is no per-lane cycle mode in the engine today.** `voiceCycleModeEffective_`
(`SequencerEngine.hpp:1310`) is per-voice, and `effectiveLaneLor` has no mode branch, so "a Follow
lane" currently means a lane under a Follow voice; the lane inherits the row's mode. V3's
one-control-per-level gives the lane tier its own mode and resync value, at which point a Follow lane
under a Cycle voice becomes expressible and the paragraph above is what it must do. **[code]**

### What the engine does today, measured against the cadence rule (2026-12-18)

**The voice tier already matches.** `refreshVoiceLorLatches()` (`SequencerEngine.cpp:1098`) gates on
`pos_.atPhraseEdge()`, and the anchor law makes the voice's rotation point the transport's range
edge. *Not verified:* that `atPhraseEdge()` is the transport's range edge rather than a neighbouring
tick. Read it before relying on this line.

**Gap 3 — the lane tier fires at the voice's ROTATION CELL, not its RANGE EDGE.**
`refreshLaneLatchesForVoice(v, ...)` (`:1183`) is gated by `voiceFrameEdgeLive_(v)`, whose CYCLE
branch is explicitly the voice's rotation cell — the comment at `:1187` says so outright: *"the
commit fires at the voice's ROTATION MOMENT — the step at which the voice READS its rotation cell
(read cell == O + R)."* Under the anchor law the lane's rotation point is the voice's RANGE edge, so
the commits are displaced by `R_voice`, and are correct only at `R_voice = 0` — the same term and the
same cause as gap 1.

`test_rotation_commit_gate` pins the pre-ruling landmark deliberately: it sweeps
`authR : {1, 5, 20}`, so it is not passing by luck, and it needs re-aiming exactly as the three
suites in #540 did.

**Not yet read:** the second caller of `voiceFrameEdgeLive_` at `:1335`. If that one wants the
rotation moment for an unrelated reason, the gate has to split into a "lane re-anchor" predicate and
that use, so this is NOT assumed to be a one-line change to the CYCLE branch.

### TWO CONTROLS: RESYNC AND MOD SYNC — RULED 2026-12-22

> **Resync laps: 1-8 plus infinity. Mod sync: 1-8.** Independent. "So for example resync each 2
> laps but mod each 1 or 3 or 4" (Rodney, 2026-12-22).

**This supersedes the rate half of the 2026-12-18 cadence ruling.** That ruling's line — *"The knob
needs no companion parameter for this: the cadence is the re-anchor, and the knob already moves the
re-anchor"* — is exactly the companion parameter now being added. **What survives untouched is the
PHASE half:** the commit still lands at the row's own rotation point. Only the coupling of the rate
to the re-anchor goes.

**Why two controls are better than one, beyond the extra freedom:** they dissolve the Follow carve-out.
The 2026-12-18 section had to write Follow up as a special case — phase and rate being separable is
what let the cadence rule apply there at all. With two controls, resync ∞ with mod 3 is an ordinary
setting and Follow stops being special.

**No infinity on the mod control.** Considered and rejected, 2026-12-22. The LOR CV holds two values:
`laneLorCvPendMacro_`, refilled every control block from the input, and `laneLorCvMacro_`, written
only at the commit gate; `effectiveMacroLaneLor` reads the committed one while the panel preview reads
the pending one, and *"the gap between them IS the modulation wireframe"*
(`SequencerEngine.hpp:1222-1224`). **[code]** So mod = ∞ would mean never committing: the wireframe
would keep moving while the engine kept reading the last committed window. Audibly that is identical to
not patching the CV at all, so it buys a display state and not a musical one — and it puts a non-rate
value on the end of a control that otherwise means a rate. Rodney, asking the question that killed it:
*"What cv if lor cv is frozen?"*

**Resync past 2 is compositional, not corrective.** The window caps at 32 and the longest bounce period
is `2 * 32 = 64`, so resync 2 is always enough for any figure to COMPLETE. Values 3-8 buy repetition,
not fitting. Worth saying on the panel label.

### What a mod landing mid-figure does — MEASURED 2026-12-22

Setting mod below resync puts a commit inside an unfinished figure. Rodney, 2026-12-22: *"if mod is 1
but resynch 2 and we have ping pong the return lap would potentially play over a different range or
from a different rotation"*, and *"Change of offset would reverse through same length different
steps."* Both correct, and the three items behave differently. Pingpong, window 8, resync 2, the mod
landing at the turn (tick 8), shown as absolute ring steps:

```
  no mod          1 2 3 4 5 6 7 8 | 8 7 6 5 4 3 2 1
  OFFSET   0->4   1 2 3 4 5 6 7 8 | 12 11 10 9 8 7 6 5
  ROTATION 0->3   1 2 3 4 5 6 7 8 | 3 2 1 8 7 6 5 4
  LENGTH   8->6   1 2 3 4 5 6 7 8 | 4 3 2 1 1 2 3 4
  LENGTH   8->12  1 2 3 4 5 6 7 8 | 9 10 11 12 12 11 10 9
```

- **OFFSET relocates the figure intact.** Same geometry, same eight-step descent, different absolute
  steps — the retrograde survives.
- **ROTATION re-phases it.** Same absolute steps, different entry cell; still a proper retrograde.
- **LENGTH reshapes it.** The turn point moves. At 8->6 the return starts from 4, bottoms out early and
  climbs again from tick 12; at 8->12 it does not turn at all but keeps ascending, because tick 8 is
  still in the outward half of a 12-wide pingpong.

So two of the three are safe mid-figure and one is not. An earlier note in this chat called this
"clipping the figure" — wrong: the figure completes, the two legs simply stop being each other's
retrograde. This is the net-steps caveat appearing where it said it would, that purity holds BETWEEN
position-authority events; a length mod is not a snap, but changing the fold has the same effect on the
retrace.

**[measured — closed-form arithmetic, NOT a driven engine test.]** No CV mod has been pushed through the
real commit gate to confirm the engine lands on these cells. Do that before relying on the rows above.

### ABSOLUTE IS THE GATE AXIS — model B ruled 2026-12-22, the rest still open

**Model B is the way, confirmed.** Rodney, 2026-12-22: *"Right so B is definitely the way to go."* The
two candidate reads were:

- **A, retired:** content pinned to absolute global steps — the voice reads global step g, audible when
  g is inside [O, O+L).
- **B, live:** content is the voice's own window walk; only the AUDIBILITY is pinned to global steps.

`outputMaskPasses` gates identically either way — *"All output-only gating against the global step; the
READ is the base-mode law above (abs1 full phrase, cycle confined)"* (`SequencerEngine.hpp:1135`). So
the two differ only in what is heard INSIDE the window, and they are identical at rotation 0, Forward,
in lockstep. They diverge once the voice has a rotation, a direction, a resync, or Follow. **[code +
measured]** Model B is already what runs: the 2026-11-21 ruling "[RESOLVED] CYCLE-CONSISTENT ABSOLUTE
MODE" retired the full-phrase read, and `kRangeBaseReadsFullPhrase = false` keeps the dead branch only
until the Rack feel-test passes.

**Why that settles composition.** Under B, Absolute touches nothing in the read — it is a pure output
gate — so it composes with Cycle and with Follow. Under A it REPLACES the read and so can compose with
nothing. Rodney proposed the composition on 2026-12-22 (*"combine absolute voice lane behaviour with
both the cycle and follow behaviours"*) and the engine already stores it that way: `maskKind_` is a
separate per-voice array from `voiceCycleMode_`, and the painted overlay *"composes on either base"*.
**[code]** What is left is a UI change — one exclusive list of base modes becomes a base mode plus a
gate kind — not engine work.

**TWO CORRECTIONS THIS FORCES IN THIS DOCUMENT.** The section "Why Absolute shares the voice control"
argues from model A. It cites `V2:17` for *"it reads the full global phrase and the window becomes a
mask"* and concludes *"there is no voice period for a resync count to apply to, and `Absolute + resync
3` is not a meaningful state."* Under model B the voice keeps its own window walk, so it HAS a period
and resync can apply to it — and with the two controls above, so can mod sync. That premise was retired
on 2026-11-21, five days before the ruling built on it. **The conclusion may still be right for other
reasons; the argument given for it is not. Treat it as reopened, not as settled.**

**STILL TO CONSIDER PROPERLY — Rodney, 2026-12-22:** *"The one thing i really want to consider properly
is absolute mode which is really an automatic gate and painted gate."* That reading matches `MaskKind`
exactly: `MASK_CYCLE` the all-on degenerate gate, `MASK_DYNAMIC` the AUTOMATIC gate derived from the
row's O/L each evaluation (abs1), `MASK_PAINTED` the PAINTED gate (abs2 static, abs3 rotation-sourced
from the row's R). **[code]** So "Absolute" names two different gates, and the UI presents them
alongside position modes as if all were siblings. Nothing is ruled here yet — the open questions are
what the two gates should be called, whether they are one control or two, how they compose with each
other as well as with the base mode, and whether `cycle ⊂ abs1 ⊂ abs2 ⊂ abs3` should surface as a
containment at all or stay an implementation note.

### THE ENUM GOES, AND FOLLOW IS IN THE WRONG CELL — RULED 2026-12-23/24

> **Drop `{ Phrase, Custom, Follow }`.** Rodney, 2026-12-23: *"If we actually have a phrase follow
> custom enum it is too confusing and we should move to resync yes or no (finite or infinite) and
> transport vs voice range."* The two controls replace it:
>
> - **RANGE SOURCE** — the transport's range, or the voice's own.
> - **RESYNC** — finite (1-8) or infinite.
>
> plus MOD SYNC (1-8) from the ruling above.

**FOLLOW WAS MEANT TO BE THE VOICE RANGE.** Rodney, 2026-12-24: *"follow was supposed to be voice,
same as cycle but no resync."* As built it is not. **[measured 2026-12-24]** With the transport at 8
and a voice authoring L=16, `effectiveVoiceLor` returns L=8 — `resolveCycle`'s Follow branch assigns
`out.L = clampLen(transportLen)` and discards the authored window entirely. So:

| | resync finite | resync infinite |
|---|---|---|
| **transport range** | Phrase | **Follow, as built** |
| **voice range** | Custom | **Follow, as intended** |

Section 2 of this document describes the as-built Follow accurately and therefore records a mode that
is not the one it was meant to be. The two-axis move is not tidying — **it is the fix for a mode that
was built in the wrong cell.**

**One correction explains a chain of findings.** All three of these are consequences of Follow being
sourced from the transport, and all three dissolve when it is sourced from the voice:
- a Follow row's L/O/R are inert (`SequencerEngine.hpp:1329`) — because `resolveCycle` overwrote them
- the AUTOMATIC GATE is a no-op in Follow — the gate's range is the whole phrase, so it never mutes
  (sharpened 2026-12-28: per-parameter, the gate is inert at exactly the FULL-GEOMETRY lock positions,
  and bites at Lock-L and Lock-O both — see the lock-control section)
- F1 had to walk the transport's window, since that is what the row's effective length was

F1 (#542) no longer hardcodes `cachedLength` for this reason: the four walk sites read the row's
effective length instead, which is identical today and correct under both definitions.

### THE INTERSECTION RULING — 2026-12-24

> **SUPERSEDED 2026-12-27.** Kept for its measurements, which still stand. "Which cells sound" turned
> out to belong to the GATE axis (it is the automatic gate), and the position axis keeps only the
> traversal budget. See "RESYNC IS A TRAVERSAL BUDGET" below.


> **The voice range is NOT clamped into the transport range.** Rodney, 2026-12-24: *"Intersection"*.
> The sounding set is the INTERSECTION of the voice range and the transport range, and resync decides
> how many transport laps the voice range gets to traverse.

This answers the "all modes should react similarly to global transport changes" clause of 2026-12-23
by giving every cell one rule instead of a per-mode behaviour: a transport change alters which global
steps exist, and nothing else. Authored values are never destroyed by a transport shrink; the parts of
a voice range that fall outside simply do not sound.

**[measured 2026-12-24]** The two cases it has to cover, both with the transport at 8:

```
  voice L=16 O=0  ->  effective L=16, reads  1 2 3 4 5 6 7 8 | 1 2 3 4   (cells 9-16 never sound)
  voice L= 4 O=6  ->  effective L= 4, reads  7 8 9 10 7 8 9 10          (9 and 10 are ring cells
                                                                         the global never visits)
```

- A voice range LONGER than the transport lap has its tail cut by the re-anchor. Resync >= 2 should
  reach it. *(Predicted from the resync definition, NOT measured — resync does not exist yet.)*
- A voice range OFFSET past the transport's end reads ring cells that no global step ever reaches, so
  under the intersection they are silent.

Phrase and Follow avoid both today only because they overwrite L with the transport's — which is the
mis-cell above, not a property worth keeping.

### RESYNC IS A TRAVERSAL BUDGET — RULED 2026-12-27, and it supersedes INTERSECTION

> **Resync N gives the child N PARENT laps' worth of steps before it re-anchors.** Child length <=
> N x parent length means the whole child plays. Rodney, 2026-12-27: *"Just let the probability lane
> steps played be dictated by the resync knob. E.g. fwd mode voice 8 prob 24 resync 3 gives enough
> for all 24 steps to play."*

**WHOSE LAPS: THE PARENT'S.** Ruled explicitly 2026-12-27 (*"Yes parent laps multiple"*). The earlier
text said "every N laps" in four places without saying whose, and the two readings differ by a lot:
voice 8 / lane 24 / resync 3 is 24 steps under the parent reading and 72 under the child's. Fixed in
place above.

**One rule now covers two cases that were being handled separately.** A lane longer than the parent's
window and a BOUNCE longer than its own window are the same arithmetic — a pendulum over a 32 window
needs 62 steps, resync 2 buys 64. It also explains why resync 2 always suffices for any bounce: the
window caps at 32 and the longest period is 2 x 32 = 64, which is exactly what a budget of 2 buys.
Everything from 3 to 8 is compositional repetition, as recorded above.

**THE 2026-12-24 INTERSECTION RULING IS SUPERSEDED**, by two things that already exist rather than by
anything new. Rodney, 2026-12-27: *"Starting to think intersection idea is a bit silly or maybe its
own mode."* It is its own mode: the range-as-mask IS the automatic gate (base = range, the old abs1),
which lives on the GATE axis. So "which cells sound" was never a position-law question, and the
position axis keeps only the traversal budget.

What that removes is the whole "what happens when the voice range extends past the transport" problem.
It stops needing a ruling. **[measured 2026-12-27]**, ring cap 32:

```
  transport  8, voice L=4 O= 6  ->  7 8 9 10  repeating          (past the transport's end)
  transport  8, voice L=4 O=30  ->  31 32 1 2  repeating         (wraps the ring)
  transport  8, voice L=6 O=28  ->  29 30 31 32 1 2 | 29 30 |    (wraps, then the re-anchor cuts it)
  transport 16, voice L=24 O= 0  ->  1..12 ...                    (budget: needs resync 2)
```

The question splits into two independent ones, and both are already answered: **LENGTH** past the
transport's length is a traversal-budget question, solved by resync; **OFFSET** past the transport's
end is placement, and the ring is 32 with content in every cell, so it simply works. NOT restricted to
the transport range: clamping would destroy authored values on a transport shrink, which is what the
intersection ruling was chosen over on 2026-12-24, and there is no undefined region to protect.

*Unmeasured:* with the AUTOMATIC GATE on, a range placed past the transport's end is partly muted,
since the gate compares the global step against [O, O+L) and the global step never exceeds the
transport's length. How much survives depends on how the window wraps on the ring. The positions above
were measured; the gate's behaviour in that configuration was not.

### THE MOD CONTROL GETS INFINITY AFTER ALL — corrected 2026-12-27

The 2026-12-22 rejection above is **withdrawn, and its central claim was wrong.** It said mod = infinity
would be *"audibly identical to not patching the CV"*. It is not. The latch gates the CV CONTRIBUTION
only: `laneLorCvPendMacro_` is refilled every control block from the input, `refreshVoiceLorLatches`
commits it into `laneLorCvMacro_`, and those refreshes are *"the ONLY writers of the latches"*
(`SequencerEngine.hpp:1233`). The knob/store value is separate and applies without a gate. **[code]**

So mod = infinity HOLDS the CV contribution at its last committed value while the knob stays live and
the pending value keeps tracking the input. Unpatching drives the contribution to ZERO; infinity holds
it at a captured non-zero value. Those are different windows. The gesture is a sample-and-hold on the
modulation: run an LFO into a lane's length, hear a window worth keeping, freeze it, and carry on
editing the base by hand.

Rodney's question at the time — *"What cv if lor cv is frozen?"* — has a clean answer that was not
given: the CV keeps arriving and keeps updating the PENDING value, so the wireframe still shows where
it would land, and coming off infinity jumps there at the next commit.

The secondary objection (a non-rate value on a rate control) does not discriminate either, since
resync's infinity does exactly that and was kept. **Both controls are 1-8 plus infinity.**

### RESYNC IS PER TIER, AND ONE CELL IS REDUNDANT — RULED 2026-12-27

> **Each tier's resync counts ITS OWN PARENT's laps.** Rodney, 2026-12-27: *"Voice lane resync #
> means # transport laps and prob lane resync # means # voice laps."*

**Nothing propagates.** An earlier draft of this section had resync infinity meaning "nothing
re-anchors here, mine included", because the transport-range + infinity cell looked degenerate
otherwise. Per-tier resync removes the need: a lane free-runs because the LANE's control says
infinity, not because its voice's does. Each row answers only for itself.

**The four cells, and the one that does nothing:**

| range source | resync | what it does |
|---|---|---|
| transport | finite | locked to the bar |
| transport | infinity | **WITHDRAWN 2026-12-28 — the "nothing" here was an artifact of two degenerate probes; see below** |
| voice | finite | polymeter, re-seated every N transport laps (the tresillo) |
| voice | infinity | free-running polymeter |

**[measured 2026-12-27]** With the row's window equal to the transport's and R = 0, the VOICE reads
are byte-identical between finite and infinity. The only divergence is one tier down — a len-5 lane
restarts its lap at tick 16 under finite and carries on counting under infinity — and under the
per-tier rule that is the LANE's resync talking, not the voice's:

```
  transport + finite    voice: 1 .. 16 | 1 2 3 4
                        lane5: 1 2 3 4 5 1 2 3 4 5 1 2 3 4 5 1 | 1 2 3 4   <- restarts
  transport + infinite  voice: 1 .. 16 | 1 2 3 4
                        lane5: 1 2 3 4 5 1 2 3 4 5 1 2 3 4 5 1 | 2 3 4 5   <- carries on
```

**The redundancy survives transport L/O modulation**, which is the case that would break it if
anything did. **[measured 2026-12-27]** Transport L changed 16 -> 12 mid-lap at tick 6, and
separately O changed 0 -> 5: both cells stay byte-identical through the change, the mid-lap jump and
the re-alignment after it.

Why, and this corrects a wrong prediction made in chat before measuring: a child's index is
anchor-relative (restart-at-anchor, not phase-continuity), so it was reasoned that with no anchor
nothing would re-seat the row after the window changed shape. That is true of a VOICE-RANGE row,
which tracks a window separate from its own position. A TRANSPORT-RANGE row does not track the
transport's window — **it is that window**: same tick, same length, recomputed live. There is no
separate index to fall out of step, so no anchor is needed to restore anything, modulated or not.

**DOES THE VOICE CONTROL STILL NEED INFINITY? YES.** Rodney asked (2026-12-27) whether the
redundancy means the voice's lap knob can drop infinity and only the probability lane keeps it. It
cannot: the redundancy is per COMBINATION, not per tier. Infinity is inert when the voice takes the
transport's range and fully live when it takes its own — that is the free-running polymeter voice,
where finite resync cuts the lap off and re-seats it and infinity lets it run. So the voice's
infinity position is dead in one of its two range settings and meaningful in the other.

**The probability lane cannot hit the redundant cell at all**, because it has NO range-source axis:
`effectiveLaneLor` has no cycle-mode branch, so a lane always uses its own L/O/R. **[code]** Its
infinity is therefore always live. *Open, not ruled: whether the lane should GET a range-source axis
("track the voice's range"), which would reproduce the same redundancy one tier down.*

**`laneSeed`'s identity branch is a special case to RETIRE, not a mechanism to generalise.** Today a
lane free-runs under a Follow voice because `laneSeed` hands identity rows their own congruence — a
Follow-shaped branch, not resync semantics. Under the per-tier rule the lane should free-run only
because its own resync says infinity, so that branch goes when the real control arrives.

### THREE MODES AFTER ALL, AND LOCK IS THE NAME — RULED 2026-12-28

> **Three, not four.** Rodney, 2026-12-28: *"I think we still need 3 modes. 'Phrase' or 'lock' mode to
> lock to 1 level up ... Plus the others."* And: *"Yes I think lock geometry not phase."*

| mode | geometry (L, O) | phase (R) | resync |
|---|---|---|---|
| **LOCK** | the parent's | **yours** | inert |
| own range, finite | yours | yours | every N parent laps |
| own range, infinity | yours | yours | never |

**LOCK LOCKS THE GEOMETRY, NOT THE PHASE.** "All settings become redundant" would undo the 2026-11-29b
ruling, which is already stated in `CycleModeCore.hpp`'s Phrase branch: **[code]**

```cpp
  out.L = clampLen(transportLen);        // follows the transport, live
  out.O = normOff(transportOff);         // the transport offset SLIDES the window, 1:1
  out.R = normRot(authored.R, out.L);    // FREED (2026-11-29b, Rodney): R is the USER'S
                                         // phase/sync control even in Phrase
```

with the formulation to keep: **the transport owns the geometry, the user owns the phase.** A locked
row's rotation still decides which cell it starts on.

**WHY THREE AND NOT FOUR — the redundancy explains it rather than being a wart.** Locking the geometry
removes the thing resync acts on: there is nothing to re-seat when your window already IS the parent's.
The measurements from 2026-12-27 hold for exactly this case, static and under transport L/O
modulation. They did NOT hold where the row keeps its own L, which is the own-range row and a
different cell — a voice of length 5 under a lap of 16 diverges at tick 16 (finite re-seats, cutting
the fourth lap at its second step; infinity carries on). That case was measured away in the 12-27 probe
by setting the voice's L equal to the transport's, which is the one configuration where the two cannot
differ. **Correction recorded rather than quietly fixed:** the redundancy is a property of LOCK, not of
the transport-range row in general.

**LOCK DOES NOT BELONG ON THE SYNC KNOB — WITHDRAWN 2026-12-28.** This section argued it did, on the
grounds that Lock made resync inert so folding them into one control was lossless. **That is false, and
the bounce case is why.** Rodney, 2026-12-28: *"That wouldn't work. Lock L free O still need sync
repeats."* It is broader than the case he named — resync stays live at EVERY lock position, full lock
included. **[measured 2026-12-28]**, row length 8 locked to a parent lap of 8:

```
  pendulum (period 14 > 8)   resync 1:  1 2 3 4 5 6 7 8  1 2 3 4 5 6 7 8   <- truncated, pure forward
                             resync 2:  1 2 3 4 5 6 7 8  7 6 5 4 3 2 1 2   <- the bounce completes
  pingpong (period 16 > 8)   resync 1:  1 2 3 4 5 6 7 8  1 2 3 4 5 6 7 8
                             resync 2:  1 2 3 4 5 6 7 8  8 7 6 5 4 3 2 1
```

A row's period equals its length only when it runs forward or reverse. A bounce is `2L` or `2(L-1)`,
so a locked row still needs the repeats — and **this is the case the knob was introduced for.** "Voice
pendulum and pingpong never work in Phrase", found 2026-12-18, IS the Lock-with-resync-1 case. Locking
is where resync matters most, not where it stops mattering.

**HOW BOTH REDUNDANCY CLAIMS WENT WRONG, recorded because the mistake repeated.** Each probe isolated
the resync axis by pinning another axis to the one value that makes resync invisible. The 2026-12-27
probe set the voice's L equal to the transport's, which Rodney caught on 12-28 with a length-5 voice
under a lap of 16. Both probes also left direction at Forward, the value for which period == L, which
he caught the same morning. A measurement that pins a second axis to its degenerate value cannot tell
you anything about the first.

**THE NET CHANGE FROM WHAT IS BUILT IS ONE THING: Follow moves cell.** It sits in the parent-geometry
row and the 2026-12-24 ruling puts it in the own-range row. The enum's SHAPE was right; one of its
three values was in the wrong place, and the axis decomposition is what made that visible. Worth
stating, because a week of analysis landing back on three modes could read as wasted motion and is not.

**"Lock" is the better name** than "Phrase": it says what it does rather than which thing it follows,
and it reads correctly at the lane tier too, where the parent is the voice and not the phrase.

**ALTERNATIVE, OPEN — separately lockable L, O, R.** Rodney, 2026-12-28. More expressive, and two
intermediates are genuinely useful: **Lock O only** (own length, the parent's offset) gives a 5-step
voice anchored to the bar start without hand-syncing the offset, and **Lock L only** gives the same
size window over a different region of the ring. The costs are eight geometry combinations times the
resync values rather than three states, and **lock-R needs defining before it means anything**, since
rotation already composes additively down the tiers — "lock R" could mean take the parent's R or zero
your own, and those differ. Not foreclosed by the knob: Lock-on-knob is exactly `Lock L + Lock O` in
the finer scheme, so the per-parameter locks stay an additive refinement rather than a redesign.

### THE CONTROL SHAPE — TWO KNOBS PER TIER, RULED 2026-12-28

> **A LOCK knob and a SYNC knob, separate.** Rodney, 2026-12-28: *"lock knob for l o or both (maybe
> all 3, rotation lockable only makes sense if l and o locked). Sync separate."*

**LOCK — five positions:** none · L · O · L+O · L+O+R.

**Why R-lock requires L+O, and it is not a tidiness rule.** Rotation is modulo L, so inheriting the
parent's R is only DEFINED when your L matches the parent's. With your own length, the parent's R may
exceed it and you would be wrapping a value that means nothing in your window. The three excluded
combinations (R alone, L+R, O+R) are excluded by the arithmetic, not by preference.

**The full-lock position is not the same animal at both tiers.** The transport has no rotation, so at
the VOICE tier lock-R inherits nothing and resolves to zero — making L+O+R exactly today's Follow
window resolution (`out.R = 0`), a true pass-through row that contributes nothing. At the LANE tier
the parent IS a voice and does have an R, so it genuinely inherits one. Rodney, 2026-12-28: the gate
observations *"relate to voice lane lock control which can dump rotation setting"* — that dumping is
this, and it happens only at the voice tier.

**SYNC — 1 to 8 plus infinity, and live at EVERY lock position**, full lock included, because a
bounce's period exceeds its window whatever the geometry is locked to (measured above). There is no
lock position at which the sync value stops meaning anything, which is the whole argument for keeping
the two controls apart.

**WHAT THIS BUYS THE AUTOMATIC GATE — two positions the mode view could not see.** The gate masks when
the global step falls outside the row's own [O, O+L), so it is inert exactly when that range equals the
parent's, which is the full-geometry positions. At the other three it bites:

| lock | the row's range | gate |
|---|---|---|
| none | yours entirely | bites |
| L | the parent's LENGTH at YOUR offset — same size, shifted, so partial overlap | bites |
| O | YOUR length at the parent's offset — a shorter window leaves a masked tail | bites |
| L+O, L+O+R | identical to the parent's | inert |

Lock-L and Lock-O were both called inert while this was being thought of in whole modes. They are not,
and Lock-O in particular is a useful shape on its own: a short voice anchored to the bar start without
hand-syncing the offset.

**Per-tier control count, for the panel budget:** lock (5 positions), sync (1-8 + infinity), mod sync
(1-8 + infinity) — three controls per tier. With the 2026-12-18 ruling that per-lane N is a polyrhythm
feature, the lane tier multiplies by seven strands. Not an objection, but the thing to size before
building.

**The free-run phase origin.** `V2:36-39` still applies unchanged: resync ∞ has no re-anchor event to
set phase from, so "a free-run row begins at its ROTATION on its first tick, and two with identical
settings start together" is a requirement, not a consequence.

**The CV mapping.** `V2:44-45` wanted the three-way voice switch to share the four-way direction
control's voltage-to-state mapping. Nine and ten positions cannot share a four-way mapping — but that
makes the case for generalising it **once** as an N-way scheme serving direction (4), voice (10) and
probability (9), rather than the three bespoke schemes V2 was trying to avoid.

**Where Absolute sits in the cycle order.** On a click-through cell, `… 8 → ∞ → Absolute → 1` puts
one click between "drifting freely" and "full-phrase masked", a much larger jump than `1 → 2`. Past
∞ is probably right, but decide it rather than letting the enum order decide.

**The default is 1** at both levels (`V2:46`). V2 justified that by saved patches staying
bit-identical; that reason does not count here (CLAUDE.md: no backward compatibility for saved
patches, and never shape a design around one), so the default needs an argument on merit — 1 is
"re-anchor every parent cycle", the behaviour the three existing modes all describe, which is a
case, but make it rather than inherit it. Absolute must not be the default position. Note that `auto` as the shipped default would change the 84
configurations in §4 — all of them currently broken — so "default 1" and "default auto" are different
promises. Pick one deliberately.

**The display.** A row re-anchoring every N parent cycles sweeps across several cycles before
returning, so the playhead's slot mapping has to follow. That is the same mapping the boundary-law
change exercised on 2026-12-16, so it is known ground rather than unknown, but it is work beyond the
read law.

---

## 6. CONTEXT: WHAT IS IN FLIGHT AS OF 2026-12-16

**The boundary law — PR #537, MERGED 2026-12-16**
(`CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC.md`, the amended primitive;
`test_reverse_boundary_anchor`): *"Start of R, or end of R−1, is the voice playhead when the global
playhead is at the start of its first step — any direction."* R names a boundary, not a cell, so
reverse enters R−1 and a reverse lap is the exact retrograde of the forward lap. All four walk
policies now carry `anchorBias() = 0`. This is why `voice 8 / lane 12 / reverse` now reads
`12 11 10 9 8 7 6 5` rather than `1 12 11 10 9 8 7 6`. **[measured]**

**Still open from the audit** (`DIRECTION_COMPOSITION_AUDIT.md`, PR #536, merged 2026-12-16), and all
of it is upstream of anything in this document:

- F1 — Follow mode discards direction at every level; `isIdentityCycle` is called only from
  `test/test_cycle_mode.cpp`, never from `src/`.
- F4 — Macro's per-voice lane direction is clobbered to Forward every control block, so no Macro lane
  can hold a direction without East and the poly expander present.

Building resync on top of F1 and F4 would be building on a floor that is not down yet.

**One stale comment, now fixed on #537:** `SequencerEngine.hpp`'s anchor-bias block still explained
the old law ("the anchor lands at R in EVERY direction") after the constants changed. Rewritten
while drafting this document.

---

## APPENDIX — the harness

All measurements ran headless against `SequencerEngine` with `numPolyVoices = 4`, V2 as a
Macro-delegated follower, lane MELODY, transport stepped with `advancePlayhead(1, nullptr)`, cells
read through `getStrandIdx(laneTickV_[v][lane], laneLen, 0, rot)`.

Two traps that cost a pass each:

- `numPolyVoices` defaults to **0** and the lane recompute loop is
  `for (int v = 1; v <= numPolyVoices; ++v)` (`SequencerEngine.cpp:1620`). With the default, every
  lane reads STATIC and the results are meaningless.
- `cachedLength` defaults to **32**, and Phrase and Follow rewrite the voice window to it, so an
  authored Lv is silently replaced. Only Custom uses what you set.

The resync model was applied on top of the real walk functions rather than in the engine: the
coordinate is `t mod (N · Lv)` folded by `walkFold(dir, coord + 1, min(laneLen, Lv))`. So the walk
laws in every table are the shipped ones; the re-anchor count is the proposal.
