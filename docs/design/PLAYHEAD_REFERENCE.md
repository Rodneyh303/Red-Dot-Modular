# PLAYHEAD REFERENCE — the modes, what resyncs when, and when modulation lands

Written 2026-12-25 at Rodney's request: *"document now the modes we have, when voice and prob lanes
resync and when modulation hits. In playhead terms."*

Everything below is **as built on master** unless a line says otherwise. #540, #541, #542 and #543 all
merged on 2026-12-26 and master is green with them in, so what was "ruled, not built" in the first draft
of this document is now simply built; §6 lists what remains. Status markers: **[code]** verified by
reading it, **[measured]** verified by running it, **[ruled, not built]** decided but not implemented.

---

## 0. THE CONVENTION — what "playhead" means here

Rodney's distinction of 2026-12-17, which is why this document exists in these terms at all:

> **A playhead position is a BOUNDARY, not a cell.**

"The start of step R" and "the end of step R−1" name **one instant**, not two. Which *cell* gets read
from that instant is decided by direction: forward reads R, reverse reads R−1. Two descriptions of one
playhead position, and the cell is the consequence.

Why it matters: every sync question below sounded contradictory while it was asked in cells. A probe
that reports cells cannot see a boundary, and cells only diverge from boundaries under reverse or at
non-zero rotation — which is where almost nothing had been measured.

---

## 1. THE MODES WE HAVE

### 1a. The position modes — `CycleMode { Phrase, Custom, Follow }`

Per voice, with Macro delegation (`voiceCycleModeEffective_`). From `resolveCycle`
(`src/dsp/CycleModeCore.hpp:88`). **[code]**

| mode | the range the voice walks | resync | rotation R |
|---|---|---|---|
| **Phrase** | the transport's — L and O overwritten, tracked live | every transport lap | authored, survives (freed 2026-11-29b) |
| **Custom** | its own authored L and O | every transport lap | authored |
| **Follow** | the transport's — L and O overwritten, **R forced to 0** | **never** | forced 0, inert |

**A Follow row honours its direction** as of #542 (F1), merged 2026-12-26. Before it, Reverse, Pendulum
and PingPong on a Follow row were all silently pure forward. The walk runs on an UNWRAPPED tick, so a
bounce spans the window boundary instead of being truncated at it, and the direction composes into the
row's lanes through its effective clock `kV` — the lanes keep their own free-running congruence and
simply free-run the other way. **[measured]** PingPong's turn repeats its end cell, and the direction
cue flips to the NEW run there rather than holding the stale value (Rodney's double-tap ruling,
2026-12-19).

Two axes hide in those three rows: **which range** (the transport's, or the voice's own) and **does it
re-anchor**. Phrase and Custom differ only in the first; Phrase and Follow only in the second. The
fourth combination — the voice's own range with no re-anchor — has no name, which is the subject of
§5b.

### 1b. The gate axis — independent of the above

Not a position mode at all. From the 2026-11-21 ruling (`UNIFIED_ADDRESSING_SYSTEM.md:479`): **[code]**

> BASE = cycle (all-on) or range (the window [O,O+L) on the global ring). OVERLAY = none or a painted
> pattern. Gate = `base ∧ overlay`, evaluated per GLOBAL played column.

So four gate configurations, two independent switches, composing with any position mode:

| old name | base | overlay |
|---|---|---|
| cycle | all-on | none |
| abs1 ("Absolute") | range [O,O+L) | none |
| abs2 | either | painted |
| abs3 | — | **deleted 2026-11-30** (follow-R retired 11-21) |

The painted overlay is **static** — fixed to global-step positions, independent of R and of voice
direction. The old `cycle ⊂ abs1 ⊂ abs2 ⊂ abs3` chain is dead: the axes are independent, not nested.

**The automatic gate (base = range) only does anything where the row's range differs from its
parent's.** Stated as "only in Custom" until 2026-12-28, which was the mode view; per-parameter locking
makes it sharper — the gate is inert at the full-geometry lock positions and bites at Lock-L and
Lock-O both.** **[measured 2026-12-22]** In
Phrase and Follow the gate's range is the whole phrase, because `resolveCycle` hands those modes the
transport's L and O, so it never mutes. Only an authored window gives it a sub-range to bite on.

---

## 2. WHEN THE VOICE LANE RESYNCS

