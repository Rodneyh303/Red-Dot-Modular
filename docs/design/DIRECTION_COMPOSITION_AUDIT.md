# DIRECTION COMPOSITION AUDIT — East vs Macro, every voice mode, every lane direction

Written 2026-12-16 for Rodney, who asked: *"make a detailed analysis of how east chooses direction
and macro does and then compare them. I'm sure east is doing it better."*

Short answer: **East is not doing it better.** Both tiers run the same seed law and the same fold.
East looks better because of two things that have nothing to do with the tier — which cycle mode the
row is in, and whether the lane is shorter than its parent window. There is one defect that is
genuinely Macro-only, and it is a wiring gate in the manager, not engine law.

The deeper finding is that **C3 (per-level direction) was decided on 2026-11-15 and never built.**
`DESIGN_POSITION_UNIFICATION.md:15-17` says so in as many words: *"C3's gate is LIFTED; the
per-level-direction BEHAVIOUR is now buildable (not yet built)."* Everything below is a consequence
of that gap. Direction composes today only as a side effect of the UAS nesting, and the nesting
carries it on a coordinate that cannot express it.

Every claim here is cited to a line of code, a design doc, or a measurement I ran against the real
engine. Where I could not establish something I say so.

---

## 1. WHAT THE SPECS SAY

### UAS V1 — the law (`UNIFIED_ADDRESSING_SYSTEM.md:108-175`)

- *"Effective direction = voice direction x lane direction (sign multiply)."* (`:110`)
- voice fwd × lane fwd = forward; voice REVERSE × lane fwd = reverse; voice REVERSE × lane reverse =
  forward. (`:113-115`)
- *"Do NOT flip lane direction when the voice reverses — it INHERITS by composition."* (`:116`)
- Three factors: **`effective = playhead_dir x voice_dir x lane_dir`**, even reversals → forward, odd
  → backward. (`:130-131`)
- Pendulum/ping-pong are an **instantaneous** sign: *"effective_dir(t) = playhead_dir(t) x
  voice_dir(t) x lane_dir(t)"*, and — the line that matters most here — ***"Each ping-pong level
  flips at ITS OWN window boundary (voice at voice edges, lane at lane edges, playhead at global
  edges)."*** (`:149-150`)
- Ping-pong reads the endpoint twice (+1 step per turnaround); pendulum reads it once. *"pendulum =
  ping-pong minus the second endpoint read."* (`:170`) The code agrees: `walkPeriod` is `2*(L-1)`
  for Pendulum and `2*L` for PingPong.

### The cycle modes (`src/dsp/CycleModeCore.hpp:41-56`)

Three, not two: `Phrase = 0, Custom = 1, Follow = 2`.
- **Follow** — *"the row has NO cycle of its own: the transport is the cycle... the lanes FREE-RUN
  against the transport, and nothing re-anchors them between resets."*
- **Phrase** — *"the transport is the cycle, but the row re-anchors every lap."* A non-dividing lane
  is cut at the lap (`3-in-8` → `3,3,2`, the tresillo). (`:52-54`)
- **Custom** — an authored cycle.

The same header states the direction rule plainly at `:140-145`: *"Lanes may run Reverse / Pendulum /
PingPong in BOTH Phrase and Custom modes... and the lane's direction also MULTIPLIES with the
transport's."*

### The cadence slices (`DESIGN_POSITION_UNIFICATION.md:180-195`, `CC_PROMPT_CADENCE_C1_LOR_PHRASE_LATCH.md`)

- Nested LOR latches at the **addressed-against frame**: probability lanes at the voice-frame edge,
  the voice row at the global phrase edge. (C1)
- C1 explicitly defers direction: *"Direction `d` rides the same accessors, so it stays
  live/unlatched here; its own cadence is C3."* (`C1:66`)
- C3: *"per-level direction → each level at its OWN edge... **TODAY laneFlipQuant is a SINGLE enum**
  (one edge for the whole engine, lock-scope picks which strands) — per-level EDGES are the
  extension."* (`:188-191`)

**Still true today.** `SequencerEngine.hpp:625` declares one `LaneFlipQuant laneFlipQuant =
LaneFlipQuant::Phrase`, and `SequencerEngine.cpp:479-480` and `:544-545` assign that same value to
both `macroDirLatch_.policy.quant` and `voiceDirLatch_.policy.quant`.

There is no cadence-C3 prompt doc. `C0`, `C1`, `C1B` and `C4` exist; the per-level-direction slice
was never written. Two files look like they might be it and are not:

- `CC_PROMPT_POSITION_RESOLVER_C3_UNIT_OF_ABSOLUTENESS.md` is a **different C3** — `transportTick_`
  as the unit of absoluteness (PR #364). Beware the collision when searching: this project has two
  slices called C3.
- `ZAI_PROMPT_resolver_step4_direction.md` is the resolver's **delegation** refactor, the thing that
  produced `resolveDirItem`. Its own honesty block says it is *"byte-identical everywhere EXCEPT ONE
  unconsumed store row... the direction values the audio thread sees do not change."*

So the only direction work that landed moved the Macro/East *selection* into the resolver without
touching behaviour. Composition was never built.

### The net-steps read law (`CC_PROMPT_POSITION_RESOLVER_NETSTEPS.md`)

- *"`readCoord = netSteps_ % lenG`... No `entryDir_`, no direction field in the read."* (`:18-22`)
- *"THE READ IS A PURE, TOTAL FUNCTION OF netSteps: read = netSteps mod lenG"* (`:75-79`)
- *"There is NO natural 'reset to zero' regulator, and there must not be: the read tracks UNBOUNDED
  net motion precisely so reverse can span arbitrary forward phrases."* (`:109-112`)
- The standing target, item 3 (`:164-168`): fold `laneTickV_` / `laneSignV_` into resolver-owned
  views, preserving *"UAS nesting (voice R ← global 1; lane R ← voice 1)"*.

Hold those two together, because the rest of this document is the gap between them: **UAS says each
level flips at its own boundary. Net-steps says the coordinate is unbounded net motion. The lane's
coordinate today is neither — it is the parent's bounded position.**

---

## 2. WHAT IS IMPLEMENTED

### 2.1 The direction stores

| store | shape | tier | written by |
|---|---|---|---|
| `macroDirLatch_` | `[7]` strands | Macro / mono | `MonsoonExpanderManager.cpp:142` (reset), `:168`, `:174` (push) |
| `voiceDirLatch_` | `[16][7]` | East / per-voice | `.cpp:139` (reset), `:459` (push), `StraitsEastSandsVisual.cpp:1400` (dir cell) |
| `macroVoiceLorDir_` | scalar | Macro voice row | the Macro panel |
| `voiceLorDir_[v]` | `[16]` | East voice row | the East panel |

`laneTick_` and `laneSign_` are **references** to `laneTickV_[0]` / `laneSignV_[0]`
(`SequencerEngine.hpp:606-607`) — one store, with voice slot 0 as the mono row.

### 2.2 `resolveDirItem` is a selection, not a product

`SandsModifierResolver.hpp:528` — `resolveDirItem(delegated, ownDir, macroGlobalDir)` fills
`in.delegated / in.base / in.macroBase` and returns the policy's `effective()`. Delegated → Macro's
global cell; otherwise the voice's own. The comment calls it *"a Macro/East selection"*.

**This is correct and is not the bug.** It answers *whose authored value does this lane use* — the
delegation axis. It is not where composition was ever supposed to happen.

### 2.3 Composition happens only as a side effect of the nesting

There is no `×` anywhere in the direction path. What composition exists comes from the seed:

`SequencerEngine::laneSeed` (`.cpp:1224-1289`), with comments stripped, is:

```cpp
if (win == LaneWin::Mono) {
    effectiveMonoLaneLor(l, lm, lom, rm, dm);
    s.len = max(1, lm);  dir = dm;
    phase = lanePhase_[l];  frameValue = frameT0[0];
    identity = voiceLorIdentity(0);  advOff = advanceOffset_[0];
} else {
    effectiveLaneLor(slot(v+1), strandLaneId(l), lv, lov, rv, dv);
    s.len = max(1, lv);  dir = dv;
    phase = lanePhaseV_[v][l];  frameValue = frameT0[v];
    identity = voiceLorIdentity(v);  advOff = advanceOffset_[v];
}
s.t0 = identity
    ? ((passG || s.len < lenG) ? phase
                              : wrapMod(wG + advOff, boundedWalkModulus(dir, lenG)) + offG)
    : frameValue;
```

Two arms, selected by `identity`:

- **mapped arm** (`identity == false`) → `frameValue = frameT0[v]`, which is written at `.cpp:1587`
  as `frameT0[v] = abs1Read ? wnow : wrapMod(wnow - rho, L)`, and `wnow` at `.cpp:1543` is
  `walkFold(vd, ft0+1, L) % L` — **the voice's folded read position**. The voice's direction `vd` is
  baked into it, so voice × lane composes here by construction.
- **pass-through arm** (`identity == true`) → `wG = pos_.phaseClock(transportTick_)`, which
  `PositionResolver.hpp:292` defines as `wrapModTick_(transportTick - 1, len_)` — a bare wrapped
  transport tick, and `:297` says outright that it carries no runtime direction. **The voice frame is
  skipped entirely, so the voice's direction is dropped.**

The selector is the mode and nothing else. `voiceLorIdentity(v)` (`SequencerEngine.hpp:1440-1442`) is:

```cpp
bool voiceLorIdentity(int v) const { return voiceCycleModeEffective_(v) == CycleMode::Follow; }
```

and `macroRowIdentity()` (`:1449-1451`) is the same test on `macroCycleMode_`, with the comment
*"no direction test - see voiceLorIdentity"*.

### 2.4 The engine does not call the proven identity law

`CycleModeCore.hpp` opens with *"THE LAW (pure, so it is proven here once and the engine just CALLS
it)"*. Its predicate is:

