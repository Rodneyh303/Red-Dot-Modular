# CC prompt — reverse mode for the CLOCK and GATE timing origins

Branch: `fix/ca5-walkkey-gate` (prompts) → engine work on a fix branch off it. COORDINATE
with the legato-tie work: gate reverse edits `executeModeB`/`executeModeBSubdivided`, the SAME
functions the tie work touches — land this AFTER the tie work merges, or rebase carefully.
Rack behaviour is Rodney's feel-test; the traversal/determinism below is Rack-free testable
(compile against the engine with `CPLUS_INCLUDE_PATH=/home/claude/simde`).

## The mode model (Rodney's correction, verified MonsoonModeController.cpp ~455-470)
There are THREE timing origins, cycled by the one MODE button (Clock-Gate-Phase):
  - CLOCK  = modeId 0, `executeModeA` ("Mode A")
  - GATE   = modeId 1, `executeModeB` ("Mode B")
  - PHASE  = modeId 2, `executeModeE` ("Mode C" to the user; `executeModeE` is just the phase
             origin's CODE PATH — a legacy name, NOT a separate user mode).
Q-MIX (generate vs quantise) is an AXIS engaged per step (beginQuantiserSource_), NOT a mode: the old
C/D/F "quantiser modes" are gone (MODE_COLLAPSE_6_TO_3 — "that timing origin with q-mix up"). So
reverse has to work for exactly two origins, CLOCK and GATE; PHASE already reverses.

## The mechanism that already exists (verify by reading, do not trust this text)
Two reverse axes, both wired TODAY for the PHASE origin and for neither clock nor gate:
1. WITHIN-DRAW PLAYHEAD TRAVERSAL — `executeModeA(rm, noteVal, in, int dir=+1)` passes `dir`
   to `advancePlayhead(dir)` (`dir<0` = reverse traversal within the pattern window,
   SequencerEngine.hpp:1816). The playhead walks the window backward: RETROGRADE.
2. DRAW-COUNTER REVERSE — `PatternEngine::setReverseActive(bool)`: the signed draw index steps
   −1 per boundary (regenerating the PREVIOUS draw) instead of +1. This is the scrub/canon axis.
The PHASE origin drives BOTH from `phase.reverse` (Monsoon.cpp ~1040-1053: `setPhaseReverse(eff)` +
`engine.pe.setReverseActive(eff)`); its code path `executeModeE` passes `phaseReverse ? -1 : +1` to
`executeModeA` (MonsoonModeController.cpp:330). So the phase origin is the working reference — REUSE
its plumbing; do NOT invent a second mechanism. (Note the phase path reuses `executeModeA` as its
executor, which is why the engine already honours `dir` — the clock origin just never passes it.)

## State today
- CLOCK origin: the ENGINE's `executeModeA` accepts `dir`, but `ModeController::executeModeA()`
  (line 337) calls it WITHOUT a dir → always +1. No reverse source, no `setReverseActive`.
- GATE origin: `executeModeB(gate1Rise, gate1High, noteVal, in)` and `executeModeBSubdivided(...)`
  take NO `dir` at all. Reverse needs an ENGINE signature change threading `dir` to
  `advancePlayhead`, plus the gate-specific subtleties below.

## Control source — RESOLVED (Rodney 2026-11-22, SUPERSEDES the earlier "dedicated expander")
Reverse lives on MONSOON ITSELF, as a new GATE 4 INPUT. Panel change (there is room — confirmed on the
panel): SHIFT THE OUTPUT GATES one column to the RIGHT; the slot the GATE output vacates becomes GATE 4
(`GATE4_INPUT`), sitting next to G3. G4 is ASSIGNABLE like G3 — reuse the existing Gate3 assignable-mod
infrastructure (the `Gate3Target` enum + `gate3Trig` Schmitt pattern, Monsoon.hpp ~698-704) — but the
ONLY target available now is REVERSE TOGGLE (for clock and gate modes). So: a G4 rising edge toggles the
reverse state; the assignable menu has one entry today, extensible later. No separate expander, no interim
param — the home is G4 on Monsoon. (The earlier Direction/Reverse-expander entry in GROUP_PANEL_INVENTORY.md
is retired.) Panel work (gate reposition + the G4 jack + the G4 assignable menu) is a Rack/feel-test item;
the port id for GATE4_INPUT is frozen once in the enum.

## Panel — ADDENDUM (Rodney 2026-12-01): a BUTTON and a PENDING LIGHT, like the dice
Because the cadence is phrase-boundary, the user needs to see that a flip is armed but has not
taken effect yet. So the panel gets a reverse BUTTON and a PENDING LIGHT alongside the G4 jack,
following the arm/consume pattern Change Alley already uses for TRUE-REV
(`MonsoonCantonment.hpp:179` — `armTrueReverse()` sets the pending latch and lights
`LIGHT_TRUE_REV`; the light is "cleared on consume (applyPendingTransforms syncs it from the
queue flag) — idempotent while lit, the CA rule").

So reverse has two equivalent arming sources, one latch, one light:
  - the BUTTON (momentary) — arms the pending flip
  - the G4 jack rising edge — arms the same flip, assignable as already specified
  - the LIGHT — lit while a flip is pending, cleared when the phrase boundary consumes it
### Second press — RESOLVED (Rodney 2026-12-01): it CANCELS. Reverse is a CYCLE, not an arm.

The family is the DirCell, the only other staged control the user cycles rather than fires:
`nxt = (((int)voiceDirLatch_.peek(pv, lane)) + d) % 4` — four presses return to the committed
direction. Two presses do the same over reverse's two states. Dice and CA's TRUE-REV are
deliberately NOT this; they are one-shot events that fire and are consumed, so arming twice is one
event and there is nothing to return to. `latchTrueReverse()` says so itself: *"idempotent —
arming while the request is pending changes nothing (one queued request, the lamp is the
affordance)."* Reverse is a persistent direction, which is why it cycles.

The cancel needs no new mechanism. Pending IS `staged != committed`, so cycling the staged value
back to the committed one leaves nothing pending and the light goes out — no second flag and no
clear path to forget. What shipped first computed the target from the COMMITTED state
(`armReverse(!reverseActive())`), so a second press re-staged the same target and the flip could
not be called off.

`SequencerEngine::cycleReverse()` is the one definition, so the button, G4 and any later source
cannot each compute the next value their own way (the Cantonment `latchRow` rule). `armReverse(bool)`
stays for staging a specific value, and is still idempotent for a given value.

### Lock — RESOLVED (Rodney 2026-12-01): reverse STAYS LIVE

`ReversePolicy::scopeLive` returns true; the flip commits at the wrap locked or not. Reverse is a
transport gesture, not generation shaping. `MonsoonLockManager` splits controls into LATCH (Spread,
Lor, Pins, BigFive, Reseed, Direction) and LIVE (Clock, Mute, Transpose); reverse touches no
probability array, it reverses the order a frozen pattern is read in, so it sits with Clock.
Per-lane `Direction` is LATCH because it changes which steps feed the read. The performing reason:
lock exists so you can play against a pattern you have committed to, and a locked pattern you
cannot reverse is a locked pattern you cannot perform with.

### Gate composition — RESOLVED (Rodney 2026-12-01): MIRROR, not override

Gate mode already had a per-rise direction — `decide()`'s sign, the probabilistic retrograde — so
reverse composes with it. Override (force BACKWARD regardless of `p`) would throw that away for as
long as reverse is on: bipolar Variation would stop affecting direction, agreeing with mirror only
at `p = +1` and deadening the knob everywhere else. `REPEAT -> REPEAT` is part of the ruling: a held
step has no direction to mirror, and mapping it to BACKWARD would change the rhythm of repeats
rather than their direction.

### Patch save — RESOLVED (Rodney 2026-12-01): NO

Committed reverse does not survive a save. Already the behaviour: `reverseLatch_` is a runtime
member and `MonsoonPersistenceManager` never touches it, matching Cantonment's own note that its
arm is *"runtime-only (like armed[] — a save never carries a request)."*

## Cadence — RESOLVED (Rodney 2026-11-22): PHRASE-BOUNDARY, not per-step
The toggle changes direction at the END OF THE CURRENT PHRASE, never mid-phrase. A G4 edge sets a PENDING
reverse flag; the actual flip (both `dir` and `setReverseActive`) commits at the next phrase boundary —
the SAME phrase-quantised promotion the engine already uses (`laneFlipQuant == LaneFlipQuant::Phrase` at
the wrap, SequencerEngine.cpp ~522). So mid-phrase the current direction runs to the wrap, then the new
phrase plays reversed. Rationale: a step-cadence flip would jolt and would break the draw retrace's
phrase alignment; a phrase-boundary flip keeps the draw axis coherent (the counter reverses cleanly at
the boundary the draw already rolls on).
(Flavour: a title-only song-nod to R.E.M. "Stand" fits the direction theme — no lyrics in the repo.)

RESOLVED (Rodney 2026-11-22) — the DRAW AXIS acts EXACTLY like phase reverse: the control sets BOTH
axes, `setReverseActive(rev)` AND the `dir` passed to the executor. Verified: `rhythmDrawDir()`/
`melodyDrawDir()`/`qmixDrawDir()` use `reverseActive ? -1 : +1`, and `advance*Draw` steps the counter
by it (PatternEngine.hpp ~936-951). So reverse makes the draw counter step −1 per boundary,
REGENERATING THE PREVIOUS DRAW — "forward becomes last draw backwards next": the draw sequence is
retraced, not just the within-draw playhead. Identical to what the phase origin already does (same
`setReverseActive`), so clock/gate reverse is behaviourally the same as phase on the draw axis — no new
draw logic, wire the same call. The Gaussian-copula reversibility makes the retrace exact (forward then
an equal reverse returns to the same draw state); pin it in a test.

## Clock (Mode A) — the small half
- Add a reverse source (per the decision) read in the controller; pass `rev ? -1 : +1` as `dir` to
  `engine.executeModeA(...)` in `ModeController::executeModeA()`; call `engine.pe.setReverseActive(rev)`
  where the phase path does (so the draw axis matches). Keep forward bit-identical when rev=false.

## Gate (Mode B) — the engine half
- Thread `int dir=+1` through `executeModeB` and `executeModeBSubdivided` to `advancePlayhead(dir)`.
- SUBTLETIES to get right (each a test): the BOUNDARY INTERRUPT clear-at-wrap (executeModeA/B comment
  ~2344/2490) must fire at the reverse wrap (window start, not end); the SUBGATE ratchet/ghost edge
  streams walk the SHARED playhead (executeModeBSubdivided) — in reverse they must step it backward
  consistently (the ratchet advance −1, the ghost in-gap read mirrored); `legatoCheckpointOnFall`
  (the fall advanced one step — SequencerEngine.hpp:286) must advance in the reverse direction; the
  per-voice STEP-ADVANCE net offset (advanceOffset_) composes with reverse. Gate mode is externally
  clocked, so "reverse" = each external gate edge advances the READ backward through the pattern,
  time still moving forward.

## Tests (failing first where the behaviour is absent; Rack-free; register in run_all.sh)
Engine-level (compile against SequencerEngine/PatternEngine; the forward path is the oracle):
1. CLOCK retrograde: N forward steps capture the read sequence; N reverse steps (dir=-1 from the same
   seed/window) read that sequence REVERSED; a full reverse lap returns the playhead to the start.
   (The engine supports dir=-1 already — this pins it as the spec and proves the clock engine half;
   the controller wiring is then the only clock gap.)
2. DRAW RETRACE (the draw axis, phase-equal): with setReverseActive(true) the draw counter steps -1
   per boundary — the PREVIOUS draw regenerates. Forward k boundaries then reverse k boundaries returns
   the draw counters (rhythm/melody/qmix) AND the slewed buffers to the starting draw state, bitwise
   (the copula reversibility). Clock and gate origins both; byte-equal to the phase origin's reverse on
   the same seed.
2. CLOCK reverse determinism (canon tie-in): a forward engine and a reverse engine, same seed/length,
   produce MIRRORED reads — ties to CC_PROMPT_SCRUB32_BIDIR_SLEW_PHRASE test 1 (the counter-offset mirror) and the
   crab-canon use.
3. GATE retrograde: executeModeB with dir=-1, each simulated gate rise reads one step backward; the
   reverse read sequence == the forward sequence reversed; the boundary interrupt clears at the reverse
   wrap. Fails today (no dir param) — the reproduce-first compile failure, then green.
4. GATE SUBDIVIDED reverse: a ratchet edge and a ghost edge in reverse walk the shared playhead
   backward correctly (the subgate streams stay consistent); legato checkpoint-on-fall reverses.
5. Forward bit-identity: rev=false everywhere is byte-identical to today (the whole battery + a
   targeted golden). The DEFAULT must not move.
Mutation: gate dir not threaded to advancePlayhead → test 3 fails; boundary interrupt keyed to the
forward wrap only → the reverse-wrap gate-clear test fails; setReverseActive not called for clock →
test 2 (draw-axis mirror) fails.

## PROGRESS (2026-12-01)

**Verified against the code, as this prompt asks.** Every state claim above still holds:
`executeModeA(rm, noteVal, in, int dir = +1)` accepts `dir`; `ModeController::executeModeA()`
(now `:389`, was `:337`) calls it without one; `executeModeE` (`:373`) passes
`phaseReverse ? -1 : +1`; `executeModeB`/`executeModeBSubdivided` take no `dir`.

**The coordination warning at the top is now stale, in a good way.** `fix/ca5-walkkey-gate`
has 34 unmerged commits, but its engine diff touches `executeStep`, `quantize` and
`executePolyVoice` — NOT `executeModeB`/`executeModeBSubdivided`. Gate reverse will not
collide with the tie work as it currently stands.

**One correction to the mechanism this prompt describes.** The retrace is credited to "the
Gaussian-copula reversibility (forward then an equal reverse returns to the same draw
state)". Reading the draw path, it is simpler and stronger than that: a draw's Philox base is
`(uint64_t)(rhythmDrawCtr) * DRAW_CHUNK + rhythmCursor++` (`PatternEngine.hpp:1159`) and the
counter is signed. Draw content is a pure function of an ADDRESSABLE counter, so stepping
back to counter k regenerates draw k because it *is* draw k — no inversion is involved, and
the route taken to get there does not matter. That is a better guarantee than reversibility:
it holds even if forward and reverse runs differ in length or are interleaved with scrubs.
Pinned explicitly, since it is the property the whole feature leans on.

**Done — spec tests 1, 2 and 5's engine half** (`test/test_clock_gate_reverse.cpp`, 40 checks):
- CLOCK retrograde: `dir=-1` steps the read one cell BACKWARD through the ring on 15 of 15
  consecutive reads, and a full reverse lap returns the playhead to its start. The forward
  run is asserted to actually move first, so "reversed" is not vacuous.
- DRAW RETRACE: forward k draws then reverse k draws returns `rhythmDrawCtr` AND every cell
  of the slewed buffer bit-identically, with a check that the forward k changed something.
  `setReverseActive(true)` is confirmed to make `rhythmDrawDir()` return −1.
- FORWARD BIT-IDENTITY: a defaulted `dir` and an explicit `+1` produce identical reads.

**Done — the GATE engine half** (step 1 below, landed): `int dir = +1` threaded through
`executeModeB` and `executeModeBSubdivided`. Spec tests 3 and 4 green, plus the gate half of 5.

THE RULING THIS NEEDED (the Report section asks for it). Gate mode ALREADY has a per-rise
direction — `decideStepAdvance_` returns `StepAdvance::decide`'s sign, the probabilistic
retrograde from CC_PROMPT_STEP_ADVANCE_CONSUMPTION, where `p < 0` walks the playhead backward
on that rise. This prompt was written as if gate traversal were forward-only, so a global
reverse has to COMPOSE with a per-rise one. The composition implemented is a MIRROR of the
decision: reverse turns FORWARD into BACKWARD and BACKWARD into FORWARD, and leaves REPEAT
alone because a held step has no direction. `StepAdvance::Decision`'s values ARE the direction
signs (BACKWARD = −1, REPEAT = 0, FORWARD = +1), so this is a multiply, and `StepAdvance::mirror`
carries it with four `static_assert`s including involution (mirror twice is identity).

Why mirror rather than override: at `p = +1` — the golden pin, FORWARD for every `u` — it
gives exactly this prompt's plain reading, every gate edge stepping the read backward. With a
bipolar `p` the wander is preserved and reflected, which keeps "ONE PLAYHEAD: the direction is
whatever THIS event's threshold sign gave" true in both modes. An override would silently
delete the probabilistic retrograde whenever reverse was armed. **Needs Rodney's confirmation.**

Mirroring the DECISION rather than the transport call is also what keeps it to one line per
function: the per-voice fold and `advancePlayhead` both key off the decision, so the subgate
ratchet and ghost streams inherit the reversal without either carrying its own reverse logic —
which answers this prompt's "subgate reverse semantics especially".

The seed advances (`!started()`) now honour `dir` too, so a sequence started in reverse enters
from the window's far end instead of stepping forward once first.

**NOT PINNABLE RACK-FREE — the reverse-wrap boundary interrupt** (spec test 3's second clause).
Measured, with the forward case as the control: the interrupt clears `gs.gateHeld` BEFORE the
step runs ("Applied before wasHeld capture") and the step re-arms it, so nothing is observable
after `executeModeB` returns — **zero observed clears FORWARD as well as reverse**, i.e. no
reverse asymmetry to catch. `wrapped`'s other consumers are the Phrase-quant direction commit
and the module-layer draw roll, and the draw counter does not move inside `executeModeB` in
either direction across two laps. `atPhraseEdge()` is `(netSteps_ % len) == 0`,
direction-agnostic by construction and documented as bit-identical on cold reverse. So this is
a FEEL-TEST: hold a note across a lap in reverse and listen for whether it re-articulates.
(My first attempt pinned the index crossing `0 -> 15` instead of the lap and "failed" — which
would have had me fixing an engine that was right.)

What IS pinned instead: one reverse lap returns to the starting cell, and the reverse walk
visits the forward walk's cells in mirror order (15 of 15).

**Done — the CONTROLLER WIRING** (step 2 below). The clock origin passes `rev ? -1 : +1` to
`engine.executeModeA`; both gate paths pass it to `executeModeB` / `executeModeBSubdivided`.

THE PENDING LATCH rides the CA1 skeleton rather than a hand-rolled flag:
`LatchedControl<ReversePolicy>` with `edge(ctx) = ctx.wrapped`, ticked at the SAME
post-advance site the Phrase-quant direction commit uses — one edge definition, one commit
site, so an armed flip cannot land mid-phrase. `armReverse(bool)` stages,
`reverseActive()` reads the committed value, and `reversePending()` is
`peek(0) != read(0)` — which is exactly what the panel's PENDING LIGHT shows, and it goes
dark on its own when the boundary consumes the flip, with no separate clear to drift out of
step. Arming twice before the boundary is one flip (idempotent while pending, the CA rule).

ONE WRITER FOR THE DRAW AXIS, which needed fixing on the way. `Monsoon.cpp`'s clock/phase
block had `else { engine.pe.setReverseActive(false); }` — so in clock or gate mode it forced
the draw axis off every block, and a controller that also wrote it would have won or lost by
process() ordering. That else branch now reads `engine.reverseActive()`, and the controller
writes the draw axis NOT AT ALL: it only passes `dir`. The site picks its source by origin
(`phase.reverse` for phase, the latch otherwise). An ordering dependency there would not have
survived the next refactor.

Pinned (`test_clock_gate_reverse`, now 71 checks): arming does not flip immediately;
`reversePending()` is true between the arm and the wrap; a second arm is idempotent; 8 of 16
steps still has not committed; the wrap commits it; pending clears itself.

**Done — the PANEL** (step 3 below). Rodney, 2026-12-01: "Just use any spare spot on the
panel. We made it wider recently for scrub knobs. We make it functional now, pretty later."
So the gate-reposition this prompt specified is NOT done and is not needed — the three new
controls went into the free band on the right, below the MA-depth knobs from the scrub work:

| anchor | cx, cy | note |
|---|---|---|
| `input_GATE4_INPUT` | 670.28, 310.04 | the jack row's free right end, under DEPTH R |
| `param_REVERSE_PARAM` | 705.71, 310.04 | aligned to the DEPTH M column |
| `light_REVERSE_PENDING_LIGHT` | 705.71, 327.76 | 17.72 below its button — the RUN_GATE convention |

Verified free before placing: nothing in the panel occupies x > 600 with cy > 280. Added to
BOTH `Monsoon_panel_dark_monsoon.svg` and `Monsoon_panel_light_monsoon.svg` (97 → 100 anchors
each), with matching `bindInput`/`bindParam`/`bindLight` and G4/REV labels. Monsoon is not one
of the 13 modules in `audit_anchor_bind.py`, so that gate does not cover these — checked by
hand instead: each id present in both SVGs and bound in the widget.

GEOMETRY IS PROVISIONAL, IDS ARE NOT. `REVERSE_PARAM`, `GATE4_INPUT` and
`REVERSE_PENDING_LIGHT` are appended before their `NUM_*` and frozen, the same discipline the
DEPTH params' own comment states, because saved patches carry ids.

ARMING: both sources call `engine.armReverse(!engine.reverseActive())`, which is naturally
idempotent — pressing twice before the wrap stages the same value twice, so it is one flip
(the CA TRUE-REV rule). The arm is deliberately MODE-AGNOSTIC: the phase origin has its own
reverse source, so arming while in phase mode just leaves a staged value that applies when
the user returns to clock or gate. The light reads `engine.reversePending()` in
`UIManager::updateDiceLights`, beside the dice lights it shares its shape with, at the same
dim-idle level.

**OPEN, flagged not invented:**
- **Does a second press CANCEL a pending flip?** Currently no — idempotent, like CA's
  TRUE-REV. Cancelling would be `armReverse(reverseActive())`. The user can SEE the arm on the
  light, so cancelling is arguably right; CA's precedent says otherwise.
- **Should committed reverse PERSIST across a patch save?** Currently no: `REVERSE_PARAM` is a
  momentary, and the latch is engine state, so a reloaded patch starts forward. Defensible as
  transport state, but a patch saved mid-retrograde reopens playing forward.
- **Lock interaction** (from step 2): `ReversePolicy::scopeLive` returns true, so reverse
  commits at the wrap regardless of lock. Direction freezes under lock and flushes at unlock;
  reverse has no scope bit.

**Still to do:** nothing in this prompt's scope. The remaining items are the three rulings
above and Rodney's feel-tests: — thread `int dir = +1` through `executeModeB` and
   `executeModeBSubdivided` to `advancePlayhead`, with the four subtleties listed above
   (boundary-interrupt clear at the REVERSE wrap, subgate ratchet/ghost on the shared
   playhead, `legatoCheckpointOnFall` direction, `advanceOffset_` composition). Spec tests
   3 and 4. Rack-free testable.
- reverse in CLOCK mode: arm, hear the current phrase finish, the next one plays retrograde
- reverse in GATE mode: each external edge reads backward; with Variation bipolar, the wander
  mirrors rather than disappearing
- the boundary interrupt across a reverse lap (not pinnable Rack-free — see step 1)
- the pending light: lit on arm, dark at the wrap, one flip for two presses
- the G4 assignable menu still has no entries wired; REVERSE TOGGLE is the only target today
  and the jack arms it directly, so the menu is cosmetic until a second target exists.

## Report
Red/green, the control-source choice implemented, whether clock/gate reverse drives the draw counter,
and any gate subtlety that needed a ruling (subgate reverse semantics especially).
