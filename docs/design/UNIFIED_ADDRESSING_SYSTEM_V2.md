# UAS V2 — three-level re-anchoring and the 6 playback modes (design, Rodney)

Status: DESIGN. Build AFTER the fold work (cycle-phrase-anchor + 16-triage + Macro seed consolidation land).
Supersedes the nesting section of UNIFIED_ADDRESSING_SYSTEM.md where the two conflict (see "Changes from V1").

## THE THREE LEVELS AND THEIR ANCHORS
Each level re-anchors (or not) to the level ABOVE reaching a defined point:
- GLOBAL TRANSPORT (top): has NO rotation. Its only anchor event is its STEP 1. (Step 1 is the anchor ONLY because the
  transport has no rotation to offer — this asymmetry is correct, not a gap. Do NOT "add rotation to the transport" to
  make it symmetric.)
- VOICE LANE: anchors to the VOICE's ROTATION at GLOBAL STEP 1 (when it re-anchors at all).
- PROBABILITY LANE: anchors to the PROBABILITY lane's ROTATION when the VOICE LANE reaches the VOICE's ROTATION.
Chain: global step 1 -> voice hits its rotation -> probability lane hits its rotation.

## THE MODE CHOICES (per level)
- VOICE LANE — THREE-WAY: ABSOLUTE / CYCLE / FREE RUN.
  * ABSOLUTE: reads the full global phrase (silent outside the voice LOR; abs1 behaviour).
  * CYCLE: cycles within the voice LOR; RE-ANCHORS to the voice rotation at global step 1.
  * FREE RUN: cycles within the voice LOR on its own period; NEVER re-anchors to the global transport.
- PROBABILITY LANE — TWO-WAY: CYCLE / FREE RUN.
  * CYCLE: hits its rotation each time the voice lane reaches the voice's rotation (RE-ANCHORS to the voice).
  * FREE RUN: runs on its own period; never re-anchors to the voice.

## THE 6 MODES (3 voice x 2 probability — all distinct, no collapse)
| Voice \ Prob | Prob CYCLE (re-anchor to voice rotation) | Prob FREE RUN |
|--------------|------------------------------------------|---------------|
| ABSOLUTE     | 1                                        | 2             |
| CYCLE        | 3                                        | 4             |
| FREE RUN     | 5                                        | 6             |
Why voice-free-run does NOT collapse the prob choice: the probability lane anchors to the VOICE reaching its rotation,
and that event keeps happening whether or not the voice re-anchors to the global transport. So:
- Mode 5 (voice free-run + prob cycle): the voice drifts against the bar, but each prob lane still snaps to rotation at
  every voice-rotation event — the lane stays coherent relative to its voice while the voice floats against the transport.
- Mode 6 (voice free-run + prob free-run): three independent periods (prob, voice, global) all drifting.

## FREE-RUN PHASE ORIGIN (must define — no re-anchor event to set it)
Cycle gets its phase origin from the re-anchor event. Free run has none, so define the start explicitly: at patch
start / transport start, a free-run lane begins at its ROTATION value on its first tick, then never re-anchors. Two
free-run lanes with identical settings must therefore start together, not at arbitrary offsets. Pin this.

## CONTROLS (small additions, reuse existing patterns)
- PROBABILITY LANE: a two-state toggle (cycle / free run) — BUTTON + JACK, the existing per-lane toggle pattern.
- VOICE LANE: a THREE-WAY switch (absolute / cycle / free run), modelled on the DIRECTION control (which is FOUR-WAY).
- DRY: the voice three-way switch and the direction four-way switch SHARE the voltage-to-state jack mapping (same code,
  different state count). Do NOT invent a second jack-mapping scheme.
- DEFAULTS (no behaviour change for existing patches): voice defaults to whichever of the three reproduces today's
  behaviour (CYCLE, assuming cycle is current); probability defaults to today's (CYCLE). Nothing moves until switched.

## CHANGES FROM V1 (reconcile against UNIFIED_ADDRESSING_SYSTEM.md when building)
1. The probability-lane anchor moves from the voice's FIRST STEP to the voice's ROTATION. (V1's nesting section may still
   say first step — update it.)
2. FREE RUN is added: a third voice-level mode and a second probability-level mode. V1 had only absolute + cycle.
3. The step-1 vs rotation asymmetry at the top is documented as intentional (the transport has no rotation).

## BUILD NOTES (when this is scheduled, after the fold work)
- FREE RUN = CYCLE without the re-anchor. The cycle-phrase-anchor fix ADDS the re-anchor to cycle; free run is the same
  path with the re-anchor suppressed. Build free run on top of a CORRECT cycle — do NOT build it before the
  cycle-phrase-anchor fix lands, or the two get conflated.
- East and Macro share the voice-frame path — the mode switch and the free-run behaviour are ONE implementation for both
  (the seed-consolidation helper is the place).
- Macro is global: the voice-lane mode is a single global setting for all voices. East is per-voice.
- GATES: each of the 6 modes has a distinct, pinned read sequence for a non-dividing L (so free-run vs cycle is provably
  different); defaults bit-identical to today; the shared jack-mapping reused (grep: no second mapping).
