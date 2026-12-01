# Concept-level ODR Audit — Red-Dot-Modular (lane-expander-refactor)

**Lens:** not line-level DRY (the prior audit's line-level sections A–E of
`CODEBASE_REFACTOR_REVIEW.md` — A1 strand-mapping ×6, A2 ID helpers, A3 dead
`SpreadInterpolation.hpp`, C1/C2, E1–E3 — cover that; its F1–F9 are a separate RT-safety
category list) and not panel-local — *concepts* duplicated across
distant modules that deserve ONE formalized abstraction, the way
`SandsModifierResolver<Policy>` + the `SandsModifierPolicy` C++20 concept unified
Spread/Warp/LOR/Dir resolution.
**Method:** grep-driven, every finding read in context at `origin/lane-expander-refactor`. Confidence stated per item.
**Re-verified at `fix/bug6-stable-edge` (3172d5c1, 2026-11-18):** every cite below re-checked against the branch and refreshed where its commits moved them. Two branch events touch the findings and are marked inline: **BUG 6** (`b3ba2ea8` — the lane-CV commit edge re-defined to the landed phase) sharpened CA1's drift-history and changed CA5's edge cite; the **display-unify merge** (Stage A/B + BUGs 3–6 now ancestors of this branch) realized the dissolve CA3 predicted. One mis-citation found and fixed: the cross-reference section cited F-numbers that do not exist in the named docs (see that section).
**Reference precedent:** `src/dsp/SandsModifierResolver.hpp` — one skeleton (delegation + own-CV + East-add + Macro send-tap + end-clamp), four policies. The target shape for the findings below.

---

## CA1 — HIGH · The "latched-at-boundary control" lifecycle is copy-pasted per control

The commit TRIGGER is already unified: `MonsoonLockManager::queueFires() = (boundaryNow && !locked) || unlockNow` (`MonsoonLockManager.hpp:184`). But everything hanging off it — the {pending store, committed store, commit-copy, per-scope live-gate} — is re-rolled per control:

