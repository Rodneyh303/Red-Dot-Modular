# CC_PROMPT — THE RESYNC MULTIPLE (voice tier first)

Written 2026-12-28. Scoped after locating the re-anchor site but before implementing, because the
implementation has a reverse interaction that wants a focused pass rather than a quick patch.

Rodney's decision: build **sync at the voice tier first, on its own** — it is the smallest piece that
produces an audible change, since a voice bounce has never completed in the common configurations.
The LOCK control and the MOD SYNC control follow separately; this prompt is the resync value only.

Read `UNIFIED_ADDRESSING_SYSTEM_V3.md` and `PLAYHEAD_REFERENCE.md` first. The rulings this implements
are all recorded there; do not re-derive them.

---

## 1. WHAT RESYNC N MEANS

**Resync N gives the row N PARENT laps' worth of steps before it re-anchors** (ruled 2026-12-27).
Child length <= N x parent length means the whole child plays. At the voice tier the parent is the
transport, so voice resync N = N transport laps.

Values: **1 to 8, plus infinity**. Infinity = never re-anchor. Default 1, which must be byte-identical
to today.

Live at every lock position, including full lock — a bounce's period exceeds its window whatever the
geometry is locked to, so there is no configuration where the value stops mattering (ruled and
measured 2026-12-28).

---

## 2. THE SITE — and the one that LOOKS right and is not

**THE RE-ANCHOR IS `SequencerEngine.cpp:1646`**, in the CYCLE arm of the mapped-row derive:

```cpp
const int64_t sPosV  = pos_.readCoord();                          // entry-anchored
const int64_t vCoord = wrapMod(sPosV + advanceOffset_[v], lenG);  // <- folds by the TRANSPORT's length
ft0 = vCoord;
```

`vCoord` wraps every transport lap, so a walk whose period exceeds `lenG` can never complete. That is
the truncation.

**`driverTickAt` is NOT the site.** Its fold (`(t-1) % len`) looks like the same thing and is not: it
has pass-through arms returning the raw tick unfolded for `len == 16 && off == 0` and for the full-ring
window, under what its comment calls the RAW-TICK POLYMETER LAW. A first attempt at this work aimed
there and would have produced a control that does nothing in exactly those pass-through
configurations. **[measured 2026-12-28]** Phrase at transport 32 restarts its pendulum at 32 even
though `passG` bypasses that fold entirely, which is what proves the re-anchor is elsewhere.

---

## 3. MEASUREMENTS TO REPRODUCE BEFORE CHANGING ANYTHING

All on master @0156ac2f, Custom at both tiers unless stated, voice window authored 8:

```
  transport 16, Custom voice 8 Pendulum : 1 2 3 4 5 6 7 8 7 6 5 4 3 2 1 2 1 2   <- turns (pass-through)
  transport 32, Custom voice 8 Pendulum : 1 2 3 4 5 6 7 8 7 6 5 4 3 2 1 2 3 4   <- turns (pass-through)
  transport  8, Custom voice 8 Pendulum : 1 2 3 4 5 6 7 8 1 2 3 4 5 6 7 8 1 2   <- cut AT the turn
  transport 12, Custom voice 8 Pendulum : 1 2 3 4 5 6 7 8 7 6 5 4 1 2 3 4 5 6   <- turns, then cut at 12
  Phrase, transport 32, Pendulum        : 1 .. 32 | 1 .. 32 | 1 2               <- never turns
  Phrase, transport 16, Pendulum        : 1 .. 16 | 1 .. 16 | 1 2               <- never turns
```

**Read these carefully, because two of them corrected earlier conclusions.** A row that "reads pure
forward" is NOT a row whose direction was discarded — it is truncation where the outward leg happens to
equal the window exactly, so the turn is never reached. Transport 12 is the proof: the same voice turns
at 8 and is then cut at 12. An earlier note claiming "Custom is the only mode where a voice bounce is
audible" is wrong: audibility depends on where the cut lands relative to the turn, which is a function
of the transport window, not of the mode.

---

