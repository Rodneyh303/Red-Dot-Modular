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

## The algorithms, step by step

### Input conditioning (both axes, before anything else)
The quantiser CV is **octave-folded** into the `[−4, +5]` window — `foldPitchIntoRange` shifts
by whole octaves until the value lies in range (`7.3 V → 4.3 V`, `−0.75 V → 0.25 V`), never a
hard clamp (a clamp parks every out-of-range input exactly on a rail, and both rails are a
root/C center, so a 0–10 V source quantised everything above 5 V to C). In-window CV passes
through bit-exact. Non-finite input falls back to the low rail.

### Degree snap — the weighted pairwise partition (`weightedQuantize`)
Given the active degree set as `(position, weight)` pairs (positions in volts, see microtonal
below) and the window `[vLo, vHi]`:
1. **Enumerate instances** of every active degree across `[vLo−1, vHi+1]` — a one-octave margin
   each side so an edge input gets real weighted boundaries from its wrap-neighbours. Degrees
   with `weight ≤ 0` are skipped (muted = transparent, never a target). Instances are inserted
   **sorted by voltage** (so "adjacent" always means pitch-adjacent — degree index order is
   irrelevant; a non-monotone micro tuning sorts correctly).
2. **Partition the axis**: the boundary between adjacent instances `a, b` sits at
   `c_a + (c_b − c_a)·w_a/(w_a + w_b)` — the gap split in proportion to the two weights
   (`wsum ≤ 0 → midpoint`). Each instance owns the slice between its two boundaries. No
   nearest-fallback, no fixed radius — the axis tiles completely.
3. **Locate** `vIn` in its slice → winning instance → its degree + octave.
4. **Fold the winner** into `[vLo, vHi]` by whole octaves, **recording the fold** in
   `wrapDelta` (0 mid-range, +1 a below-range winner folded up, −1 above folded down).

**Equal weights ⇒ every boundary is the midpoint ⇒ exact nearest-degree snapping**, byte-identical
to the legacy quantiser — the goldens' regime, and the reason the fallback ladder is the same
function. Full derivation: `QUANTISER_WEIGHTED_PARTITION.md`.

### No-preference fallback
All active weights zero (all faders down) ⇒ the engine substitutes **uniform weight 1 over the
governing scale set** at the single point weights enter each path, so the quantiser snaps to the
nearest note of the selected scale (uniform ⇒ midpoints) and generation picks uniformly over the
scale with warp still distorting the draw. Full rules + the membership channel:
`QUANTISER_FALLBACK_LADDER.md`.

### Octave axis + the mixed rows
External octave = the register the folded CV sits in (`floor`-ish, carried in `volts`/`octave`).
The source select is the second threshold on the shared draw (above). In a mixed row the
`wrapDelta` memo is applied as the *inverse* fold so re-octaved material lands in the register the
CV actually named — `voicePitch` in `QUANTISER_FALLBACK_LADDER.md`.

## Microtonal operation and the tuning-module family

Everything above is tuning-agnostic because the quantiser reads **positions** from the shared
`dotModular::TuningTable`, never from a hardcoded `s/12`:

- **Position of degree `s`** = `tuning.degreeVolts(s)` = `cents[s] / 1200` (within-octave), plus
  the integer octave the caller adds. At the 12-TET default (`cents[i] = i·100`) this is exactly
  `i/12` — the `isDefault12TET` flag takes the literal `s/12` so 12-TET is **bit-identical** to
  the pre-microtonal engine; any detune flips the flag and activates the cents path.
- **Degree count** `N` (12 built-in, up to `MAXN = 24` for a Micro-24) bounds every walk.
- **Membership** (which degrees are in-scale) and **loudness** (the weights) are separate channels
  (`enabled[]` vs `weight[]`): weight 0 = in-scale-but-silent (a legitimate snap target), `enabled
  = false` = out-of-scale (zeroed at read regardless of weight). The partition positions come from
  `cents[]`; the weights from `weight[]`/the faders; the membership from whichever channel owns the
  mask this block.
