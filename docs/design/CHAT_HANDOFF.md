# CHAT HANDOFF — read this first in a new chat
Purpose: get a fresh Claude productive on dot.modular WITHOUT re-explaining the project. The repo (code +
docs) is the durable memory; the chat is just the reasoning that produced them. When in doubt, CHECK THE
CODE — do not reason from a plausible story (hard-won lesson: a lying abstraction + plausible-but-wrong
narratives cost weeks; verify against code/tests, not vibes).

## WORKING MODEL (how Rodney and Claude work)
- THIS CHAT surface = HIGH-LEVEL ARCHITECTURE + design reasoning + writing CC prompts. Claude has repo
  access via git (token-based clone/commit/push); it reads code to ground answers and commits design docs.
- CLAUDE CODE (CC) = executes the plans/prompts this chat produces. CC is good at mechanical + TESTABLE
  work; it FAILS at behavioural bugs it can't verify (no Rack) and will confidently say "fixed" when not.
  So: give CC verifiable tasks with tests; Rodney feel-tests in Rack.
- Branch: MASTER is the live branch and the target for all PRs. `lane-expander-refactor` was the live
  branch when this doc was written; it is fully merged, STALE, and now DELETED from origin — do not base
  work on it. Cut feature/fix branches off master and open PRs INTO it; never push straight to master.
  CLAUDE.md carries the same rule and wins any disagreement with this doc. CI (GitHub Actions) builds
  Linux, Windows and macOS per PR.
- Repo: github.com/Rodneyh303/Red-Dot-Modular  (VCV Rack v2 plugin, C++).

## WHO RODNEY IS (for calibration, not flattery)
Quant finance (XVA), finance PhD + actuarial + maths, advanced C++ daily (adjoint AD). Deep probability/
numerics fluency — talk to him at that level (copulas, inverse-CDFs, PhiInv, conditioning are native).
Electronic musician; this is his instrument. Based in Singapore. Naming is Singapore geography (Straits,
Causeway, Raffles, Colonnades, Shophouse, Changi, Keppel, Fullerton, Sikit).

## WHAT THE INSTRUMENT IS (one paragraph)
dot.modular / Monsoon: a generative polyphonic sequencer built on a CORRELATIONAL randomness engine — a
GAUSSIAN COPULA couples voices (cross-voice = spread/CA) and time (temporal = SLEW, lag-1 corr r, signed
+/-), all REVERSIBLE (Philox-keyed, ~1e-15 round-trip -> scrub/reverse/offset). Plus microtonal tuning
authoring (Scala/.dmtune via Colonnades/Sikit/Duo), per-voice octave offsets (Straits), modulation
(Causeway). Positioning: "correlational randomness" — a 3rd category beyond subtractive (filter) and additive
(sum) randomness. Layered + optional: usable as an "enhanced Melodicer" (Vermona HARDWARE, not Vult) with the
lid closed, deep underneath. "Music is math" — the math objects ARE the musical gestures.

## HOW TO ORIENT (don't read 180 docs)
Read in this order:
1. docs/design/00_VISION.md, LAUNCH_INTENT_AND_STORY.md, MODULE_NAMING_AND_ROADMAP.md, ROADMAP_SEQUENCING.md
   — vision + module map + sequence.
2. **docs/design/PLAYHEAD_REFERENCE.md** — for ANY position, sync or modulation-timing question:
   the modes as built, when the voice and probability lanes resync, and when each of the three
   modulation gates lands, all in playhead terms. It also lists where the built behaviour disagrees
   with a ruling, and which rulings are decided but not implemented. Read it BEFORE reasoning about
   sync from the engine source, or you will rediscover the step-vs-playhead confusion from scratch.
3. The CURRENT-FOCUS docs (below) for whatever Rodney is working on now.
4. Grep/read specific code when a detail matters. plans/Monsoon_plugin_codebase_familiarization.md helps.
Then just ask Rodney "what are we working on" — he'll point you.

## CURRENT STATE (updated 2026-12-02 — verify with git log AND git ls-remote)
*** EVERYTHING BELOW IS ON MASTER. There are no unmerged feature branches. ***
The 2026-10-18 "BRANCH REALITY" block is spent: `feat/dmcurve-widget-phase2`, `feat/dmcurve-phase2-5` and
`lane-expander-refactor` are all GONE from origin, and their content is on master. Verified in code, not
commit messages: `src/dsp/Distribution.hpp` declares 10 types with Mobius and LogitSigmoid present,
`MonotoneCurve::fromDistribution` exists, `WarpBank::serialize/parse` round-trip `editor.warp` in the
persistence manager, and the warp mirror + its display twin (`warpDisplayMix` -> `WarpBank::warpedValue`
-> `resolveWarpCell`) are live in the engine. So Phase 2, Phase 2.5 AND Phase 3 (warp integration) have
all shipped. Suite: `CPATH=/home/claude/simde bash test/run_all.sh` — 202 suites green, plus five gates
(anchor/bind, array-guard, prob-view chokepoint, store-axis width, probmod vocabulary).

### 2026-12-03/04 — the automation question is SETTLED. Read AUTOMATION_PARAM_BUDGET.md
Measured in Bitwig against Rack Pro 2.6.6, not reasoned about. The short version, so a new chat
does not re-derive it:
- The host param pool is **1024 slots, shared across the Rack instance**, and overflow is a
  CLIFF — a module past the ceiling exports NOTHING.
