# Quantiser blend architecture — where quantisation stands

**Summary doc (2026-11-28).** The state of the quantiser/sequencer blend after the #359
weighted-partition + fallback + window arc. Sits above the two mechanism docs it points to:
`QUANTISER_WEIGHTED_PARTITION.md` (the degree partition) and `QUANTISER_FALLBACK_LADDER.md`
(the no-preference ladder, the octave-wrap memo, the pitch window). This is the map, not the
mechanism.

## The category claim

Monsoon's quantiser is not a quantiser and not a sequencer — it is a **per-step, per-voice
probabilistic blend between an external signal and the generated engine**, chosen
independently on separate musical axes, with the blend driven by the same correlated copula
process that drives everything else. The thing no other sequencer-quantiser does: you can
randomly blend in the **degree** and the **octave** of an external signal against the
generated material, as separable axes, while the gate rhythm is independently taken or
reshaped. "Quantiser" undersells it; it is the q-mix axis of the instrument.

## The two blendable axes (DEGREE, OCTAVE) share ONE q-mix draw

Each sounding note's pitch is assembled from two axes, each independently **external**
(quantised from the input) or **generated** (drawn by the engine):

| Axis | External source | Generated source | Threshold |
|---|---|---|---|
| **Degree** (pitch class) | input CV → weighted-partition snap to scale | melody lane `pickSemitone` over the scale weights | `qmixLevel` |
| **Octave** (register) | the register the input CV sits in | octave lane roll between LO/HI | `qmixOctResolved()` |

Both thresholds are compared against the **same single q-mix draw** `r_qmix` (per voice, from
the Sands process). There is deliberately **no second q-mix draw** — one draw, two thresholds
(space-constrained and intentional). The consequence is a clean reachability rule:

> The **lower-threshold** axis is the one that can be selected (external) on its own; the
> **higher-threshold** axis never appears external without the lower axis also external.

So from one draw and two thresholds you reach either *the lower axis alone* or *both* — never
the higher axis alone. Which axis plays the "lone" role is set by which threshold you dial
lower (`qmixOctResolved()` vs `qmixLevel`). `qmixOctResolved()` follows `qmixLevel` by default
(Monsoon-alone, and any engine that hasn't been through ModeController's per-block resolution)
— in that default the two thresholds are equal and the axes flip together (a note comes wholly
from outside or wholly from inside). The Straits q-mix-octave bank is the sole writer that
makes them diverge and opens a mixed row.

The mixed rows themselves (`voicePitch`): external degree can ride the generated octave (the
musical re-octaving case), or a generated degree can seat in the external register. The
octave-wrap memo (`QuantResult::wrapDelta`) keeps the fold direction consistent across the
seam — see `QUANTISER_FALLBACK_LADDER.md`.

## The degree algorithm — settled (pending Rack feel-test)

The piece that was genuinely unfinished and is now resolved. Weighted pairwise partition
(boundary between adjacent degrees ∝ their weights), plus: margin enumeration (kills the
lowest-active-degree tail bias — the "faint C picked constantly" feel-test), class-preserving
input octave-fold (not a hard clamp onto the rails — the SEQ-3 0–10 V green-C feel-test),
the **[−4, +5] pitch window** (octaves 0..8, centred on middle C = 0 V; tuning-independent
because TuningTable degrees are within-octave [0,1) with the root locked at 0), and the
no-preference fallback ladder (all faders down = equal weights over the selected scale ⇒ exact
nearest-note snap through the same partition; Chromatic is the default scale). Measured-correct,
186/186 suites green. This model should not be revisited unless feel-test says otherwise.

## The GATE axis is NOT a q-mix axis — and can't be

There is **one gate input and one master transport**, so there is no external-vs-generated
*source select* to blend on the gate the way there is for pitch. Gate flexibility lives in a
different, hard-won mechanism: the **main-gate + subgate (ratchet + ghost) architecture**. The
external gate is taken **as-is or modified** by the engine's rest / legato / ratchet / ghost
decisions — it is reshaped in place, not crossfaded against a second generated gate stream.
This subsystem interacts with Cantonment and is independent of the pitch/octave q-mix. Gate is
therefore not a missing third symmetry; it is its own established architecture.

## Correlation structure — per-lane over voices, linked by atoms

Each lane is its own Gaussian copula **over the voices**. Lanes are **not** tied to each other
by a correlation parameter. Where lanes connect, they connect through **atoms** (shared
modulation / distribution atoms), not through a cross-lane ρ. (So there is no "ρ between
degree-external and octave-external", and no plan to add one — the shared single draw is the
only coupling between those two axes, and it is per-voice within each lane's own copula.)

## Input CV sources — mono CV2 vs poly Straits

| Source | Shape | Reach |
|---|---|---|
| Monsoon's own **CV2** jack | **MONO** — read with `getVoltage()` (channel 0) | broadcast in unison to all 16 voices; counts as a quantiser pitch source **only in `cv2Mode == 5`** ("Quantiser in") — in modes 0..4 CV2 is a modulation target, never the pitch source (the role clash, enforced on both mono and poly patched-detection) |
| Straits **`QUANT_CV_INPUT`** | **POLY** — `getPolyVoltage(v)` / `getChannels()` | per-voice: a 1-channel cable normals to every voice (unison); a 16-channel cable gives each voice its own pitch → true poly quantise. Voices beyond the source's channel count **generate** (no silent wrap) |

Patched-detection is by **port presence, never value** (0 V is a valid pitch). An unpatched
voice generates. Whichever source is used, the CV is octave-folded into the [−4, +5] window
(class-preserving), never clamped onto a rail.

## Status

Degree work (partition edge fixes, fold, window, fallback ladder, poly CV2 role-clash) is
fresh on `feat/quantiser-wiring` (#359), tests green, **awaiting Rodney's Rack feel-test**.
Octave is the threshold trick on the shared draw (unchanged mechanism, new window). Gate is
the established main+subgate subsystem (unchanged). Nothing new is planned here — this doc
records the settled shape.