- **LED naming** under a custom tuning uses `nearestDegree(frac)` (nearest `cents/1200`) — the
  12-TET `round(frac·12)` is wrong off-grid.
- **Octave-period assumption**: `cents` are within-octave `[0,1200)` and the window/enumeration are
  octave-aligned, so every tuning's octave-`n` degrees fit `[n, n+1)` and nothing pokes past the
  window — true for all octave-period tunings. Non-octave periods (Bohlen-Pierce tritave) would
  need a period parameter; flagged, not built.

Who owns the table each block (single-writer discipline), and what the quantiser therefore snaps to:

| Module | What it writes | `maskAuthored` | Effect on the quantiser |
|---|---|---|---|
| **(none)** — Monsoon alone | built-in 12-TET; Monsoon's own `ScaleManager` owns the mask (`activeScaleMask`) | false | Positions `s/12`; membership = the context-menu scale; weights = the 12 note faders. The host path. |
| **Sikit** (tuning expander, Phase 1) | `cents[]` **only** (12 cents knobs; root locked at 0); loads 12-note `.scl` | false | **Retunes positions** via `degreeVolts` — shifts which note is "nearest" and the weighted boundaries — while membership + weights stay Monsoon's. A Sikit at default knobs is byte-identical 12-TET. |
| **Colonnades** (Micro-12, Phase 2) | `cents[]` + `enabled[]` (mask) + `weight[]` (loudness) | **true** | Full authority: positions from its cents, **membership from `enabled[]`**, weights from its faders. Default tuning **12-TET**. |
| **Colonnades Duo** (Micro-24, Phase 3) | same, `N = 24` | **true** | As Colonnades at 24 degrees. Default tuning **24-TET**. |
| **Shophouse** (scale expander) | pushes an **override scale mask** into Monsoon's `ScaleManager` (`setOverrideMask`, boundary-quantised; cleared on detach) | false | Host path: overrides the context-menu scale → changes **membership** only. Positions stay 12-TET (or Sikit's). |
| **Shophouse Micro** (scene expander) | drives a bound Colonnades/Duo's **scene** (cents knobs + `enabledState`) and carries the **Guide/Enforce** toggle | — | Reshapes the Micro's authored tuning+mask live; Guide = out-of-scale degrees still sound (visual guide), Enforce = hard mask (silent). The quantiser sees the resulting `cents`/`enabled`. |

**File formats:**
- **`.scl` (Scala)** — the standard tuning file: cents from root, root implicit 0, ordered. Lossy
  (positions only, no mask/weight). Sikit reads 12-note `.scl`; a Micro reads `.scl` into `cents[]`.
- **`.dmtune` (dot.modular-native)** — JSON preset carrying the **tuning (`cents`) + the scale mask
  (`enabled`)**, never the live weights (a scale masks, it doesn't set loudness). Round-trips
  losslessly into a Micro. `scaleOnly` flag = a 12-TET-cents file labelled scale-only (Monsoon loads
  it into `authoredMask`); `transposable` = a root-relative (tonic) mask that rotates with the root.
  Microtonal (cents-carrying) `.dmtune` is never transposable (arbitrary tunings have no tonic).

So the fallback ladder's "nearest note of the selected scale" resolves, per rig, to: the
context-menu scale (host), the Shophouse override (host), or the Micro's `enabled[]` set — which
itself may have come from an `.scl`, a `.dmtune`, or a Shophouse Micro scene — all through the one
`weightedQuantize` with uniform weights.

## Status

Degree work (partition edge fixes, fold, window, fallback ladder, poly CV2 role-clash) is
fresh on `feat/quantiser-wiring` (#359), tests green, **awaiting Rodney's Rack feel-test**.
Octave is the threshold trick on the shared draw (unchanged mechanism, new window). Gate is
the established main+subgate subsystem (unchanged). Nothing new is planned here — this doc
records the settled shape.