| Control | Pending store | Commit-copy site | Live-gate |
|---|---|---|---|
| Voice/Macro LOR | `voiceLorCvPend_` | `refreshVoiceLorLatches` (`SequencerEngine.cpp:694` @bug6) | `lorLive_` / `lorCommitGate_` |
| Lane LOR | `laneLorCvPend_` | `refreshLaneLatchesForVoice` (`:706` @bug6) | `lorLaneCommitGate_` |
| Lane direction | `laneDirPending_` / `laneDirVPending_` | `:455` + `:463` (StepEdge, mono+per-voice), `:520` + `:526` (Phrase) | `dirLive_(l)` |
| Lane sign | `laneSignPending_` / `laneSignVPending_` | alongside dir | (dir's gate) |
| Dice / CA / cantonment | own pending | own site — **"the fire rides lockManager.queueFires() exactly like CA's (\"copy CA exactly\")"** (`MonsoonExpanderManager.cpp:129`) | own |

(The `@bug6` tags: `b3ba2ea8` moved the LOR commit machinery — the cites shifted `:690→:694`, `:702→:706`, and the dir sites `:451→:455`, `:516→:520`, each now with a per-voice twin alongside.)

The comment `"copy CA exactly"` is the smoking gun: this lifecycle is **documented copy-paste**, not a shared abstraction.

**Why it matters — and this is not hypothetical.** The double-commit bug was precisely a *drift inside one copy* of this lifecycle: the LOR commit edge was checked against a `voiceFramePhase_` that got advanced between the two check sites, so the latch fired twice. A `LatchedAtBoundary<Policy>` skeleton — pending/committed storage + "commit on `queueFires()`" + a scope live-gate, with the per-control storage shape and the "what counts as my edge" as the policy — would have made that a single, pinned definition rather than something each control re-derives and can get subtly wrong. This is the same win the modifier resolver already bought for the resolution layer. And it happened AGAIN (the branch's BUG 6, `b3ba2ea8`): the edge itself was wrong — the head tested the *entry* phase (`voiceFramePhase_` before the frame advance), so every lane-CV commit fired one step after the wrap; the fix re-defined the edge for all three lane families at once as the **landed phase** `wrapMod(t0EffNow, walkPeriod(dir, L)) == 0` (`SequencerEngine.cpp:1060`/`:1080`/`:1100`). Two drift events in the same lifecycle, in two different places (the cadence, then the edge) — each fixed by hand across all the copies. That is exactly the "single pinned definition" the skeleton buys.

**Shape of the fix:** a `LatchedAtBoundary<Policy>` (Policy supplies: the value type, the edge predicate, the scope bit, the commit action) that LOR / dir / sign / dice / CA / cantonment all instantiate. Biggest payoff of the lot — it turns "the commit cadence" into one edit and one pin, exactly where the drift bugs live.
**Confidence:** HIGH that the duplication is real and documented; the abstraction is a design call (storage shapes differ: per-lane, per-voice-lane, scalar — templating handles it, as the resolver already proves).

## CA2 — MED · The per-axis pattern-engine lifecycle (rhythm / melody / qmix) is hand-unrolled ×3

> **2026-12-01: this class has now produced a live defect - see CA10.** The spread publishers
> hand-unroll the same lane axis across six sites in five shapes, and two of them covered 4 and
> 5 of 7 lanes, so VARIATION and LEGATO spread never reached the poly voices in MACRO_SOLE. The
> cost of an unrolled axis is not only duplication; it is that nobody can answer "which lanes
> does this cover?" without counting assignment statements, and counting them is how the gap
> survived. Worth raising CA2's priority accordingly.

`PatternEngine` writes the same lifecycle out three times, once per axis (all cites are `PatternEngine.hpp`, re-verified still exact — the header declares the trio/counter/zero state; the `.cpp` definitions sit at `:481`/`:602`/`:689` and `:771`/`:826`/`:871`):
- `recomputeEffectiveRhythm` / `…Melody` / `…Qmix` (`:620-622`) and the `…ForVoice` trio (`:703-705`).
- `rhythmDrawCtr` / `melodyDrawCtr` / `qmixDrawCtr` (`:901`); `zeroRhythmIndex` / `zeroMelodyIndex` / … (`:920-921`); the three draw caches.

The *content* differs per axis (rhythm = gates, melody = pitch, qmix = mix) but the *lifecycle* (draw → cache → recompute → counter → zero) is identical. Proof it templates cleanly: `pruneDrawCache_` is ALREADY a single template over all three (the bounded-cache work). The rest wasn't parameterized.

**Why it matters:** a cadence/cache change has to be applied in three places and the three can drift — the same failure class as CA1, one tier down. (The bounded-cache fix had to touch all three; a one-axis miss would have been a silent per-axis divergence.)

**Shape of the fix:** parameterize the axis — an `Axis` enum indexing arrays, or a small `PatternAxis<Policy>` holding {counter, cache, recompute} with the per-axis draw as the policy. Bigger surgery than CA1; worth it when the next pattern-engine change would otherwise be ×3.
**Confidence:** HIGH the duplication is real; MED on whether it's worth the surgery now vs a test that pins the three lifecycles equivalent.

## CA3 — RESOLVED 2026-12-01 · (was MED) `applyMacroCV` is a verbatim-copied macro-CV composition that bypasses the resolver

> **How it was closed, and why not the way this entry proposed.** The duplication was real:
> `base + cv*att*(hi-lo)` then clamp, written twice — `MonsoonExpanderManager`'s `eastLorVal`
> (East's per-voice jack) and `MonsoonSandsManager`'s `applyMacroCV` (Macro's global jack),
> the latter self-documented as copied verbatim. Both now call
> `redDot::cvSpanOffset(CvTerm, lo, hi)`.
>
> This entry's suggested fix — "route `applyMacroCV`'s callers through the
> `SandsModifierResolver` Macro branch" — is **superseded**, by a decision recorded with
> `LorPolicy` after this entry was written. The resolver deliberately does not own this math:
> the reads are interleaved with module ports (`eastVisual->inputs[...]`, `getPolyVoltage`)
> and a pure policy cannot take port reads, and the INTERMEDIATE clamp is load-bearing —
> poly East-owned resolves `clamp(clamp(base+cv) + blend)`, and summing once differs
> (hi=16, base+cv=21, blend=−3 → 13 vs 16). `LorPolicy::scaleCv` is identity for exactly
> that reason. Routing through the resolver would have undone a considered choice.
>
> So the shared part is the span scaling. The port reads and the clamp stay at each site,
> which is what the design requires.
>
> **The pin:** `test/test_cv_span_offset.cpp`, 3651 checks, **bit** equality against the old
> expression kept verbatim as the oracle. Both call sites are in Rack-dependent managers and
> cannot be compiled here, so this is the only local proof that the substitution is exact;
> CI compiles the sites. Float multiplication is not associative, so one leg asserts the
> grouping specifically — `cvSpanOffset` computes `(cv*att)*(hi-lo)`, which is how
> `cv * att * (hi - lo)` already grouped — and an anti-vacuity check confirms that
> regrouping to `cv*(att*(hi-lo))` really does change bits, or that leg would prove nothing.
>
> **Lesson for the remaining items.** An audit entry's suggested fix can go stale faster than
> its finding. The duplication CA3 named was still there a year later; the remedy it proposed
> had been ruled out in the meantime, with reasons, in the header the entry pointed at. Read
> the current design before applying an old prescription.

### (original entry) CA3 — MED · `applyMacroCV` is a verbatim-copied macro-CV composition that bypasses the resolver

The managers' per-lane resolve rides the skeleton (both under `src/dsp/managers/`) — `splitWriteLane` → `SandsModifierResolver<LorPolicy>` (`MonsoonExpanderManager.cpp:264` — the wiring comment; the lambda now at `:308`), spread → `SpreadPolicy` (`:333`), dir → `DirPolicy` (`:458`). Good. But `MonsoonSandsManager.cpp:996-1001` (comment `:994`) defines `applyMacroCV` — `clamp(base + cv·att·(hi−lo))` — **"copied VERBATIM from processDNA's local helper"** (its own comment). It hand-rolls the macro's CV-applied read instead of riding the skeleton's Macro-send branch.

This is the un-latched path we traced driving the Macro lane-row display (it writes `macroBase`/`macroCVDelta`, `:1062`). So "Macro's CV-applied value" is defined twice: once inside the resolver (the send-tap contract), once as this verbatim copy. The predicted partial dissolve **has happened**: the display-unify branch is now merged into *this* branch (Stage A/B + BUGs 1–6 are ancestors), and the lane-RANGE display reads ride the committed window (`disp*` / `effectiveLaneLor`, `SequencerEngine.hpp:1282`). What remains is the *manager-side* `applyMacroCV` composition (its TU untouched by the branch — last commit `d3703f54`) and the Macro lane-row display trace it still feeds.

**Shape of the fix:** route `applyMacroCV`'s callers through the `SandsModifierResolver` Macro branch (or document it as a deliberately-live diagnostic read, as the prior audit's F2 suggests for the fingerprint site).
**Confidence:** HIGH it's a verbatim copy (self-documented); the display-side half cleared with the display-unify merge, the manager-side copy remains.

## CA4 — RESOLVED 2026-12-01 · (was LOW, "flagged, not asserted") The engine's delegation answer disagreed with the topology's

> **The entry guessed wrong, in the safe direction.** It said "likely two legitimate stages,
> NOT a dup… I am NOT calling it a violation." Checking it found a live divergence of the CA6
> shape: one question, two answers.
>
> | | answer |
> |---|---|
> | `SandsTopology::owner(v, Element::voiceLane())` | `!macroPresent \|\| store[v] != 0` — has the no-Macro escape |
> | `SequencerEngine::effectiveVoiceLor` → `eastOwnsElement` | `return voiceLorLocalEast_[v]` — a raw store read |
>
> The engine is never told whether a Macro is attached, and the flag it reads was pushed
> straight from the editor store (`Monsoon.cpp:2005`). `editor.voiceLorLocalEast` defaults to
> 0 = follow Macro. So:
>
> - **East alone, nothing touched:** the topology says EAST owns, so the UI lets the voice
>   range strip be edited — and `effectiveVoiceLor` read `macroVoiceLor_`, a row no attached
>   module authors. **The edit was silently ignored.**
> - **Macro alone, flag left set by a saved patch:** the mirror. The engine read East's row
>   after East was removed.
>
> The mask had it identically (`maskLocalEast_` / `maskEastOwns`).
>
> **The fix:** the engine is pushed the RESOLVED ownership, not the raw flag — the same
> "delegation is resolved at write time" model Rodney confirmed for spread. The law is now a
> named function, `SandsTopology::Inputs::singletonEastOwns(storeFlag, eastPresent,
> macroPresent)`, used by both `fillSingletonOwners*` and Monsoon's two push sites. The
> editor store stays the authoring surface: the menu checkmarks read `getVoiceLorLocalEast`
> and persistence saves `editor.voiceLorLocalEast`, both untouched — only the engine's view
> is resolved. `eastOwnsElement` stays a bare flag read, which is correct once the flag means
> "the resolved owner".
>
> **The pin:** `test/test_voice_lane_owner_agreement.cpp`, 65 checks over both singletons ×
> six presence/flag combinations. Mutation-verified: feeding the engine the raw flag, as
> master did, produces **20 disagreements**.
>
> **What CA4 asked about and I did NOT change.** Whether the engine's `effective*Lor` should
> share the resolver's clamp and base+CV-delta composition. That part of the entry still
> stands as written — those are two legitimate pipeline stages (the resolver composes the
> committed base manager-side; the engine adds the live CV delta on read), and CA3 showed what
> happens when you apply an old prescription without re-reading the design. The delegation
> DECISION was the duplicated part, and that is what this closes.
>
> **Needs a Rack feel-test:** East attached, no Macro, nothing else touched — edit a voice's
> range strip and confirm the engine follows it now. Before this it did not.

### (original entry) CA4 — LOW · The engine's `effective*Lor` read hand-rolls delegation + clamp the resolver formalizes (likely two legit stages — flagged, not asserted)

`SequencerEngine::effectiveVoiceLor` and family (inline in `SequencerEngine.hpp` — `:983+` at the audit baseline, `:1023`/`:1038` @bug6, with the lane member `effectiveLaneLor` at `:1282`) hand-roll {local-vs-macro branch, base + committed-CV delta, `lorRowClamp_`} and do **not** include/use `SandsModifierResolver<LorPolicy>` (grep re-run @bug6: still exactly ONE incidental reference in the whole engine TU — `SequencerEngine.hpp:1899`, the spread-term comment). The resolver also expresses a delegation branch (`delegated`) and a clamp (`constrain`).

**But** these are plausibly two legitimate pipeline stages, NOT a dup: the resolver composes the *committed base* (manager side, pre-store); the engine adds the *live/committed CV delta* on *read* (the C1b cadence). The overlap is only the delegation decision (local-vs-macro) and the clamp, applied at both layers. So this is a "share the primitives?" question, not a "collapse two copies" one. I am NOT calling it a violation — logging it so the question gets asked when CA1 is tackled (the `composeLor_` helper the decomposition note proposes, `:43`, is the natural shared primitive).
**Confidence:** LOW it's a true ODR; recorded for design judgement.

## CA5 — RESOLVED 2026-11-30 · (was HIGH) The phase-holder maintenance skeleton hand-rolled ×4 / ×8

> **STATUS 2026-11-30 — the duplication is gone. Read this before the body.**
>
> All EIGHT holder sites now route through one law, `PositionResolver::PhaseHolder`:
> `advance(storedKey, phase, key, t0, k, period)` for `tickHolders` and
> `reseed(storedKey, key, t0, period)` for the `anchorTransport` re-anchor. The four verbatim
> copies the body below describes no longer exist.
>
> The LAST site reached it on 2026-11-30: the voice frame in `anchorTransport` took its phase
> from `voiceFrameTickAt`'s out-param and wrote `frameKey_` separately underneath. Its comment
> claimed that was `≡ tEffV − 1 (mod the row walk's period)` — `reseed`'s law — and measurement
> agreed: `fp == wrapMod(tEffV − 1, walkPeriod(dir, L))` over 4800 configurations (lenG × L ×
> all four directions × offset). Routed, byte-identical: suite 191/191 and every golden
> unchanged. The equivalence is pinned in `test_position_holders`, and perturbing `reseed`'s
> law by +1 fails three of its gates, so the pins bite.
>
> **The key completion stays closed: NO REPRO** (gate run 2026-11-22, `fix/ca5-walkkey`, now on
> master). `walkKeyOf(dir, len)` still omits the parent cycle, but the holders stay congruent to
> `transport + advanceOffset_` at every step through a 16→4→16 global dip (416 checks, 0 bad),
> because a parent change moves `t0Eff` only through `advanceOffset_` and `k` carries that
> delta. Completing the key would re-seed to the value the congruence already holds. Per the
> prompt's own instruction — do not invent a behaviour change without a failing test — it is
> left alone. What WAS reproduced is the wander accumulator `advanceOffset_` itself, which is a
> separate item.
>
> **The span/`RingView` sub-step landed too**: `src/dsp/engines/RingView.hpp` with
> `test_ring_view`. Its survey found nothing left to route — the row storage is already
> `std::array`-backed, so the pointer+length pairs the prompt expected do not exist, and the
> scattered `& (kMaskRing - 1)` masks are 16-folds on the 32-wide storage (domain reductions,
> not ring wraps), deliberately unrouted because masking 31 where they mask 15 would change
> behaviour.
>
> **What remains is OPTIONAL and is not a duplication**: the holder STATE still lives on the
> engine (`lanePhase_`, `lanePhaseV_`, `voiceFramePhase_`, `macroFramePhase_` and the four key
> arrays) rather than inside `PositionResolver`, so the producers share one law but not one
> home. CA5's original goal said "views of one state". Moving the state is a larger change with
> none of the drift risk the shared law removed — the law is what the four copies could disagree
> about, and they no longer can.

### (original entry, kept for the reasoning)


The "maintain a bounded walk PHASE congruent to a driver coordinate, re-seed when the walk KEY changes" lifecycle is written out four times in `SequencerEngine.cpp::tickHolders` (`:963` @bug6), identical in shape — **and the same four key-writes are re-rolled AGAIN in `anchorTransport` (`:880`, the scrub/re-anchor path: `:907`/`:927`/`:942`/`:952`)**, so the skeleton is really two functions × four holders (re-verified @bug6):

| Phase holder | Stored key | Re-seed site |
|---|---|---|
| Macro frame | `macroFrameKey_` | `:1016` |
| Voice frame | `frameKey_[v]` | `:1078` |
| Per-voice lane | `laneKeyV_[v][s]` | `:1098` |
| Mono lane | `laneKey_[s]` | `:1116` |

Each copy is:
```
const int key = walkKeyOf(dir, len);
phase = (storedKey != key) ? wrapMod(t0(+advanceOffset), walkPeriod(dir,len))
                           : wrapMod(phase + kV, walkPeriod(dir,len));
storedKey = key;
```
The re-seed KEY is the one shared function `walkKeyOf(dir, len) = dir*64 + len`
(`SequencerEngine.hpp`) — the walk's OWN direction and length. **It does not include the
parent/global cycle.** So when a parent cycle changes under a holder without changing the
holder's own dir/len, the phase never re-seeds and silently keeps a stale alignment.

**Why it matters — not hypothetical (CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC.md).**
Setting the global transport below the voice length accumulates a per-voice
`advanceOffset_` divergence (`:632`, `foldPerVoiceAdvance_`); restoring the global length
does not clear it, and because `walkKeyOf` omits the global, the voice-frame phase never
re-seeds to correct it. Result: the probability-lane LOR commit (fired at the **landed phase** since BUG 6 `b3ba2ea8` — `wrapMod(t0EffNow, walkPeriod(dir,L)) == 0`, which fixed the wrap-STEP reference; before that fix the commit rode the entry phase and landed one step late) still lands at the wrong transport step once `advanceOffset_` has drifted: `voicePeriod − advanceOffset_` (the "step 6/7" bug — diagnosed on this branch, `d85f0655`, with the repro diags `diag_octave_step6.cpp` / `diag_advoffset_phase_shift.cpp`; NOT yet fixed). The voice frame and the per-voice lanes share the exact `advanceOffset_` dependency,
so the same drift is latent in the per-voice lanes; the macro and mono holders share the
key's blind spot and would drift if their parent changed under them (same shape, not yet
reproduced).

**Relationship to CA1 — adjacent, not the same.** CA1 is the commit *lifecycle* (the
consumer); its edge policy for the LOR lane is now the landed-phase test
(`wrapMod(t0EffNow, walkPeriod(dir,L)) == 0`, the BUG-6 correction). CA5 is the *producer*
of that phase. The double-commit (CA1's exemplar) was the seam between them (a phase advanced
between two commit sites); the `advanceOffset_` desync is one layer deeper — the phase is
mis-aligned before the commit reads it. Building `LatchedAtBoundary` (CA1) does NOT fix CA5.

**Shape of the fix:** a single `PhaseHolder` — the `POSITION_HOLDER_MODEL.md` machinery made
one templated skeleton, which is already the decomposition note's item 4 ("finish the
`PositionResolver` migration — migrate `laneTickFor` / `getStrandIdx` / the
`voiceFramePhase_`/holders behind `pos_`"). ONE key definition means the parent cycle is added
to the key once and all four holders re-seed correctly together, pinned by one test. The
point-fix (re-anchor `advanceOffset_` on a global-length change, or fold a global-generation
counter into `frameKey_`) stops the step-6/7 bug now; the `PhaseHolder` migration stops the
class. NB: re-seeding `voiceFramePhase_` alone does not fix it — `t0EffNow` already carries
`advanceOffset_`, so the accumulated offset itself must be corrected.
**Confidence:** HIGH the duplication is real (four verbatim copies in `tickHolders` plus `anchorTransport`'s second roll — eight key-write sites, one shared key); HIGH the
key's blind spot is the mechanism behind the reproduced desync.

---

## CA6 — RESOLVED 2026-12-01 · (was HIGH) "One voice's probability" has TWO implementations, and which one runs depends on the VOICE (found 2026-11-30, CONFIRMED in Rack)

> **How it was closed.** One line: the master out entry takes `ProbLens::Owner` instead of
> `ProbLens::MacroOwn`, so the lens follows OWNERSHIP rather than the call site. The Owner
> lens's V1 amount is `spreadERef(0, lane)`, which `MonsoonSandsManager::sprForLane` publishes
> as `SpreadResolver::effective` with `delegated = monoOwnedByMacro(lane)` — on a Macro-owned
> lane it already IS Macro's amount, and warp delegates the same way through
> `warpDisplayMix`'s `warpDelegated_`. So no leak is reinstated, and `test_ui_to_resolver`
> T7(e) proves it: flip the lane to Macro-owned and ch0 goes back to Macro's global cell
> unchanged.
>
> **The pin:** `test/test_prob_out_accessor_parity.cpp` — accessor parity, not value identity.
> Mutation-verified: with the old lens it fails 3, `test_ui_to_resolver` fails 4,
> `test_macro_own_output` fails 1.
>
> **The reconciliation, and what it cost.** Five assertions across two suites had pinned the
> OLD behaviour as the contract (T6a, T6b, T6c, T7(d), C1). All five confused "the master
> prob-out entry" with "Macro's prob-out". Macro's out is `laneProbabilityAtStep` (C4);
> `masterLaneProbability`'s only production caller is East's ch0. Each was retargeted to the
> entry that actually owes the property. Two lessons worth keeping: ONE PRODUCER means one
> ACCESSOR, not one LENS — two modules showing different V1 values when they own different
> things is delegation working; and an anti-vacuity guard asserted per cell pins the fixture
> (T6a's did, on lane 4) when the real claim is that the values do not ALL collapse.
>
> **Half of the reported symptom was not a defect.** ch0 shows no movement under spread in
> anchor-V1 mode, and that is correct: spread interpolates each poly voice toward V1, so V1 is
> the fixed point, and `SpreadInterp::applyMono` — the AUDIO law — collapses to the same
> endpoints. The out agrees with the audio. The lens is only observable on spread under
> follow-CA, where the endpoints separate; that is the leg the pin uses. Warp was a real
> defect in both modes.
>
> **The root cause is NOT closed — see CA7.** The lens was picked per-voice because V1's
> spread lives in a different store from V2..V16's. CA6 is a symptom of that split.



**The symptom Rodney saw.** East's probability OUT: channel 0 reflects neither spread nor warp;
channels 1+ reflect both. Confirmed on hardware, not inferred.

**The mechanism.** `VoiceResolver::laneProbability` picks a different implementation per voice:

```cpp
if (isMono(v)) return eng.masterLaneProbability(lane);     // -> effectiveProbability(..., MacroOwn)
if (isPoly(v)) return eng.polyLaneProbability(LaneId{lane}, slot(v));   // -> pe.warpRow(...)[idx]
```

| | ch0 (V1) | ch1+ (V2..V16) |
|---|---|---|
| spread amount | `macroOwnSpread[l]` | `cachedPolySpread[v][l]` |
| warp | `warpDisplayMixMacroOwn` (Macro's global cell) | the real warp mirror / `warpRow` |

`macroOwnSpread` is written ONLY by `MonsoonSandsManager::publishGlobalProduce_`, whose guard is
`hasMacro && macroVis`. So with East alone it is never written: ch0's spread term is
definitionally 0 and its warp composes against an unpublished Macro cell. The channel is dead
by construction, not by accident.

**It was created by a correct bug fix.** `masterLaneProbability`'s own comment records it: the
OLD path read the shared mono row, "which the owner's spread pass WRITES, so East's spread
modulated this out (the leak Rodney scoped)". Switching V1 to the Macro lens fixed a real leak
for the Macro-attached case and silently killed the channel for the East-only case. So a REVERT
is wrong — it reinstates the leak. The fix is the no-Macro escape `laneOwnedByMacroTopo` already
uses for the V1 spread knob: Owner lens when Macro is absent, MacroOwn when present.

**Why the existing detector missed it, which is the part worth internalising.**
`test_lane_voice_uniformity` hunts exactly this class, loops all 16 voiceSlots x 7 lanes, and
names "V1 asymmetry" among the cells it exercises explicitly. Its manifest is EMPTY and strict
passes. It missed this because of WHAT it asserts: write a distinct value into one cell, check
the consumer reads it and no other cell moved — per-CELL VALUE identity. Every cell here is
correct. What differs is which ACCESSOR the consumer calls.

And `VoiceResolver`'s header says it "exists so callers can address all 16 voices through ONE
interface instead of the scattered mono-vs-poly bridging". It unified the INTERFACE and kept TWO
IMPLEMENTATIONS behind it. The seam was not eradicated; it moved inside the abstraction, where
no test looks. Nothing anywhere asserts that the 16 channels of one output port are produced by
one law.

**Shape of the fix — two parts, and the second matters more.**

1. The point fix: ch0 takes the Owner lens when Macro is absent.
2. An ACCESSOR-PARITY pin, which is the class fix: for one configuration, assert that
   `laneProbability(1, l)` and `laneProbability(2, l)` respond to the same INPUTS — perturb
   spread, perturb warp, and both move or neither does. That is a different assertion from the
   uniformity harness's per-cell one, and it would have failed on the day the lens changed.

**Is this a concept (Rodney asked)?** Partly, and it is worth being precise about which half.

YES for the lens. `ProbLens` is already a de-facto policy expressed as an enum and switched in
TWO places inside `effectiveProbability` — once for the spread amount (`:2258`), once for the
warp composition (`:2283`). A `ProbabilityLens` policy supplying {spread amount, warp mix} with
ONE resolution body is exactly `SandsModifierResolver`'s shape, and it would make a third lens
impossible to add half-wired — which is the failure mode here: two term choices that must move
together, kept in step by nothing.

NO for the root cause. A concept on the lens would not have prevented
`if (isMono(v)) lensA else lensB` at the call site. The per-voice CHOICE of lens is the defect;
the parity pin is what catches that. So: policy-ify the lens because the term-wiring deserves
it, but do not expect it to close CA6 on its own.

**Confidence:** CERTAIN on the mechanism (guard condition + confirmed in Rack). HIGH that the
accessor-parity gap is the reason this class keeps recurring.

---

## CA7 — PARTLY RESOLVED 2026-12-01 · (was HIGH) "Mono is voice 0" is not true in the stores, so every layer above re-derives it (found 2026-12-01, Rodney)

> **Done — the function layer.** All four provable redundancies are deleted:
> `SpreadInterp::monoSlewed` / `monoSlewedPub` / `monoPreRemap`, `applyMono` (27 call sites
> moved to `applyPoly(…, 0, …)`), the three `(v == 0)` ternaries in `effectiveProbability`,
> and `laneProbabilityAtStep`'s `isMono` branch. Two orphans went with them: `target()` had no
> callers at all, and `v1caSrc` was used only by `applyMono`'s assert. Net −101 lines across
> `SpreadInterp.hpp`, `VoiceResolver.hpp` and `SequencerEngine.hpp`. Suites 194/194.
>
> The deletion was measured first, not reasoned: `test_mono_is_voice_zero` asserted the
> identity over 4488 checks and passed on master BEFORE anything was removed. What survives in
> that file is the lane map at row 0 plus the anchor law.
>
> **Two notes against earlier claims of mine.** The lint I proposed — fail on a new
> `for (int v = 1;` voice loop — does not survive contact with the code: at
> `SequencerEngine.cpp:1554` `v` is a SLOT and the loop does skip V1, but
> `MonsoonExpanderManager.cpp:803` and its neighbours range over the expander's own V2..V16,
> which may be correct by design. A grep cannot tell those apart, so no such gate was added.
> And `applyAnchorV1Only` turned out to have live callers (`SpreadManager.hpp:308` plus four
> suites), so it stays; it now reads `polySlewedPub(pe, lane, 0, step)`.
>
> **Correction to this entry, 2026-12-01.** It first listed the direction split as
> `macroDirLatch_` vs `laneDirV_[v]`. **`laneDirV_` does not exist** — it was retired, and every
> remaining mention is a comment saying "was `laneDirV_`". I took the name from the stale
> comment at `SequencerEngine.hpp:1562` and repeated it in this document, which is the exact
> failure this document exists to catalogue. The ninth such comment this session. The real
> member is `voiceDirLatch_` (a `LatchedBank2D`).
>
> And the direction STORE is already unified: `kMonoLaneDirRow == 0`, so
> `getLaneDir(kMonoLaneDirRow, l)` and `getLaneDir(0, l)` are the same cell, and both arms
> resolve through the same `redDot::resolveDirItem`. What is left is two latch objects holding
> one answer, and two different delegated-flag sources (`src.macroGlobal` from
> `monoDirAuthority` vs `topo.owner(v, l) == MACRO`). Whether those two agree is worth a pin.
>
> **2026-12-01: the lane tick is resolved.** `laneTick_`, `laneSign_` and
> `lanePingPongHold_` are now references to row 0 of `laneTickV_` / `laneSignV_` /
> `lanePingPongHoldV_` — one storage, V1 at index 0, every existing call site unchanged.
> `polyLaneTick(mono(), lane)` now returns V1's real tick instead of a zero nobody wrote.
> Pinned by `test_v1_is_tick_row_zero` (140 checks; red before the change with "reads 0").
> No Rack feel-test needed: no value changes, the storage moves.
>
> What that deliberately does NOT merge is the ADVANCE POLICY. Row 0 is advanced by the mono
> arm (Mono window seed + `effectiveMonoLaneLor` + the mono dir); rows 1..15 by the poly arm
> (Poly window seed + `effectiveLaneLor` + the voice's own dir). V1's frame IS the mono
> frame, and a voice's direction is absolute rather than inherited, so that difference is
> real. `masterLaneStep` and `polyLaneStep` therefore still read different LOR, and
> collapsing them needs the two direction latches unified first (`macroDirLatch_` vs
> `voiceDirLatch_` row 0) — manager-side, and gated on proving `src.macroGlobal` equals
> `topo.owner(0, l) == MACRO`.
>
> **Still open — one store.** The spread amount (`spread[0][lane]` vs
> `cachedPolySpread[v][lane]`). Its writers are manager-side, so it needs a Rack feel-test.

---

## CA9 — RESOLVED 2026-12-01 · The OUT jack and the bars beside it reported different quantities (found with CA6, scoped by Rodney)

CA6 was one channel on the wrong lens. The larger case underneath it: **East's bars and East's
OUT were reading different functions entirely.**

| | East's bars | East's OUT (before) |
|---|---|---|
| ch0 (V1) | `effectiveProbability(Owner)` | `masterLaneProbability` → `effectiveProbability(MacroOwn)` — CA6, fixed in #406 |
| ch1..ch15 | `effectiveProbability(Owner)` | `polyLaneProbability` → `pe.warpRow` — the CONSUMPTION mirror |

Measured before the fix: the production out disagreed with the bars on **105 of 112 cells** —
exactly 15 voices × 7 lanes, V1's seven agreeing because #406 had already moved ch0.

`polyLaneProbability`'s own comment said "the CV out reports what the voice will CONSUME".
That is the wrong authority. **Rodney's ruling:** the Sands bars and the prob OUT are about the
probability GENERATED AND READ — the drawn value after spread, warp, LOR, slew, scrub and
Change Alley, plus their modulation. The threshold the engine later compares it against
(`draw >= restProb`) is consumption and is a different signal. Macro reports what Macro
computes, East what East computes, each reflecting lane delegation.

That last clause is why "one shared value" cannot be the fix: Macro's view and East's view of
the same cell are legitimately different numbers. An earlier proposal of mine — publish the
warp mirror and have every consumer read it — is wrong for exactly that reason and was
withdrawn.

**The fix: `src/dsp/SandsProbView.hpp`.** One view per module, mint-only (private ctor;
`forMacro` / `forEast`), so no call site can name a lens and no consumer can invent a third.
`at(voice, lane, step)` for the bars and Macro's out (which samples at Macro's own global LOR
step); `sampleNow(voiceNumber, lane)` returns `{step, value}` together for East's out, because
the jack needs the step for sample-and-hold and computing it twice is how the two drift. Six
consumers moved onto it: East's out sweep and its three bars sites, Macro's bars and its out
walk. No cache inside the view — Macro's sweep is already step-cached by the module and East's
is control-rate throttled; a third copy of that policy is not wanted.

**The pins.** `test/test_prob_out_equals_bars.cpp` asserts VALUE EQUALITY, not response parity:
for each view, the out value equals the bars value at the step the out sampled. The parity
formulation in `test_prob_out_accessor_parity` caught CA6 but could never have caught this —
`warpRow` and `effectiveProbability` both respond to spread and warp, they just report
different numbers. A `static_assert` pins that `SandsProbView` is not constructible with a
lens argument, and the suite asserts the two views differ somewhere, or the equality legs
would pass under either lens.

`test/lint_prob_view_chokepoint.py` keeps the view the only way in: the module layer
(`src/*.cpp`, `src/*.hpp`) may not call `effectiveProbability`, `laneProbability`,
`laneProbabilityAtStep` or `polyLaneProbability` directly. Comments are exempt. Mutation-tested
by planting a bypass. Wired into `run_all.sh`.

**Now production-dead** (test-only): `laneProbability`, `laneProbabilityAtStep`,
`polyLaneProbability`, and `finalRandomByStrand` — the last had no callers in `src/` even
before this. Four accessors that each composed a probability a slightly different way. They
are kept for now because several suites drive them; deleting them is a follow-up, and the lint
prevents a new production caller meanwhile.

Suites 195/195.

---

## CA8 — RESOLVED 2026-12-01 · `editor.laneDir` was 6 lanes wide and indexed by a 7-lane loop (found 2026-12-01 while mapping CA7)

Not a duplication finding. A bug, found by following CA7's stores down.

The lane axis went 6 → 7 with the sands consolidation (`STRAND_LEGATO = 6`,
`NUM_STRANDS = 7`, "was 6"). The loops that read and write direction were widened to 7, and
`MonsoonExpanderManager.cpp:445` documents deleting its old `l < POLY_LANES` arm as dead code
on exactly that ground. But the store did not move:

```cpp
float laneDir[96] = {0};                                              // Monsoon.hpp:910 — 16 x 6
float getLaneDir(int v, int lane) const { return editor.laneDir[v*6 + lane]; }   // :1616, no bounds check
void  setLaneDir(int v, int lane, float x) { editor.laneDir[v*6 + lane] = x; }   // :1617
```

Its neighbour in the same struct is `bool eastOwns[112]` — **16 × 7**. One array of the pair got
the migration; the other did not.

**Consequences, all on live paths:**

| | effect |
|---|---|
| read, lane 6, v < 15 | `getLaneDir(v, 6)` = `laneDir[(v+1)*6 + 0]` = voice **v+1's MELODY** direction. LEGATO follows another voice's melody lane. |
| read, lane 6, v = 15 | `laneDir[96]` — one past the array. |
| write, lane 6 | `setLaneDir(v, 6, x)` clobbers voice v+1's MELODY direction cell. The East DIR cells are built for `lane < EAST_LANES` and `EAST_LANES == 7`, so the UI reaches it. |
| write, lane 6, v = 15 | out-of-bounds write into adjacent struct storage. The next declared member is `eastOwns`. The exact landing depends on layout and is not asserted here. |

Both direction staging loops run `l < NUM_STRANDS` with no guard
(`MonsoonExpanderManager.cpp:138-143` reset, `:445-468` push), and the push reaches
`v = effPolyVoices` from the `v = 1` loop at `:214`.

**A second, independent problem in the same array — the row convention.** The declaration
comment at `:905` says poly-bank (`v = 0..14 -> V2..V16, v = 15 -> V1/mono`); the accessor
comment at `:1612` says row 0 = V1. They contradict each other, and the writers disagree too:
`StraitsEastSandsVisual.cpp:717` and `:1453` write voiceSlot rows (V1 → 0), while `:1466`
writes `setLaneDir(ch - 1, ...)` from a `ch = 0..15` loop whose `ch == 0` arm is V1 — so a
direction gate-mod aimed at V2 writes row 0, the row the UI shows for V1. The array's own
comment says "Scheduled for reconciliation — MVC_UNIFICATION.md step 1". A lint cannot settle
which convention is intended; that is Rodney's call.

**The gate:** `test/lint_store_axis_width.py` reads `NUM_STRANDS` and `kVoiceSlots` from source
and checks each lane-axis editor store against them. It is now WIRED INTO `run_all.sh`, and its
coverage went from 2 stores to all 16 on the axis.

Two things per store, and the order matters. The declared WIDTH against
`kVoiceSlots * NUM_STRANDS * items` is the check that catches this class without depending on
how any accessor spells its arithmetic. The per-voice STRIDE is checked where an accessor
spells it, and four spellings are in use (`[v*7 + lane]`, `[(v*7 + lane)*4 + item]`,
`[slot*21 + bank*3 + c]`, `[v*28 + laneCol]`), all of which reduce to the same invariant: the
per-voice stride is the lane axis times the items per lane. `laneDir`'s accessors now delegate
to `redDot::laneDir::index`, so an indirection table resolves the constants out of that header
— matching only the first spelling is exactly how the earlier version of this lint silently
stopped checking three stores. It also strips comments before matching, because it had been
reading `float macroOwn[112]` out of a sentence describing a store that no longer exists.
Mutation-tested both ways: `kLanes` back to 6, and `spread` declared `[96]`.

**RESOLVED.** The index math moved to `src/dsp/LaneDirIndex.hpp` (`redDot::laneDir::index`), one
definition, and the store is declared from `kSize`. The row convention question above is settled
the way the read path already assumed: row 0 = V1, rows 1..15 = V2..V16 — so the `:1466`
writer's `ch - 1` was the bug, not the convention, and it is now `ch`. `pv = ch - 1` stays as it
was for `voiceDirLatch_`, which really is poly-bank indexed.

No patch migration was written. Rodney, 2026-12-01: *"Dont need any existing patch
compatibility. Dont change design for that."* That is now a NON-NEGOTIABLE RULE in CLAUDE.md, so
an old 96-entry array loads short and the remaining cells come up Forward. The first version of
this fix did build a `migrateLegacy` re-indexer with its own tests; all of it was deleted on that
instruction, which left the header and the test smaller and the persistence load a plain copy.

**The pin:** `test_lanedir_axis` walks the whole 16 × 7 axis — every `(voice, lane)` inside the
array, no two pairs sharing a cell, the walk covering the array exactly, V16 LEGATO last. 229
checks, 18 of which die against the old stride, verified by mutation. The store lives on a Rack
module and cannot be instantiated headless, which is why the arithmetic is in a header of its
own.

Rodney's question, after CA6: *why is mono still getting special treatment and own code paths?*
Measured answer: it is not algorithmically special anywhere in this chain. Three STORES keep V1
in a parallel array, and every mono-only function exists to serve that split.

**Provable redundancy — the same code twice. Byte-identical by substitution, deletable now:**

| Mono form | Is exactly | Evidence |
|---|---|---|
| `SpreadInterp::monoSlewed` / `monoSlewedPub` / `monoPreRemap` | the poly form at voice 0 | all three return `…*[0][step]`; the poly form returns `…*[voice][step]` |
| `SpreadInterp::applyMono` | `applyPoly(…, voice 0, …)` | substitute voice=0: `ownSlewed`, `monoS`, `own`, and all four `resolveFollowCaSpread` fields collapse term-for-term |
| `effectiveProbability`'s three `(v == 0) ? mono… : poly…` ternaries | the poly side alone | `monoPub` IS `pubSlewedPoly*[0]`, which is what `base` reads at v=0 |
| `VoiceResolver::laneProbabilityAtStep`'s `isMono` branch | the poly branch | `static_assert(mono() == slot(1))` is in that same file, line 189 |

**Real splits — the root, three of them:**

| Quantity | V1 lives in | V2..V16 live in | Note |
|---|---|---|---|
| lane tick | ~~`laneTick_[l]`~~ → `laneTickV_[0][l]` | `laneTickV_[v][l]` | **RESOLVED 2026-12-01** — `laneTick_`/`laneSign_`/`lanePingPongHold_` are now references to row 0, the trick `PatternEngine` already used for the mono draw rows. Row 0 had never been advanced (both the advance loop at `:1554` and the reset at `:199` start at `v=1`) |
| lane direction | `macroDirLatch_.read(strand)` | `voiceDirLatch_.read(v, el)` | row 0 maintained, read by nothing in production (verified: no production call reaches the poly LOR with a slot-0 argument) |
| spread amount | `spread[0][lane]` (engine) | `cachedPolySpread[v][lane]` (pattern engine) | the CA6 split |

**11 loops** across `SequencerEngine.cpp`, `MonsoonExpanderManager.cpp` and
`MonsoonSandsManager.cpp` start at `v = 1`, so V1 is excluded by construction and a parallel
mono path catches it. `masterLaneStep`, `masterLaneProbability` and `polyLaneTick`'s
`laneTick_` fallback exist only to serve those three stores. Collapse the stores and the mono
entries delete themselves — `masterLaneProbability` included, which is what CA6 was about.

**Risk classes differ, so do not do these in one pass.** The four redundancies are mechanical
and provable with a test that fails if the forms ever diverge. The three store collapses touch
the audio path and need a Rack feel-test.

**Standing gate, not a one-time sweep.** A test asserting every mono accessor equals its poly
form at slot 0, plus a lint that fails on a new `for (int v = 1;` loop over voices, catches the
next instance at the commit instead of at the scope. Without that, this class recurs: CA6 was
its fourth appearance after four unification passes.

**Confidence:** CERTAIN on the four redundancies (substitution, plus an existing
`static_assert` for the fourth). CERTAIN on the three splits (grepped writers and loop bounds).

---

---

## CA10 — RESOLVED 2026-12-01 · VARIATION and LEGATO spread never reached the poly voices in MACRO_SOLE

An instance of **CA2** (the hand-unrolled per-axis lifecycle), found by accident while
answering a question about delegation. CA2 was filed MED and left unscheduled; this is what it
costs when it bites.

**Rodney's ruling:** "Wherever we have probability lane processing variation and legato must be
on equal footing." And his diagnosis of why it hid, which is the more useful half: *"The mere
fact you had trouble identifying var leg poly reach indicates code smell."* Asked whether
VAR/LEG spread reached the poly voices, I could not answer by reading, and got it wrong once on
the way. The publishers hand-unroll the lane axis across **six sites in five shapes**:

| site | lanes covered |
|---|---|
| `MonsoonExpanderManager.cpp:509/531/556/583/606` (East) | 5, one `cachedPolySpread[v][LANE] = ...` each |
| `MonsoonExpanderManager.cpp:620-636` (East, VAR/LEG) | 2, a side loop of its own |
| `MonsoonExpanderManager.cpp:1035-1045` (MACRO_SOLE poly push) | **5 - VAR/LEG missing** |
| `MonsoonSandsManager.cpp:635-638` (standalone Macro) | **4 - VAR/LEG/QMIX missing** |

`refreshPolyRandomCell` is lane-generic over all 7 and applies
`cachedPolySpread[voice][lane]`, so in MACRO_SOLE the VARIATION and LEGATO cells were read
default-initialised and applied as amount 0 - silently, with a plausible value. V1 got VAR/LEG
spread in that config (the `spv` loop publishes all 7 to `spreadERef(0, .)`, and the mono pass
applies them explicitly at `:615-618`); V2..V16 did not. Mono special-cased again, in the lane
pair that keeps getting it.

**A correction I owe the record.** I first reported this as "VAR/LEG spread never reaches poly
voices", which was wrong - the East path covers both through `combineSpread`, with delegation
resolved. My grep had dropped the line-wrapped writes. The real scope is MACRO_SOLE and
standalone Macro. Second overclaim from an incomplete read in one session.

**The fix.** Both short publishers now loop the lane axis - a loop cannot cover 4 of 7. The tap
and the base were already lane-generic (`getMacroTap(v, lane, which)` indexes
`macroTap[(v*7 + lane)*2 + which]`, stride 7), so the unroll bought nothing and cost the two
lanes. All six publish sites now go through `PatternEngine::setPolySpread(v, lane, amount)`,
which records lane coverage in a per-voice bitmask, so "which lanes did the publishers cover?"
is one flag rather than a survey of assignment statements. `refreshPolyRandomCell` sets
`polySpreadUnwritten` when it reads a lane no publisher wrote.

That flag is deliberately NOT wired to a Rack WARN: publishers cover voices `1..nPoly`, so
raising the voice count can have a newly active voice read once before its first publish of
that tick, and anything reporting to the user must separate that transient from the real gap.

**The pin:** `test/test_varleg_spread_equal_footing.cpp` - leg 1 reproduces MACRO_SOLE's
five-lane publish and asserts the coverage record catches VAR/LEG; leg 2 asserts full coverage
reports nothing, or leg 1 would pass on a stuck flag; leg 3 asserts spread moves a poly voice's
value on all 7 lanes, so publishing the amount is enough. Suites 195/195.

**Needs a Rack feel-test** - both manager files need Rack and cannot be compiled here (the
plugin-TU smoke test is skipped without an SDK at `RACK_DIR`), so CI is the compile check. With
Macro attached, no East, several poly voices: VAR and LEG spread should now move V2..V16.
Before this they moved only V1.

## Examined and found NOT to be concept-dup
- The tiered LOR stores (`voiceLorStore_` / `macroVoiceLor_` / `lor()` / `polyLOR()`) — the design; the resolver + effective accessors are the chokepoints.
- `laneDir_ ← laneDirPending_` at StepEdge (`:455`) vs Phrase (`:520`) — two intentional quantizations, not copies (matches the prior audit's non-finding).
- The four resolver policies (Spread/Warp/LOR/Dir) — the unification itself, working as intended.

## Cross-reference with the prior (line-level) audit
**Attribution corrected @bug6:** this section originally cited "the prior audit's F3/F7" as
if they lived in `CODEBASE_REFACTOR_REVIEW.md` / `REFACTOR_PRIORITY.md` — they do not. Those
docs' F1–F9 are the RT-safety categories (their F3 = thread-safety of UI↔audio shared state,
F7 = param config completeness). The F-numbers below come from
`SEQUENCER_ENGINE_DECOMPOSITION_NOTE.md:42-48`, which cited a line-level audit whose F-list
was chat-delivered; it is **now committed as `LINE_LEVEL_ODR_AUDIT.md`** (re-verified
@`964acc2a`, per-point held/dissolved/reduced status there). The substantive claims are real
and were re-verified against this branch's code:
- The **direction-authority widget re-resolve** (the decomposition note's "line-level F3") still exists: `StraitsEastSandsVisual.cpp:1408` calls `expanderManager.monoDirAuthority(lane)` (was `:1441` at the audit baseline — the file was reworked by the branch's BUG-4/BUG-5 display commits). It is the *widget-side* instance of CA1's direction lifecycle — same family; do them together under the direction track.
- The **effective-LOR accessor family ×8** (the decomposition note's "prior audit F7 / concept audit CA4") is the line-level face of CA4; the `composeLor_` helper the decomposition note proposes (`:43`) is the shared primitive CA4 asks about.
- CA5 is the concept face of the decomposition note's **item 4** (`:33`, the `PositionResolver` migration) — cite verified.

## Suggested order

> **2026-11-30:** CA1 landed (PR #360, lane direction through the latch skeleton). CA5 is
> RESOLVED (see its entry). CA3 lost one of its two copies — `applyMonoCV` went with the
> Mono-dead deletion — leaving the single `applyMacroCV` copy in `MonsoonSandsManager`. CA4's
> "share the delegation primitive?" question now has a concrete candidate that did not exist
> when this was written: `SandsTopology::owner(voice, Element)`, which answers delegation for
> all nine ownable elements from all four stores.
>
> **2026-12-01 (latest):** CA10 is RESOLVED — VAR/LEG spread never reached the poly voices in
> MACRO_SOLE. It is an instance of **CA2**, which was filed MED and left unscheduled, so CA2
> moves up: its cost is not duplication but that nobody can answer "which lanes does this
> cover?" without counting assignment statements. Also correcting an earlier line below: CA7's
> remaining roots are **two** stores, not three — lane tick and spread amount. The direction
> store turned out already unified (`kMonoLaneDirRow == 0`); I had taken `laneDirV_` from a
> stale comment. So the live order is **CA8 (decided, needs the migration), CA2, CA7, CA3,
> CA4**.
>
> **2026-12-01 (later):** CA9 is RESOLVED — the OUT/bars divergence, the larger case CA6 sat
> inside. Rodney settled the authority question: the jack and the bars carry the GENERATED
> probability, per module, reflecting delegation. `SandsProbView` is the chokepoint and a lint
> holds it. CA8 is open and waiting on nothing but the migration (convention decided:
> voiceSlot, row 0 = V1, stride 7).
>
> **2026-12-01:** CA6 is RESOLVED (see its entry). Its root cause is filed as **CA7** — "mono
> is voice 0" is false in three stores, which is why the lens could be picked per-voice at all.
> CA7 leads the order now: it carries a user-visible defect class that has recurred four times,
> and four of its items are mechanical deletions. So the live order is
> **CA7, CA3, CA2, CA4**.

## CA11 — RESOLVED 2026-12-01 · LIVE WASTE · Two constants named `SCRUB_K`, and the one the draw cache prunes by went stale at ±6 (found 2026-12-01 while costing Rodney's ±64 question)

**The concept.** "How many draw positions must the cache keep either side of the counter?"
There is a law for it in `ScrubOffsetCore.hpp`: `K + scrub + margin <= kCacheHalfSpan`, with
`kCacheHalfSpan = COPULA_K + SCRUB_K + 16 = 112`. `maxScrubForK()` hands out jog range from
exactly that allocation, which is why halving the moving-average depth doubles the shuttle.

**The second implementation.** `PatternEngine.hpp:1377` held its own `static constexpr int
SCRUB_K = 6`, from Phase 2 when the scrub span really was ±6, and rebuilt the prune bound from
it: `DRAW_CACHE_HALF_SPAN = MovingAverageCopula::K + SCRUB_K + 16 = 86`. The shared core said
112. Nothing else read the local one — its comment "kept for the scrub callers" named callers
that do not exist.

**What it cost.** A gather reads `[N-f-1-(K-1) .. N-f]`, so the farthest position from the
counter is `|f| + K` at `f > 0`. Feed that the deepest offset each depth affords and it is
`halfSpan - margin = 96` at *every* detent, by construction — 64+32, 32+64, 16+80, 1+95. The
prune kept 86. So the ten deepest positions were evicted and recomputed on each gather that
ran, at every depth setting. Bit-identical (a draw is a pure function of its position, so
eviction changes only what is memoised) and therefore invisible except as wasted Philox and
PhiInv. The order inside `recomputeEffective*` hid it too: prune runs before the fill, so right
after a recompute the deep entries are present — it is the *next* prune that drops them.

It would also have blocked the thing that surfaced it. Raising the configured span to give ±64
at K=64 moves `kCacheHalfSpan` to 144 and the reach to 128, while a stale literal 6 keeps the
prune at 86: 42 positions churning instead of 10.

**The fix.** Deleted the local `SCRUB_K` and defined `DRAW_CACHE_HALF_SPAN` as
`redDot::scrub::kCacheHalfSpan` — the number the law hands range out of IS the number the cache
prunes by, one source. The law now also states its own demand, `scrub::worstGatherReach(K)`, so
the requirement lives beside the allocation rather than being re-derived at the use site; the
budget helpers became `constexpr` to allow it. Two `static_assert`s in `PatternEngine`: the
copula window the law reserves taps for equals the window the engine gathers
(`scrub::COPULA_K == MovingAverageCopula::K`), and the prune span covers `worstGatherReach` at
all four detents.

**The pins.** The `static_assert` fails to compile on the pre-fix header (86 against 96) — that
is the fail-before. `test_scrub_depth` leg D6 is the behavioural one: gather at the deepest
offset each K affords, then run `pruneDrawCache_` again in isolation and assert nothing the
gather read was evicted. Verified failing with the span mutated back to 86 and the
`static_assert` neutralised, so the runtime leg stands on its own if the assert is ever removed.

**What a duplication audit would not have seen.** CA11 is not two copies of a routine; it is one
number spelled twice, in two headers, with different values, where only the *larger* is
documented as the law. Nothing reads wrong, nothing computes wrong, and no test could fail —
the only symptom is work done twice. Same class as CA8's width arithmetic: the defect is in a
constant, not in a code path.

**The measurement that found it.** Costing ±64 meant sizing a draw position: `CachedRhythmDraw`
24,576 B + `CachedMelodyDraw` 12,288 B + `CachedQmixDraw` 6,144 B, about 42 KiB a position with
map nodes. At halfSpan 112 that is 225 positions, 9.2 MiB per Monsoon fully swept; 144 would be
289 positions, 11.9 MiB. Two thirds of every entry is the `double` PhiInv memo
(`[kVoiceSlots][kStepStorage]` per lane) — `float` there would roughly halve the per-position
cost, but it changes numeric output, so it is not a casual change.

## CA12 — RESOLVED 2026-12-01 · "The maximum moving-average depth" was spelled in four places with twelve literals (found 2026-12-01, raising the pool on Rodney's instruction)

**The concept.** One number: the longest window a read can average over. It is simultaneously the
compile-time size of every weight and tap array, the top of the depth param's range, the clamp in
the manager, the deepest detent, and one of the two terms in the cache budget.

**The spellings.** `MovingAverageCopula::K = 64`. `scrub::COPULA_K = 64` (described as a mirror,
and since CA11 asserted equal, so that pair was already held). Then
`ParameterManager::get{Rhythm,Melody,Qmix}Depth` with `readParam_(…, 1.f, 64.f)` *and*
`clamp(…, 1, 64)` — six literals. Then `configParam(DEPTH_{R,M,Q}_PARAM, 1.f, 64.f, 64.f)` — three
more. Plus `kDepthDetents = {1,16,32,64}`. Raising the ceiling meant editing four files, and a
clamp left behind would have silently capped the deepest detent with nothing failing.

**The fix.** `scrub::COPULA_K` is the one source. `MovingAverageCopula::K` is defined from it (with
a `K % 4 == 0` assert, since `sumZ` reduces four lanes at a fixed order). The param range, the
manager clamps and the top detent all read it — `kDepthDetents` ends in `COPULA_K` itself, so the
ceiling and the deepest stop cannot drift apart. `kMaxScrubEver` and the three scrub
`configParam` ranges came off their `95` literals the same way. Raising the ceiling is now one
constant.

**The raise.** 64 → 96, with the margin gone (see CA11's note on that), so the pool is
`COPULA_K + SCRUB_K = 128` and Rodney's two pairings are both available: MA 64 with scrub ±64,
MA 96 with scrub ±32. The full table: K=96→±32, 64→±64, 32→±96, 16→±112, 1→±127. The depth
default stays **64**, not the new ceiling, so an existing patch keeps the averaging it was voiced
with — and at the wider pool that default now affords ±64 of jog where it afforded ±32.

**What it costs.** Memory: 257 cache positions instead of 225, 10.56 MiB against 9.24 MiB per
Monsoon fully swept — +1.3 MiB, half of what the raise alone would have cost, because dropping the
margin paid for the rest. CPU: real, unlike the scrub range. `sumZ` reduces the full `K`
unconditionally (the zero weight tail makes the extra taps a no-op in value, not in work), so the
dot product is 96 mul+add pairs where it was 64 — about 131k extra operations per rhythm recompute
at 16 voices, at **every** depth, not only at 96. The recompute runs once per draw, not per
sample. This sandbox is too noisy to size it (three reps at matched depth overlap: 355–504 µs
against 302–398 µs), so the magnitude **needs a Rack measurement**; the direction was consistent
in every rep.

**The pins.** Five `static_assert`s in `ScrubOffsetCore`: `kMaxScrubEver == maxScrubForK(kMinCopulaK)`,
`SCRUB_K == maxScrubForK(COPULA_K)` (so the name keeps meaning "the range at the deepest average"),
`budgetFits(COPULA_K, SCRUB_K)`, and Rodney's two pairings by name so a later pool change cannot
quietly drop one. `test_scrub_offset` carries the new table as literals rather than re-derived from
the constants, plus `!budgetFits(96, 64)` to say what the pool still cannot do. `test_scrub_depth`
D6 now runs all five detents.

**Two of my own checks caught my own errors, which is the point of writing them.**
`spanCoversAllDetents` first took the span under test and passed it into `maxScrubForK`, which made
the comparison tautological — reach came out equal to the span by construction, so the red/green
pin `!spanCoversAllDetents(kCacheHalfSpan - 1)` failed and exposed it. It now computes the range
from the live allocation and compares that to the span under test. And the version before that was
a hand-written conjunction indexed `[0]`..`[3]`, which would have stopped checking the moment the
fifth detent arrived — the identical shape to CA8's 7-lane axis walked by a 6-wide loop, written by
me three hours after filing CA8.

**A correction to the record.** When I found that `patternXAt`'s full-K gather is unreachable in
production, I called it dead code and offered to delete it. That was wrong: `test_slew_copula` and
`test_voice_count_partial` drive it directly as the reference copula readout. It is a reference
path that production does not use, which is a legitimate structure — it just was not written down,
and it differs from the production path in reach (full K from `pos`, not `kAct` from `N-f`) and in
prune centre (`pos`, not the counter). Documented at the function rather than refactored;
`scrub::worstGatherReach` now says explicitly that it describes the production scrub path.

## CA7 (last store) — RESOLVED 2026-12-01 · The spread AMOUNT lived in two [16][7] arrays, each using the rows the other never touched

**The concept.** "What spread amount applies to this (voice, lane)?" One quantity, resolved once
per lane by `SpreadResolver::effective`.

**The two implementations.**

```cpp
SequencerEngine::spread[16][7]            // slot 0 = V1; rows 1..15 never written or read
PatternEngine::cachedPolySpread[16][7]    // rows 1..nPoly; row 0 never written
```

Same dimensions, same lane axis, disjoint live rows — and `effectiveProbability` branching on the
voice to pick one:

```cpp
: ((v == 0) ? spreadE(0, l) : pe.cachedPolySpread[v][l]);
```

Measured, not inferred: every one of `spread`'s six call sites passes slot `0` (five
`spreadERef(0, ·)` writes, one `spreadE(0, l)` read), so 105 of its 112 floats were dead. Every
writer of `cachedPolySpread` opens with `for (int v = 1; ...)`, so its row 0 was dead too. The only
reader of `spread` was that ternary — the Mono visual's read that its comment claimed turned out to
be a comment and nothing else.

**Three stale claims in the deleted store's own comment.** It said `spreadE` "absorbs the
engine→editor permutation at this single boundary" — `editorLane()` clamps and returns, so the
permutation had become the identity and the accessor pair was doing nothing. It said "Only the 4
spread lanes (editor MEL/OCT/REST/ACC = 0..3) are used; VAR/LEG (4,5) have no spread" — CA10 made
VAR/LEG full spread lanes, and the editor order puts them at 5 and 6, not 4 and 5.

**The fix.** One store: `pe.cachedPolySpread[voiceSlot][lane]`, row 0 = V1. The two publishers write
V1 through `setPolySpread(0, lane, sp)` — the same entry point the poly rows already used — and the
ternary collapses. `SequencerEngine::spread`, `spreadE` and `spreadERef` are deleted.

**What it bought beyond one array fewer.** `setPolySpread` records coverage in
`spreadLanesWritten`, so the read-before-publish check that caught the VAR/LEG gap for poly voices
now covers V1 as well. Before this, V1's row had no publisher going through that entry point, so
the one lane-coverage mechanism in the spread path skipped the one voice that always exists.

**The duplication was visible in a test fixture.** `test_ui_to_resolver` had to copy the value
across:

```cpp
se.spreadERef(0, MEL) = -0.45f;
se.pe.cachedPolySpread[0][MEL] = se.spreadE(0, MEL);   // the V1 refresh reads the same amount
```

That second line existed only because the stores did. It is gone, along with its twin for VAR.

**The pin.** The repointed fixtures are the proof: `test_macro_own_output`, `test_ui_to_resolver`
and `test_prob_out_accessor_parity` now publish V1's amount into the unified store only and assert
the Owner lens reads it. Restoring the two-store ternary kills all three, verified by mutation —
on the old engine a V1 publish into `cachedPolySpread[0]` was invisible to the lens, which read the
other array. `test_probmod_roundtrip`'s spread suite was repointed too: the engine→editor conversion
it used to pin no longer exists, so it now pins that the surviving store covers every voice row
including V1 and that coverage is recorded for each. 201/201 suites green.

**Why a duplication audit saw this one and not CA8 or CA11.** This is two arrays holding one
quantity with a branch choosing between them — the shape an audit is built to find, and CA7 did
find it; it was the last of its own list to close. CA8 was one number spelled with the wrong
stride, CA11 one number spelled twice with different values. Neither is a second copy of a routine.

**Not changed:** the APPLICATION cadences stay as they are. V1's arrays are written full-field at
control rate by the mono pass (16 cells, cheap); poly rows are refreshed per step from the cache
(`refreshPolyRandomCell`). Those differ for a reason and unifying the store does not touch them.

**NEEDS RACK FEEL-TEST:** nothing should change audibly — V1's amount is the same number from the
same resolution, now read from a different cell. Worth confirming on V1 spread with Macro alone,
with East alone, and with both attached on a delegated lane.

1. **CA1** — the `LatchedAtBoundary` skeleton. Highest value: it's where the commit-cadence drift *bugs* occur (the double-commit, then BUG 6's edge correction — two drift events, see above). Pair with the cadence pin the line-level audit proposed.
2. **CA5** — the `PhaseHolder` / `PositionResolver` migration. The other place drift *bugs* occur (the global<voice desync); the point-fix is cheap, the migration is the class fix.
3. **CA3** — route `applyMacroCV` through the resolver (or label it); the display-side half already rode in with the display-unify merge (an ancestor of this branch).
4. **CA2** — parameterize the pattern-engine axis, or at minimum pin the three lifecycles equivalent.
5. **CA4** — decide if the engine read shares the delegation+clamp primitive, alongside the decomposition note's `composeLor_` item.

*Produced 2026-11-17 (CA1–CA4), CA5 added 2026-11-18; line numbers originally at `origin/lane-expander-refactor`. Re-verified against `fix/bug6-stable-edge` @3172d5c1, 2026-11-18: all cites re-checked, stale ones refreshed (marked `@bug6`), the F3/F7 cross-reference attribution corrected, and the `anchorTransport` second copy added to CA5.*