- **Rack Pro writes `params[]` without going through `ParamQuantity::setValue`.** The probe on
  Sands Fold came back BYPASS. So a store-backed value **cannot** be reached by DAW automation,
  whatever you do to the quantity. There is no interception trick.
- `engine::ParamHandle` is `{moduleId, paramId, module}`, so MIDI-Map, MIDI-CC and every
  Stoermelder mapper can only target a **declared paramId** too. Store-backed knobs are
  invisible to every mapping route, of which a DAW is only one. That bites harder than
  the DAW case for a live rig.
- `config()` sizes `params[]` AND `paramQuantities[]` together and Rack Pro exports one slot per
  SLOT, not per quantity — so ids a module reserves but never configures export as nameless
  entries. Monsoon was shipping 90 of them; fixed by `MONSOON_OWN_PARAMS` (49 exported now, was
  139 declared), gated by `test/lint_monsoon_param_export.py`.
- Straits at its target of 14 panels x 16 + ~10 base is **234**, and Rodney wants multiple
  Monsoons. All-real-params is 283/rig, so the 4th rig goes over the cliff. That killed the
  all-real-params plan.

Six decisions came out of it, all frozen once built because `config()` runs once: Straits'
16-knob panels store-backed (all 14), the base's ~10 real, ONE pool of 64 on Monsoon (not per
module — every store-backed control already resolves to Monsoon's `EditorState`) that POLLS
`params[]` rather than intercepting writes, the Micro's weight faders staying real params, the
Micro's cents moving to the store with tuning changed by Shophouse Micro scene, and one slot
kept spare for a scene-morph. The doc carries the arithmetic, the rejected alternatives and the
open ends (the mapping UI is undesigned; Sikit is not costed).

### 2026-12-01/02 — the CA (Concept ODR) arc, CA1 through CA11, ALL CLOSED
Rodney's directive that started it: *"Why is mono in this code still getting special treatment and own code
paths? … I am so tired of waiting for engine work to finish due to constant odr dry violations and
unjustified special paths, even after I ask for an audit."* `docs/design/CONCEPT_ODR_AUDIT.md` is the
record; each entry says what the duplicated CONCEPT was, what it cost, and what pins it now. Worth reading
before any engine work, because four of the eleven are shapes a duplication audit structurally cannot see:

- Width arithmetic (CA8): `editor.laneDir` was `float[96]` strided `v*6` while `NUM_STRANDS` had gone to 7,
  so lane 6 read the NEXT voice's cell and at v=15 ran past the array. Plus a second defect in the same
  store: the dir-mod writer passed the POLY-BANK index into a voiceSlot-indexed store, so cycling V2's
  direction wrote V1's row. Index math now lives once in `src/dsp/LaneDirIndex.hpp`, and
  `test/lint_store_axis_width.py` checks all 16 lane-axis editor stores (it is WIRED now; it was not, and
  it failed on master for weeks).
- One number spelled twice with different values (CA11): the draw cache pruned by a stale local
  `SCRUB_K = 6` while the budget law said 32, so the ten deepest positions churned on every gather.
- Two stores for one quantity (CA7, last): the spread AMOUNT lived in `SequencerEngine::spread[16][7]`
  (row 0 only) and `PatternEngine::cachedPolySpread[16][7]` (rows 1..n only), with
  `effectiveProbability` branching on `v == 0`. One store now, row 0 = V1.
- Twelve literals for one ceiling (CA12): "max MA depth" was spelled in four places. `scrub::COPULA_K` is
  the one source and the ceiling went 64 -> 96 in a single constant.

### 2026-12-01/02 — scrub/depth pool, reverse mode, and persistence
- SCRUB POOL = `COPULA_K + SCRUB_K` = 128, margin 0. Depth detents {1,16,32,64,96} split it:
  K=96 -> +/-32, 64 -> +/-64, 32 -> +/-96, 16 -> +/-112, 1 -> +/-127. The depth DEFAULT stays 64, so an
  existing patch keeps its averaging and gains +/-64 of jog. `depthFromParam` snaps the read to a detent —
  before that nothing called `snapKToDetent` at all and the knob was continuous.
- CLOCK/GATE REVERSE MODE shipped: engine, wiring, panel (button + GATE4 + pending light). All four open
  rulings settled 2026-12-01 — a second press CANCELS (reverse is a 2-state CYCLE like the DirCell, not a
  one-shot arm like dice or CA's TRUE-REV); reverse STAYS LIVE under lock (it is transport, not generation
  shaping); gate composition is MIRROR not override; committed reverse does NOT survive a patch save.
- PERSISTENCE: the poly draw field is NO LONGER SAVED. `polyRhythm/Melody/OctaveRandom` (3 x 240 floats)
  held the post-everything final, and the load path already seeds Philox, re-applies `drawCtr` and calls
  `recomputeEffective*` full-field with no lock gate — so the rebuild overwrote every restored cell.
  `test_poly_dna_rebuild` pins that (poison all 720 cells, assert bit-identity after rebuild) and is what
  makes the deletion safe. Seven write-only `*Source` DNA arrays were deleted the same way.
- NO BACKWARD COMPATIBILITY FOR SAVED PATCHES is now a CLAUDE.md non-negotiable (Rodney 2026-12-01) and
  both legacy migration blocks are gone. Do not write migration paths or legacy index helpers.

