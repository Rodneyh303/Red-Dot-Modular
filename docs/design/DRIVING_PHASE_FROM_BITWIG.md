# Driving Monsoon's Mode E phase from Bitwig

Practical recipe, verified working in Bitwig (110 BPM, 4/4). Companion to
PHASE_ENGINE_AUDIT.md (the engine-side motion/reverse analysis) and
DAW_PARAM_AUTOMATION_ISSUE.md (why the param wasn't reaching the host until the
NUM_PARAMS migration dropped every module under the 1024-slot cap).

## What this drives

Monsoon Mode E takes its phase from CV1 when patched, and from the on-screen
PHASE knob (PHASE_PARAM) when CV1 is UNPATCHED. One full sweep of the knob
(0 -> 1) advances exactly one bar (scaled by phase.phaseInMax). Because
PhaseEngine reads phase MOTION rather than rising edges, whatever you map onto
PHASE_PARAM can run the sequence forward, backward, and at varying speed.

## The canonical route (transport-locked, scrub-capable)

1. Put **VCV Rack 2 Pro** in the Note Grid track's **Post FX** slot. This runs the
   whole Rack as an insert on the Grid device chain, so the Grid's own phase source
   sits in the same chain as the plugin it drives -- no separate modulator track.
2. In the Note Grid, build: **Phasor -> Ø Skew -> lfo out** (a modulation output).
   - The **Phasor** is transport-locked (ratio e.g. 1:8, 1:64 etc.), so timeline
     scrubbing keeps the sequence aligned -- this is what a free LFO can't do.
   - **Ø Skew** warps phase velocity across the bar: linear = constant rate,
     skewed = accelerate/decelerate. This is the variable-speed scrub control.
   - **Ø Reverse** (optional, before the out) runs the ramp backward; the engine
     follows it because it reads motion, so the sequence genuinely plays in reverse.
3. Map the modulator output onto Monsoon's **PHASE** knob via Bitwig's normal
   modulation routing (grab the modulator, drag to the PHASE param, set depth).
4. Leave Monsoon's **CV1 unpatched** inside Rack, so PHASE_PARAM is the active
   phase source.

## The quick route (works, not transport-locked)

A plain **sawtooth LFO** mapped to PHASE also drives the sequence -- a saw ramp IS
a phase ramp, mechanically identical to the phasor. The only thing you lose is
transport sync: a free-running LFO drifts against the bar, so scrubbing the
timeline won't stay aligned. Fine for playing and modulating; use the Phasor route
when you want scrub-follows-timeline.

## Plain automation lane

Automating PHASE_PARAM directly from a clip/automation lane also works (it's just a
host parameter now). Draw a rising ramp per bar for forward playback; draw it
however you like for tape-style scrub effects.

## Known seam caveat

Shortest-path phase delta reads 0.98 -> 0.02 as *forward* across the bar-line
(correct for a looping ramp, which is the intended use). So a deliberate BACKWARD
scrub that crosses the exact 0/1 seam aliases to forward for that one step. This is
inherent to any wrapped phase and is imperceptible in musical use. If unambiguous
full-range backward scrub is ever needed, the unbounded non-wrapping phase mode
sketched in PHASE_ENGINE_AUDIT.md (prevContPhase already tracked) is the fix.

## Prototyping the span-mode decision in Bitwig (2026-12-17)

`DIRECTION_COMPOSITION_AUDIT.md` §6E has an open question: what 0-10V should mean. Today one full
sweep spans the active global length (stretch); the alternative is that it addresses the full
32-step ring with length/offset bounding a sub-range (absolute). Most of that choice can be felt in
Bitwig before any engine change, because both halves already exist as Grid modules.

### The span value N is Ø Scaler

Ø Scaler speeds up or slows down an incoming phase signal, which is the span value by another name.
Phasor locked to one bar -> **Ø Scaler** -> Monsoon PHASE, with Monsoon's window set to 32:

- Scaler 1x  -> one sweep per bar, the whole 32-step pattern (N = 32)
- Scaler 2x  -> the pattern plays twice per bar (the `N < L` side, ZZC's RESO 2)
- Scaler 0.5x -> two bars to get through it once

That walks the whole N axis by ear with a knob, with no code change.

### Absolute addressing is Step Access

Set Monsoon's window to the full 32 so its own mapping is 1:1 with the ring, then drive PHASE from
**Step Access** with Range 32, Length 8, Offset 0. Step Access addresses only eight of the
thirty-two, so Monsoon plays steps 1-8 and nothing else -- the absolute model, emulated entirely on
the Bitwig side. Offset 16 should move the same eight steps to the third quarter of the bar.

### The A/B

Same Monsoon patch, two sources:

- **Phasor straight in**, Monsoon window 8  -> today's stretch: eight steps filling the bar
- **Step Access** (Range 32, Length 8), Monsoon window 32 -> the proposal: an eight-step burst,
  positioned by Offset

Same notes, different instrument. That is the decision, audible.

### THE EXPERIMENT THAT MATTERS: what Step Access does outside its Length window

This is the one thing the Bitwig user guide does not settle, and it decides the **overflow rule**
in §6E -- whether `N > L` should fold (the window repeats `N/L` times across the sweep) or park (it
plays once and the transport holds).

**RESULT (Rodney, 2026-12-17): it CYCLES. It does not hold.**

Step Access keeps the phase cycling over the selected range. At Range 8 / Length 2 on a 1/8-note
timebase it cycles four times over the two steps in the time the global phase cycles once over
eight steps. On a 1/16-note timebase it cycles eight times over the same two steps in that span. So
its period is `Length × timebase`, repeating `Range / Length` times per global cycle.

Two consequences:

- **Fold wins.** No module examined implements park, so §6E's recommendation (span value, overflow
  folds, no park subsystem) now has precedent behind it and not only cost reasoning.
- **Step Access is not the absolute model.** It is "cycle over this sub-range at the transport-locked
  rate" — which is what Monsoon already does with LOR plus stretch. Range scales its output into the
  lookup's coordinate space; it does not make the voltage an absolute step address. §6E's prior-art
  section has been corrected; the earlier "Bitwig ships both" claim came from the documentation's
  vocabulary rather than from behaviour.

### Two extras while in there

- **Ø Reverse** before the output tests the direction composition ruled in §6B. With Monsoon's own
  voice and lane directions set various ways, the sign product should hold.
- **Ø Bend** or **Ø Pinch** warping the phase is the variable-speed scrub case -- where the
  PPQN-resolution direction detection (§6C, `SequencerEngine.cpp:1755-1762`) would show its
  one-snap staleness if it is ever going to.

### Caveat

Step Access and Ø Scaler emulate the ADDRESSING, not the engine behaviour. Bitwig solves
out-of-range at the generator (it emits only the selected range); the §6E proposal solves it at the
receiver (the transport refuses to follow). The sound should match; the internals would not, and
the three-site park subsystem in §6E has no Bitwig counterpart to copy.

## Why it took a param migration to get here

configParam auto-exports every param to the host, and there's no host-hide flag in
the Rack SDK. Monsoon-family modules sized their param array to
MonsoonIds::NUM_PARAMS (~1128), overflowing Bitwig's 1024-slot per-module pool, so
the host dropped ALL of that module's params -- including PHASE. Migrating the
internal-state ranges (LANE_DIR 96 + VARLEG 128 + MACRO 584 = 808 params) out of
params[] into Monsoon::editor fields brought NUM_PARAMS to 476, under the cap, and
the params register.