```cpp
inline bool isIdentityCycle(CycleMode mode, const Cycle& resolved, bool forward) {
    if (mode == CycleMode::Follow) return forward;
    return mode == CycleMode::Phrase && resolved.O == 0 && resolved.R == 0 && forward;
}
```

**`isIdentityCycle` is called only from `test/test_cycle_mode.cpp`. Nothing in `src/` calls it.**
`resolveCycle` is called (`SequencerEngine.hpp:1296`); `isIdentityCycle` and `authoredOnModeSwitch`
are not. `test_cycle_mode.cpp:120` pins `isIdentityCycle(Phrase, p0, false) == false` with the label
`"reverse is NOT identity"` — a green test guarding a law the engine bypasses, while the engine's own
predicate says a reversed Follow row *is* an identity and takes the pass-through arm.

That is the single line that drops the voice's direction in Follow mode.

### 2.5 The Macro-only defect: reset-then-push, with the push gated

`MonsoonExpanderManager.cpp:137-142` resets **both** latches to Forward on every sync:

```cpp
for (int dv = 0; dv < 16; ++dv)
    for (int l = 0; l < NUM_STRANDS; ++l)
        engine.voiceDirLatch_.stage(dv, l, LaneDir::Forward);
for (int l = 0; l < NUM_STRANDS; ++l)
    engine.macroDirLatch_.stage(l, LaneDir::Forward);
```

The comment gives the reason: *"No East => Forward, same as no East => no delegation."* Then the two
pushes that restore direction are **not** symmetric:

- `macroDirLatch_` is pushed at `:158-174` through `monoDirAuthority` — **ungated**. With Macro
  present, `monoDirAuthority` sets `macroGlobal = true` and the mono row gets Macro's global cell.
- `voiceDirLatch_` is pushed at `:459` — inside **four** nested gates: `:180`
  `if (eastLOR && (straits || eastVisual) && polyBaseActive)`, `:213` the voice loop, `:392`
  `if (eastLOR)`, `:436` `if (mmOwn)`. `eastLOR` is `cachedEastSandsVisual` (`:57`) and
  `polyBaseActive` is `(cachedPolyVoiceExpander != nullptr) && numPolyVoices >= 1` (`:61`).

**So with Macro alone, every per-voice lane direction is clobbered to Forward on every control
block and never restored.** Not "never written" — actively written to Forward.