RECENTLY DONE & VERIFIED:
- The "brutal war" is WON: V16 melody-bar flicker + a hidden spread-lane crossing bug both TERMINATED at
  root (cause: lying voice/lane conventions — polyBankIndex returned v-1 but was NAMED/commented as 0=V2).
  Eradicated on BOTH axes (voice: [16][16] storage + voiceSlot + polyBankIndex->polyVoiceSlot; lane:
  SpreadInterp/SpreadManager/MonsoonSandsManager now speak unified PL_* order). Guarded FOREVER by
  CONTRACT TESTS (test_voice_conventions.cpp — the thing that caught it statically after 6 failed CC
  rounds). Verified 3 ways: display + tests + output jacks. LESSON: verification is the bottleneck; the
  contract tests turned an unfixable Rack-only ghost into a static failure.
- Phase 1 of the distribution feature MERGED: Distribution.hpp (double-precision probability layer) +
  MonotoneCurve.hpp (PCHIP, double) + tests. See DISTRIBUTION_LAYER.md.
- Phase 2 (dmcurve editor widget) BUILT & delightful: square dual-axis CDF/PDF display, all distributions
  render (parametric + drawn), live param morphing, drag-to-edit, "convert parametric -> editable PCHIP".
  See DMCURVE_EDITOR.md.

## THE ACTIVE FEATURE — output-layer distribution WARPING (the fun current work)
The big idea (READ THESE if working on it): OUTPUT_LAYER_DISTRIBUTION_MAPPING.md (the core + warp purpose
+ warp per-lane scope), DISTRIBUTION_LAYER.md (the 8-dist palette + precision), DMCURVE_EDITOR.md (editor),
EFFECTIVE_DISTRIBUTION_VISUALISER.md (the visualiser).
Key settled decisions:
- Because the copula keeps the output UNIFORM(0,1) end-to-end (the invariant defended in the slew/mix war),
  the output is a clean substrate: apply any F^-1 (inverse-CDF) at the output to reshape the MARGINAL per
  lane, correlation- + reversibility-preserving (Sklar: monotone marginal transforms leave copula invariant).
- Edit the CDF directly (not F^-1); PDF = its slope; F^-1 derived by reflecting + re-fitting PCHIP. No LUT —
  direct eval at control rate.
- 8-dist palette (all tunable, all cheap/closed-form or PhiInv-based inverse, NO LUT): Power, Mobius,
  Triangular, Kumaraswamy, Logit-normal, Logit-sigmoid, Truncated-normal, Drawn(PCHIP). (Dropped Arcsine:
  no params. Dropped Bates/true-Beta/t-copula: need iterative inverse — Beta^-1 harder than PhiInv, fine
  only if amortizable to set-time, disqualifying in hot/reversible paths.)
- The Distribution interface IS a monotone [0,1]->[0,1] bijection (cdf=fwd, invCDF=inv, pdf=slope) -> stat
  distributions, warps, and drawn curves are ONE object.