## 4. THE FIX SHAPE, AND WHY IT IS NOT A ONE-LINER

Folding by `N * lenG` alone achieves **nothing**, because `pos_.readCoord()` is itself phrase-entry
anchored — it resets every lap, so the coordinate never reaches `lenG` let alone `N * lenG`. The
coordinate has to accumulate across laps:

```
  vCoord = wrapMod((lapsSinceResync * lenG) + sPosV + advanceOffset_[v], N * lenG)
```

which reduces to today's expression exactly at N == 1. That needs a phrase-lap counter, incremented at
the phrase edge and wrapping at N. One global counter serves every voice, since they share the
transport's laps and differ only by `advanceOffset_[v]`.

### THE HARD PART — and the reason this is a prompt and not a patch

`readCoord()` carries TRUE-RETRACE semantics: it is entry-anchored and already handles the transport
flipping mid-phrase (*"== the old dir-signed phrasePos unless the transport flipped mid-phrase"*).
A lap counter sitting beside it has to retrace too — a mid-phrase reversal must walk the counter
BACKWARD, or the coordinate jumps and the retrace guarantee breaks. That guarantee is pinned in
`test_netsteps_model` and is the thing `LANE_POSITION_MODEL.md` exists to protect:

> position is a pure function of a signed index

**So do not add an integrator.** A counter incremented at an edge is a walker, and walkers are exactly
what that document forbids — its own measured case is a len-4 pendulum whose closed form retraces and
whose walker reads `3 0 3 0 3 0` backward. Derive the lap index from the transport tick as a closed
form instead, the way every other position in this engine is derived. If you find yourself writing
`++lapCount` at the phrase edge, stop.

---

## 5. TESTS

Reproduce-first, as always. The discriminating case is **transport 8, Custom voice 8, Pendulum**:
resync 1 must read `1 2 3 4 5 6 7 8 | 1 2 ...` (cut at the turn) and resync 2 must read
`1 2 3 4 5 6 7 8 7 6 5 4 3 2 1 2`.

Required coverage:

- **N = 1 is byte-identical to master** across the existing suite. This is the regression guard and it
  matters more than the feature: 223 suites are built on the current coordinate.
- Pendulum and PingPong at N = 1, 2, 3 against the closed form, both at pass-through transport windows
  (16, 32) and folded ones (8, 12).
- **Reverse, and a mid-phrase transport flip at N >= 2** — drive forward, flip, and assert the reads
  retrace exactly, the same property `test_netsteps_model` T11 pins for Follow rows.
- Infinity: the row never re-anchors, checked as contiguity rather than as a period (see
  `test_rotation_commit_gate`'s note on why a period check cannot serve under a bouncing parent).
- A non-dividing voice length, e.g. 5 under a lap of 16, where finite and infinity diverge at tick 16
  (finite re-seats and cuts the fourth lap at its second step; infinity carries on).

---

## 6. OUT OF SCOPE

- The LOCK control (none / L / O / L+O / L+O+R) — ruled 2026-12-28, separate work.
- MOD SYNC (1-8 + infinity) — ruled 2026-12-22, separate work.
- The lane tier's resync. Same shape one tier down, with the voice as parent, but do the voice tier
  first and feel it in Rack before generalising.
- Any panel control. The engine half goes to master; the param and its binding follow on
  `feat/fold-panel-arc`, per the branch rule in CLAUDE.md.
- The non-dividing-reverse residual pinned in `test_lane_commit_range_edge` section 2b. Related area,
  unrelated defect, and that pin is deliberately not asserted to be right.

---

## 7. STANDING RISK FOR WHOEVER TAKES THIS

Three claims about this exact area were overturned in the 24 hours before this prompt was written, all
of them from probes that isolated one axis by pinning another to the single value that makes the first
invisible — the voice's length set equal to the transport's, and direction left at Forward, for which a
walk's period equals its length. **A measurement that pins a second axis to its degenerate value tells
you nothing about the first.** Vary direction and the length relationship in every probe here, or this
prompt's own conclusions go the same way.