This is why no Macro lane reverses. And because `macroLaneDisplay` reads the **per-voice** row — that
is pinned deliberately by `test_macro_lane_holder_retire` P2 (*"the view must read the per-voice
latched LOR"*, so see == play) — the Macro panel's lanes are forced Forward whenever East is absent.

**Why VARIATION is the exception** (hypothesis, not yet proven): `getVariationStep()` at `.cpp:3384`
reads `monoLaneStep(STRAND_VARIATION, laneTick_[STRAND_VARIATION])`, and `laneTick_` is the alias for
`laneTickV_[0]` — the mono row, whose direction comes from `effectiveMonoLaneLor` →
`macroDirLatch_`, the latch that **is** pushed ungated. Every other lane on the Macro panel reads a
per-voice row. That fits the symptom exactly, but I have not traced which reader the panel uses per
lane, so treat it as the leading explanation rather than a finding.

---

## 3. MEASURED — the real engine, not reasoning

Harness: `SequencerEngine` constructed directly, `numPolyVoices = 4`, V2 as a Macro-delegated
follower, lane = MELODY, voice direction via `macroVoiceLorDir_`, lane direction via
`voiceDirLatch_.seed()`, transport stepped with `advancePlayhead(1, nullptr)`, positions read from
`laneTickV_[v][lane]` and `voiceReadPosition()`. Source in appendix A.

### 3.1 The voice level alone (`voiceRead_`)

| mode (window) | forward | reverse | pendulum | pingpong |
|---|---|---|---|---|
| Phrase (L = transport 32) | correct | correct | **pure forward** | **pure forward** |
| Custom (L = 16 authored) | correct | correct | correct | correct |
| Follow (L = transport 32) | correct | **forward** | **forward** | **forward** |

```
Follow  reverse   :  0  1  2  3  4  5  6  7  8  9 ...      the voice does not reverse at all
Custom  reverse   :  0 15 14 13 12 11 10  9  8  7 ...      correct
Custom  pendulum  :  0  1 ... 14 15 14 13 12 11 ...        correct
Phrase  pendulum  :  0  1  2 ... 22 23 24 25               truncated (period 62 > lap 32)
```

Two separate causes. **Follow** drops direction outright (§2.4). **Phrase** re-anchors every
transport lap, so a voice whose walk period exceeds the transport length can never complete its
bounce — pendulum over L=32 needs 62 ticks and the lap is 32. **Custom** is correct because the voice
hangs off the transport tick, which has no window above it to bound it.

### 3.2 The lane level, composed against the voice (`laneTickV_`)

Blank = matches the UAS sign-multiply law; `WANT x` = UAS says x and the engine gives something else.
Lane length 16, voice window as resolved per mode.

```
  voice mode Phrase
  voice\lane  F                     R                     P          PP
  F           forward               reverse               bounce     bounce
  R           reverse               forward               bounce     bounce
  P           forward  WANT bounce  reverse  WANT bounce  bounce     bounce
  PP          forward  WANT bounce  reverse  WANT bounce  bounce     bounce

  voice mode Custom
  F           forward               reverse               forward  WANT bounce   forward  WANT bounce
  R           reverse               forward               reverse  WANT bounce   reverse  WANT bounce
  P           bounce                bounce                bounce     bounce
  PP          bounce                bounce                bounce     bounce

  voice mode Follow
  F           forward               reverse               bounce     bounce
  R           forward  WANT reverse reverse  WANT forward bounce     bounce
  P           forward  WANT bounce  reverse  WANT bounce  bounce     bounce
  PP          forward  WANT bounce  reverse  WANT bounce  bounce     bounce
```

With lane length 8 under a voice window of 16, **Custom is correct in all 16 cells.** That is the
configuration you have been hitting when it works: *"unless the voice lane length is longer than the
probability lane length."*

### 3.3 The period law

Measured against the real `walkFold` / `walkPeriod`:

```
lane 16 pendulum (period 30), voice window 32 :  0..15 14..7       bounces
lane 16 pendulum (period 30), voice window 16 :  0..15  0..7       TRUNCATED
lane  8 pendulum (period 14), voice window 16 :  0..7 6..0 1 0..   bounces, re-anchors at the lap
lane 16 reverse  (period 16), voice window 16 :  0 15 14 ...       correct
```

**A lane's own bounce completes if and only if `walkPeriod(laneDir, laneLen) <= voiceWindowLen`.**

Reverse and Forward have period `L`, so they always fit when the lane is no longer than its parent.
Pendulum is `2*(L-1)` and PingPong is `2*L`, so they need the lane at roughly half the parent window
or less. That single inequality explains every bouncing-direction failure in §3.1 and §3.2, at both
levels, in both tiers.

The cause is in §2.3: the mapped arm seeds from `wrapMod(wnow - rho, L)`, a **position** in
`[0, L)`. A coordinate with `L` distinct values cannot index a 30-long walk. This is the direct
contradiction of UAS `:149-150` (*"each ping-pong level flips at ITS OWN window boundary"*) and of the
net-steps law (*"the read tracks UNBOUNDED net motion"*).

### 3.4 A correction to my own earlier measurement

I classified Phrase's lane-8 pendulum as a "jump" defect. It is not. Phrase re-anchors at the lap by
design (`CycleModeCore.hpp:52-54`, the tresillo), so a lane whose period does not divide the lap
*will* step non-adjacently at the boundary. That is intended behaviour and I mislabelled it.

---

## 4. EAST vs MACRO — the actual comparison

| | East | Macro |
|---|---|---|
| lane-direction store | `voiceDirLatch_[16][7]` | `macroDirLatch_[7]` |
| reset to Forward each sync | yes (`:139`) | yes (`:142`) |
| push that restores it | **gated** behind East-visual + poly expander (`:180, :392, :436`) | **ungated** (`:158-174`) |
| second writer | the dir cell, `StraitsEastSandsVisual.cpp:1400` | none |
| read by | `effectiveLaneLor` (`hpp:1778, 1785`) | `effectiveMonoLaneLor` (`hpp:1756, 1760`) |
| seed law | `laneSeed`, same function | `laneSeed`, same function |
| fold | `walkFold`, same | `walkFold`, same |
| flip edge | `laneFlipQuant` | the same single `laneFlipQuant` |

**The engine law is identical.** Both tiers call the same `laneSeed`, the same `boundedWalkModulus`,
the same `walkFold`. Neither composes direction by multiplication; both get it only from the nesting;
both truncate a bouncing lane by the same inequality.

The one real asymmetry is the gated push. East's presence is what makes the per-voice plane work at
all — so East "doing it better" is East being the only tier whose push is reachable, not East having
a better law. Pull East out and Macro's lanes go Forward; put East in and both tiers hit the same
truncation and the same Follow-mode drop.

---

## 5. FINDINGS

**F1 — Follow mode discards direction at every level.** `voiceLorIdentity` is `mode == Follow` with
no `forward` test, so a reversed or bouncing Follow row takes the pass-through arm and hangs its
lanes off the raw transport. The proven law `isIdentityCycle` requires `forward` and is **never
called from `src/`**; `test_cycle_mode.cpp:120` pins the correct behaviour on the uncalled function.
Measured: §3.1 Follow row, §3.2 Follow block.

**F2 — A bouncing lane is bounded by its parent's window, not its own.** The mapped arm seeds from
the voice's folded position in `[0, L)`, so the bounce completes only if
`walkPeriod(laneDir, laneLen) <= voiceWindowLen`. Contradicts UAS `:149-150` and the net-steps
unbounded-coordinate law. Measured: §3.3.

REFINED 2026-12-16, after Rodney asked whether pendulum is fundamentally incompatible with cycle
mode. **F2 bites in Custom mode only.** In Phrase and Follow the voice window is the transport's
(32 by default), so a 16-step pendulum lane needs 30 and fits. In Custom the authored voice window
can be as short as the lane, and then it does not. So this is not a general engine defect; it is the
arithmetic consequence of cutting the lane at the voice-frame edge, which is the `3 3 2` feature.
Whether it counts as a bug is the §6 ruling, not a given.

Also: the direction rulings WERE worked through (`CC_PROMPT_UAS_CYCLE_PHRASE_MODE.md:59-83`), and
the composition test they specify was written — `test_unified_addressing.cpp:674` pins "voice
Reverse x lane Forward reads BACKWARD (sign product)". But the specified sweep is **forward/reverse
only** (`:79-83`, "the 2x2x2 forward/reverse combinations"). Pendulum and PingPong are pinned only
at the voice level with L=8 against a 32-step transport (`:678-706`) — a configuration that
satisfies the inequality. The suite is green and the length-dependent failure was never in scope.
That is the coverage gap, not a false test.

**F3 — The same bound truncates a bouncing voice in Phrase mode.** A voice whose walk period exceeds
the transport length cannot complete its bounce, because Phrase re-anchors every lap. Pendulum over
L=32 needs 62. Measured: §3.1 Phrase row.

**F4 — Macro's per-voice lane direction is clobbered to Forward on every control block.** Reset at
`MonsoonExpanderManager.cpp:139`, restored only at `:459` behind four gates requiring East's visual
expander and the poly-voice expander. With Macro alone no per-voice lane can hold a direction, and
the Macro panel reads per-voice rows. §2.5.

**F5 — Cadence C3 was decided and never built.** `DESIGN_POSITION_UNIFICATION.md:15-17, 188-191`. No
prompt doc was ever written for it, and the one piece of direction work that did land
(`ZAI_PROMPT_resolver_step4_direction.md`) states it is byte-identical and changes nothing the audio
thread sees. `laneFlipQuant` is still one engine-wide enum applied to both latches
(`SequencerEngine.cpp:479-480, 544-545`), where the design calls for each level to flip at its own
edge. F2 and F3 are what "not built" looks like from the outside.

**F6 — A stale comment documents a mechanism that no longer exists.** `SequencerEngine.hpp:566-574`
says `laneTickV_` is *"Advanced in advancePlayhead by dir * polyLaneSign(v, s)"* and records a
decision that *"It was once laneSign_[s] * polyLaneSign(v, s) — mono-relative — which read as
counter-intuitive when mono was reversed."* There is no such accumulation now: the only writes to
`laneTickV_` outside reset are `laneRecomp` at `.cpp:1624`, deriving it from `laneSeed`'s `t0`
(`hpp:647` confirms it is *"the DERIVED"*). So the only place in the tree documenting a decision
*against* a sign product describes code that is gone. Worth re-opening on its merits rather than
inheriting it.

**F7 — Unproven: why VARIATION alone reverses on Macro.** Leading explanation in §2.5 (it reads the
mono row through `getVariationStep`, whose direction comes from the ungated `macroDirLatch_`). Needs
one trace of which reader the Macro panel uses per lane before it is a finding.

**F8 — The lane's direction cue is inverted on the first step of every cycle.** Measured on master
with the boundary law in, Lv 8, melody 8, offsets and rotations 0, Custom at both tiers:
`polyLaneSign(v, lane)` reads the **opposite** of the lane's actual travel on the first step of each
voice cycle, and reads correctly on every step after. All four forward/reverse combinations, same
shape each time:

```
  voice Fwd  x lane Fwd   lane reads 1 2 3 4 5 6 7 8   cue  -1 +1 +1 +1 +1 +1 +1 +1
  voice Fwd  x lane Rev   lane reads 8 7 6 5 4 3 2 1   cue  +1 -1 -1 -1 -1 -1 -1 -1
  voice Rev  x lane Fwd   lane reads 8 7 6 5 4 3 2 1   cue  +1 -1 -1 -1 -1 -1 -1 -1
  voice Rev  x lane Rev   lane reads 1 2 3 4 5 6 7 8   cue  -1 +1 +1 +1 +1 +1 +1 +1
```

The voice's own cue (`voiceSign_`, via `voiceReadSign`) is correct at every step, so this is the lane
tier alone.

**Not caused by the boundary law, but #537 did move it.** The same probe built against the pre-#537
tree shows the inversion already there. Diffed mechanically rather than by eye: the two
forward-voice rows are identical before and after, and the two reverse-voice rows shifted — the
inverted step moved from step 2 to step 1, which is the anchor move showing through.

```
  pre-#537   voice Rev x lane Fwd   cue  -1 +1 -1 -1 -1 -1 -1 -1     (inverted at step 2)
  post       voice Rev x lane Fwd   cue  +1 -1 -1 -1 -1 -1 -1 -1     (inverted at step 1)
  pre-#537   voice Rev x lane Rev   cue  +1 -1 +1 +1 +1 +1 +1 +1
  post       voice Rev x lane Rev   cue  -1 +1 +1 +1 +1 +1 +1 +1
```

So the defect predates the change and the change did not introduce it, but "untouched" would be
wrong: under a reversed voice it now lands on a different step. Display only either way — the reads
are right, so nothing is misplayed; it is the direction arrow that lies for one step per cycle.

**F9 — The fold-length cap defect also shows up under net-forward motion.** The known mismatch is
`voice 8 / lane 12 / reverse` reading `12 11 10 9 8 7 6 5` where the cap rule says
`8 7 6 5 4 3 2 1`. Measured 2026-12-16: the same root cause surfaces when the lane's *net* travel is
forward. `voice Rev x lane Rev` at Lv 8, lane 12 reads `5 6 7 8 9 10 11 12`, not `1 2 3 4 5 6 7 8`.
One fix covers both — the lane's fold length becomes `min(authoredLen, Lv)`, with rotation still
mapping into the authored window — but a test that only covers plain reverse will miss half of it.

**F10 — Phase mode did not move with the boundary law.** Measured 2026-12-16 through
`snapToPhaseStep`, the engine's own phase entry point, global window L=8, offset 0, R=0:

```
  phase forward sweep                 1  2  3  4  5  6  7  8
  its exact retrograde (the target)   8  7  6  5  4  3  2  1
  phase BACKWARD sweep                1  8  7  6  5  4  3  2     <- the pre-#537 anchor
```

Clock and gate now enter a reversed lap at `R-1` and give the exact retrograde. Phase still enters
at `R` and gives the retrograde rotated by one — the defect #537 removed everywhere else. Unlike the
cold-start transport probe in §6B, this is **not** a harness artefact: `snapToPhaseStep` is the path
the module uses, and the Slice-2B comment already describes the old convention in words —
*"backward phrasePos = wrapMod(-absStep, lenG) — the steps back to the cycle-0 entry: the walk
R, R-1, ... with the jump back to R LAST."* That comment predates the boundary law and was never
revisited.

This is a parity break on its own terms and **it does not need sample-rate direction sensing to
fix**. The direction is already correct in a steady backward sweep; what is wrong is which side of
the boundary the lap is anchored to.

**The mechanism is already named elsewhere.** `test_cross_mode_retrace.cpp` G4 records that the sole
raw-origin difference between the drivers is the entry latch — clock's first advance from fresh
*enters* (col 0, counter unmoved) and only later advances the count, while *"phase assigns directly,
no latch"* — and that the one-counter unification *"must decide who owns the latch (phase owns none
today)"*. That is this defect seen from the other side: phase lands directly on the computed
`phrasePos`, so there is no entry step for an entry-side rule to apply to. So the fix is not simply
transplanting #537's constant; it is deciding whether phase gets an entry latch or whether the
boundary law is restated so it does not need one. G4 is also where a change will land, since it pins
the divergence at exactly one step.

**What this measurement does NOT cover.** `snapToPhaseStep` takes pulses, so the probe steps a whole
PPQN step per snap and the `absStep` delta is never zero. A forward-then-backward turnaround at that
resolution came out clean (`1 2 3 4 5 6 | 5 4 3 2 1 8`), but that is the only resolution this entry
point can express. The staleness the Slice-2B comment records — hold-the-last on a zero delta, and
one possibly-off snap after a mode switch — lives *below* the PPQN grid and is invisible here by
construction. Sample-rate sensing
(`DESIGN_POSITION_UNIFICATION.md:352-383`, with the ZZC Phaseque prior art) is a separate question
and this says nothing about it either way.

---

**F11 — The rotation indicator is drawn on a CELL where rotation names a BOUNDARY.**
Rodney, 2026-12-27: *"rotation should be indicated by a bar at step boundary perhaps special at wrap,
because we want it to represent a playhead position not a whole step."* **TO DO WHEN AT RACK** — the
geometry change is small, but whether a bar reads as a boundary rather than as a thin step is a
judgement that needs eyes on the panel, and no test here can make it.

`SandsVisualEditorV4.hpp:1241` draws a chevron at the CENTRE of the rotation cell: **[code]**

```cpp
  int rotBar = (L.dispOffset + (L.dispRotation % std::max(1, L.dispLength))) % STEP_COUNT;
  rack::Rect cell = layout.getStepRect(lane, rotBar);
  float cx = cell.pos.x + cell.size.x * 0.5f;      // <- the cell's centre
```

**Why this is a correction and not a polish.** A cell-shaped indicator can only be right in one
direction. The playhead at the rotation boundary reads cell R going forward and cell R-1 going
backward (the #537 boundary law), so a chevron centred on R points at a cell a reversed lane never
starts on. A mark at the boundary is correct for both, because the boundary is what rotation names.
Moving `cx` to the cell's leading edge is most of the change.

**The wrap case is informative rather than special.** `rotBar` is `(offset + rotation) % STEP_COUNT`,
so at rotation 0 the mark's leading edge IS the range edge. Draw the range edge as a boundary bar too
and the two coincide at R = 0 and separate as rotation turns — and that separation is R, the quantity
that displaced the commits in gap 3 and the reason every probe run at rotation 0 agreed with every
law. The panel would be showing the thing that cost December.

**Check F8 at the same time, and what F8 actually is.** Rodney, 2026-12-27: *"Lane direction is
indicated by the lane playhead SHAPE which is different forward and back. We just need to make sure
it always shows correct direction which needs rack inspection/audit."* So the cue is not a separate
indicator to re-site — it is the playhead glyph itself, and the acceptance test is simply that the
shape matches the lane's actual travel at every step, including the first of each cycle where F8 says
it currently inverts. That still sits in the same family as F11 (the playhead is AT a boundary, and
the first step of a cycle is exactly where boundary and cell part company), but the fix is a shape
lookup reading the right direction, not a geometry move. **Settled by Rack inspection, not by a test
here** — the engine-side sign is already measured in F8's table above; what is unverified is which
glyph the panel draws from it.

## 6. THE RULING THIS NEEDS

F2 and F3 cannot be fixed by making lanes free-run on their own period, because that is a question
you have already answered the other way. `DESIGN_POSITION_UNIFICATION.md:121-140` records the C1
cadence fork: re-anchoring at the **voice-frame edge** is the feature — it makes lane length a
polymeter control, `3 3 2` against a 8-step voice is the tresillo behind DnB and jungle, `4 4` is
four-on-the-floor, *"SAME line, same notes, only the lane length differs"* — and *"Re-latching on the
lane's own cycle would make the lane merely restate itself every N — the cross-rhythm is gone — so
'lane's own cycle' is the musically dead option."*

So the two requirements look opposed:

- **UAS:** each level flips at its own window boundary, so a pendulum lane must complete `2*(L-1)`.
- **C1:** the lane re-anchors at the voice-frame edge, which is what produces the cross-rhythm.

They are only opposed because the code carries both on one quantity. The resolution is in the
net-steps doc: **separate the window-acceptance edge from the traversal coordinate.**

- The lane's **L/O/R latch** stays at the voice-frame edge. C1 untouched, the polymeter feature
  intact.
- The lane's **traversal coordinate** becomes unbounded net motion in the voice's frame, not the
  voice's bounded position — exactly what `CC_PROMPT_POSITION_RESOLVER_NETSTEPS.md:75-112` already
  specifies for the global read, and what its standing target item 3 (`:164-168`) says should happen
  to `laneTickV_` anyway.

Concretely, the lane's coordinate advances by the **voice's step delta** each tick, wrapped by the
lane's own `walkPeriod`. Composition then falls out by construction — I measured this shape and it
gives the full matrix correctly, including a pendulum voice turning a forward lane around and a
reverse lane turning the opposite way — and the lane's own period is reachable because the coordinate
is no longer a position in someone else's window.

**What I need from you:** whether the re-anchor at the voice-frame edge should survive on the *window*
only (my reading above), or whether you intend a bouncing lane to be cut at the voice edge the same
way a non-dividing forward lane is. The tresillo argument is about where a short lane *restarts*; it
does not obviously say a 16-step pendulum under a 16-step voice should play pure forward, which is
what it does now. I have not assumed an answer.

**One fact that lowers the stakes** (2026-12-16): unbounding the lane's walk coordinate is
**strictly additive**. Where `walkPeriod(laneDir, laneLen) <= voiceWindowLen` the coordinate never
reaches the frame edge, so the unbounded and bounded forms are identical — every configuration that
works today is bit-identical afterwards, `3 3 2` included, and so is every forward and reverse lane
at any length. The only configurations whose behaviour changes are the ones that currently collapse
to pure forward. Phrase and Follow are untouched either way (their window is the transport's), so
the change is confined to Custom rows whose lane is longer than about half the authored voice
window.

---

## 6B. RULED 2026-12-16 — DIRECTION MULTIPLIES AT EVERY TIER

Rodney, after feel-testing the boundary law in Rack with the voice and the melody lane both set to
Reverse and seeing them travel in opposite directions and cross:

> multiplication stays including global transport which currently applies

**What this settles.** A row's direction knob is **relative to its parent**, not absolute. Forward
means "travel the way my parent travels"; Reverse means "travel against it". Two reversals cancel.
There is no absolute-direction mode and none is wanted. Taken with the separate ruling that the
probability lane gets no Absolute addressing mode (recorded in `UNIFIED_ADDRESSING_SYSTEM_V3.md`),
the direction half of the composition question is now closed.

**Measured, not assumed.** The full product over transport x voice x lane, Lv 8, melody 8, offsets
and rotations 0, Custom at both tiers. `net` is the melody lane's measured travel direction;
`product` is the arithmetic sign product of the three knobs:

```
  transport +1  voice Fwd  lane Fwd   melody  1 2 3 4 5 6 7 8   net +1  product +1  MATCH
  transport +1  voice Fwd  lane Rev   melody  8 7 6 5 4 3 2 1   net -1  product -1  MATCH
  transport +1  voice Rev  lane Fwd   melody  8 7 6 5 4 3 2 1   net -1  product -1  MATCH
  transport +1  voice Rev  lane Rev   melody  1 2 3 4 5 6 7 8   net +1  product +1  MATCH
  transport -1  voice Fwd  lane Fwd   melody  1 8 7 6 5 4 3 2   net -1  product -1  MATCH
  transport -1  voice Fwd  lane Rev   melody  8 1 2 3 4 5 6 7   net +1  product +1  MATCH
  transport -1  voice Rev  lane Fwd   melody  8 1 2 3 4 5 6 7   net +1  product +1  MATCH
  transport -1  voice Rev  lane Rev   melody  1 8 7 6 5 4 3 2   net -1  product -1  MATCH
```

Eight of eight. The transport leg multiplies in today, so "currently applies" is confirmed rather
than taken on trust.

**The visible consequence, and why it is correct.** Voice Reverse x lane Reverse is net forward, so
the boundary law seats the voice at `R-1` (travelling backwards) and the lane at `R` (travelling
forwards). At Lv 8 that is voice `8 7 6 5 4 3 2 1` against melody `1 2 3 4 5 6 7 8` — opposite ends,
crossing in the middle. Confirmed at lane 5, lane 12, offset 2 and Lv 16, so it is not a length
artefact. The companion case is the check: a lane left **Forward** under the same reversed voice
reads `8 7 6 5 4 3 2 1`, dead in step with it. Playheads coinciding across tiers is therefore the
signature of agreeing directions, not an invariant of the system.

**A point this ruling appeared to open, and the measurement that closed it.** The entry side is
computed from the `LaneDir` knobs, not from the net product, and a probe that cold-started the
engine with `advancePlayhead(-1)` from tick 1 showed the global row entering at `R`, not `R-1` —
reading `1 8 7 6 5 4 3 2` where the retrograde is `8 7 6 5 4 3 2 1`. That is the pre-#537 signature,
and it looked like the boundary law was only half applied.

**It is not.** That cold start is a harness-only state. The module never reaches it: transport
reverse is armed and promoted by `reverseLatch_`, which commits at the phrase wrap and
**nowhere else** (`SequencerEngine.cpp:541`, the same post-advance `dirCtx` where `macroDirLatch_`
and `voiceDirLatch_` commit under the Phrase quant). Driven the way the module drives it — `dir =
reverseActive() ? -1 : +1`, reverse armed mid-phrase and left to promote — the global row at L=8
reads:

```
  steps 1-32   forward, 1 2 3 4 5 6 7 8 repeating; armed at step 11, latch stays PENDING
  step  33     WRAP — the latch promotes here, and only here
  steps 34-41  8 7 6 5 4 3 2 1          <- the exact retrograde of the forward lap
```

So the transport tier already satisfies the boundary law, by the same rule as the other two, and no
alignment work is needed for it. What the probe found was the cost of bypassing the latch, not a
defect in the engine.

Two things this does leave:

- `test_reverse_boundary_anchor` gate 4 pins the cold-start behaviour. It is not cementing a
  shipped accident, as I first thought, but it is pinning a state the module cannot produce, which
  makes it a weaker gate than it reads as.
- **Phase mode is untested here, and is the more likely place for a discrepancy.** The Slice-2B
  comment (`SequencerEngine.cpp:1755-1762`) records that in phase mode the sweep direction is known
  only between consecutive PPQN quantisations — the sign of the `absStep` delta, holding the last
  direction when the delta is zero, with *"the first snap after a mode switch holds whatever the
  gate/clock traversal left — one possibly-off snap, corrected at the next"*. Everything measured
  above is clock mode. A direction that can be one snap stale is exactly the input an entry-side
  rule should not be read from without checking.

---

## 6C. RULED 2026-12-16 — PHASE ENTRY-SIDE PARITY FIRST, SAMPLE-RATE SENSING AFTER

Rodney, on being shown F10:

> note entry side parity first some sync between the 2 modes holds (we discussed mode sync before
> and touted it as a feature so we need to fix it). Then my gut feeling is we'll need to add sample
> level detection; we can't be losing PPQN each time we change direction.

**Why parity is first and not optional.** Cross-mode sync is not an internal nicety; it is a pinned
guarantee. `test_cross_mode_retrace.cpp` opens by calling itself *"the DRIVER-MODE-AGNOSTIC retrace
guarantee"* — the read folds to the played column regardless of which driver advanced the counter,
*"and regardless of a driver-mode change mid-journey"*. Two drivers anchoring a reversed lap on
opposite sides of the boundary is that guarantee failing for every reversed patch.

**Why sample-rate sensing follows rather than waits.** The November weighing
(`DESIGN_POSITION_UNIFICATION.md:352-383`) judged PPQN-resolution direction against a *"single
transient wrong-direction step"* and called it bounded and self-correcting — at most one quantised
step stale, corrected at the next crossing. That framing holds per reversal and misses what repeated
reversals do. Each direction change costs a PPQN step, and against a clock-mode twin that cost does
not cancel: it is a step of divergence per reversal, accumulating across a performance that scrubs
or turns often. Bounded per event is not bounded per session, and the mode-sync guarantee above is
what it accumulates against. That is the argument the November note did not have, and it is
independent of whether the blip is audible.

**Order, then.** Entry-side parity first, as its own change with `test_cross_mode_retrace` G4 as the
test that moves. Sample-rate sensing after, on the Phaseque shape already studied — raw
`sign(delta)` per sample with the wrap-magnitude guard, no turnaround hysteresis unless our phase
source proves noisier than a clean CV.

---

## 6D. RULED 2026-12-17 — MID-PHRASE DIRECTION CHANGE STAYS IN PHASE DRIVE

> it seems we can allow change of direction mid phrase in phase drive as its unique feature

Enforcing monotonic phase — forward only within a phrase, reversal latched to the phrase boundary,
which is `PHASE_ENGINE_AUDIT.md`'s Option A — was proposed and **rejected**. The argument for it was
that it would close four open problems at once. Three of the four did not survive the evening:

- **Position drift.** Measured, not argued. `PhaseEngine::process` driven at 48 kHz against an
  independently integrated reference: error is flat at ~2.9e-8 from 10 reversals to 20,000, and the
  same order at zero reversals. It is FP rounding over 48,000 samples, not reversal cost.
  `prevContPhase += d` counts the true signed motion of every sample, so there is no detection
  *time* to accumulate — direction is a derived label, never an input to position. Dithering on a
  pulse boundary nets to exactly zero whether it is absorbed below the grid (0 events) or crosses
  it every sample (40,000 events, net move 0).
- **The hold model.** The claim was that `holdRemain`, a countdown, would burn down under scrubbing
  while position stood still. It does not: the Mode E jump path at `Monsoon.cpp:1485-1520` replays
  `executeMode` per crossed step *in the jump direction*, sets `setPhaseReverse` and
  `pe.setReverseActive` from the jump sign, and ticks the gate-pulse counter `PULSES_PER_STEP` times
  per replayed step expressly to keep *"the post-jump gate state aligned with the landing
  position"*. That was an inference drawn from two true facts without reading the path between them.
- **Avoiding sample-rate sensing.** Not a risk avoided; ZZC Phaseque ships it.

The fourth — giving phase an entry latch so the boundary law has something to attach to (F10) —
survives, but a phrase-boundary latch in phase mode was initially thought to require aligning to the
ramp's own wrap at 0V/10V, a patching constraint clock mode does not impose. That turns out not to
be forced either: `phaseStepFor` already derives the musical cycle position from the accumulator, so
a latch can key off the musical boundary without reference to voltage.

So mid-phrase reversal stays. It is what distinguishes phase drive from clock drive, the scrub
machinery to support it is already built and deliberate, and the cost of keeping it is bounded.

### The latch proposal (Rodney, 2026-12-17) — CORRECTED 2026-12-17

**This is not Absolute mode, and the first draft of this section was wrong to call it that.**
Rodney: *"Phase suggestion is not quite absolute mode because it is global transport. Merely the
idea that the global length and offset is used by clock and gate modes and we could link phase to it
also to solve the latch issue since phase has no other logical entry point other than 0v 10v."*

Absolute is a **row-level** addressing mode — a voice reading the full global phrase with its own
window reduced to a mask. This is a **transport-level** question: where the global phrase boundary
falls in phase space. Different tier, and conflating them is the same error as the abs2/abs3
conflation recorded in V3.

The proposal: 0–10V maps the full 32-step ring (the ring is exactly 32 — `kMaxPatternSteps`, and
`kMaskRing` is that same constant). The global transport's length and offset then bound a
sub-range — offset 20% of 32 = step 6.4 = 2V, length 60% = 19.2 steps, ending at step 25.6 = 8V —
and those bounds give phase a latch edge. Clock and gate already take their entry from the global
window; phase has no other logical entry point than the ramp's own 0V/10V extremes, which is a
patching constraint the other drivers do not carry.

**Most of the link already exists.** `setWindow(length, offset)` (`SequencerEngine.cpp:288`) writes
`cachedLength`, `cachedOffset`, `startStep`, `endStep` and a `windowMask` in one place, and
`phaseStepFor` reads `cachedLength` and `startStep` — so phase already derives its musical position
from the same global length and offset that clock and gate use. `isStepInWindow` already answers
"is this step inside the transport window". What is missing is only that nothing treats the
resulting phrase edge as the **latch** point, the way `reverseLatch_` treats the phrase wrap for
clock and gate.

**A warning from the first draft is withdrawn.** It said `phaseStepFor` uses `cachedLength` and
`startStep` *"but not `cachedOffset`"*, and called that the item most likely to cost real time.
Literally true and substantively wrong: `setWindow` sets `startStep = offset` alongside
`cachedOffset = offset`, so the offset is in the phase path under the other name, and the two cannot
drift apart through that setter. There is no offG asymmetry to resolve. (The only writer that
touches one without the others is the patch-load path, which restores `startStep` from JSON and
leaves the rest to the next `setWindow` — noted, not investigated.)

So the change is narrower than the first draft implied: no new addressing mode, no masking rule to
inherit, no retirement of `phaseStepFor`'s seating. Give the phase driver a latch at the window edge
it is already computing.

**Still open:** which edge, and under what direction. `startStep` and `endStep` are both materialised,
and a reversing transport arrives at the window from the other side — so whether the latch sits at
one edge, the other, or both depending on travel is not settled by anything above, and it is the
same question the boundary law answers for the other two tiers.

**Still true from the first draft:** the drift check and the snap must move together. Slice-2B says
they ask the same rule at the same resolution, and that the last structural disagreement at bar 2+
produced a per-sample re-snap strobe.

---

## 6E. SPAN MODE — WHAT 0–10V MEANS (recommended: span value, no park)

Discovered 2026-12-17 while working the latch question. Rodney: *"We never really thoroughly went
through this link before. My simple mental model was always 0 to 10v is 32 steps."*

### RECOMMENDATION (2026-12-17) — keep the span value, drop park, let overflow fold

**Make N settable, default Follow, and let `N > L` fold as `phaseStepFor` already does. Do not
build the park subsystem.**

What changes: one binding at `Monsoon.cpp:1059`, where `phase.patternLength = engine.cachedLength`
becomes a settable span with Follow as its default. **Follow is the default on merit, not for
continuity** — one sweep meaning one pass through the pattern is the conventional reading of a
phase input (ZZC Phaseque, and Bitwig's data lookups), and it is what someone patching a phasor
into a sequencer expects. Saved patches are not a consideration and must not become one
(CLAUDE.md: no backward compatibility for saved patches, and never shape a design around one).
What it buys is the one thing genuinely unavailable today — `N < L`, where a pattern takes `L / N` sweeps to
complete, which is ZZC's RESO and has no current equivalent. It needs no overflow rule at all,
because `N < L` cannot overflow. `N > L` folds for free.

**Why not park.** Three reasons, the first Rodney's and the strongest.

1. **It has no counterpart in the other two drivers.** Rodney: *"Neither clock mode nor gate mode is
   intended to dwell outside the transport range with transport not moving."* In clock and gate the
   window is a **fold bound** on a transport that always advances on an edge; nothing anywhere
   treats it as a region the transport can sit outside of, frozen. Park would invent a state unique
   to phase — and invent it in exactly the dimension this whole arc has been trying to unify. The
   boundary law, the latch and the direction product were all about making the three drivers agree.
   Park deliberately disagrees.

2. **Its main justification dissolved.** §6D argued phase has no transport-derived entry point, only
   the ramp's 0V/10V, and park's re-entry edge was going to supply one. But under stretch
   `PPB = 6 × cachedLength` and `phaseStepFor` seats at `startStep`, so contPhase 0 maps to the
   **first step of the window**. 0V is not an arbitrary electrical point that happens to be
   available — it already *is* the phrase boundary, by construction. The latch has had somewhere
   transport-meaningful to live all along. (That argument was mine, and several sections were built
   on top of it before I noticed.)

3. **Everything else it offers is generator-side, and cheaper there.** Fixed step duration
   regardless of pattern length is Ø Scaler. Offset relocating the boundary in voltage is a phase
   shift on the ramp. The burst-and-hold shape is Step Access against a 32-step window — patchable
   today, no code. Bitwig solves out-of-range at the generator precisely because the generator knows
   what it is emitting, while a receiver has to infer and refuse. Against that, park costs three
   coordinated sites in the part of the engine where Slice-2B records a per-sample re-snap strobe
   from this exact class of mistake.

**The experiment that could have reopened it came back against it.** Rodney ran Step Access in
Bitwig on 2026-12-17: it **cycles over the selected range and does not hold**. At Range 8 / Length 2
on a 1/8 timebase it wraps four times while the global phase cycles once over eight steps; on a
1/16 timebase, eight times. Its cycle period is `Length × timebase`, so it repeats `Range / Length`
times per global cycle. Fold is now confirmed by precedent as well as by cost, and **no shipping
module we have examined implements park at all**.

The analysis below is kept as written, including the park material, because the reasoning for
rejecting it is only legible beside what it was rejecting.

### What it does today, and that it was never decided

`PhaseEngine.hpp:230`: `const long PPB = (long)PULSES_PER_STEP * plen;` — pulses per full span
(phase 0→1) — with `Monsoon.cpp:1059` feeding `phase.patternLength = engine.cachedLength`.
`phaseStepFor` then seats the result at `startStep`.

So **one full 0–10V sweep spans exactly the active global length, and 0V is the window's first
step**. Phase voltage means a *fraction of the phrase*: 2V is 20% through the pattern whatever its
length. Out-of-range is unreachable — the ramp IS the window.

This was never ruled. The span was `plen`-based from the start; the PPQN_48 change converted the
units from sixteenths to steps and was explicitly bit-identical at 24. It is inherited, not chosen.
`DRIVING_PHASE_FROM_BITWIG.md` documents the user-facing consequence — one knob sweep advances one
bar — and the recipe there drives it from a transport-locked Bitwig **Phasor** at a ratio, which is
the stretch model end to end.

### The alternative

0–10V addresses the full 32-step ring (`kMaxPatternSteps`, and `kMaskRing` is that same constant);
global length and offset bound a sub-range of it. Step duration becomes fixed relative to the sweep,
and a window shorter than the ring leaves part of the sweep outside it — which is where
*"transport should not move"* (§6D) applies and only there.

**Rodney's offset case isolates the second axis.** Global length 32, offset 16: each step is
10/32 = 0.3125V, so the window starts at 5V exactly. At length 32 the window wraps the whole ring,
so nothing is out of range — the offset alone relocates the boundary, from 0V to 5V.

**This is why the span mode and the latch are the same question.** Under stretch the phrase boundary
is *always* at 0V, by construction, whatever the offset — which is exactly the "phase has no logical
entry point other than 0V/10V" problem §6D is trying to solve. Under the absolute map the boundary
lands where the transport puts it. The mode is what gives the latch a transport-derived home.

### PRIOR ART — BOTH METHODS SHIP, AND ONE HOST SHIPS BOTH

Checked against primary sources 2026-12-17 so the choice stays grounded rather than invented.

**ZZC Phaseque — stretch, with a ratio.** The precedent already studied for direction sensing. Its
Phase Clock mode takes 0–10V, and the docs say one phase period is *"scaled over the all pattern"* —
so the voltage places the playhead directly as a fraction of the pattern. Each of its 32 patterns
carries a RESO setting controlling how many phase cycles are needed to play it start to end, which
is `L / N` in our terms. So Phaseque spans the whole range `N ≤ L` and never offers an absolute step
address.

**Bitwig, the stretch end — Data lookup modules.** The Grid's Data category (Steps, Gates, Pitches,
Triggers) is described as lookup modules read by incoming phase, and phase itself is defined as a
unipolar signal from 0 to just below 1 for driving data lookup, with out-of-range input *wrapped*
into it rather than refused. A third-party Bitwig explainer states plainly that such a module
divides the device phase into equally spaced steps. **Sourcing caveat:** the equal-division wording
is from that explainer, not the official guide, which does not spell out how Steps divides phase.
Treat the direction as well-evidenced and the precise rule as secondary-sourced.

**Bitwig's Step Access — CORRECTED 2026-12-17, it is not the absolute model.** The docs describe a
transport-relative phase generator for reaching particular step ranges, with Range matched to the
length of the data being accessed, Length setting how many steps are reached and Offset the first
one. From the documentation alone this reads like absolute addressing with a sub-range, and an
earlier draft of this section said so. **Measured in Bitwig, it is not.** It cycles over the
selected range: Range 8 / Length 2 on a 1/8 timebase wraps four times while the global phase cycles
once over eight steps, and eight times on a 1/16 timebase. Its period is `Length × timebase`.

So Step Access is "cycle over this sub-range of the data at the transport-locked rate" — which is
the model Monsoon already implements with LOR plus stretch. Range exists to scale its output phase
into the lookup's coordinate space, not to make the voltage an absolute step address. The only real
difference is that Step Access derives its own period from the transport, where Monsoon takes
whatever ramp you feed it.

**What that settles, corrected.** Nothing we have examined ships the absolute model. ZZC Phaseque is
stretch with a ratio; both Bitwig paths — the Data lookups and Step Access — cycle. The earlier
claim in this section that "Bitwig ships both" was wrong, drawn from the documentation's vocabulary
rather than from behaviour.

**The anchor argument survives, narrowed.** Step Access still takes its origin from the transport
(bar 1, beat 1) rather than from a ramp's geometry, which is the point §6D reaches from "phase has
no other logical entry point than 0V/10V". That holds whether it cycles or parks — it is about where
the cycle is anchored, not about what happens past its end.

### The sub-phase tier IS affected — correction

A first pass claimed the sub-phase tier has no window of its own, so the choice could not apply to
it. Rodney: *"Since subphase relates to global transport it must be affected too."* Correct, and the
reason is in the model comment at `PhaseEngine.hpp:368`:

```
rF = regionSixteenths / patternLength      (the region as a span fraction)
```

The sub-phase's region is expressed as a **fraction of the transport span**, and `rF` is computed
from `PPB` at `:422`. Redefine the span and `rF` changes with it: at a 16-step pattern a bar-region
is the whole span today (`rF = 1`); against a 32-step ring it would be half (`rF = 0.5`). The
sub-phase does not need a window of its own to be affected — its coordinate is derived from the
transport's.

So this is **one mode, necessarily**, not a per-input switch. Not a design preference: the two tiers
share the span that the mode redefines.

(Had the tiers been independent, per-input would have been the consistent answer, since they already
compose by product — `dirT · dirS` — rather than by enforcement, matching §6B. They are not
independent here.)

### Proposed next step

A context menu option on Monsoon selecting the span mode, defaulting to Follow because that is the
conventional phase semantic — not because it preserves anything in flight. Still to decide before
it can be built: whether `phaseStepFor` branches or the
span constant alone changes; what the drift check does when the transport is parked outside the
window (§6D — it will otherwise re-snap every pulse); and whether `phase.phaseInMax`, which already
scales the unpatched PHASE knob sweep, interacts with either mode.

### THE OVERFLOW RULE IS A SECOND AXIS, NOT PART OF THE SPAN

Worked out 2026-12-17. With span N and transport length L:

| | behaviour | sweeps per pattern |
|---|---|---|
| **N < L** | the pattern needs several sweeps to complete | `L / N` |
| **N = L** | one sweep, one pass — today's Follow | 1 |
| **N > L** | the sweep addresses more steps than the window holds | see below |

`N < L` is exactly ZZC Phaseque's RESO, which is `L / N` — the number of phase cycles to play a
pattern start to end. Length 8 at N=4 takes two sweeps; length 32 at N=8 takes four.

**`N > L` has two valid readings and the earlier sections silently assumed one of them.**

- **Fold** — `absStep mod L`, which is what `phaseStepFor` does today. The window repeats `N / L`
  times inside one sweep. Length 8 at N=32 plays the eight steps four times across the ramp.
- **Park** — the absolute reading. The window plays once and the transport holds outside it.
  Length 8 at N=32 plays the eight steps in the first quarter of the ramp and freezes for the rest.

Same N, same L, two different instruments: a bar-locked ostinato against a burst-and-hold. So the
control is **a span N plus an overflow rule**, not one axis. That also tidies the earlier framing —
Follow is a *binding* on N under which overflow can never arise, and "absolute" is N=32 *plus*
park. Those were never a single stretch-to-absolute scale.

### IF IT BECOMES A CONTROL

**Stretch cannot be expressed as a number.** It is a binding — N tracks `cachedLength`, a variable.
A fixed value stops tracking the moment the window length changes. So the control needs a **Follow**
position alongside the discrete values, the same shape as V3's resync control (a tracking position
plus a count). "Absolute" then demotes from a mode to the value 32, which is only absolute because
it equals the ring: N=16 against a 16-step window is bit-identical to Follow.

**Values must be integers.** `PPB = (long)PULSES_PER_STEP * plen`, so a fractional N stops the step
grid landing on pulse boundaries. 1–32 is the natural range. Above 32 is mechanically available —
`patternLength` is never actually clamped, only documented as `1..kPatternLengthCap` — so N=64
works but contradicts a stated invariant. A short discrete list beats a free 1–32: a 33-position
control is unusable and most values are musically dead.

**Three possible surfaces.** A context-menu flag on the existing phase origin (cheapest, hidden
state). A separate `modeSelect` value (panel-visible, but `modeSelect == 2` is tested at eight sites
in `Monsoon.cpp` plus the `modeSelect != 1` tests, each needing an audit for whether it means
"phase" or "stretch phase" — and the history runs against it, since A/C, B/D and E/F were
deliberately collapsed into three origins). Or a span value, which makes the two modes two values
of one number and attaches the overflow rule to a condition (`N > L`) rather than a mode test.

### MODULATION CADENCE — N MUST LATCH

Not a preference; a hard constraint. `JUMP_PULSES = PULSES_PER_STEP`, and more than one step of
motion in a single sample is classified as a jump and routed to the replay path. Changing N changes
PPB, and `pulsePos = llround(prevContPhase * PPB)`, so position moves by `prevContPhase · ΔPPB`
instantly. N from 16 to 32 mid-sweep at phase 0.5 is 48 pulses — **eight steps in one sample**, over
the threshold, so the replay machinery fires and plays eight steps that never happened. Worst case,
1 → 32 late in a sweep, it is thirty-one.

So N latches at the phrase wrap, the site where `reverseLatch_` already commits — one commit site,
nothing landing mid-phrase, the same cadence as direction. Two riders: commit at the **old** N's
boundary and let the new N govern the next span (the boundary itself moves, so this is the same
shape as the reverse latch committing at the wrap computed under current state); and `rF` must
rescale in that same commit, or the two tiers disagree for a sample.

First slice should not be CV-modulatable at all — a stored value, latch proven, CV at phrase cadence
afterwards if it earns it. Per-step or sample-rate modulation of N should be ruled out permanently:
it is a structural parameter like pattern length, not a performance control.

### THE PARK RULE IS THREE SITES, NOT ONE

Surfaced by working N=32 against length 8. **The pulse stream does not stop during a park.** Phase
keeps moving, so `prevContPhase` advances, `pulsePos` advances and `stepEdge` fires — twenty-four
times across the dead zone in that example. Only the transport is refusing to follow. So "transport
should not move" cannot just freeze the position; it must also gate the step-edge dispatch, or the
parked step re-executes on every one of those edges.

Three sites, all keyed off the same `isStepInWindow` test, all landing together:

1. the position update — frozen outside the window;
2. the drift check — out-of-window must stop counting as a disagreement, or it re-snaps the
   transport outside its own window every pulse (§6D, and the strobe Slice-2B records);
3. the step-edge dispatch — gated, or the parked step retriggers.

**And the window can wrap.** `endStep = (offset + length - 1) & (kMaskRing - 1)`, so offset 20
length 20 gives steps 20–31 then 0–7. The `windowMask` handles that correctly, but the dead zone is
then in the **middle** of the ramp with the active regions at both ends — not the contiguous active
band the 2V–8V example suggests.

**Worked example, projected from the rule (not measured — the mode does not exist).** N=32 puts a
step at 10/32 = 0.3125V. Length 8, offset 0:

```
  0V   → 2.5V   steps 1–8      transport plays
  2.5V → 10V    steps 9–32     transport parked on step 8
  wrap → 0V     step 1         re-enters, plays 1–8 again
```

A quarter of the sweep plays, three quarters holds. Against Follow the same eight steps spread over
the whole ramp — so N=32 turns them into a burst at four times the speed followed by a hold. Offset
places that burst rather than changing it: offset 16 gives steps 17–24 at 5V–7.5V, so the burst
lands in the third quarter. Re-entry is a jump to the entry edge, not a resume — **and that jump is
the latch moment**, the transport-derived entry point §6D wants, which exists only because the
transport refused to follow the phase while it was outside.

### PPQN_48 UNDER THIS IDEA — A PRECONDITION, NOT A CONFLICT

Asked 2026-12-17 whether `CC_PROMPT_PPQN_48` still makes sense. It does, and more strongly than
"compatible".

Its decision 1 is that a step is 6 pulses, fixed, with the musical division derived from PPQN, and
its core change splits step-indexed computations (`PULSES_PER_STEP`) from musical-duration ones
(`PULSES_PER_SIXTEENTH`). A span counted in steps is step-indexed, so `PPB = 6N` is correct **by**
that rule.

It is a precondition because of what the old formula did. Span-in-steps used to work out to
`(ppqn/24) × plen`, so PPQN silently changed how many steps a sweep covers — the exact quantity N
is meant to own. Without the split, N and PPQN would both scale steps-per-sweep.

It is also what makes Rodney's original model PPQN-stable: *"phase range 192 on 24ppqn"* is
6 × 32 = 192 at **any** PPQN now. Under the old formula 32 steps at 48 PPQN would have been 384
pulses, and 192 held only at 24.

What PPQN still does in phase mode is narrower than it looks. It **drops out of step positioning
entirely** — `PPB = 6N` and `absStep = pulsePos / 6`, so the 6 cancels and the transport sits at
`contPhase · N` with no PPQN term. It does not affect where the playhead is or how fast it moves;
the ramp and N settle that between them. It sets the musical value a step represents (a 16th at 24,
a 32nd at 48 — the prompt's own title) and it scales `rF` so the sub-phase region keeps its musical
width against whatever span N defines. Both are correct uses under the split.

**What needs updating is the binding, not the decision.** The comment calls the span "the ACTIVE
pattern length in STEPS" and `Monsoon.cpp:1059` makes that true by assignment. That identity is
precisely what N breaks; the 6-pulse decision underneath is untouched.

### Sub-phase design authority (for reference)

- `PHASE_TIER_SYSTEM_IDEA.md` — IDEA 2, the decided model
- `CC_PROMPT_PHASE_TIER.md` — Stage 2, the build spec
- `PHASE_TIER_PLAN.md` — the implementation map
- `PHASE_POSITION_SPAN_SPEC.md`, `PHASE_DISTRIBUTION_SPEC.md` — span and distribution

---

## 7. SUGGESTED ORDER

Each with a reproduce-first test, failing before and passing after, per CLAUDE.md.

1. **F4, the Macro gate.** Smallest, most audible, no law change. Move the per-voice direction push
   out from behind the East/poly gates, or make the Macro tier push the per-voice plane itself.
   Test: with no East and no poly expander, a Macro global direction of Reverse reaches
   `effectiveLaneLor(v, lane).d` for every voice and lane.
2. **F1, Follow.** Make the engine call `isIdentityCycle` instead of its own predicate, so a reversed
   or bouncing Follow row stops taking the pass-through arm. Watch for the side effect: the mapped arm
   also re-anchors, which Follow is defined not to do, so this may need the §6 split first. Test:
   the §3.1 Follow row.
3. **F2 / F3, the coordinate.** The §6 change, once ruled on. Test: the full §3.2 matrix as a gate,
   plus the voice-pendulum composition rows.
4. **F5.** Split `laneFlipQuant` per level, which is C3 proper. Only worth doing after 1-3, since it
   is the cadence half and these are the law half.
5. **F6 / F7.** Correct the stale comment; trace the VARIATION reader.

Nothing here is Rack-verifiable from this side. Every item needs a feel-test, and the two that will
change audible behaviour on existing patches are 2 and 3.

---

## APPENDIX A — the measurement harness

Reproducible from the repo root. Not wired into `run_all.sh` deliberately: a gate here would pin
today's behaviour, and the fix comes with its own pins.

```
g++ -std=c++20 -msse4.1 -mavx -ffp-contract=off -D_GLIBCXX_ASSERTIONS \
    -Itest -Isrc -Isrc/tuning -Isrc/dsp -Isrc/dsp/engines -Isrc/dsp/gates \
    -Isrc/dsp/managers -Isrc/ui -I$RACK_DIR/dep/include -I/path/to/simde \
    -o /tmp/matrix matrix.cpp \
    src/dsp/engines/SequencerEngine.cpp src/dsp/gates/GateState.cpp \
    src/dsp/engines/PatternEngine.cpp src/dsp/engines/ClockEngine.cpp
```

Setup per cell:

```cpp
SE eng; eng.reset();
eng.numPolyVoices = 4;
eng.setMacroCycleMode(mode);
for (int vv = 0; vv < 16; ++vv) eng.setVoiceCycleMode(vv, mode);
eng.macroVoiceLor_[SE::LOR_LEN] = voiceLen;
eng.macroVoiceLor_[SE::LOR_OFF] = 0;
eng.macroVoiceLor_[SE::LOR_ROT] = 0;
eng.macroVoiceLorDir_ = voiceDir;                              // the VOICE's direction
eng.polyLORRef(VoiceResolver::slot(V), LaneId{SE::PL_MELODY}, SE::LOR_LEN) = laneLen;
eng.voiceDirLatch_.seed(VoiceResolver::slot(V).v, LANE, laneDir);   // the LANE's direction
for (int t = 0; t < steps; ++t) {
    eng.advancePlayhead(1, nullptr);
    pos.push_back(eng.laneTickV_[VoiceResolver::slot(V).v][LANE]);
}
```

Two traps that cost me a pass each:

- `numPolyVoices` defaults to **0**, and the lane recompute loop is
  `for (int v = 1; v <= numPolyVoices; ++v)` (`.cpp:1620`). With the default, every lane reads
  STATIC and the matrix is meaningless.
- `cachedLength` defaults to **32**. In Phrase and Follow, `phraseWindow_` rewrites the voice window
  to the transport's, so an authored `voiceLen` of 16 is silently replaced by 32 and the period
  inequality in §3.3 changes under you. Only Custom uses the authored value. Print the resolved
  window with `effectiveVoiceLor` before trusting any row.

`seed()` sets pending and committed together (`LatchCell.hpp:144, 177`), which is what makes a
direction visible without waiting for a commit edge.