**In playhead terms, as built:** the voice's playhead is at the start of its ROTATION step at the
instant the transport's playhead reaches **the transport's RANGE EDGE** — its lap boundary.

**The transport has no rotation**, so its range edge is the only landmark it can offer. (An earlier
draft of this line said "the transport's rotation step". There is no such thing, and Rodney caught it
on 2026-12-25. The error is worth recording because it is the same tier conflation that cost a week in
December: the voice's rotation decides which CELL it starts on, never WHEN it starts.)

Phrase and Custom: every transport lap. **Follow: never** — that is the whole of what Follow is.

**This tier is already correct on master** and #540 does not change it. It is #537's boundary law,
merged: *"Start of R, or end of R−1, is the voice playhead when the global playhead is at the start of
its first step — any direction."*

**[built — PR #540, merged 2026-12-26]** The UAS anchor law of 2026-12-17 generalises that to every
tier, and the tier it actually MOVES is the lane's — see §3:

> At every tier, the child's playhead is at the START of its ROTATION step (the end of the step
> before) when the PARENT's playhead is at the **PARENT'S RANGE EDGE** — with direction deciding which
> side of each boundary is read.

Master always keyed the VOICE to the transport's range edge, as above. The tier that was out of step
was the LANE: it keyed to the voice's *rotation cell*, and #540 moved it to the voice's *range edge*.
The two agree only when the voice's rotation is 0, which is why it went unseen. Gap 1 was exactly this
— `frameT0`, the lane's seed. The reasons are Rodney's, 2026-12-18: aligning the child's
*edge* instead would leave the child's rotation knob with nothing to do, and the parent's range edge is
the only landmark the **transport** can offer, since the transport has no rotation — so a
rotation-to-rotation law would have no top tier to start from.

It is **restart-at-anchor, not phase-continuity**: a child whose period does not divide the parent's is
cut off and re-seated. **[measured]**

---

## 3. WHEN THE PROBABILITY LANES RESYNC

The same law, one tier down, with the **voice** as parent: the lane's playhead is at the start of its
rotation step when the voice's playhead is at the voice's landmark.

**This was the tier that was wrong, and #540 fixed it.** The landmark was the voice's ROTATION CELL;
it is now the voice's RANGE EDGE, matching the tier above. They differ by the voice's rotation, so
every probe run at rotation 0 agreed either way — which is why it went unseen.

**Under Follow they do not resync at all.** **[code]** `laneSeed`
(`SequencerEngine.cpp:1283-1285`) hands an identity row's lanes `phase` — their own free-running
congruence — whenever `passG` or the lane is shorter than the global window. That is Rodney's
polymeter ruling of 2026-11-21: *"A lane SHORTER than the global window is a polymeter and FREE-RUNS
(t mod L)."* Nothing re-seats them, so a Follow voice's lanes drift against the bar by design.

**Rotation composes down the tiers** (additive), as direction composes multiplicatively (§6B of V3).
Length and offset stay per-tier.

---

## 4. WHEN MODULATION LANDS

Three different gates, which is most of the confusion.

### 4a. Voice-family LOR — at the TRANSPORT's range edge

`refreshVoiceLorLatches()` at `SequencerEngine.cpp:1002`, gated on
`pos_.atPhraseEdge() && lorLive_(false)`. **[code]** The transport's lap boundary, for every mode.

### 4b. Probability-lane LOR — at the VOICE's rotation step

`refreshLaneLatchesForVoice(v, …)`, gated by `voiceFrameEdgeLive_(v)`
(`SequencerEngine.cpp:856`, used at `:1176`). **[code]** Three branches:

| the row is | the commit lands at |
|---|---|
| a CYCLE row (Phrase/Custom) | the voice's **rotation step** — *"the step at which the voice READS its rotation cell (read cell == O + R)"* |
| a FOLLOW row | the **global phrase entry** (`pos_.phrasePos() == 0`) — the row has no cycle of its own |
| an ABS1 row | the raw congruence's zero over the current global phrase |

The CYCLE branch is Rodney's ruling of 2026-11-29c: *"please wire the modulate at rotation … better
than inexplicable mid-run modulation event time I visibly see now."* It reversed an earlier
window-edge gate. The reason recorded with it was that at rotation *"the windows change exactly when
the lanes restart their laps"* — **which was true under the anchor of the time and is not true under
#540's.** See §5a.

### 4c. Direction changes — at the wrap

`laneFlipQuant` is `{ StepEdge, Phrase }`, default **Phrase**, so a direction change is latched and
commits at the wrap rather than immediately. **[code]** A consequence worth knowing when testing: the
first tick after setting a direction still reads the **pre-latch** cell. **[measured 2026-12-19]**

`reverseLatch_` commits at the phrase wrap and nowhere else, at the same post-advance site as
`macroDirLatch_` and `voiceDirLatch_` under Phrase quant. **[code]**

---

## 5. WHERE THE BUILT BEHAVIOUR DISAGREES WITH THE RULINGS

### 5a. GAP 3 — the lane commit is displaced by the voice's rotation

The lane commit fires at the voice's **rotation step** (§4b). Under the anchor law the lane's rotation
point is the voice's **range edge**. The two differ by `R_voice`, so the commit is correct only at
`R_voice = 0` — the same term and the same cause as gap 1 in #540. **Not fixed.**
`test_rotation_commit_gate` pins the pre-ruling landmark deliberately, sweeping `authR : {1, 5, 20}`,
so it is not passing by luck and will need re-aiming. The second caller of `voiceFrameEdgeLive_` at
`:1335` has not been read, so this is not assumed to be a one-line change.

**This is now LIVE on master, not prospective.** The rotation gate was adopted *because* it coincided
with the lane restart. #540 moved the restart, so the gate as it stands now produces the exact mid-lap
commit the 11-29c ruling was written to cure — the symptom Rodney described as *"inexplicable mid-run
modulation event time"* is reachable again at any non-zero voice rotation. **The intent survives the
frame change; the landmark does not.** This is the first thing to fix post-merge.

### 5b. FOLLOW IS IN THE WRONG CELL

**[measured 2026-12-24]** Transport 8, voice authoring L=16 → `effectiveVoiceLor` returns L=8.
`resolveCycle`'s Follow branch assigns `out.L = clampLen(transportLen)` and discards the authored
window. So as-built Follow is **transport-range + no-resync**, while Rodney's intent (2026-12-24) is
*"follow was supposed to be voice, same as cycle but no resync"* — the voice-range cell.

One correction explains three separately-found things, all consequences of Follow being
transport-sourced: a Follow row's L/O/R being inert, the automatic gate being a no-op there (§1b), and
F1 having to walk the transport's window.

### 5c. V3's ABSOLUTE ARGUMENT RESTS ON A RETIRED READ

"Why Absolute shares the voice control" argues from the full-phrase read, retired 2026-11-21 by
"[RESOLVED] CYCLE-CONSISTENT ABSOLUTE MODE". Marked **REOPENED** in V3. Under the live read Absolute
keeps its own window walk, so it has a period and resync can apply to it.

---

## 6. RULED, NOT BUILT

| ruling | date |
|---|---|
| Mod cadence at the row's own **rotation point**, every tier (the PHASE half) | 2026-12-18 |
| **Two controls**: resync (finite 1-8 / ∞) and mod sync (1-8), independent | 2026-12-22 |
| No ∞ on the mod control | 2026-12-22 |
| Per-lane N is a polyrhythm feature — settles the control's scope | 2026-12-18 |
| **Model B** — Absolute is a pure output gate, so it composes with any base | 2026-12-22 |
| The **enum goes**, replaced by range source × resync | 2026-12-23 |
| **Intersection** — the voice range is not clamped into the transport range | 2026-12-24 |

Still open, not ruled: what the two gates are called on the panel, and whether base and overlay get one
control or two.

**Merged 2026-12-26, none yet feel-tested in Rack:** #540 the anchor law, #541 F4 Macro-only poly
direction, #542 F1 Follow direction, #543 the December docs. The outstanding feel-tests are a
non-dividing lane (3 or 5 under 8) with the voice at non-zero rotation in both directions; a Macro-only
patch with poly voices and lanes set to Reverse, Pendulum and PingPong; and a Follow voice in each of
the four directions with lanes under it, where PingPong's turn dwell is the thing to listen for.

---

## 7. THE ONE UNTESTED CLAIM IN THE RULINGS

Resync ≥ 2 reaching the tail of a voice range longer than the transport lap is **predicted from the
resync definition, not measured** — resync does not exist yet. Everything else marked [measured] above
was run.