- Scope — SETTLED 2026-10-18 BY PROOF (supersedes the old "add to all lanes, FEEL it, peel back" plan;
  no peel-back needed). WARP APPLIES TO EVERY LANE'S UNIFORM — one mechanism, uniformly applied — and the
  per-lane verdict FALLS OUT OF WHAT EACH CONSUMER DOES:
  * THRESHOLD/boolean consumers (rest, legato, accent, qmix, variation-in-gate-mode): {F^-1(U) < t} ==
    {U < F(t)} EXACTLY, so with a STATIC threshold warp is identically a knob move — same realisations
    step for step, and the JOINT law of a boolean pair is fixed by the two thresholds (so the "rest+legato
    emergent gap distribution" blind spot is EMPTY). Subgates test a FLAT threshold => E[count]=J*F(t):
    also a knob move. Under MODULATION it IS real (dP/dm = d*f(t) — the warp's PDF is the gain profile;
    affine is a strict subset of monotone) but is externally reachable by a poly-cable waveshaper EXCEPT
    per-voice. Ship that later as a RESPONSE CURVE on the modulation input, different name + UI location:
    a boolean lane has no distribution, it has a RATE.
  * FADER-MAPPED consumers (melody, octave): full marginal effect via faderMap . F^-1.
  * CV OUTS: the IRREDUCIBLE consumer — continuous, rank survives to the jack, no knob equivalent.
  Same uniform, two consumers, opposite verdicts: the redundancy was never a property of the LANE, only of
  the thresholding.
- Warp PURPOSE: melody = per-voice handle on polyphonic CHAOS<->ORDER (global warp ~= fader adjust); octave =
  distributional layer of a 4-layer octave stack (Straits offset / Causeway mod / warp / copula correlation)
  that answers the Melodicer "limited octave control" criticism.
- t-copula REJECTED (2026-10-18, real reason): not cost and not "unstable at high df" — HEAVY TAILS ARE
  INCOMPATIBLE WITH A SATURATING FIXED-GRID LUT. PhiLUT works because Phi saturates (clamp beyond |z|>=6,
  truncation error 2e-9). t_nu has polynomial tails: nu=3 gives P(T>6)~5e-3, so clamping makes ~1% of draws
  ATOMS at the rails — the exact pathology the strict-increase constraint designs out. Reaching 1e-7 needs
  |t|~200-300, which wrecks body resolution on a uniform grid. Also REJECTED: a Bernoulli comonotone "spike"
  regime (gives lambda=p exactly, but it's a TUTTI UNISON not graded co-extremity, it makes realised
  follower-follower rank corr = p+(1-p)rho^2 which BREAKS the exact-correlation headline claim, and it
  punches a hole in the MA structure the OU bridge and slew readout assume). If tutti hits are wanted,
  build them as an explicit MUSICAL feature applied AFTER the copula.
- MODULATION OF DISTRIBUTION PARAMS: IN (reversed — the old "no param modulation" scope was holding warp to
  a standard nothing else meets; Monsoon's reversibility covers the DRAW STREAM, not knob/CV state). theta
  LATCHED AT DRAW TIME (~112 evals/step; continuous between-draw tracking is a separate future MODE).
  Universal handle = warp DEPTH w: out = (1-w)*U + w*F^-1(U), monotone for all w, works on the WHOLE palette
  INCLUDING drawn curves. w is PER-VOICE (Macro-delegated default, Sands unlock), a LANE PARAM not curve
  data. LEVEL and MOD-SOURCE should unlock SEPARATELY (mod-source heterogeneity is what changes the copula
  class). w MUST be bipolar or per-voice attenuverted, or negative common-factor dependence is unreachable.
- Shared modulation makes the copula GENUINELY RICHER (one-factor/frailty mixture; Archimedean at r=0 with
  Power). lambda (tail dep) is STILL ZERO and is not reachable without atoms. Say "common-factor dependence"
  and "co-spiking at audible quantiles", NEVER "tail dependence". See OUTPUT_LAYER_DISTRIBUTION_MAPPING.md
  "MODULATED WARP IS A REAL COPULA CHANGE" + SESSION_LOG_2026-10-18.md sections 5-7.
- .dmcurve = JSON (consistent w/ .dmtune, shares the patch dataToJson schema). Distribution choice = patch
  state (no .dmdist file). Shipped defaults + user curves all .dmcurve.
STATUS 2026-12-02: Phases 2, 2.5 and 3 have ALL SHIPPED and are on master — warp is wired into the
lanes, the mirror and its display twin are live, and WarpBank round-trips through the patch. The design
decisions below are the settled record of WHY it is built this way; they are not a to-do list any more.
Treat the "NEXT"/"OUTSTANDING" phrasing anywhere below as historical unless git says otherwise.

PHASE 3 ARCHITECTURE — SETTLED 2026-10-18 (full reasoning: SESSION_LOG_2026-10-18.md + …-18b.md):
- STORAGE: warped_[16][7][16] MIRROR alongside random_ (the insertion seam is polyRandom() -> random_, the
  final post-everything uniform). UPDATED 2026-10-18b: the mirror holds the EFFECTIVE w-MIXTURE (one array,
  the single value BOTH engine and display read), NOT a separate full-warp array. Raw random_ is retained as
  the w=0 BASIS the mixture is built from. (This DROPS session-a's raw<->full-warp display toggle — see
  TIMING below — which removes the latched-vs-live hazard: there is only one value to show.) The LIVE-PREVIEW
  KEYSTONE still falls out (drag -> dirty -> rebuild -> Sands bars redistribute).
- TIMING (SETTLED 2026-10-18b, …-18b.md §2): DISPLAY rebuilds IMMEDIATELY on any curve/w edit and ALWAYS
  shows the effective w-mixture — NO raw↔warped toggle (it would show full-warp-at-w=1, a value not in
  effect = the plausible-wrong-display failure class). ENGINE latches w at DRAW TIME (step). Step is correct
  BY the phrase-boundary rule, not an exception: phrase boundary is reserved for items that break Sklar/
  uniformity per step; the w-mixture (1-w)·id+w·F^-1 is MONOTONE → Sklar-SAFE per step → step granularity.
  PROTECTED PROPERTY: sight leads sound by ONE STEP (edit→see instantly→hear next step). Do NOT quantise the
  display to the step "to sync" — that breaks the feel. w:1→0 IS the warp on/off (no separate mode switch =
  no second source of truth); continuous w gives a smooth uniform→warped morph.
- DOUBLE COMPUTE, FLOAT STORE. Exact double invCDF on the rebuild path — NO new numerical path, NO new LUT.
  (Do NOT borrow PhiInvFast: it's a 4097-entry binary search, plausibly SLOWER than the branch-light Acklam
  rational, and it exists for mix2 BIT-IDENTITY, not throughput.)
- WHY the mirror, not at-read: the project's OWN cacheability rule (GaussianCopula.hpp:37-46 — LUT for
  UNCACHEABLE hot callers, exact erfc for CACHED ones). The warp is a CACHED caller and the mirror IS that
  cache. Also single-source-of-truth: with at-read every consumer must REMEMBER to warp, and any site
  reading polyRandom() directly silently gets unwarped values while looking plausible — the polyBankIndex
  failure shape. (At-read is a legitimate alternative IF guarded by a contract test on every consumption site.)
- SCOPED DIRTY MASK, not a bool: Macro edit = one lane x delegating voices (<=256 cells, SKIP unlocked
  voices); Sands-east edit = one lane, one voice (16 cells). 1792 is the WHOLE array — pattern regeneration
  only, never a UI interaction.
- VISUALISER NEEDS FORWARD F, NOT INVERSIONS: P(bin k) = F(c_k) - F(c_{k-1}) at the fader boundaries, and it
  TELESCOPES (46 evals -> 45 masses). ~736 evals/frame worst case = ~0.35% of a core, so frame-rate
  modulation is affordable exactly, and a sampled-CDF LUT is actively WRONG for a modulated curve.
- LATCHED vs LIVE theta on the display: SHOW BOTH. Latched = solid bars (what's in effect), live = ghosted
  outline (what the next draw uses). The gap IS the information. Engine reads warped_ (latched); the
  visualiser path takes live theta and NEVER reads the mirror — crossing them = a plausible display of the
  wrong thing.
- OUTPUT-STAGE CLAMP: DEFERRED. On fader-mapped lanes a clamp is EXACTLY a fader setting (proved); on
  thresholded lanes a threshold shift; only the CV outs are irreducible. If ever built: AFFINE RANGE (no
  atoms, all claims intact) is the safe one; HARD CLAMP creates atoms. Params are LANE params, NOT .dmcurve.

UI ATTACHMENT — SETTLED 2026-10-18b (full detail: SESSION_LOG_2026-10-18b.md §7):
- EDITOR = a POPUP bound to the lane's LaneDist (Macro: lane; East: lane+voice). NOT per-cell bar editing
  (the deprecated per-cell code was unintentional, never used). THREE surfaces, each shows ONE thing: bars
  = engine output (on module), curve editor = authored F (popup), effective-distribution = warped marginal
  (SEPARATE visualiser module).
- WARP DISPLAY injection = ONE accessor: finalRandomByStrand (PatternEngine.hpp:419) feeds every bar AND
  the prob outs. Mirror holds the effective w-mixture → bars + CV outs + visualiser all read it. Prob outs
  carry the w-mix automatically.
- LAYOUT: DO NOT resize the probability bars. Insert columns LEFT (w-level, w-depth, w-mod jack, param1/2
  jack+attenuverter = 7 cols ≈63mm, BOTH panels) and RIGHT (Macro ONLY: w-mod-send, w-mod-tap ≈18mm).
  Full-size controls (no shrinking). Interim widths ~60HP east / ~74HP macro — accepted; subpanel exit later.
- SEND/TAP ALL ON MACRO, authored per-voice via Macro's TAB; East RECEIVES only (no East send/tap controls).
  macroTap[224] authored on Macro, read by East, never written by East — fold into the send-tap CC prompt.
- POPUP TRIGGER button near deleg/dir cells: Macro ALWAYS; East ONLY when lane delegated to East.
- GEOMETRY INTEGRITY = test/audit_anchor_bind.py (CI via run_all.sh, in the gate block after the suites):
  asserts every generator anchor has a widget bind + counts match SandsGrid constants. 13 migrated modules
  pass as of 2026-12-02 (was 4 — east/macro/keppel/causeway — when this was written). Width task = add
  anchors in panel_src gen + binds in widget + `counts` IN THE SAME COMMIT (the audit's one gap: a
  wrong/absent count is only caught if you added it). GOAL: migrate ALL panels eventually. Monsoon itself
  is still NOT migrated, so its panel anchors are hand-maintained in res/panels/Monsoon_panel_*.svg —
  anchors are `<circle id="..." cx cy r="3" fill="none" stroke="none"/>`, and both dark and light panels
  must gain the same ones.
- SUBPANELS (param mods' right long-term home) BLOCKED by the adjacency problem, which is NOT a bespoke
  bug — it is the GENERAL connection/binding problem the suite already has a LOCKED SPEC + partial
  migration for. See docs/design/CONNECTION_MODEL_MIGRATION_NOTE.md (added 2026-10-18b) and the spec
  CONNECTION_MODEL_SPEC.md. Short version: Rack has no API to forbid a user inserting a module between a
  host and its expanders/subpanels; the adjacency walk then breaks. The FIX is the id-pairing model
  (hostPairId, resolveFollowedT<Monsoon>, graceful unbind) — already built + tested as generic templates
  (ui/IntertropicalPairing.hpp), used by Lantern/Changi/MicroTuning/ChangeAlley, and being rolled out per
  CONNECTION_MODEL_SPEC §7 stages (1-2 appear DONE: segment-rule findMonsoonEitherSide + Monsoon.pairId;
  3-4 = explicit selection + CA primary = PENDING). The subpanel-loses-adjacency fix IS stage 3, not a
  new mechanism. NEW STRAITS has the SAME exposure (StraitsBase.cpp spawns lanes + tracks them by walking
  rightExpander — insert-between breaks it; StraitsLaneExpander.hpp). So: do NOT write a bespoke subpanel
  fix (it would be a 5th mechanism — exactly what the spec forbids). Warp modulation-tier → subpanel
  migration is GATED on connection-model stages 3-4 DONE *and* warp proven. Warp ships on WIDE PANELS now,
  independent of all this (prompts 01-04).

STILL OPEN — BLOCKS CC:
1. Distribution OWNERSHIP: ANSWERED 2026-10-18b (SESSION_LOG_2026-10-18b.md §1). NOT unique_ptr (allocates
   on the modulation control path) and NOT variant (wrecks the flat array). Split identity+params (per
   voice) from behaviour (not): store a FLAT POD `LaneDist{uint8_t kind; float p[4];} laneDist[112]` beside
   spread[112] — kind is a TAG, params ≤4 doubles, behaviour is a switch(kind) → the SAME closed-form math
   as Distribution.hpp exposed as free fns. Distribution.hpp STAYS as the authored/editor/set-time form;
   add a tested one-way `lower(const Distribution&)` at the engine-entry seam (same shape as macroBase→
   published-deltas). Drawn curves = index into a set-time PCHIP pool (not inline). Guard the lying-
   abstraction: ONE inline fn per curve shared by both the subclass and the switch; contract test
   lower(d).invCDF(u)==d.invCDF(u). Remaining = the CC build + tests, not a decision.
2. (CLOSED 2026-12-02) melodySource[16][16] was indeed write-only — and so were its six siblings
   (rhythm/variation/legato/accent/octave/qmix Source). All seven DELETED on Rodney's call: every
   reference in src/ and test/ was a write, a loader write, or a stride-walk checking the array's SHAPE
   and never a value. The mechanism they served (cache the draw before rotation/scramble) is superseded —
   draw content is a pure function of the draw counter now, so the pre-rotation value is re-derivable.
   THE SEAM QUESTION STANDS, just without a store attached: faders ARE a discrete inverse-CDF
   (widths = mass), so faderMap . F^-1 is where melody warp lands. PIN THAT SEAM BEFORE DESIGNING IT, and
   if it needs a pre-warp snapshot, re-derive one from the counter rather than reinstating a cache.
3. (CLOSED 2026-10-18b) Change Alley is a SEPARATE layer (latent-assignment operator; different files, no
   crossover). CA and w-modulation are INDEPENDENT dependence handles that COMPOSE; neither routes the
   other. (Session-a's "CA routes w's factor structure" claim WITHDRAWN.)

IMMEDIATE CC WORK — SHIPPED (verified 2026-12-02: `editor.macroTap[224]` exists with
`getMacroTap/setMacroTap((v*7 + lane)*2 + which)`, and the store-axis lint checks its width). Kept below as
the record of what the change was and why the per-voice tap forced publish-both-endpoints:
- docs/design/CC_PROMPT_per_voice_send_tap.md — fixed a REAL regression found by code-reading: the
  Macro→East SEND is per-voice (macroSend[448]) but the PRE/POST TAP is Macro-GLOBAL (globalTap[14]),
  forcing every receiving voice onto one tap. Fix = per-voice tap (macroTap[224]); the non-mechanical
  heart is that per-voice tap moves the choice DOWNSTREAM of the publish, so Macro must publish BOTH
  endpoints (macroPreDelta/macroPostDelta) and each voice lerps with its own tap. Hardens the publish-
  both-endpoints contract the w-send + per-param sends inherit. 4-assert contract test on SpreadResolver
  (confirmed compiles standalone). NB the tap is a CONTINUOUS lerp effAtt=1+(att-1)·tap, not a toggle.

## RECURRING HARD-WON PRINCIPLES (so you don't relearn them)
- VERIFY against code/tests, never a plausible narrative. (polyBankIndex lied; so did some of my design
  stories until Rodney caught them.) Check the code when in doubt.
- Keep the LAYERS distinct: base(knob) / correlation-intensity(slew+spread) / F^-1(marginal) / copula(the
  dependence we don't touch). Conflating them is where bugs AND confused reasoning hide.
- Perceptual questions (does it sound good) -> build cheap + FEEL, don't settle analytically. Reasoning sets
  the default, experience sets the verdict.
- "Tractable inverse or it's out" governs both distributions (closed-form/PhiInv or set-time LUT) and the
  copula (Gaussian's PhiInv, not t's Beta-inversion).
- Precision: the copula/PhiInv MATH layer is double (reversibility-critical, U_EPS 1e-12); storage is float;
  cast at the storage boundary. Distributions are double (siblings of PhiInv).
- CC can't verify behavioural/Rack things — give it tested/mechanical tasks; don't let it declare victory on
  feel. Rodney feel-tests.
- A DUPLICATION AUDIT CANNOT SEE EVERY ODR VIOLATION (learned the hard way across CA1-CA11, 2026-12-01/02).
  Reading for "the same code twice" found CA1-CA5. Four of the remaining six were invisible to that method
  because the duplicate was not a routine: one NUMBER spelled twice with different values (CA11), one
  number spelled with the wrong STRIDE (CA8), two CONSUMERS of one question (CA9), and a branch inside a
  single function (CA10). The method that found those was tracing one QUESTION to every site that answers
  it — "what spread amount applies here", "how wide is the lane axis" — and then checking the answers
  agree. Grep for the concept, not for the code.
- FILTERED OR TRUNCATED TOOL OUTPUT IS A LEAD, NOT A FINDING. Three wrong conclusions in one session came
  from a `grep` that dropped line-wrapped writes and a `diff` truncated at 40 lines. If a claim rests on
  filtered output, widen it before stating the claim.
- A LINT OR TEST THAT IS NOT WIRED INTO run_all.sh DOES NOT EXIST. Two gates sat passing-but-unwired
  (`lint_store_axis_width` failing on master, `lint_probmod_vocabulary` clean) while their findings were
  documented as enforced. Wire it in the same commit that writes it, or it is a comment.
- WRITE-ONLY STORES ROT QUIETLY. Seven `*Source` arrays and one whole `SequencerEngine::spread` array were
  written at control rate and read by nothing, each a superseded mechanism nothing was repointed away from.
  When a mechanism is replaced, delete the old store in the same change — a plausible-looking array that
  nothing reads is the raw material for the next lying abstraction.

- A SELF-CONSISTENT FRAME PRODUCES NO MISMATCH, SO MEASUREMENT CANNOT FIND IT (2026-12-17 — Rodney
  found the step-vs-playhead distinction; CC did not, across a whole day of measuring the right
  code). The UAS anchor had been reworked three times — edge, then entry-extreme, then rotation —
  and every fix was correct by its own lights. The tests passed, the code and the comments agreed
  with each other, and every expectation CC generated came out of the SAME framing the code used,
  so no number anywhere was wrong. The error was in what the words claimed: "the playhead is at the
  end of step 8 and playing step 1" cannot be true of a row travelling backward, because at that
  boundary going backward you have just left step 1 and are entering step 8. Rodney found it by
  stating the claim physically and noticing it was nonsense. Two rules follow.
  - REPEATED REWORK IN ONE PLACE IS DATA ABOUT THE FRAMING, not just project history. Three correct
    fixes to one anchor with the confusion still returning means the words are wrong, not the
    numbers. Read a file header's history of superseded laws as a symptom, not as background.
  - PROBES THAT REPORT CELLS CANNOT SEE BOUNDARIES. Every probe printed "which cell is read at step
    t", which makes "on cell R" and "at the boundary of R" indistinguishable. They only diverge
    under reverse or at non-zero rotation — and essentially every measurement in this repo before
    2026-12-17 used rotation 0 and forward, which is exactly where the distinction hides. Report
    playhead position and boundary crossings, and test the asymmetric cases first.

## NEXT MAIN FOCUS — THE FOLD MODEL: SANDS FIRST, THEN STRAITS (revised 2026-12-02 evening)

> **START HERE, 2026-12-05: `docs/design/CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE.md`.**
> The Sands bands were built by re-deriving each panel's control placement in mm. Four bugs
> followed, all the same cause: a band has no SVG anchors, so it sits outside
> `test/audit_anchor_bind.py`, the one check that turns a missing control into a build failure.
> That prompt is the restart — one `ControlSite` type, the band's coordinates become a
> transform of the panel's instead of a second copy, and the band comes back under the audit.
> It lists what to salvage from the arc and what to delete.
>
> **Steps 0 (#460) and 1a (#462) are done and merged.** Step 0 added `ControlSite.hpp`, the
> wiring recorder and six goldens, and deleted the band code and both fold models. Step 1a
> added `src/ui/SandsDistributionBuild.hpp` and the `kitResolve` seam in `SvgPanelKit.hpp`,
> and the Distribution standalone now runs on it, feel-tested.
>
> **Steps 0, 1a and 1b are merged (#460, #462, #464).** `ControlSite.hpp`, the wiring
> recorder and six goldens; `SandsDistributionBuild.hpp` and the `kitResolve` seam; the
> `FoldBand` class, the Distribution descriptor and `SandsFold` back, hosting one band.
>
> **The current task is PART TWO of `docs/design/CC_PROMPT_SANDS_STEP2_MACRO.md`** — the
> Macro descriptor, its editor feed, the band art, and the first two-band SandsFold.
> Part One is merged (#466): the Distribution panel is on SandsGrid's ladder, the Macro
> builder is extracted, and both builders now share one signature taking no module.
> Read that file's "What Part One changed" note before writing the descriptor.
>
> After this: the EastTierSurface retype (its own pass — see the NOT DONE note in
> `src/dsp/MacroTierSurface.hpp`), then the East host band and SandsEastFold, then the
> Sends band. Four tasks in all to finish both Sands fold modules.

Rodney, 2026-12-02: *"lets agree engine stable and complete enough fold model can be next main focus
not tonight, starting with straits."* So the engine arc closes here and panel/container work is the
next focus.

STRAITS IS THE DESTINATION BUT NOT THE FIRST GROUP TO FOLD. The "starting with Straits" call was made
before the port census and the de-param lint existed, so it was decided without the two numbers that
settle the order. With both now measured:

| group       | bands | blocked by de-param | the port union to freeze                                |
|-------------|-------|---------------------|---------------------------------------------------------|
| Sands Macro | 2     | 0 — all re-hostable | host 39 in / 7 out, Sends 0 (98 store knobs), Dist 56 in |
| Sands East  | 2     | 0 — all re-hostable | host 47 in / 7 out, Dist 56 in                            |
| Straits     | 6     | 4                   | host 9 in / 5 out, every knob panel 0                     |

The four blocked Straits bands are MonsoonStraitsExpander (11 param sites), StraitsLaneExpander (2),
Intertropical (1) and MonsoonCausewayPolyExpander (9) — each needs the container-owned-param vs
store-backed call from the DAW-automation ruling before it can be re-hosted. Straits' real difficulty
is its 224 per-voice knobs, not its ports: every Straits knob panel binds zero ports, so its union
freeze is nearly trivial and proves little.

Sands gives both challenges at once — a real port union AND a store-backed knob band already working
— with nothing blocked. So FOLD_CONTAINER_ARCHITECTURE.md's build order (step 3 Distribution + Macro,
step 4 Straits) stands as written; this section was the stale one.

Order: Sands Macro first (shortest real path — the Sends band already works as the spike, so the group
needs the Macro visual as host plus Distribution), then Sands East (reuses that same Distribution band,
which is what the "two groups for now" ruling actually needs tested), then Straits once the DAW subset
is settled.

Authority docs: FOLD_CONTAINER_ARCHITECTURE.md (the two reusable bases),
SEAMLESS_FOLD_PLAN.md (the rulings), GROUP_PANEL_INVENTORY.md (the classification — 1:1 association
folds, 1:many is an island), EXPANDER_INVENTORY_TESSERA_FOLD.md (mechanics verified against Tessera's
source, plus where we deliberately diverge).

ALREADY BUILT AND PINNED — do not rebuild these:
- SandsFold is the working spike (it re-hosts the 98 Sends knobs store-bound).
- Four Rack-free cores in `redDot::fold`, each with its own suite: FoldPanelWidthCore (clamp/snap),
  FoldBandSetCore (width from the enabled band set), FoldBandLayoutCore (band rects), FoldViewportCore
  (the Straits viewport). Plus test_fold_resize_adjacency, test_sands_fold_width, test_fold_undo_restore.
  Seven fold suites green.
- The Tessera-verified mechanics: applyWidth(hp) + right-screw reposition, setModulePosForce for row
  collision (public API), a right-edge resize handle snapping closed below the midpoint, panelHp
  persisted but CLAMPED on load.

NOT BUILT: `redDot::fold::ContainerModule` and `redDot::fold::ContainerWidget`. The namespace is real
and the four cores live in it, but the bases that COMPOSE them do not exist — so SandsFold is still
bespoke and every further container would be too. That is the work.

WHY STRAITS FIRST (checked, not assumed): FoldViewportCore was written FOR the Straits group panel —
its own header says the Straits subpanels exceed the HP cap, so the player picks an HP showing N
subpanels (1/2/4/6) — and it already composes with FoldBandSetCore as one interior band. Straits is
also the only group whose panels are ALL THREE already in the anchor/bind audit (straits_base,
straits_subgate_panel, straits_qmix_oct_panel), and its spawned panels declare no ports of their own,
so the declare-on-host rule is already half-true there. Most of the groundwork for one container is
Straits-shaped.

DAW AUTOMATION — RULED 2026-12-02: a deliberately chosen SUBSET is exposed, not the grid. Rack Pro
automates up to 1024 params per patch and the lane-axis editor stores alone are 1,925 cells, so the
per-voice x per-lane grid cannot be params and stays store-backed (CV-modulated via CvTerm, reachable
from a DAW through MIDI→CV). PERFORMANCE controls get real params on the host or the container — which
a container CAN declare itself, up front, exactly as it already must for ports. FOLD_CONTAINER_
ARCHITECTURE's old "no Rack params" claim overstated the constraint and is corrected there. Decide the
subset per band as each container is built; param IDs freeze once shipped.

THE PRECONDITION TO VERIFY BEFORE WRITING THE BASES — the DE-PARAM STORE LAW. The container only works
because the panels' controls are store-backed (placeStoreKnob into Monsoon's EditorState), not Rack
params on each panel's own Module: a control can then be drawn by ANY widget pointing at the same store,
with no persistence migration and no param-id juggling. FOLD_CONTAINER_ARCHITECTURE is blunt that if
these were Rack params the whole scheme would be impossible. That makes it a load-bearing invariant with
no gate on it, which is the exact shape of everything that rotted this session. FIRST TASK: a lint
asserting every control on a foldable panel is store-bound and no panel Module declares params of its
own — same family as lint_store_axis_width, and it either de-risks the bases or finds the thing that
would have broken the first fold. JACKS stay the exception (a port belongs to one Module): frozen union
port enum declared up front on the host, pop-out reveals already-declared port widgets.

## OUTSTANDING FEEL-TESTS (waiting on Rodney in Rack, as of 2026-12-02)
Claude cannot verify any of these headless. Listed so a new chat does not re-litigate them as open design.
- REVERSE MODE: phrase finishes then plays retrograde (clock mode); gate mode with bipolar Variation — the
  wander should be MIRRORED, not flattened into a straight retrograde, and repeats should stay repeats;
  the pending light; a second press inside one phrase cancelling the flip; reversing a LOCKED pattern;
  a held note across a reverse lap.
- SCRUB/DEPTH: a DEPTH knob landing on five stops rather than sliding; the jog range jumping with it
  (+/-32 at 96, 64 at 64, 96 at 32, 112 at 16, 127 at 1); a scrub position inside the new range surviving
  a depth change; whether MA 96 is musically worth it or just flattens; CPU at K=96 with 16 voices (the
  sandbox was too noisy to size it — `sumZ` reduces the FULL K at every depth, so the cost is real).
- laneDir: cycling V2's direction from a dir-mod CV and confirming V1's cell no longer moves with it;
  LEGATO direction on V16 sticking without disturbing another voice.
- PERSISTENCE: save mid-pattern, reload, poly voices back on the same draws — including LOCKED, and with
  a patch saved at MA depth 96.
- SPREAD: V1 spread unchanged after the CA7 store unification (Macro alone, East alone, both on a
  delegated lane); VAR/LEG spread reaching V2..V16 with Macro alone; East prob OUT ch1+ tracking the strip;
  East-only voice range strip followed by the engine.
- Older: Drift as default, retrace under Drift, the VAR/LEG position change, and #404's three panel controls.

### Done 2026-12-03/04, no longer outstanding
- The AUTOMATION PROBE on Sands Fold: answered BYPASS in Bitwig. Store-backed values are not
  reachable by DAW automation. See AUTOMATION_PARAM_BUDGET.md; do not re-run it.
- The 90 nameless export slots: Rodney read them off Bitwig's parameter list (about 30 named
  Monsoon controls, then 90 entries labelled only "dot.modular", then the dice/scrub/slew tail).
  Fixed and gated.

## TRANSITION NOTE
This is handoff #N — context keeps getting lost across chats despite the docs. The fix: docs ARE the memory;
this file is the index. When starting fresh, read 00_VISION + this file + the current-focus docs, confirm
state with `git log`, and ask Rodney what's current. Don't re-derive; read + verify.

AND VERIFY THIS FILE TOO. On 2026-12-02 it still said `lane-expander-refactor` was the live branch (it had
been merged, gone stale and been deleted), still told you to merge a dmcurve branch that no longer exists,
still listed per-voice send tap as shipping FIRST before any Phase 3 (both shipped), and still carried
anchor counts and a run_all.sh line number that had moved. CLAUDE.md is shorter, is auto-loaded, and wins
any disagreement with this file. When you find a stale claim here, FIX IT IN THE SAME SESSION — the cost of
this doc being wrong is a fresh Claude confidently building on it.
