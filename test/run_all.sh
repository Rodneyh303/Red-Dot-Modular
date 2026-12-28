#!/usr/bin/env bash
# run_all.sh — compile and run every standalone unit test, one command, from repo root
# or from test/. This script is the SOURCE OF TRUTH for each test's compile line: the
# per-file "Compile:" header comments drifted (six different -I conventions, undocumented
# companion .cpp requirements), so trust this over them. Add new tests to TESTS below.
#
# Usage:
#   test/run_all.sh            # run all, summary + nonzero exit on any failure
#   test/run_all.sh -v         # also echo each test's own stdout
#   test/run_all.sh gsstep     # run only tests whose name matches the filter
#
# Why companion sources: a few engine units are split .hpp/.cpp (GateState, PatternEngine,
# SequencerEngine), so their tests must LINK the matching .cpp. Header-only tests list none.
# test_MeloDicer is intentionally excluded — it needs the real Rack SDK header, not the
# test/ shim, so it only builds in the plugin tree.
set -u

# resolve repo root whether invoked from root or test/
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/.." && pwd)"
cd "$root"

# python for the anchor/bind audit: python3 (Linux/macOS) or python (MSYS2/Windows)
PYBIN="$(command -v python3 || command -v python || true)"

INCS="-Itest -Isrc -Isrc/tuning -Isrc/dsp -Isrc/dsp/engines -Isrc/dsp/gates -Isrc/dsp/managers -Isrc/ui"
# SIMDe (for the SIMD Philox compat test) lives in the Rack SDK's dep/include.
# Add it when RACK_DIR is set (CI sets it); tests not needing SIMDe are unaffected.
if [ -n "${RACK_DIR:-}" ] && [ -d "${RACK_DIR}/dep/include" ]; then
  INCS="$INCS -I${RACK_DIR}/dep/include"
elif [ -d "../../dep/include" ]; then
  INCS="$INCS -I../../dep/include"
fi
STD="-std=c++20"
# SSE4.1 for SIMD Philox (x86 only; arm64 uses SIMDe NEON emulation, no flag needed)
ARCHF=""
if [ "$(uname -m)" = "x86_64" ] || [ "$(uname -m)" = "i686" ] || [ "$(uname -m)" = "i386" ]; then
    ARCHF="-msse4.1 -mavx"   # SSE4.1 for Philox int ops, AVX1 for sumZ double _mm256 dot product
fi
STD="$STD $ARCHF"
# Match the plugin's deterministic-FP flags (Makefile DETERMINISTIC_FP) so bit-exact float tests
# (EXPECT_BITEQ in test_TuningTable etc.) hold across x86 and arm64. Without -ffp-contract=off, arm64
# (Mac) contracts (a*b)*c into an FMA that rounds differently from x86 -> last-bit diff -> false failure.
STD="$STD -ffp-contract=off"   # DECIDED: match Makefile DETERMINISTIC_FP — dropped reassoc guard (nil value), kept -ffp-contract=off (cross-platform FMA determinism; keeps bit-exact tests valid across x86/arm64)
STD="$STD -D_GLIBCXX_ASSERTIONS"   # CA5 lane addressing (CC_PROMPT_REVERSE_COMPLETIONS_THEN_CA5): span::operator[] is unchecked in C++20 — the bounds live in the test builds
# WINDOWS TEST STACK (CI fix): MinGW exes reserve a 1 MiB stack (Linux/macOS: 8 MiB).
# Several tests keep multiple engines ON THE STACK (SequencerEngine is ~0.4 MiB since the
# 2-slot z/xi cache), so a frame can exceed the reserve and __chkstk faults BEFORE main
# prints anything -- test_step_advance died this way on Windows CI only (bare RUNTIME FAIL,
# no output). 16 MiB reserve for TEST binaries only; the plugin is a DLL on Rack's threads
# and takes no flag from here.
case "$(uname -s)" in
  MINGW*|MSYS*|CYGWIN*) STD="$STD -Wl,--stack,16777216" ;;
esac
GS="src/dsp/gates/GateState.cpp"
PE="src/dsp/engines/PatternEngine.cpp"
SE="src/dsp/engines/SequencerEngine.cpp"
CE="src/dsp/engines/ClockEngine.cpp"

# name|companion sources (empty = header-only). Keep alphabetical.
TESTS=(
  "test_12tet_identity|$SE $GS $PE"
  "test_reverse_boundary_anchor|$SE $GS $PE $CE"   # Rodney 2026-12-16, the BOUNDARY LAW: "Start of R or end of R-1 is the voice playhead when the global playhead is at the start of its first step, any direction." R names a BOUNDARY, not a cell, so reverse enters R-1 while forward, pendulum and pingpong enter R. Replaces the cell-based UAS statement that CC_PROMPT_REVERSE_ANCHOR_OFFBYONE.md encoded as WalkRev::anchorBias() = 1 -- that bias made a reverse row read the retrograde ROTATED BY ONE (0,7,6,5,4,3,2,1 at L=8 R=0), so flipping a row to reverse did not play back what it played forward. All four policies are now 0 and anchorBias is a no-op. Gate 1 (retrograde) and gate 2 (the boundary) fail on the old constant, 12 checks; gates 3-5 are invariants that hold either way.
  "test_lane_anchor_range_edge|$SE $GS $PE $CE"   # Rodney 2026-12-17: the UAS anchor ruling (gap 1, forward)
  "test_lane_commit_range_edge|$SE $GS $PE $CE"   # GAP 3, 2026-12-26: the probability-lane commit fired at the voice ROTATION CELL where #540 put the lane re-anchor at the voice RANGE EDGE, so at any non-zero voice rotation the commit landed R_voice steps from the lane restart - the mid-lap commit the 2026-11-29c ruling was written to cure. Pins the INTENT (the commit IS the lane restart), not the landmark. Byte-identical at R == 0.
  "test_macro_display_seam|$SE $GS $PE $CE"   # Rodney, Rack 2026-12-15: "macro reverse mode not working ... for variation it plays outside its LOR range in forward and backwards mode". macroLaneDisplay took its L/O/R AND direction from the REPRESENTATIVE VOICE's row while the window beside it is drawn from macroLaneDisplayLor -- different stores, and a voice row is only written from globalDir when the lane is delegated to Macro AND East is present. So window and engine reversed and the playhead did not. Pins the agreement with the seam macroLaneDisplayLor's own comment already declares, plus that the display shares the engine's bounded modulus (#534 fixed only the engine's copy).
  "test_lane_seed_walk_period|$SE $GS $PE $CE"   # Rodney, Rack 2026-12-15: "pendulum/pingpong only work if the probability lane length is less than the voice lane length". laneSeed's bounded-global arm (s.len >= lenG) wrapped the walk coordinate by lenG, which is only safe for a walk PERIODIC IN ITS LENGTH -- Forward/Reverse. Pendulum is 2*(L-1) and PingPong 2*L, so the wrap truncated them to their outward leg and they played as PURE FORWARD on any lane at or past the global length. Drives the fix through its own decision point, SequencerEngine::boundedWalkModulus, so reverting the fix fails this. Guards: Forward/Reverse bit-identical under either bound at L=4,7,16,32; the short-lane arm that already worked keeps working.
  "test_follow_voice_direction|$SE $GS $PE $CE"   # F1, Rodney 2026-12-18: "So far I never saw ping pong or pendulum working for voice lane". A FOLLOW row discarded its direction outright - voiceRead_ never read the row LaneDir, so Reverse, Pendulum and PingPong were all pure forward. Follow is resync infinity so a bounce SPANS the window boundary; the walk needs an unwrapped tick. Forward is kept verbatim in its own arm. Section 3 pins, without endorsing, the open collision between the 2026-11-21 polymeter ruling and UAS V3 section 6B.
  "test_arming_gate_scan|"   # THE ONE arming-gate edge detector (dsp/ArmingGateScan.hpp), rack-free: per-channel rising edges, wrap-safe uint8 consumption, the 1-channel broadcast convention, and the disconnect-clears-level rule. Counts rather than sets a sticky bool, so a consumer slower than the scan does not lose a second rise -- which is the ordinary case at control rate with a frame-rate consumer, not a corner. Mutation-proven five ways 2026-12-15.
  "test_quantize_cold_memo|$SE $GS $PE"   # regression: quantize() COLD path (activeSemiCount==0, empty-scale/reset state) must write lastQuantOut, else the input-keyed memo serves the stale reset 0.0 to a repeated input. Found by CC during POLY_TIE_EMERGENT; fix 2026-11-22. Fails 4 before the fix
  "test_GateState|$GS"
  "test_continue_note|$GS"   # THE ONE JOIN - GateState::continueNote (the tie/legato collapse). The old join was TWO functions picked by the caller (extendHold / slideNote) and extendHold wrote NEITHER currentPitchV NOR lastSemitone, so a join classed Tie discarded the pitch it had just drawn - benign only because every caller happened to pair it with the strict same-degree-AND-octave test, a discipline not a property, and it had already broken once (the degree-only compare dropped the new octave; CC_PROMPT_POLY_TIE_EMERGENT). continueNote writes the drawn pitch/degree on EVERY path, DERIVES Tie-vs-Legato from the same predicate the action uses, and RETURNS it so no caller repeats the test. GATES: G1 always-writes (sub-epsilon tie still stores the drawn value BIT-EXACT; same-degree-new-octave slides AND lands; a one-cent retune slides - TIE_UNDER_MICROTONALITY; lastSemitone written so the NEXT compare is against the degree now sounding) - G2 the label emerges (returned == lastNoteType; == isSameAsHeld measured before the call over a 7-case table; degree equality required so a duplicate-pitch scale slides; the epsilon boundary both sides) - G3 a tie needs a HELD predecessor (a cold open with a matching pitch is Single and re-strikes; cold SETS the hold, held SUMS it) - G4 the LED rule from the SAME predicate (tie lights the fader for the SUMMED hold, slide for THIS note's dur only - the old pair had this right and a naive collapse would smear every fader in a legato run; isQuant routes to the green timer on both legs) - G5 the epsilon's two bounds (above 1e-7 V dust, below one cent by 8x; isSamePitch symmetric). MUTATIONS: M1 restore the omission (if (!tie) currentPitchV = pitchV) KILLED by G1a - the old split's behaviour is now a detectable mutant; M2 drop wasHeld from the predicate SURVIVED - STRUCTURAL, verified by reading back: tie is read ONLY inside if (wasHeld), so on a cold open it is computed and discarded and the Single label comes from the branch, not the predicate - no test can separate the two; the conjunct is kept as the guard that would matter if continueNote ever returned the bool instead of lastNoteType; M3 markSemi always dur KILLED by G4a; M4 markSemi always holdRemain KILLED by G4b; M5 if (!tie) lastSemitone = semitone SURVIVES and SHOULD - the predicate contains sem == lastSemitone, so the write is a provable no-op; kept unconditional so widening the predicate later cannot reintroduce the discard.
  "test_cross_mode_retrace|$SE $GS $PE $CE"   # driver-mode-AGNOSTIC retrace: fold(readCoord,len)==playedColumn in EVERY cell regardless of which driver advanced the counter (phase absStep accumulation vs clock/gate +/-1) AND across a mode change mid-journey. The off-by-one is raw-magnitude-only (origin: phasor-zero vs musical-entry); the FOLD is the invariant. G1 phase multi-cycle laps (abs 0..19 crosses the lap at 16) + clock-reverse handover; G2 phase FWD->phase REV->clock REV past the 0-wrap; G3 phase REV across 0-wrap -> clock FWD handover (direction survives); G4 phase and clock land the same column at step 5, raw differs by a whole-lap multiple. GROUND-TRUTH TODAY, SPEC for the one-counter version: the precondition the setWindow in-window re-seed waits on (three faces move onto ONE counter) - a regression here is the re-seed silently returning
  "test_continue_note|$GS"
  "test_latch_cell|"   # CA1 (CONCEPT_ODR_AUDIT) - the latched-at-boundary lifecycle as a SELF-FORCING control (redDot::LatchedControl<Policy> over LatchCell). The two bugs that bit were in the EDGE (double-commit: edge checked against a phase that moved between two sites; BUG 6: entry-phase vs landed-phase), so unifying only the copy would have caught neither. This owns the three things that make both classes unrepresentable: (1) the EDGE cadence is ONE definition per control (Policy::edge); (2) ONE commit entry (LatchedControl::tick, edge evaluated once before the sweep => single commit site); (3) committed storage reachable only via read()/commit(). BRIDGES (not yet wired into the engine - the reviewed step): G1 LaneDirPolicy over all 7 strands == a VERBATIM inline dirLive_ oracle, 100k-tick fuzz of (edit,quant,stepEdge,wrap,lock,scope); G2 LorLanePolicy == the refreshLorLatches oracle WITH the suspend||sticky hold, 100k fuzz. G1E pins the EDGE functions DIRECTLY: direction truth table (Phrase fires only on wrap - the BUG-6 guard), LOR edge = phraseEdge||unlockNow (unlock flush fires with no phrase edge), a no-edge control never commits. G3 commit precedence; G4 bank one-sweep. MUTATIONS killed: edge escapes the control (drop policy.edge gate) -> G1a; drop !held -> G2a; drop scopeLive -> G1a; copy-before-gate -> G1a; and the BUG-6 shape (Phrase edge keyed off entry phase c.stepEdge instead of landed c.wrapped) -> G1a + G1Ea + G1Ec.
  "test_fold_panel_width|"   # seamless-fold resize spike core (FoldPanelWidthCore.hpp): clamp/snap/min-content, saved-width decode never crashes, right anchor, neighbour shift
  "test_fold_resize_adjacency|$GS"   # fold resize keeps the row flush for grow AND shrink (the chain-break + shrink-gap feel-test): simulates setModulePosForce's contract and proves resizeNeighbourOrder/resizeSelfFirst land every push on empty space; G3 shows the legacy getModuleIds-order plan RED (grow cascades, shrink gaps)
  "test_subgate_mod_route|"   # dsp/SubgateModRouteCore.hpp: the 8 SG_MOD jacks on StraitsBase read TWO WAYS (Rodney 2026-12-02) - 1 channel drives the GLOBAL row exactly as before, 2+ drives channel == voice into the PER-VOICE plane. That plane (SubgateBank::ownDelta) was already built, resolved by subgateDisplayThreshold and watchdogged, but setSubgateOwnDelta had ZERO callers: the per-voice subgate knobs live on spawned panels and a spawned panel owns no ports, so nothing could feed it. The tail is SILENT, not a broadcast of ch0 - deliberately unlike Monsoon.cpp:362's quantiser-CV helper, because a delta is not a pitch and shifting the unsent voices would be invisible to the player. S6 pins EXCLUSIVITY (no channel count ever writes both planes), which the caller depends on since subgateDisplayThreshold ADDS the two. Independent double-precision oracle compared at float tolerance (a 1e-9 tolerance failed correct code on the first run); mutation-tested seven ways
  "test_fold_band_set|"   # SEAMLESS_FOLD_PLAN 2026-11-22 rulings (FoldBandSetCore.hpp): width DERIVED from the popped-out bands (sum of extents, order-independent, junk/negative extents are no-ops), snapped UP to the even HP grid anchored at kMinHp (the grid-anchor bug: clampHp(hp,hp) leaves odd HP odd — caught by an INDEPENDENT even-from-12 oracle), kMaxHp cap + bandWouldExceedCap pop-out refusal, edge-pinned ordering (jack panels outside, interior re-orderable, no jack between interiors — oracle = Left/Interior/Right stable partition), and removalNeedsGuard (block/warn iff cabled jack panel)
  "test_fold_band_layout|"   # CC_PROMPT_FOLD_SEAMLESS_DRAW §1-2 (FoldBandLayoutCore.hpp): bands TILE [0,totalPx] exactly (x0==0, x1==next.x0, last==total — no gap/overlap), the single flexible band absorbs the remainder (0-flexible -> last band absorbs; >1 -> first absorbs), interior dividers PIXEL-SNAPPED integer, titleFits conservative (no two titles overlap at min HP, a fitting title never passes its band), degenerate totals (zero/negative) defined no-crash. INDEPENDENT oracle (accumulate mins, remainder to flexible — never layoutBands). Mutation-proven: dropping the flexible remainder -> 429 failures
  "test_fold_viewport|"   # Straits group viewport (FoldViewportCore.hpp): show N subpanels (1/2/4/6), scroll across the rest. maxScroll=max(0,total-visible), clampScroll in [0,maxScroll], visibleRange covers the tail at the end, arrow enablement matches the clamped position, viewport HP snapped to the even grid, reclamp on visible-change keeps the left edge stable. Independent oracles; the forgot-minus-visible mutant fails 606 checks
  "test_sands_fold_width|"   # CC_PROMPT_FOLD_RESIZE_SPIKE (the WIDGET HALF) — the core EXTENSIONS the fold module needs + the saved-width law, INDEPENDENT ORACLES ONLY (never isAllowedHp — the doc's circularity note; the oracle recomputes the SPEC: a multiple of 2 inside [12,120] from the prompt's own constants): mmToPx (Rack's factor via the HP IDENTITY: 5.08mm == 15px, i.e. 75dpi per window/Svg.hpp; the old oracle asserted 96dpi and so restated the bug), contentMinHp (the min-content rule: hp*15px >= rightMm*15/5.08 px and two HP less never fits — the band's floor), the saved-width round trip (every allowed width decodes to itself), the garbage set (absent/NaN/inf/+/-huge/off-grid/below-min/over-cap -> every result SPEC-allowed, never a crash), and the min-content floor honoured through decode (with a band floor of 30 nothing decodes below it). RED FIRST: the suite did not compile before the core extension landed (mmToPx/contentMinHp absent) — the G2 compile-failure precedent. The MODEL (SandsFold.hpp) is a 1:1 delegation onto decodeSavedHp; the widget half (SandsFold.cpp) is the Rodney feel-test list
  "test_fold_undo_restore|"   # CC_FIX_FOLD_UNDO_EXACT — the exact-restore undo's PURE half: undo restores STATE, not the operation. The action records {id, oldX, newX} per moved neighbour (newX READ BACK after setModulePosForce — Rack rounds/snaps; a refused push records newX == oldX), and a recorded neighbour is restored only if STILL at the position the action left it — shouldRestoreNeighbour(currentX, expectedX, 1px), NaN/missing = skip, never a crash. The doc's mandated cases (exact restore, a user-moved module left alone, a missing module skipped, an empty list a no-op, the tolerance edge) + the MUTATION CHECK: the gate swept against an INDEPENDENT closed-interval oracle (cur in [exp-1, exp+1], finite-only — never the function under test's |difference| form) + the record shape pin (aggregate {id, oldX, newX}; the refused-push convention). RED FIRST: the suite did not compile before the core helper landed
  "test_fold_visibility_undo|"   # a fold gesture that changes what is SHOWN owes an undo entry. Hiding a band or a column group mutated visibility and then called resizeWithHistory, whose early return asked only `panelHp == before` -- so a hide that did not move the width pushed NO history, and one that did pushed width ONLY, leaving Ctrl+Z to restore the panel size with the band still hidden: a state the user never saw. REPRODUCE-FIRST: the test carries the old width-only rule as oracleOldPredicate and pins the two cases it misses. FoldVisibilityCore.hpp holds the predicate (shouldPushLayoutAction) and the snapshot; hiddenGroups is normalised so walk order never invents a change. The Rack half (one Ctrl+Z puts band AND width back) is a Rodney feel-test.
  "test_scrub_offset|"   # CC_PROMPT_SCRUB32_BIDIR (ScrubOffsetCore.hpp): the pure +/-32 draw-offset math — FLOOR-safe split (s=-3.25 -> f=-4,frac=0.75; frac always [0,1); integer s -> frac exactly 0; the truncation bug fails 450 checks), exact k/32 representability + round trip, snapToIntegerPosition (nearest, idempotent, exact output), bridge-key indices (hi-lo==1 both directions, f<0 reads AHEAD N+|f|, f=0 = current draw), mix-CV clamp, cache half-span = K+SCRUB_K+margin; the depth-detent law (nearest stop, ties to the LARGER K, idempotent, output always a detent); and the DEPTH READ PATH - depthFromParam, which is what ParameterManager::get*Depth does with the knob, swept over the whole continuous range in 0.025 steps incl. out-of-range: every reachable position resolves to a detent, stays in bounds, spends the pool exactly and is a fixed point, and an off-detent value never reaches the engine as itself (3652 checks die against the unsnapped read master had). Independent oracles
  "test_lanedir_axis|"   # CA8 (LaneDirIndex.hpp): editor.laneDir is on the 7-lane axis. Walks the whole 16x7 grid - every (voice, lane) lands inside the array, no two pairs share a cell, the walk covers all 112 cells with none spare, V1 LEGATO is cell 6 inside V1 own row, V16 LEGATO is the last element. The pre-fix stride v*6 aliased (v, lane 6) onto (v+1, lane 0) and ran to [96] past a 96-float array; 18 of these 229 checks die against it (mutation-verified). No migration legs: CLAUDE.md gives saved patches no backward compatibility
  "test_poly_dna_rebuild|$PE $GS $SE"   # 2026-12-02 (Rodney: "why do we need to persist random draw? Instead of seed and key for philox?"): the poly draw field is reconstructed from seed + counter, so polyRhythm/Melody/OctaveRandom (3 x 240 floats) are no longer saved. THIS IS WHAT MAKES THE DELETION SAFE - it poisons all 720 cells the old format carried, runs the rebuild (recomputeEffectiveRhythm/Melody, what regenerate*B calls) and asserts the field comes back BIT-IDENTICAL to a never-poisoned engine, over four (counter, depth) cases including a negative counter and K=1 at the 96 ceiling. Add a lock gate to recomputeEffective* and 240 cells per case fail (mutation-verified)
  "test_scrub_bidir|$PE $GS $SE"   # CC_PROMPT_SCRUB32 Part B: the scrub is a BIDIRECTIONAL +/-32 signed draw offset (offset-direct: the latched value IS the offset in draws), floor-split via ScrubOffsetCore through ONE shared path (PatternEngine::scrubSplit) at all six recompute sites; f<0 reads AHEAD of the counter (Philox is signed-addressable). G1 the crab-canon law: equal (n - f) => bitwise-equal buffers, any sign mix, negative counters, counters reached by forward AND reverse rolls, r==0 and copula paths (the clamp-back-to-6 mutant fails 4); G2 negative-f floor split == the lerp of the two integer-offset windows bitwise (truncation mutant dies here); G3 offset 0 + slew 0 == the raw draw at N (the live read, old-default identity); G4 snap idempotence/integer fixed points; G5 a +32/-32/+32 round trip lands the first visit's bits (prune never corrupts; misses recompute identically); G6 held-frac marginal uniformity at six held positions (family-wise 1% KS: the output-crossfade mutant breaks exactly this); BENCH prints +/-1-step and 32-jump cold costs with a generous bound
  "test_scrub_depth|$PE $GS $SE"   # CC_PROMPT_SCRUB32 Part B: per-stream MA DEPTH K - the OTHER copula-window parameter, carried by the SAME CopulaWindowLatch as slew and committed by the ONE consume() (Part A generalised, not a second mechanism). Runtime K 1..64 per stream: first-K taps L2-normalised, weight tail ZEROED so the full-K fixed-reduction sumZ is bit-exactly unchanged, and draws beyond K are never FETCHED (the cache budget law K+scrub+margin<=half-span stays honest at deep offsets). The scrub budget follows the DRAW-FIXED K (splitScrubAt with maxScrubForK - the fixed +/-32 internal clamp silently capped a K=16 stream's legal +/-80, caught here by D2). D1 depth is draw-fixed: mid-phrase latches never re-bake; the boundary consumes to the latest K and re-derives (64->4 at r=0.6; NOTE 64->48 at r=0.6 re-derives bit-identical buffers - dropped tail mass ~1e-21, the prompt's budget-trade-is-free-at-low-r physics, correct not a bug); D2 the crab law holds at any K incl. offset 60 at K=16; D3 the ACCEPTED JUMP: a K commit that shrinks the range clamps a deep offset to the new budget; D4 K=1 is the raw draw (r-invariant); D5 marginal uniformity at K in {16,32} (family-wise 1% KS); D6 the draw-cache PRUNE SPAN covers a legal gather at every depth detent - gather at the deepest offset K affords, then prune again in isolation and assert nothing the gather read was evicted (the pre-fix span rebuilt the number from a stale local SCRUB_K of 6, giving 86 against a reach of 96 at EVERY detent, so the 10 deepest churned per gather; mutant dies here and at the static_assert in PatternEngine.hpp)
  "test_bridge_per_cell|$PE $GS $SE"   # feat/bridge-per-cell-xi: INDEPENDENT bridge innovations per cell (xi keyed pairIndex*stride+fi, memoised in ZWindowCache beside z0/z1). X1 cross-cell independence at held frac (the A/B discriminator: shared-xi parent FAILS with corr~v, this branch ~0); X2 revisit determinism (Philox replay, bitwise); X3 the three fill paths (miss / lazy z-hit / ForVoice partial) agree bitwise, incl. the xi-HIT cached path; X4 integer positions draw no xi (sqrtV==0, xiValid stays false); BENCH hit-path wiggle + cold jump at 16 voices + raw ns/draw
  "test_scrub_cache_dither|$PE $GS $SE"   # perf: 2-slot z/xi cache (boundary dither = pure hits, both pairs resident; value-invisible memo of a pure function) + 1/512-draw mix deadband in refreshVisualCache (sub-audible CV ripple on a parked offset no longer re-blends every frame tick). D1 slots keep both pairs under dither; D2 revisits bitwise; D3 deadband red/green (old raw != compare FAILS it); D4 invalidate clears both slots; BENCH dither at hit cost
  "test_control_site|"   # CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 0: the ONE coordinate source (ui/ControlSite.hpp). siteFromPanel = the kit seam (findNamed + centerOf) verbatim; siteFromBand = the §3 TRANSFORM, px_band = panel centre + mmToPx(groupShiftMm + originMm), y untouched, asserted bit-exact against fold::mmToPx over East's real group numbers incl a hidden-group shift; locate false IS "this panel does not show that control" (anchor absent / groupOf -1 / group hidden); the port-id bases ride the struct (Distribution's inBase 39). Px POD not rack::Vec so it is unit-testable in the rack-free shim.
  "test_cycle_mode|"   # CC_PROMPT_UAS_CYCLE_PHRASE_MODE (CycleModeCore.hpp): the Cycle Phrase/Custom LAW — Phrase L=transport (NOT the 32 cap: the bug-23 fix, so a 16-step pattern REPEATS every lap; that mutant fails 68), O locked 0, R=transport offset 1:1 negative-safe; the read law rotates WITHIN the phrase (a lap is a permutation of 0..L-1 — the slide mutant fails 2505), first step reads the cell AT the global offset; identity = Phrase && R==0 && forward (replaces the L==cap sentinel); Phrase->Custom adopts the effective window (no audible jump), Custom->Phrase discards. Independent oracles
  "test_moving_average_copula|"   # the NEGATIVE-r / anti-correlation copula path (test_GaussianCopula covers positive r: SUM w^2==1, apply(u,0) passthrough, KS uniformity — this fills the r<0 gap): symmetric -R_MAX clamp, alternating-sign geometric ratio, lag-1 correlation NEGATIVE for r<0 (hocket) and odd in r, apply(u,r<0) finite+uniform
  "test_GaussianCopula|"
  "test_LegatoLeadTable|"
  "test_PatternEngine|$PE"
  "test_no_preference_fallback|$SE $GS $PE"   # fallback-ladder ruling (2026-11-28): all faders down = equal faders over the governing scale set, ONE degenerate rule for quantiser + generative. S1 core helpers (weighted regime byte-identical, uniform over members, FB6 empty-membership defensive). S2 uniform==nearest-member snap + weight-scale invariance. S3 rebuildScaleCache membership fallback + quantizeResolve scale-snap (RETIRES raw passthrough). S4 pickSemitone substituted==explicit-equal for every r (warp-proof); monotone-C drone dead. S5 QuantResult::wrapDelta memo (0 mid-range, +1/-1 edge folds; equal weights never fold). S6 voicePitch mixed rows consume the fold inverse (deg-ext+oct-gen: B just BELOW the register; deg-gen+oct-ext: unfolded octave). S7 permutation invariance (degree order != pitch order; Micro tunings may be non-monotone).
  "test_quantiser_partition|"   # the weighted-partition quantiser core (QUANTISER_WEIGHTED_PARTITION.md) - fixes qmix's 1%-degree-sounds-~half bug. Old quantize gives each degree radius=w/12 and, outside every radius, falls back to NEAREST active degree WEIGHT-IGNORED, so a faint low degree wins every CV for which it is merely nearest. The core makes it a PARTITION: boundary between adjacent instances proportional to weights, axis tiles (no fallback), octave wrap falls out of the slice, only [0,5] centers considered (tail absorb). RED-FIRST G1: a VERBATIM transcription of old quantize is the oracle; {C@1%,G@100%} full [0,5] sweep -> oracle plays C 50.0%, core 0.99% (asserts oracle>0.30, core<0.03, >10x); sparse (G1b); share tracks weight (G1c). G2 UNIFORM == oracle byte-identical, dense off-midpoint (chromatic+pentatonic) - the goldens' regime. G3 seam: 0.95V->C+1oct, 1.05V->B-1oct, 2:1 split. G4 single degree owns axis; 0V->lowest active oct0; near-5V never past 5; out-of-range vIn clamps in-range; two faint degrees split in ratio. MUTATIONS killed: boundary->midpoint (G1a/b, G2 uniform still passes - the point); swap ratio (G1a); drop [0,5] filter (G4e); require lower bound (G1a). NOT yet wired into quantize() - that swap + voicePitch rows + octave patched-detection are the reviewed steps.
  "test_pattern_axis_lifecycle|$PE"   # CA2 (CONCEPT_ODR_AUDIT) - pins the per-axis pattern-engine lifecycle (rhythm/melody/qmix) EQUIVALENT so a cadence/cache change to one axis that does not match the others is caught instead of silently diverging (the bounded-cache fix had to touch all three). One op script run through each axis via an axis-blind hooks table, asserted in lockstep after every op: G1 counter cadence (advance(dir) steps all three identically, magnitude-blind, zero resets all) - G2 the intra-draw cursor (begin zeroes it, each philox draw bumps it by exactly 1, begin leaves the counter alone) - G3 the draw cache fills to the same size on the same keys and patternXAt prunes every cache to the same window around the same center (pruneDrawCache_ is already the one shared template; this pins each axis INVOKES it identically) - G4 the r==0/slew=0 bit-identity shortcut is the shared contract (patternXAt(pos,0)==cachedXDraw(pos).draw bitwise) - G5 keyed and full reseed both zero the counter and clear the cache on every axis - G6 the three streams stay DISTINCT (same seed float + same ctr/cursor -> pairwise-distinct draws, 0 collisions over 32 draws): the lifecycle is shared, the RNG is NOT - guards the re-collapse the keyed-seed site documents. MUTATIONS killed: advanceMelody +2 -> G1a; beginQmix no cursor zero -> G2a; patternMelodyAt skips prune -> G3b; seedQmix forgets ctr=0 -> G5a; seedMelody uses STREAM_RHYTHM -> G6a while every lifecycle pin still passes.
  "test_PhiloxRng|"
  "test_SandsTopology|"
  "test_SpreadInterp|"
  "test_pattern_length_cap|$SE $GS $PE $CE"   # STEPS_32: the length-domain pins — the constants (cap == 32 since the 2b flip), the master-window wrap sweep 1..cap (visited set == [0,L), mask popcount L, period exactly L), the wrap PERIOD at offsets (the Stage-1 cases + the new 32-bound cases), the clamp report (over-range requests clamp to the cap; 17..32 deliver in range now), the CV map (D1's *31: 10V -> 32, 5V -> 17), the lane clamp via setStrand + the lane own-length wrap sweep
  "test_sands_lane_display_roundtrip|$SE $GS $PE $CE"   # CC_PROMPT_SANDS_STEP2_FIXUP s2: the DISPLAY-READ side of the length round trip that test_pattern_length_cap leaves open (it reads raw lorRef; the feed reads the effective* accessors). MONO via effectiveMonoLaneLor and POLY via effectiveLaneLor at VoiceResolver::slot(macroLaneRepVoice()+1) - feedMacroEditor's own read path - both read a 32-length lane back unchanged (no snap to 16); kMaskRing and kStepStorage are 32 so step 31 is addressable. Pins that the 16-column cap is NOT engine-side.
  "test_slew_copula|src/dsp/engines/PatternEngine.cpp"
  "test_slew_phrase_fixed|src/dsp/engines/PatternEngine.cpp"   # CC_PROMPT_SCRUB32 Part A: slew is draw-fixed (CopulaWindowLatch) -- a mid-phrase mix/scrub move cannot pull the live slew into the buffers (the leak); consumed only at the roll / boundary
  "test_slew_leak_probe|src/dsp/engines/PatternEngine.cpp"   # INVESTIGATION probe (Part A step 1): reproduces the mid-phrase slew leak; prints counts, no assert
  "test_slew_latch_regression|$PE"   # CC_PROMPT_slew_latch_regression: slew latches UNCONDITIONALLY (latchSlew) — ABMix lock must not gate it; probabilities change at the roll, macro + east
  "test_sweepsig_gate|$PE $SE $GS"   # CC_PROMPT_restore_sweepsig_gate_START: the RESTORED prob-out gate — fires on every fingerprinted input, skips unchanged, bit-identical skips, the own-slot defense (MacroOwn reads Macro's global cells only)
  "test_SquaresRng|"
  "test_stage2b_flip32|$SE $GS $PE $CE"   # STEPS_32 Stage 2b's own pins (the plan, run after the two REQUIRED PRE-GATES): the factory default window rides the RING (wrap at 32, both bars reachable, the bar-boundary walk 15->16->31->0; cachedLength still reports the knob default 16 and the module-default push resolves (16,0) — the live <=16 world), mask bits address ALL 32 steps (painted single cells 0..31 through the real pushMaskEditor + a local east bit at cell 20 + the all-on sentinel + the >=32 drop, the 64-headroom law), and the draw-window headroom math pinned (static_asserts: DRAW_CHUNK == ring*64 == the rhythm fill, the buffers hold the fills, the unit()-cursor worst cases fit; runtime: the 2048/1024/512 fill relationships)
  "test_stage2b_pregates|$SE $GS $PE $CE"   # STEPS_32 Stage 2b REQUIRED PRE-GATES (plan: "REQUIRED PRE-GATES (from the 2a review)") — GATE 1: the non-default <=16 equivalence pin (the mis-read detector): varied per-step probabilities on every lane x voice row (a cross-row read reads the NEIGHBOUR's value), painted macro+east masks + an offset/length window + a MASK_DYNAMIC voice, non-default ratchet/ghost REST/LEG/ADV/ACC thresholds, 6 marches x 64 steps x the REAL executors, every observable (decision/nv/gate/CV all 16 voices, walk display state, mask projections, melody + published-slew row mirrors) digested WHOLE + PER STEP vs the committed oracle test/goldens/steps32_gate1_cap16_ref.txt (EQUIV lines compare at every cap; CAP16WRAP lines — the D3-documented wrap configs — compare only while cap==16; record: <bin> --record once at the 2a tip; the golden survived the 2026-12-09 lane renumber UNCHANGED -- the poly fill and the laneTick_ digest field now walk lanes by NAME (kGoldenLaneOrder), which made the digest byte-identical to the pre-renumber recording) — GATE 2: the beyond-ring zero-fill pin: every per-step row's cells >= kPatternLengthCap exactly zero (random_/warped_/slewed*/preRemapSlewed*/remapSnap*/source caches/melody mirrors/draw scratch/cached-draw z rows/z0-z1 window caches) + the uint64 mask planes' bits beyond the ring clear, sampled at t=0, every 8 steps, and end-of-run (a leak can be transient); caught its first real leak on the maiden run: PatternEngine::reset() seeded its factory defaults storage-wide (1536 nonzero cells past the ring)
  "test_stage4_persistence|$SE $GS $PE $CE"   # STEPS_32 Stage 4 — the control + persistence gate (plan: "Pattern-length parameter, persisted; absent key → 16. Gate: old patches load at 16 unchanged; round-trip 32"): S0 the VALUE layer (the knob domain 1..32 + mid-drag fractions round-trip the json-double encoding exactly, the round() landing is a pure function of the stored value) — S1 the SOURCE facts (the test_module_lookup L5 grep-gate precedent): exactly ONE configParam site per param in MonsoonConfigurator and its spelling is the cap-derived default-16/0 one (D2), NO source line anywhere writes PATTERN_LENGTH_PARAM / PATTERN_OFFSET_PARAM (the knob answers only to the user and Rack's patch restore — a load hook that snaps the knob is the ruled-out failure class), and NO second persisted home (no "patternLength" json key — one value, one home, the MODE LAW) — S2 ABSENT KEY → 16 (the default push lands (16,0), the walk stays in [0,16), the default push marches BIT-IDENTICALLY to the authored (16,0) window) — S3 ROUND-TRIP 32 (lengths 1..32 x offsets {0,7,31} restore EXACTLY through the updateWindow call — no residual clamp, mask == windowMaskBits; the restored 32-window wraps at 32 with both bars reachable; the restored (32,0) and (32,7) pushes march BIT-IDENTICALLY to their authored twins — the Philox draw stream cannot shift on reload) — S4 OLD PATCHES ≤16 UNCHANGED (lengths 1..16 x offsets {0,5,15} restore exactly; the old-patch wrapping configs (12,10) the bar-crossing D3 extension and (16,5) the full old ring shifted march BIT-IDENTICALLY restored vs authored — GATE 1 owns the cross-flip equivalence, this owns the restore path)
  "test_stage5_combined|$SE $GS $PE $CE"   # STEPS_32 Stage 5 — verify (the plan's combined case, "per the earlier lesson that clean merges can still have interaction bugs"): the FULL-LOADOUT marches at length 32 through the REAL executors (A/B/BS, 96 steps = three ring passes each) — varied probability rows over ALL 32 cells x per-voice subgate thresholds x painted macro+east patterns with bits in BOTH bars x a MASK_DYNAMIC voice with a bar-2 region (10/22, its LOR's LOCAL-EAST flag set) x lanes whose own walks cross the bar line (rhythm 20/0, melody 32/0, octave 7/27 wrapping) x bar-2 poly windows x 15 voices + the legacy star graph: V1 determinism (each march built+run twice — whole + per-step content digests + all 16 per-stream digests bit-identical) + GATE 2's post-flip bite (the uint64 mask planes' bits >= ring clear at t=0/every 8/end) — V2 wrap at 32 + BOTH BARS through the executors (the mode-A walk covers ALL 32 cells with period EXACTLY 32 — the seed is phase-dependent, the laws are bound/period/distinctness/crossings — globalWalk_ tracks the landed cell, the 15->16 crossing and the 31->0 ring wrap in sequence, non-rest decisions in both bars, a melody DRAW fills the ring, the lane walks cross/wrap) + the DETERMINISTIC subgate/advance crossing (subResLive ADV=1: a RATCHET edge walks the shared playhead 14->15->16 across the bar line, a GHOST edge wraps 31->0 in the gap and plays) — V3 the display law under the combined loadout (BAR LEDs exclusive + follow stepIndex's bar layer, the lamp-0 tell, the unique playhead lamp, the standing levels only with the TRAIL's 0.5 reading the trail master's own membership, NO ghosts at the full window, the trail on lamp 15 at both mode-A ring wraps, the CURRENT-LAP ghost set at the (16,24) D3 wrap window) — V4 the ONE mask gate LIVE on the marches (outputMaskPasses == the authored painted/dynamic model at EVERY landed frame incl. bar 2, the effectiveOutputMask* projections, a painted-off bar-2 cell (16) refuses the mono output even with hot subgate thresholds — the mute multiplies post-engine) — V5 the bar-1 EXTENSION equivalence (the (32,0) march's first bar BIT-IDENTICAL to the (16,0) march's whole walk — content + mono + all 15 voice substreams, frames 0..15, the walk coordinate captured at its <=16 PROJECTION (setWindow re-anchors it mod newLen — the GATE 1 low16 discipline), the WALKING loadout: mono main-advance 0.95 for both twins — then they diverge: D3's extension, not alteration) — V6 the bar-2 ISOLATION twin (rotating voice 6's bar-2 poly rows moves only voice 6's stream; the mono lane and the other 14 leaf voices bit-identical ALL march — the cross-row mis-read detector at 32) — V7 the combined loadout's <=16 face ((16,0): landings stay at -1 (the pre-start park before the first edge) or in [0,16), BAR 1 lit throughout, no ghosts, the bar-2 mirror cells stay zero before any draw)
  "test_ScalaFile|"
  "test_ScaleMaskArbiter|"
  "test_StepGate|$SE $GS $PE"
  "test_TuningList|"
  "test_TuningRoundTrip|"
  "test_TuningTable|"
  "test_StoreEditAction|"
  "test_ca_qmix_source_select|"
  "test_ca_true_reverse|"
  "test_change_alley_module|$SE $GS $PE $CE"   # the Change Alley V2 MODULE-STATE core (ChangeAlleyModuleCore, rack-free), headless - the sibling of test_cantonment_module and the thing that was IMPOSSIBLE before the core existed: CA's commit cycle lived on the Rack Module (applyPendingTransforms), so #372 could only TRANSCRIBE the fire/axis rule. S0-S9 drive the core cycle (defaults, the hold, commit, axis gating, the q-mix 0b111 all-axis rule and its 0b011 regression guard, chronological stamp order, scatter counters, true-reverse consume + STOP-at-start, undo snapshots, resetAll). E1 drives it END TO END through the REAL seam - SequencerEngine + the real LockManager feeding queueFires() into core.applyAtBoundary - the forward verb commits exactly at the wrap, the reverse one commits off-boundary (the inherited heuristic defect, characterized). The join #372 had to mock
  "test_lock_mode_commit|$SE $GS $PE $CE"   # the LOCK contract for the CA/Cantonment boundary commit (lock+undo are months old; re-pinned before the boundary rework). Drives the REAL dotModular::LockManager + the REAL cores. Contract: queueFires() = (boundary && !locked) || unlockEdge. L1-L3 Cantonment (rides queueFires directly, no live path): unlocked boundary commits; LOCKED boundary does NOT (verb QUEUES, stays armed); the UNLOCK edge FLUSHES (commits the queue away from a boundary). L4-L7 Change Alley: same queue/flush, PLUS the live-under-lock path - locked + a CA scope bit (SB_CA_R) fires that axis LIVE with the mask narrowed (rhythm commits, melody/qmix stay queued). The CA fire/axis decision is transcribed from MonsoonExpanderManager.cpp (keep in lockstep). Stacked on the CA core (#373)
  "test_change_alley_boundary_drive_modes|$SE $GS $PE $CE"   # the Change Alley V2 BOUNDARY SEAM under the three drive modes - the CA sibling of test_cantonment_boundary_drive_modes. The gap: the four CA suites (pending-order / transforms / true-reverse / qmix-source) drive the transform machinery directly, none drive the BOUNDARY that fires it. CA gets its fire from the SAME seam as Cantonment: lockManager.tick(pos_.playedColumn()) -> queueFires() passed to MonsoonExpanderManager::sync as caQueueFires, ORed into fireNow = caQueueFires || caLiveR || caLiveM || caLiveQ. So CA inherits the column heuristic (playedColumn < prevStep_) verbatim, reverse inversion included. CA applyPendingTransforms is Rack-Module-bound (no rack-free core), so this suite drives the rack-free half - real SequencerEngine + real LockManager producing caQueueFires - and pins the manager fire/axis DECISION as a documented transcription. Gate 1 clock FORWARD (pinned): caQueueFires exactly at the wrap, once per phrase. Gate 2 clock REVERSE (CHARACTERIZED, the inherited defect): fires on every non-boundary step, silent at the true wrap - CA scatter/transform commits on the NEXT step not the boundary; EXPECTED TO MOVE with the engine-edge fix (pos_.atPhraseEdge()); shared root with Cantonment and rateManager Rate::Phrase. Gate 3 PHASE (snapToPhaseStep): forward pinned, backward characterized. Gate 4 GATE mode + SUB GATES (forward): ratchet burst fires IFF it spans the wrap, ghost/held never spuriously fire. Gate 5 the CA fire+axisMask decision transcribed from MonsoonExpanderManager.cpp: a QUEUE fire commits ALL THREE axes (0b111, the q-mix-inclusive bugfix that replaced 0b11); locked+no live CA bit => no fire; locked+live CA bit => fire narrowed to the live axes. Needs Rack feel-test only for the eventual reverse fix
  "test_ca_pending_order|"
  "test_change_alley_transforms|"
  "test_cantonment_edits|"   # Cantonment step 1: edit checks (self reject, ancestor-closure wavefront reject, valid accept, idempotent re-pin, remove/clear always valid) + raw uint16[16] serialize/deserialize round-trip identity (the WARPDIAG lesson) + reject-invalid-blob guard; seeded-Philox random-DAG march (600 seeds x 80 edits, validity asserted at every step)
  "test_cantonment_transforms|"   # Cantonment step 2: the DAG-closed gesture verbs — known-answers (spec chain invert, rotate/reflect conjugation, collapse union, collapse-all flat-single-root), per-verb closure property over seeded random DAGs (acyclic + no self-bits + save/loadable after EVERY verb), the plan's active-pool conjugation law via the sigma-pullback oracle, group laws (involutions, dihedral), composition marches (iterated collapse -> empty fixpoint; 200 DAGs x 100 mixed verbs), EXPAND lossiness (R3 seam), the anchored flatten + the reduction (2026-10-27), the RANDOM draws (row 7: seedForest the outright stateless page + scatterEdges the state-dependent pass — validity/determinism/lone-root/V1-free/the reverse-as-undo + the CA scrub pins + the scatter POOL SPAN: held rows, pool-masked remove, the pool-1 no-op, default==explicit pool)
  "test_cantonment_pending|"   # Cantonment step 3: the phrase-boundary pending machinery — latch/stamp rules (stamp on unarmed->armed only), hold-then-commit (latch never touches the graph), chronological order (COLLAPSE-ALL x INVERT non-commuting = order audible; invert x collapse naturality pinned), row-index tie-break, out-of-axis persistence (mask-0 defers, stamps kept, no jump-to-front), reset-when-empty, EXPAND trajectory (pre+post push works from the first commit, STOP at start, branching, edit-ride), ring serialise/deserialise (corrupt-state reject), rotate-step config, 400-seed batch closure march, the RANDOM row (page counter fwd/rev, the outright reverse-as-undo EXACT restore, the latest-arm direction rule, the scatter scrub oracle, the scatter POOL SPAN at polyphony 10: the pool oracle + held rows + the surviving above-pool pin), the DECLUTTER row (the reduction gesture: known answer, closure-preserved, idempotent, counter untouched, trajectory stepBack, stamp-order compose with collapse-all), the TRUE-REV queue (the global-reverse consumer: not a verb row, no stamp, applyAll does not consume it — the core does, before the verb bracket)
  "test_cantonment_boundary_drive_modes|$SE $GS $PE $CE"   # the Cantonment BOUNDARY SEAM under the three drive modes (clock / phase / gate incl. the sub-gate streams) - the gap: the four cantonment suites MOCK the boundary; the real seam is lockManager.tick(pos_.playedColumn()) -> queueFires() -> applyPendingTransforms, and tick's boundary is the COLUMN HEURISTIC (playedColumn < prevStep_). This suite drives the REAL engine + REAL LockManager + REAL CantonmentModuleCore, Monsoon's control-tick cadence, no mocks. Gate 1 clock FORWARD (pinned correct): an armed verb commits exactly AT the wrap, once per phrase, zero/offset/odd windows. Gate 2 clock REVERSE (CHARACTERIZED DEFECT, measured 2026-11-26): the heuristic INVERTS - fires on every non-boundary step, silent exactly at the true low->high wrap, so an armed verb commits on the NEXT STEP not the boundary; EXPECTED TO MOVE when the boundary rides the engine edge (pos_.atPhraseEdge() / wrapped) instead of a column comparison. NOTE the blast radius: Monsoon feeds the same boundaryNow() to rateManager.advance(Rate::Phrase, ...), so everything phrase-rated inverts in reverse too. Gate 3 PHASE drive (snapToPhaseStep sweeps): forward pinned (one commit per cycle at the wrap); backward characterized (same inversion family). Gate 4 GATE mode + SUB GATES, forward, pinned: a RATCHET burst (several steps between two control ticks) fires IFF it spans the wrap and the commit lands there; GHOST sparsity and HELD stretches never spuriously fire. Needs Rack feel-test only for the eventual fix, not for these pins
  "test_cantonment_module|"   # Cantonment step 4: the MODULE-STATE core (CantonmentModuleCore, rack-free) — fresh-core defaults, the pin-edit path, THE CYCLE (edit->latch hold->boundary commit->undo publication + trajectory growth), the owner-guard protocol (driver A applies, driver B skips, window reopens), no-op batch publishes NO snapshot, the EXACT production save schema round-trips (object + TEXT, incl. the RANDOM row's signed page counter + mode + density), corrupt-save policies (malformed graph->R2 default, absent key->kept, stale/cyclic tail->dropped, RANDOM keys absent->defaults/out-of-range->ignored), SPSC undo ring (order continuity + drop-if-full), the RANDOM commit publishes undo + trajectory (requirement 3/4 inherited), 60-seed march with mid-march save/load, the TRUE-REV consume (the global-reverse consumer, the CA engine mirrored: pure consume restores the previous committed state with NO undo — the modulation-class rule; mixed boundary brackets only the verbs; uncommitted pin drift discarded; out-of-axis stays queued; buffer-start STOP; branching; the RANDOM commit replays back)
  "test_distribution|"   # header-only: the Distribution probability core (parametrics + Pchip; jansson via test/jansson.h shim)
  "test_edge_cases|"
  "test_eradication_harness|$PE"
  "test_final_random_by_strand|"
  "test_fractional_tail|"
  "test_kumaraswamy_reparam|"   # header-only: Kumaraswamy (mode,conc) <-> (a,b) authoring map (conc:=a, closed-form b; CONC_MAX=5 load-bearing)
  "test_lane_direction|"
  "test_lane_bitcompare|$SE $GS $PE"
  "test_voice_count_partial|$PE"
  "test_simd_compat|"   # header-only: SIMD compat layer (SIMDe: native SSE on x86, NEON emulation on arm64)
  "test_lane_types|"
  "test_lane_voice_uniformity|$PE $SE $GS"   # SEAM_ERADICATION_PLAN Stage 0: the per-(voice,lane) uniformity harness. Known seams print but don't fail CI; UNIFORMITY_STRICT=1 = the per-stage gate.
  "test_holder_congruence_parent_change|$SE $GS $PE $CE"   # CA5 key-completion GATE: phase holders stay congruent to the transport through repeated parent length/offset changes (no repro for the walkKeyOf blind spot)
  "test_global_dip_differential|$SE $GS $PE $CE"   # CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC guard: dip 16->4->16 leaves no residue (static wander A==B; live commits fire iff the engine's own live anchor holds); the abs1 A-table leg is parked
  "test_lantern_mask|$SE $GS $PE $CE"   # Lantern is POST-mask by default (a step the output mask mutes records empty, so it agrees with the scope); the pre-mask toggle keeps the generated view
  "test_intertropical_scene|$SE $GS $PE $CE"   # Intertropical (the scene sequencer) had ZERO test coverage; this closes it across the three drive modes. FINDING (measured): Intertropical advances scenes on eng.lastStepResult.wrapped - the ENGINE's own phrase-wrap flag (the net-steps atPhraseEdge) - NOT the LockManager column heuristic (playedColumn < prevStep) CA/Cantonment use, so UNLIKE those it is CORRECT IN REVERSE: one scene crossing per phrase in clock-fwd, clock-rev AND phase. It dodged the reverse-inversion defect by consuming the sound signal - the very signal #371/#372 propose CA/Cantonment move onto. The advance state machine was extracted to the rack-free IntertropicalSceneCore (the CA/Cantonment-core precedent); the module delegates to it (type-checked vs the SDK). S1-S5 pin the core (repeat hold, loopLen wrap, read-at-boundary membership, the post-reset one-wrap swallow = the 0->1 off-by-one guard, the same-column no-op). E1-E4 drive the REAL engine per mode and assert one advance per phrase, forward and reverse, dividing and non-dividing windows
  "test_lantern_drive_modes|$SE $GS $PE $CE"   # Lantern (the note-output visualiser) record path under PHASE and GATE drive incl. SUB GATES - the existing Lantern suites (test_lantern_bars / test_lantern_mask) only drive Mode A (clock fwd + a reverse lap-arrival block), never phase or the gate executors. beginSample() is drive-mode-AGNOSTIC (reads playedColumn + lastStepResult each step edge), so this pins the write-path split (writeBar=step/16, writeCol=step%16) and the follow-disc display law under every executor. Gate 1 PHASE (snapToPhaseStep sweep across both bars). Gate 2 GATE main (advancePlayhead + executeModeB). Gate 3 GATE + SUB GATES: a main rise advances + records, but ratchet/ghost sub-events fire WITHIN the step (no column change) and must NOT open a new Lantern cell - exactly one cell per STEP, not per sub-gate (subEvents > mainSteps, edges == mainSteps)
  "test_lantern_bars|$SE $GS $PE $CE"   # STEPS_32 Stage 3 — the DECIDED Lantern gate (16 cols always, follows the disc, BOTH BARS RECORDED): the bar-aware write path (bar = step / 16, column = step % 16) pinned against the REAL executor marches — a 32-step run records steps 0-15 into the bar-1 buffer and 16-31 into bar-2 (the old bar-blind step >= 16 guard DROPPED them), the displayed bar equals the engine bar index (stepIndex / 16) on every step incl. the boundary landing, the content routing carries each step's live pitch into its own slot (per-cell varied melody — a mis-routed write cannot alias), the lap formula is ABSOLUTE (arrival only at the ring wrap 31->0 / reverse 0->31 and against-travel jumps, NEVER the mid-phrase 15->16 bar crossing), the (20,0) live window plays through the bar line (bar-2 records exactly the window's 4 bar-2 cells; the window wrap 19->0 IS a lap), and <=16 is unchanged (the (16,0) window keeps every write in bar-1 = the full history, bar-2 byte-default)
  "test_legato_leading_edge|"
  "test_boundary_engine_edge|$SE $GS $PE $CE"   # THE CA/CANTONMENT BOUNDARY FIX (reproduce-first): LockManager phrase boundary now rides the ENGINE wrap flag (eng.lastStepResult.wrapped = net-steps atPhraseEdge) instead of the column heuristic playedColumn<prevStep, which inverted in reverse (fired every non-boundary step, silent at the true wrap). tick(playedColumn, atPhraseBoundary); boundaryNow_ = atPhraseBoundary. That boundary feeds BOTH CA/Cantonment (queueFires) AND rateManager (Rate::Phrase), so one change fixes reverse commit timing for everything phrase-rated. Direction-agnostic: one boundary per phrase in clock-fwd, clock-rev AND phase (Intertropical already rode this flag). REVERSE gate FAILS on the old heuristic (fires lenG-1x/phrase) and PASSES on the engine flag; unlock-edge logic unchanged. Flips #371/#372 gate 2 (EXPECTED TO MOVE) to correct. Needs Rack feel-test (reverse commit timing + the reset-edge: wrapped fires post-transport-reset, same as Intertropical justReset)
  "test_lock_behaviour|$PE"
  "test_dice_undo|$PE"   # G1 of lock+undo sweep (#377): dice-undo RESTORE contract - undo/redo round-trip reproduces exact pre/post-roll pattern, ORDER-MATTERS (seed zeros drawCtr so ctr set after), rhythm/melody/qmix stream independence. restore*Dice replicated rack-free; SPSC diceUndoRing plumbing left to feel-test
  "test_macro_own_output|$PE $SE $GS"   # CC_PROMPT_macro_output_east_leak: the backwards-delegation contract — East's spread on an East-delegated lane must not reach Macro's prob OUT (who-responds at the source; the bars were already one-way-fixed)
  "test_macro_lane_authority|$SE $GS $PE $CE"   # CC_PROMPT_MACRO_LANE_LOR_AUTHORITY: option C, the gate the four earlier fixes missed -- crosses the write/read boundary. numPolyVoices==0 (no poly expander), author a lane length of 32 through the GLOBAL store + pushMacroLaneLorEditor, assert the display seam macroLaneDisplayLor reads it back (not the 16 seed the per-voice row kept). FAILS on the pre-flip seam (per-voice read), PASSES once the seam reads effectiveMacroLaneLor
  "test_lane_strand_identity|$SE $GS $PE $CE"   # LaneMapping's "editor lane == strand index" law, both directions. A STRND[7] table in MonsoonExpanderManager held the PRE-renumber order {3,0,1,4,2,5,6} indexed by a PL_* lane: 5 of 7 entries wrong, so a window dragged on MELODY landed on REST. indices 5 and 6 were its only fixed points -- VARIATION/LEGATO as numbered THEN, which is why only variation reversed in Rack. The 2026-12-09 UI-order renumber makes those indices REST/ACCENT, so the test holds that history in literals: a historical record written in today's constants re-interprets itself at every renumber (it did, and the counts flipped to 7 wrong / 0 fixed)
  "test_tier_id_formulas|"   # CC_PROMPT_SHARED_TIER_IDS: the ONE copy of the tier id arithmetic (src/SandsTierIds.hpp) produces exactly what Macro's and East's per-tier copies did. lint_tier_id_formulas.py stops a SECOND copy appearing; this pins THIS copy, swept over the full lane/column space plus the mapper's three sentinels. Rack-free (constexpr int over ints).
  "test_macro_lane_mod_arcs|$SE $GS $PE $CE"   # the Macro modulation wireframe: before the latch the preview must lead the effective read by the un-latched CV, after it the two converge. macroLaneDisplayPreview had been written as a delegation to effectiveMacroLaneLor, making the gap identically zero and the arcs invisible
  "test_mode_b_gate|$SE $GS $PE"
  "test_mode_b_gap|$SE $GS $PE"
  "test_gate_mode_agnostic|$SE $GS $PE"
  "test_clock_gate_reverse|$PE $SE $GS $CE"   # CC_PROMPT_CLOCK_GATE_REVERSE: the CLOCK/GATE reverse axes — engine retrograde (dir=-1 walks the window backward, a full lap returns), the draw retrace is bit-exact because the counter ADDRESSES the draw, and forward is unmoved by an explicit +1
  "test_gate_smoke|$SE $GS $PE $CE"
  "test_modes_bcd|"
  "test_modes_cd_microtonal|"
  "test_monsoon_discovery|"
  "test_module_lookup|"   # CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START: the fourth authority — event-driven adjacency (onExpanderChange → topology epoch → memoized lookups); L5 is the raw-walk grep-gate — FATAL by default since the TAIL migration (template forms included; MODULE_LOOKUP_STRICT=0 = local debug hatch)
  "test_mono_dir_authority|"
  "test_poly_dir_authority|"   # F4: the POLY twin of mono_dir_authority. Direction is reset-then-pushed; until 2026-12-18 the only push site sat inside sync's East-gated block, so Macro-as-sole-editor reset every poly lane to Forward and never pushed back -- no poly lane could reverse, bounce or ping-pong (Rodney 2026-12-16). macroPopulationProduce_ now carries the twin push. REPLICA test: MonsoonExpanderManager.cpp cannot compile here (Rack GUI headers), so this pins the decision table both tiers must answer, not the wiring. Behaviour needs a Rack feel-test.
  "test_monotone_curve|"   # header-only: the .dmcurve Phase 1 math module (jansson via test/jansson.h shim)
  "test_MpeMath|"
  "test_MpeTransmitter|"   # the generic CV→MPE-out substrate (Layer 1): channel alloc (LRU + steal), MPE config handshake (once + on range change), note lifecycle (bend→noteon→cc74→pressure), dedupe, note-off RELEASE VELOCITY, re-articulation (neutral release, reused vel), allNotesOff
  "test_MpeReceiver|"      # the generic MPE-in→poly substrate (mirror): channel→voice map, note lifecycle + release velocity, bend→pitch via reconstructVolts, CC74→Y / pressure→Z, and the MpeMath inverse mappers (exact round-trip against the forward mappers)
  "test_MpeRoundTrip|"     # tx→rx identity: drive MpeTransmitter with Keppel-style values, pipe its messages into MpeReceiver, assert note/bend/CC74/pressure/vel survive EXACTLY (MIDI-domain) and CV→encode→tx→rx→decode recovers the CV within quantisation — proves the two cores are exact inverses
  "test_multistep|"
  "test_note_length|$PE"   # DOTTED BUILD: the varyNoteIndex rank-window pins need PatternEngine.cpp
  "test_engine_element_delegation|$SE $GS $PE $CE"   # the engine's ONE element->flag mapping (eastOwnsElement), replacing ten raw reads of voiceLorLocalEast_/maskLocalEast_ that each repeated "East tier or Macro tier for this voice". Pins the asymmetry that made this area confusing: the engine carries a flag for TWO of the nine elements (voice lane, mask) and NONE for probability lanes, whose ownership is resolved at the control tier and arrives as values — so a prob lane answers FALSE and must NOT fall through to the voice lane's flag (the discriminating leg: a fall-through reads plausibly and is how VAR/LEG position delegation survived four unification passes). Plus the AGREEMENT pin: the engine's answer equals SandsTopology::owner(voice, Element) fed the same flags, and the mask's TIME follows the voice lane where the two flags disagree
  "test_topology_element_owner|"   # header-only: SandsTopology answers OWNS and the new TIME question over all NINE ownable elements (7 probability lanes + the voice lane + the mask), not just the 7. Pins (1) the probability-lane path is byte-identical — owner(v, Element::probLane(l)) == owner(v, l) for all 16x7 under every config and owner pattern — and (2) TIME is NOT OWNS: the mask owns no L/O/R, so a mask delegated to Macro while the voice lane is East still walks EAST timing (it borrows the voice lane through the one abs1 window read), and the mask is the ONLY element whose TIME can differ from its OWNS. Also the per-voice fill (voiceLorLocalEast_ / maskLocalEast_ -> Inputs), the no-Macro short-circuit, and that an allElements() ownership loop finds no hole
  "test_ownership_flip|$PE $SE $GS"   # layer-2 (ZAI_PROMPT_delegation_decision.md §4): the 16×7 owner-flip grid + warp-derivation pin — Rodney's 3-case rule fails a suite, not in ears
  "test_varleg_uniformity|$SE $GS $PE $CE"   # VAR/LEG get NO special treatment (Rodney 2026-11-30). Every lane's per-voice read is polyLaneStep(lane, voice) = getStrandIdx(own tick, own L/O/R); VAR/LEG also had getVariationStepForVoice / getLegatoStepForVoice, which consulted varlegLocalEast_ and by DEFAULT returned V1's position, so a dialed per-voice VAR/LEG window was ignored while a MELODY window was honoured. Pins one formula across all seven lanes with no per-lane branch, divergence from V1 on a dialed window for every lane (the leg that FAILED pre-retirement), identical reads for identical window+tick across lanes, and a source-text guard that the deleted accessors and flag stay deleted
  "test_per_voice_articulation|$SE $GS $PE"
  "test_poly_slur_roll|"
  "test_poly_legato_quantiser|$SE $GS $PE $CE"   # CC_PROMPT_POLY_LEGATO_QUANTISER — the poly SLIDE / RE-ARTICULATE / MID-HOLD sites honour the quantiser (degree AND octave): S1/S2/S3 drew genPitchLive directly, so in a quantiser mode a poly voice's slides and re-strikes ignored the quantised CV (mono and poly disagreed). THE RIG is the WORKING harness — test_step_advance's star graph (star_seam.hpp) + seedEngine + the GateStream + forestDrive loop — with COVERAGE COUNTERS (the dip-guard discipline): s1 (connect-slides at a mono landing), s3 (re-articulates at a mono landing), holds (mono mid-hold steps), each asserted > 0 — the march REACHES the paths. THE ORACLE: the voice's own clamped CV channel (in this rig the engine's quantize reduces to the [0,5] clamp — an independent formulation, never voicePitch). RED FIRST, PROVEN against the PRE-CHANGE engine (7fe4a7ec checked out, the suite compiled with -DPLQ_NO_DIRECT for the helper-free engine): the marches FAIL from step 5 — the slides/re-articulates drew generated (-4.0) instead of the CV — degree AND octave both wrong; GREEN on the fix (all pass). THE BYTE-IDENTITY LEG: the quantiser-OFF march digest (pitch/gate/slur/semitone per voice per step + a QMIX-LANE CANARY read at the end) == the fixture 90622406689384125 captured from the PRE-CHANGE engine — the fix's RNG guard proven at the trace level (the onset's unconditional QMIX refresh reproduced via qmixAlways; S1-S3 add NO QMIX work outside quantiser modes). The MIXED rows: the per-axis flags (isQuant true/false) + the both-external divergence catcher (the axis-tied mutant collapses the mixed row onto the both-external draw). MUTATION CHECKS �M— DONE (2026-11-22, the hardened protocol: every mutant built to a unique binary, the build VERIFIED, no stale runs): revert-S1 KILLED (3 failures, the original bug's signature: drew -2.833 generated, want the CV 1.261); tie-the-octave-flag KILLED (2 failures, the MIXED-row divergence catcher); revert-S2 SURVIVED — STRUCTURAL: the S2 arm is unreachable (monoConnectLanding routes on the same const rd.gateType; the tie task's finding), so no march can exercise a reverted S2; drop-the-guard SURVIVED — STRUCTURAL: SpreadInterp::applyPoly is a PURE recompute (it reads the immutable slewed buffers, not the cell), so repeated refreshes are idempotent and the guard's extra S1-S3 QMIX work is byte-invisible BY DESIGN — proven by the suite's SPREAD-ARMED leg (the QMIX lane's spread cache armed; fixture 4233743815775381588 pins the guarded engine, and the unguarded mutant does not move a single digest byte; the leg now guards the refresh's idempotence itself — a future non-pure refresh would move the fixture and be caught)
  "test_poly_tie_emergent|$SE $GS $PE $CE"   # CC_PROMPT_POLY_TIE_EMERGENT — TIE IS EMERGENT: one rule at every join (mono ~:2037, poly S1, the S2 merged arm, the onset-path slide): a tie = the same degree AND the same octave (isSamePitch: sem equality PLUS |pitchV-held| < kPitchEps=1e-4 V), else a slide. The mono join compared the DEGREE only (the new octave silently discarded by extendHold); poly S1 froze on MONO's tie (connect && isTie); the S1/S2 slides never compared pitch (a held CV = the zero-interval "Legato"). 4 marches on the forestDrive rig, the SCHEDULE as the independent oracle (never isSamePitch/quantize): M1 the mono octave bug + same-pitch tie + the labels + the quant flash; M2 the poly independence matrix (mono ties/voice slides + mono slides/voice ties, per-voice 16ch CV); M3 the epsilon catcher (a mid-march microtuning retune of the same degree, +8.3e-6 V, must STILL tie — red only under the epsilon-0 mutant); M4 LegatoMax (the forced slide untouched; the same-pitch S1 connects relabel Legato->Tie). RIG TRAPS pinned in the header: the headless quantize COLD path never writes lastQuantOut (the memo then serves reset's 0.0 to repeated inputs — the suite ingests the scale; a latent engine bug for any cold mode with repeated CVs) + Mode B nullifies the internal note length (executeModeB clears holdRemain/gatePulseRemain pre-guard — no stepped MidNote edges, so the mid-hold path/S2/the MidNote arm are STRUCTURAL ZEROS here, pinned by the mode-A suites instead). MUTATIONS (all RED, builds PROVEN — the stale-binary lesson): degree-only restored (152), poly follows mono's verdict (434), isQuant dropped on the S1 tie arm (88 — the flash), epsilon 0 (1125) and huge (152). RED first: 543 failures on 78ba4cb2, 1107 on 7fe4a7ec.
  "test_poly_voices|"
  "test_probmod_roundtrip|"
  "test_qmix_octave|$SE $GS $PE"   # QMIX_OCTAVE Stage 1 (docs/design/CC_PROMPT_QMIX_OCTAVE.md + QMIX_OCTAVE_PLAN.md): the single Qmix crossfade split into TWO independent reads of the SAME r_qmix stream (degree + octave — the subgate pattern), the octave threshold following the degree threshold by default (the bit-identity gate — the split with no new control is the proof): genPitchLive re-expressed on genPitchSplit is BIT-EXACT to the frozen legacy formulas across the swept 12-TET + Micro grids (raw-float compare, association-exact reassembly incl. the clamp; the transpose's formula-grouped placement pinned — 12-TET rides the DEGREE term, Micro's octaves-only shift rides the OCTAVE term), the voicePitch truth table (both-equal rows VERBATIM: the external branch + genPitchLive; the MIXED rows compose each source's contribution by its own grouping — gen-deg/ext-oct = floor(vExt)+DEG_GEN with the transpose included, ext-deg/gen-oct = OCT_GEN+frac(vExt) THE MUSICAL CASE, outSem names the DEGREE source, mixed rows clamp [-5,+5], failed-pick mirrors, quantiser gating falls all four rows through to genPitchLive, the external operand CA-routed in both rows), and the ENGINE DEFAULT LAW (qmixOctResolved() == qmixLevel bit-exact while the qmixOctLive gate is closed — the subResLive precedent: every rack-free engine nobody resolved keeps the two decisions EQUAL, a stale stored level cannot leak)
  "test_qmix_poly|"
  "test_quantize_cache_invalidate|$SE $GS $PE"   # the quantize() memo is dropped when the active-degree set changes (a held CV no longer snaps to a zeroed fader)
  "test_qmix_rng|"
  "test_quantize_engine|$SE $GS $PE"
  "test_rate_manager|"   # CC_PROMPT_RATE_MANAGER_START: the compute-rate authority — manager-dispatched producers + skip-on-unchanged fingerprints (Stage 0: lean core; the Macro sync population is the first producer)
  "test_resolver_dir_bridge|"   # header-only: resolver step-4 BYTE-IDENTICAL gate — BOTH direction pushes' moved selection algebra (DirPolicy via redDot::resolveDirItem) vs a verbatim copy of the OLD poly line (exhaustive 242-case grid + seeded 20k full-Inputs fuzz, int equality + same-BITS pre-round float). The direction pin; step 1's spread bridge is the template.
  "test_resolver_lor_bridge|"
  "test_macro_cv_resolver_pin|"   # CA3 (CONCEPT_ODR_AUDIT) - pins MonsoonSandsManager's verbatim-copied applyMacroCV EQUIVALENT to the SandsModifierResolver it bypasses (the audit's lighter option - catch drift in either definition without the engine-side routing change). oracle = verbatim applyMacroCV = connected ? clamp(base+(cv/10)*att*(hi-lo),lo,hi) : base; other side = the LIVE SandsModifierResolver<LorPolicy>::effective Macro-own path (only ownCv set). G1a fuzzes all three real windows (LEN/OFF/ROT) x (base,cv,att,connected), 60k each, bit-exact. G2 pins the contract: disconnected->base; within-range; end-clamp at hi and lo; negative atten inverts. FINDING recorded: the two agree mathematically but diverge in float multiply ORDER - a naive route-through-the-resolver would move bits; the byte-preserving feed computes the full ordered term (cv/10)*att*(hi-lo) and passes it with atten=1 (CV arithmetic is the port-read site's job; the resolver owns compose+clamp). MUTATIONS: resolver clamp swap -> G1a; oracle drop *(hi-lo) -> G1a; oracle forget /10 -> G1a; drop effective()'s connected-guard SURVIVES - STRUCTURAL (CvTerm::contribution() already returns 0 when disconnected; G2a still pins disconnected->base).   # header-only: resolver step-3 BYTE-IDENTICAL gate — combineLOR's moved delegation algebra (LorPolicy via redDot::resolveLorItem) vs a verbatim copy of the OLD MonsoonExpanderManager combineLOR (seeded 120k-case fuzz, int equality + same-BITS pre-cast float). The LOR pin; step 1's spread bridge is the template.
  "test_resolver_spread_bridge|"   # header-only: resolver step-1 BYTE-IDENTICAL gate — SandsModifierResolver<SpreadPolicy> + the compat shell vs a verbatim copy of the OLD SpreadResolver formula (seeded 120k-case fuzz, same-BITS). The permanent pin; steps 2-4 extend the pattern.
  "test_resolver_warp_bridge|"   # header-only: resolver step-2 BYTE-IDENTICAL gate — WarpBank's resolver-routed mix/effective members vs a verbatim copy of the OLD WarpF.hpp formulas (seeded 120k-case fuzz, same-BITS mix + same resolved (f,w)). The warp pin; step 1's spread bridge is the template.
  "test_rule2_consume|"
  "test_rule2_integration|"
  "test_rhythm_decision_core|"   # STAGE R R-3: the five named predicates (C1-C5) table-driven over every MonoDecision x own-state combination — the pure-layer spec (grows with the ladder: R-4 tuple assembly, R-5 star data)
  "test_rhythm_decision_differential|$SE $GS $PE $CE"   # STAGE R R-1: the reference oracle — 24 seeded marches x 64 steps x 3 modes (clock / plain gate / gate+subgates) through the REAL executors + the shipped IMPL 2b drive; per-voice gate/accent/pitch/decision streams -> per-mode FNV-1a golden digests (the byte-identity pin for every Stage-R commit); INV-C2 (mono rest closes all poly gates), INV-ENV (poly gate never exceeds the mono envelope), INV-DET (double-run determinism)
  "test_forest_rhythm|$SE $GS $PE $CE"   # STAGE F F-1: the FOREST behavioral spec — free voices (E(v)=Own(v): mono rests do NOT close them, gates rise while mono is low, own-window self-clocking), poly containers (V3 in V2 follows V2, not V1; the captured per-container view), the star contrast (the legacy invariants hold on the AUTHORED graph), downward-edge determinism (the documented F-2 caveat)
  "test_ring_view|"   # CA5 lane addressing (CC_PROMPT_REVERSE_COMPLETIONS_THEN_CA5 Part 2, the span/RingView sub-step) — RingView{span, O, L}, the wrapping-window STORAGE read: operator[](i) = data[(O+i) & (ring-1)] with ring == the STORAGE size. The doc's mandated cases (wrap, non-wrap, O+L==ring, L==1) + the doc's own O=30/L=4 example + the ROUTING PIN: the masked row read PatternEngine::finalRandomByStrand rode (`row[step & (kPatternLengthCap - 1)]`) equals RingView(row, 0, kStepStorage)[step] for EVERY step incl. negative (two's-complement & == the double-mod) — the byte-identity the routing rides, pinned for step -3..cap+3 — + the mutable view (writes wrap into the storage). SURVEY (the commit records it): the engine's pointer+length accessor pairs do not exist (the row storage is already std::array-backed — warpRow/polyRandom return array refs), and the scattered `& (kMaskRing - 1)` masks are 16-folds on the 32-wide storage (DOMAIN reductions, not ring wraps) — deliberately unrouted, masking 31 where they mask 15 would change behaviour
  "test_ring_bar_indicator|$SE $GS $PE $CE"   # STEPS_32 Stage 3 — the ring + the inner-disc bar indicator (P6's ring-map pins, D10 as re-scoped by D15): the 16-STAY twice-around form (lamp k carries masters k and k+16; the rendered master is the CURRENT LAP's — D10's split test on the playhead) pinned lamp-by-lamp per landed frame against the D15 model oracle (playhead 1.0 > trail 0.5 > in-window note 0.35 > ghost strictly below the 0.07 rest — the hierarchy is the law); the ≤16 face bit-identical and STABLE ((16,0): no lap flip, no ghost renderable, BAR 1 lit throughout); the full window renders NO ghosts and the BAR LEDs alone carry the lap (exclusive, follow stepIndex, 4 flips over two passes + the wrap home, invariant 2 — the new bar's LED lit on the lamp-0 tick); the ghost arc at a D3 wrap window == the flip-table model's CURRENT-LAP set (scripts/d15_ring_flip_table.py); the straddling window flips ONCE per pass at the tick crossing and the window wrap restores lap 0; the TRAIL REPAIR (the 2b flip killed the comet trail on the whole second bar — trailIdx ≥ 16 could never match a 0..15 lightIdx; the lamp landing restores it incl. across the bar line); mode D and the pre-start -1 park leave both BAR LEDs silent (the % 16 landing guarded); the atomic re-scope (indicator + ghost set + playhead lamp move within the ONE landed frame)
  "test_scale_list|"
  "test_scale_nondestructive|"
  "test_send_tap|"   # header-only: per-voice send-tap contract (SpreadResolver + MacroTapBank seams)
  "test_sands_grid_windows|$SE $GS $PE $CE"   # STEPS_32 Stage 3 — the Sands probability grid's DIMMING RULE gate (the plan's "## DIMMING RULE" block): the grid's in-window cell set (the VERBATIM-extracted SandsLaneWindowCore — the rack-free testable surface; the widget's ProbabilityLane inherits it and the widget-side static_assert pins STEP_COUNT == kPatternLengthCap, compiled by the TU smoke) equals SequencerEngine::windowMaskBits's engine set — R1: EVERY off+len<=16 window phrase-wide (the <=16 dimming unchanged); R2/R3: per BAR-1/BAR-2 half for the named classes (the module default, bar-2-only, the crossing, the WRAP past 32, the straddle, the full phrase, single cells at the head/bar-2/ring-end, a short wrap, the D3 (20,25) class); R4: both bars light their intersections; R5: display only (setDisplayLOR moves the visible window without touching the edit values, the divergence flag fires, sync restores, the set is rotation-invariant); the edit mirror + windowIndexOf across the wrap; the clamp defence yields engine-agreeing windows even over-range
  "test_range_strip_gesture|"   # CC_FIX_VOICE_RANGE_STRIP_INTERACTION — the voice-range strip's THREE interaction faults (the rack-free SandsRangeGestureCore surface; the widget consumes it + the TU smoke pins the wiring): A the edge drags are delta-relative from the PRESS window (delta 0 == the press window — NO engagement jump; one cell at a time; the other edge stays; exhaustive on the ring), B the edge zones are >= max(1 cell, 8px) EACH side of the edge boundary (the body never captures within one cell of an edge; beyond is the paint arm's NONE; tiny + wrapped windows), C the rotation drag is the LANES' rule (window-relative, clamped [0, len-1] — the chevron (off+rot) is ALWAYS in-window, exhaustive (off,len,step)); + the WINDOW slide law pinned verbatim (behave as before); D the preset bank gone (grep-in-test), E the lane edge drags run the strip's press-anchored law (one core, both owners); F/G (§F+G) the lane-window constants at the cap (kLaneOffsetMax 31 / kLaneLengthMax 32, static_assert + runtime, the gesture ring == the length max) and NO bounding literal in the two managers' LIVE lane-window code (comments stripped — the 0..15/1..16 float pairs and the % 16 wraps, the midpoint-snap class)
  "test_LorDrag|$SE $GS $PE $CE"   # LOR_EDITING_BUG_LIST §PLAN 1+3 — THE DRAG REDUCER (lorDragReduce: the press/move/release state machine extracted from the GLFW handlers — the doc's ROOT ISSUE; the widget is now the translation layer) + its widget-model gate suite: 1 the edge drags one-cell-at-a-time with NO jump at engagement (START+END, a lane and the strip), 2 past 16 and past 31 — no snap at the old boundary, no wrap anomaly at the seam, offsets 16..31 APPLY (the F-domain at the reducer level), 3 ONE OWNER PER DRAG (a lane press never writes the voice window nor fires onRangeEdit; a strip press never writes a lane; the setRangeState push guard holds; the commits fire on the right surface with the before/after pair), 4 the press's zone rides the drag (NONE never engages; moves on an inactive drag are no-ops), 5 rotation in [0, len-1] for EVERY (len, off, step) and re-clamped into a resized window, 6 the body drag slides with the grab offset held (len/rot preserved, wrapping both directions); 7 (bug 9) the wrapped window's body is grabbable (drag past 32, release, press in the body, move); 8 (bug 10) a length-1 window's bar moves it, the outside bands resize (Rodney's ruling); 9 (bug 11) the strip's tint draws from the ONE windowContains law (the exhaustive oracle + the delegation pins); 10 (bug 12) the chevron's x-extent is exactly one step width; 11 (bug 13) the RAW cell index — a drag toward the grid edge crosses the seam continuously (the wrapped one-step-side window drags back); 12 (bug 14) the 1-wide outside handle bands clamp into the grid rect; 13 (bug 15) the strip's window figure meets the minimum contrast ratio (the constants pinned, the old grey-on-grey recorded); 14 (bugs 17+18) the SHARED lane playhead (lanePlayheadBar) is in-window for EVERY (off,len,rot,tick) — the VAR scan exception retired everywhere (the delegation + no-caller pins); 15 (bug 17) the identity voice's read cell folds on the RING — a bar-2 global window keeps the strip's playhead in bar 2 (the old %16 fold pinned dead)
  "test_sands_snap_geom|"   # header-only: the Sands snap magnet's PURE near-miss decision (ui/SandsSnapGeom.hpp) — same-row gap window [0,2] grid units, mirroring Rack v2 updateExpanders' exact rounded-grid-box equality (the "subpanels not snapping together" fix)
  "test_cv_span_offset|"   # CA3: redDot::cvSpanOffset is bit-identical to the LOR CV span expression it replaced — the only local proof, since both call sites are in Rack-dependent managers
  "test_spread_resolver|"
  "test_voice_lane_owner_agreement|$PE $SE $GS"   # CA4: the engine and SandsTopology must answer "who owns this voice lane / mask?" identically — the engine is never told whether a Macro is attached, so it must be PUSHED the resolved answer (20 disagreements when fed the raw store flag)
  "test_v1_is_tick_row_zero|$PE $SE $GS"   # CA7: V1's lane walk IS row 0 of the per-voice store — laneTick_/laneSign_/lanePingPongHold_ are references to row 0 of their V-counterparts, whose row 0 was never advanced (both loops start at v=1)
  "test_mono_is_voice_zero|$PE $SE $GS"   # CA7: the mono forms ARE the poly forms at voiceSlot 0 — proof of safety for deleting them, plus the surviving law (V1 is the spread anchor, in the audio AND the accessor)
  "test_prob_out_equals_bars|$PE $SE $GS"   # a probability OUT carries the VALUE its own module's bars show — value equality, not response parity: East's out read pe.warpRow (consumption) for ch1..ch15 and disagreed with the bars on 105 of 112 cells
  "test_varleg_spread_equal_footing|$PE $SE $GS"   # VAR/LEG are probability lanes like any other — every lane the spread cache is READ for must be WRITTEN by a publisher (MACRO_SOLE published 5 of 7, so poly VAR/LEG spread was applied as 0)
  "test_prob_out_accessor_parity|$PE $SE $GS"   # CA6: every channel of ONE probability OUT obeys ONE law — the lens follows OWNERSHIP, never which voice a channel carries. ch0 (V1) read the MacroOwn lens while ch1+ read the owner's, so with East alone ch0 showed neither East's spread (follow-CA) nor East's warp
  "test_ui_to_resolver|$PE $SE $GS"   # CC_PROMPT_UI_TO_RESOLVER_SPEC: the ONE-PRODUCER contract suite — effectiveProbability is the single producer (engine draw == bars == out, modulo the latch); ownership lenses, explicit voice, subsumption of the old formula; T4 (direction) + T5 (rate) structural halves land with their commits
  "test_unified_addressing|$SE $GS $PE $CE"   # CC_PROMPT_UNIFIED_ADDRESSING_SPEC Stage 1: the nested global->voice->lane chain, GLOBAL map first — the PASS-THROUGH GOLDEN PIN (six FNV-1a march digests captured pre-change: default config == GOLDEN_A/B/BS, and NON-DIVISIVE lane lengths 7/5/6 with pendulum/pingpong walks bit-identical — the case a bounded driver would break), the MAPPED RULES (the KNOWN-ISSUE fix: an authored window makes the driver the window walk, so default lanes read INSIDE the global window and lanes with their own windows compose against the container length), the driverTickAt unit table, reversibility (backward retraces forward), re-authoring re-bounds the reads
  "test_output_mask_gate|$SE $GS $PE $CE"   # LOR_EDITING_BUG_LIST bug 16 (the AUDIO regression report) answered with the doc's demanded pins, END-TO-END from the editor-store shapes through pushMaskEditor to the composed gate at every global step: 1 the all-cycle default == NO gate (every voice every step), 2 cycle + painted bits off — exactly those steps silenced, the Macro-tier voices unaffected, 3 painted CHANGED -> the gate changes (the written-but-never-read smell becomes a test), 4 abs1 + a non-full LOR — silent outside [O,O+L) incl. the WRAPPED window and the full-window identity, 5 the Macro tier's paint gates the followers, 6 the OUTPUT-STAGE structural pin (MonsoonOutputGenerator applies outputMaskPasses at engine.stepIndex on BOTH the mono and poly paths — the composition is LIVE), 7 the write-only maskPainted_ echo is GONE (the working read is the anchored copy). The suite RECORDS the audit: the report's located cause is disproven on this branch — the working read path is the anchored copy via effectiveOverlayPattern, the composition is outputMaskPasses, and the output stage calls it; the reads stay ungated BY DESIGN (b134490's model)
  "test_16_triage|$SE $GS $PE $CE"   # CC_PROMPT_16_TRIAGE (option C, Rodney's ruling) + Prompt 2 (the cycle-mode phrase anchor): "16" means THREE things — each occurrence TRIAGED, never blanket-replaced. GATE 1 THE GREP PIN: no anonymous 16/15 in the engine's CODE (comments stripped, word-boundary tokens) — every one is kPatternLengthCap, kVoiceSlots, kDefaultPatternLen, kRingLamps, or the allowlisted bucket-1 polymeter arms (len == 16 && off == 0 VERBATIM at driverTickAt/driverTickBefore + the passG twins) — the DURABLE no-untriaged-16 law; GATE 2 the pass-through arms (the 16 arm verbatim + the CAP arm: the full-ring window passes through, driverTickAt unit); GATE 3 the reset state (option C's split: the TRANSPORT default cachedLength/endStep/globalWalk_/dnaLength == the cap; the LANE-WINDOW seeds == kDefaultPatternLen 16 — the stay-16 group, the cap move DEFERRED; the identity rows == the cap, bug 23); GATE 4 the default march (a len-7 lane free-runs (T-1)%7 under the cap transport — the cap arm; a default lane reads (T-1)%16; the playhead wraps at the cap); GATE 5 the authored 16/0 bit-identity (the two arms congruent); GATE 6 the mapped 10@2 fold (unchanged); GATE 7 PROMPT 2 (an L=7 R=3 voice row under a 16-step pattern reads the phrase-anchored fold (((T-1)%16 + 3) mod 7) — the macro row's twin identical — and R at EVERY global step 1: the cycle restarts from R each phrase; was the raw congruence's free-run); GATE 8 the dividing-L congruence (L=8 R=3 under 16: the phrase anchor congruent with the old law — the goldens hold); GATE 9 kVoiceSlots == 16 at every spelling (the class alias, the namespace hoist, VoiceBank's slots)
  "test_cycle_phrase_mode|$SE $GS $PE $CE"   # CC_PROMPT_UAS_CYCLE_PHRASE_MODE: Phrase locks the voice window to the transport (O=0, R=transport offset, L=transport length; authored ignored, direction free); Custom (engine default) reads authored verbatim; default-config Phrase == old (cap,0,0)
  "test_redraw_global_transport|$SE $GS $PE $CE"   # Rodney 2026-11-24: the RE-DRAW (roll / draw-counter / slew-consume boundary) follows GLOBAL TRANSPORT in all cases -- once per global wrap, cadence = the global length, independent of any per-voice/lane window length. Pins the invariant so the future Cycle:Custom wiring cannot add a per-draw-window-lap re-draw.
  "test_macro_lane_seed|$SE $GS $PE $CE"   # CC_FIX_MACRO_LANE_SEED_AND_CONSOLIDATION: the lane SEED (t0) law — Macro's inline seed had NO identity/mapped branch (the non-pass arm the raw GLOBAL walk wG+offG), so the Macro lanes folded over the global pattern; ONE laneSeed helper now holds the window->seed law for all three loops (East mono / East poly / Macro, the branch inside, identical — laneRecomp unchanged), the Macro mapped arm seeding the MACRO ROW's frame value. GATES: 1a the default global + identity row — the len-7 lane cycles its OWN 7 ((T-1)%7, the raw-tick polymeter free-run, UA_NONDIV's visible edge, UNCHANGED); 1b a mapped global 10@2 + identity row — the shared IDENTITY law (the bounded global walk folded by the lane's length, East's arm bit-identical); 1c an authored row 8@16 CYCLE — the lane hangs under the ROW's walk (((T-1)%8)%7, period 8, restarting at the row's wrap — pre-fix the free-run, the row ignored); 1d ABS1 — the row walks the FULL PHRASE (the ring, rho=(R-O)), the lane cycling its own 7; 2 EAST UNCHANGED — V1's mono lane with the same window == the Macro lane under BOTH globals (the helper reproduces the inline law; the deep byte-identity is the battery's UA_NONDIV golden + the position-holder suite); 3 SAME WINDOW -> SAME TICK — the drift-proof: V1's mono lane, EVERY follower V2..V16's lane and the Macro lane produce the SAME tick for every tick (the three seed sites, one law); 4 V1..V16 voice-independence (one global row); 5 the STRIP READ — macroFrameRead_ walks the authored window [16,24) (the row's walk — pre-fix the GLOBAL walk folded %16, bug 17's twin at this tier), R phase-shifting the walk (rho=R) with the lane inheriting the shifted frame value
  "test_voice_frame_read_offset|$SE $GS $PE $CE"   # CC_FIX_VOICE_FRAME_READ_OFFSET — the frame READ cell (voiceRead_/macroFrameRead_, the strip playhead) was a 2nd representation of the voice read, separate from the frame VALUE the lanes seed off (frameT0=wnow); it recomputed placement as wnow+(abs1?O:offG+O), adding the global offset in CYCLE only, so offG!=0 slid the strip playhead to rotation+offG ("the offset gets added to the rotation"). Collapsed to ONE frame-derived law read=wnow+O (no offG, no mode branch; abs1's offG rides in wnow). GATES (reproduce-first, FAIL pre-fix for offG!=0): 1 macro cycle read lands on the rotation (O+R%L) at global step 1 and stays in windowContains(O,L) for offsets {0,2,3,5,7} over a row roster; 2 the same on the East V1 per-voice path. offG==0 bit-identical.
  "test_variation_scan_display|$SE $GS $PE $CE"   # fix/variation-scan-display — the VARIATION lane's gate-mode SCAN-AHEAD chevron (bug 18 retired it on a false "the scan leaves the window" premise; the restore brings back the five variationLanePlayhead* sites). ENGINE INVARIANT (E1-E3, reproduce the SAFETY): stepAdvanceStrandIdx delegates to getStrandIdx — (((tick+delta)%len+len)%len+off)%ring is ALWAYS in [off,off+len) for ANY signed scan delta (mono identity, mono dialed L7/O5/R3, per-voice Local East L6/O4/R2); at delta 0 it is bit-identical to the shared playhead (getVariationStep / ...ForVoice). STRUCTURAL PINS (S1-S4, the before/after oracle): the variationLanePlayhead* callers are PRESENT again at all five sites and read stepAdvanceScanDelta (bug 18's no-caller grep was the inverse — this FAILS on the retired engine, PASSES restored); non-VAR lanes still delegate to the ONE lanePlayheadBar law
  "test_macro_shared_state|$SE $GS $PE $CE"   # CC_PROMPT_MACRO_RESOLVER_AND_IDENTITY (LOR_EDITING bugs 19-21 + 23) — the MACRO-follower coverage the battery lacked, driven through VoiceResolver for ALL 16 voices incl. the mono slot: 1+3 the SHARED WINDOW (a Macro window O=16 L=8 — EVERY follower V1..V16 reads [16,24) with the identical period in lockstep; the mono slot's reads equal every other slot's — NOT special), 2 the SHARED MASK (a painted Macro mask gates every follower identically at every step; all-on passes everywhere, all-off mutes everywhere), 4 IDENTITY = the FULL voice window (the cap sentinel — was the literal 16; the identity voice unrestricted within the global window, the reads spanning all its cells; the global length changed mid-play leaves it unrestricted), 5 the GREP PIN (voiceLorIdentity + the two pass-through checks spell the named constant). RECORDS THE AUDIT: bugs 19-21's located cause (the raw-v liveness test) does NOT reproduce at the engine level — the loop's body resolves every live slot through effectiveVoiceLor, all followers share the window (gates 1-3 pass pre-fix); the PART-A resolver routing lands as the mandated hygiene with these gates proving the no-change; gate 4 is bug 23's failing-first reproduction
  "test_phase_tier|$SE $GS $PE"   # PHASE_TIER Stages 1+2 (docs/design/CC_PROMPT_PHASE_TIER.md + PHASE_TIER_PLAN.md): Stage 1 the transport phase span — span probes at 16 == the old p16*16 formula (bit-identical) and at 32 == p16*32 (the full-span D9 answer), the 32-step sweep covers ALL 32 steps with period 32 (FNV-1a digest equality, binary-exact pulse drive, the span wrap reads continuous-forward), the 16-span cycle lands k%16 every span (drift-rule consistency, no strobe), the bar-2 jump lands the MUSICAL step (the steps-32 kMaskRing-flip regression repair), the PHASE-STEP RULE (phaseStepFor == (startStep + absStep%len)%ring, always in-window, == absStep%16 at the default window — one rule both sites, snap + drift check). Stage 2 the subphase tier — UNPATCHED == process() exactly (the delegate, dirs neutral, reseed on a fresh cable), the QUOTIENT/REMAINDER pins at regionSize 1 bar AND 1 quarter (hand-computed seed probes incl. the wrapped transport input and the exact-boundary coarse; 8 regions across the two bars — the doc's own numbers), the transport's within-region fine motion QUANTISED AWAY (no position move, no edges), the subphase positions within its region continuously, the SIGN-PRODUCT MATRIX (fwd·fwd = forward, fwd·rev = backward, BOTH-reverse = FORWARD — the design doc's open check adjudicated intended; a flat tier carries no direction, the other tier's sign governs), the REGION LANDING through the EXISTING jump contract (jumpSteps == regionSixteenths (the replay unit is the STEP — the same number at 24), same sub-position in the new region, snap + drift rule accept it), NO-CROSS (a full subphase sweep through its ramp wrap never leaves the region's pulses — the floor mapping keeps it STRICT) and the wrap as a backward jump inside the region ("its jumps stay inside one bar"). Stage 3 the DISPLAY CONFIRM — the ring lamp + the inner-disc BAR LEDs read engine.stepIndex alone, so the pin asserts the display law under subphase: a full subphase sweep inside a bar region walks ONLY that bar's cells (the lap never flips — "no jumps between bars" made visible in the disc), the lap flips EXACTLY at the region landing (the clock-reading invariant), and the twice-around lamp feed stays coherent
  "test_macro_lane_holder_retire|$SE $GS $PE $CE"   # CC_PROMPT_RETIRE_MACRO_LANE_HOLDER — the display-only macro-tier lane holder (macroLOR_ -> macroLanePhase_ -> macroLaneTick_/macroLaneSign_, the last parallel position tracker) is RETIRED; the Macro strip's playhead + direction cue read the DERIVED VIEW macroLaneDisplay: the macro ROW's frame authority (macroFrameT0_) mapped through the lane's FULL latched LOR from the per-voice path (effectiveLaneLor) — see == play. Reproduce-first (captured pre-fix): P1-fact the holder matched the audio at equal LEN + nonzero O/R (the draw re-applies O/R — the doc's no-divergence branch, ODR cleanup there); P2-bug the holder walked the WRONG domain when the per-voice latched LEN diverged from macroLOR_ (a voice's own LEN CV patched). AUDIO byte-identical: the holder fed no audio reader — the battery passing unchanged is the deletion's audio-safety proof
  "test_bug6_commit_wrap_guard|$SE $GS $PE $CE"   # CC_FIX_BUG6_COMMIT_EDGE_FINDING — the REGRESSION GUARD for the BUG 6 commit edge: the probability-lane offset-CV commit lands EXACTLY at the true voice-frame wrap (laneTickFor(dir, phase+1, L)==0, P12's reference), ONCE per pushed CV, across four scenes — A static period, B global length modulated (windowed voice, period fixed), C MASK_DYNAMIC full-phrase voice + global modulated (latch on the constant 32-ring), D the voice's OWN length CV'd (period genuinely moves, commit chases the CURRENT period's wrap). Reproduce-first found NO off-wrap scatter in the engine; this pins that the agent's "unstable recompute" edge is in fact congruent with the maintained phase (+ the re-seed on key change) so a future edge change can't silently re-break it. The finding: global range NEVER moves the probability-lane commit edge; only the voice's own length/direction does (correctly). PASSES on the current engine (a guard, not a reproduce-first failure)
  "test_playhead_slot_edge|$SE $GS $PE $CE"   # CC_PROMPT_REVERSE_VOICE_ROTATION_EDGE — the strip playhead draws the PLAYHEAD SLOT (the read cell minus the rotation fold minus the reverse anchor bias — playheadSlotBar, lanePlayheadBar's POSITION twin), so the sweep ENTERS at the direction-entry edge (LEFT fwd / RIGHT rev) reading rotation content R, for EVERY R, both directions, O swept {0,2}. Reproduce-first: the pre-fix draw fed the strip the RAW read cell (the drawn slot == content == R at the read-R step — the LEFT-side slot in reverse, exactly the LEFT edge at the R==0 degeneracy that hid this next to the commit-edge bug); the diag table (test/diag_reverse_rot_edge.cpp) matched the doc's headless observation exactly, and the old-law mirror is pinned INSIDE the test as still violating (the pre-wiring run of the property checks FAILED from the first non-degenerate R). The modulated-rotation edge case (the doc's agreed addition): a voice-rotation CV landing at the commit edge (the voice row's phrase-edge cadence) re-folds the slot ATOMICALLY to the NEW rotation — not the old, not one step late, no early jump — swept old→new pairs (none degenerate), both dirs. Commit timing UNTOUCHED (voiceFrameEdgeLive_/638879aa); the read cell (the audio truth) UNTOUCHED; laneTickFor UNTOUCHED
  "test_problane_phase_coupling|$SE $GS $PE $CE"   # CC_PROMPT_REVERSE_PROBLANE_ROTATION_EDGE UPDATE 2 (the re-aimed lever: the lane PHASE coupling, not the draw) — the transport step at which the prob-lane playhead sits on its rotation cell COINCIDES with the step at which the VOICE is at its DIRECTIONAL first step: the LEFT cell (O_v) forward, the RIGHT cell (O_v+L_v-1) reverse ("in reverse the voice's first step is the right end"). THE RIG is the faithful V1 config: the WINDOWED voice row (O=3 L=6, cells 3..8 — the `8 7 6 5 4 3` walk at R_v=5) reversed via voiceLorDir_[0], the lane cells LEFT AT FORWARD so the lanes reverse THROUGH the voice (the multiplicative rule), with the ANTI-LYING GUARD asserting the lane walk actually follows the voice's direction (the doc's config trap — a rig whose lanes still walk forward proves nothing). THE FIX: deriveHolders' mapped rows hang the lanes off the ENTRY-ANCHORED frame value (wnow - walkEdge(vd, L)) — the rotation-hit phase tracks the voice's directional first step; forward byte-identical (edge 0), abs1/identity untouched, the strip read (voiceRead_) and the commit edge untouched. Reproduce-first (diag_problane_phase_coupling, the pre-fix table in the commit): the un-anchored tie put the rotation-hit on the LEFT-extreme steps in BOTH directions — pinned INSIDE as the OLD-law mirror still violating (reconstructed on the LEFT-extreme steps). Sweeps: both dirs x R_v {0,2,5} x lane R 0..5 (L_l==L_v: the hit set EQUALS the extreme-step set) + a shorter lane L_l=4 (the coincidence at the extreme step for any lane length) + the coupling law (the tick realizes the anchored frame) + the strip-unchanged guard (the entry read O_v+R_v, the read in-window). AUDIO: under reverse windowed voice rows the lane probability read shifts one transport step (the rotation content at the RIGHT-extreme wrap, not the LEFT) — the accepted engine-side lever, the differential in the commit
  "test_rotation_commit_gate|$SE $GS $PE $CE"   # ROTATION-SYNC take 2 (2026-11-29c, Rodney: "wire the modulate at rotation") — the cycle commit fires when the voice READS its rotation cell (read cell == O+R mod L), NOT at the window edge. Replaces the law pinned by test_cycle_commit_edge (CC_FIX_CYCLE_COMMIT_WINDOW_EDGE): the two are the mirror halves of one discriminator and cannot both pass. WHY IT FLIPPED: the edge law belonged to an EDGE-anchored lane frame; under the rotation-aligned frame (anchor wnow - rho) the edge commit landed (L-R) ticks after the rotation-sync moment forward and (R+1) reverse, displacements tracking R AND the transport length via Phrase normRot(R,L) — the lane windows changed MID-LAP at an unpredictable moment (Rodney: "inexplicable mid-run modulation event time"). Sweeps: the discriminator (mapped L=8, O {0,3}, R 0..7, both dirs — the commit cell MUST track R), direction symmetry (the edge law reverse +1 is gone), Phrase zero-displacement (TL {8,12,16,32} x off {0,5,8} x authR {1,5,20}: commit tick set EQUALS rotation tick set), and the bounce cadence as MEASURED (Pendulum once per period and R-INDEPENDENT — the edge law fired 9/12/15 at R=0/2/5; PingPong double-hits on ADJACENT ticks because its period repeats endpoints, so the voice really reads its rotation cell twice in a row). Reproduce-first VERIFIED: 104 failures on the restored edge gate
  "test_netsteps_model|$SE $GS $PE"   # CC_PROMPT_POSITION_RESOLVER_C3 - the NET-STEPS model: one signed counter (pos_.netSteps(), +1/-1/0 per step, first motion enters, reset re-inits, no re-park) reproduces the engine CYCLE read as (netSteps+R) mod L. T1 pins it across forward, mid-phrase FLIP (retrace), HOLDs, and R/O/L changes; T2 cold reverse from zero; T3 locks the one divergence - reverse straight after a real window change (the engine re-parks, the model stays drift-free = the C3 choice)
  "test_position_consolidation_bridge|$SE $GS $PE $CE"   # POSITION_RESOLVER_CONSOLIDATION — the step-1 BYTE-IDENTICAL bridge: every value the consolidation introduced is a pure re-expression of what ships, swept over the full grid — walkFold == laneTickFor+anchorBias (dir x len x t, negative-safe ticks), walkEdge == the shipped wEdge law, the four WalkPolicies' declared anchorBias()/entryEdge() == the runtime constants (the concept static_asserts completeness — an incomplete policy is a LOCATED compile error), PositionResolver::playheadSlotBar == the shipped CC_PROMPT_REVERSE_VOICE_ROTATION_EDGE expression (moved verbatim out of SandsRangeGestureCore; the ENTRY-EDGE property re-proven through the POLICY face closed-form: at the entry frame value rot the slot is LEFT fwd / RIGHT rev for every len/rot/off), signedPhraseCoord == voiceFrameEdgeLive_'s shipped inline vCoord. The AUDIO byte-identity is the whole battery passing unchanged — the reads flow through the migrated sites (the established deletion-safety proof)
  "test_lor_phrase_latch|$SE $GS $PE $CE"   # CC_PROMPT_CADENCE_C1_LOR_PHRASE_LATCH — the FIRST deliberate behaviour change: nested LOR latches at the ADDRESSED-AGAINST frame (voice row + Macro row at the global phrase edge pos_.phrasePos()==0, probability lanes at the voice-frame edge voiceFramePhase_[v]==0 — an identity row's pass-through cycle IS the phrase), edge-triggered on the LIVE boundary (the 8->6 trace: the shrink moves the latch point to the new earlier wrap), global L+O stay step-rate, C2 keep-counting pinned (phrasePos folds mod the new length, never re-seeds). A/B/C march structure (old-value / new-value-from-reset / change-mid-march) on MAPPED rows — the reads are pure in (phrasePos, L, O, R), so C==A until the edge and C==B from it, bit-for-bit. Reproduce-first: the four latch pins FAIL on the pre-slice engine (the store change bit the next step); the C2 pin already held and is pinned to survive
  "test_lane_preview_unify|$SE $GS $PE $CE"   # CC_PROMPT_LANE_RANGE_DISPLAY_UNIFY Stage B — the PENDING-PREVIEW accessors (effectiveLanePreview/effectiveMonoLanePreview/effectiveVoicePreview/effectiveMacroRowPreview = base + laneLorCvPend_/voiceLorCvPend_/voiceLorCvPendMacro_, the SAME lorRowClamp_) are the wireframe's authority: base + PENDING (the live-modulated window exactly) vs the effective reads' base + COMMITTED (what plays). G1 identity (no CV: preview == effective == base, every tier); G2 the A/B divergence (pending pushed, not committed: preview == base+pending while effective == base — the pair the wireframe exists to draw); G3 commit follows (at the C1b gate committed == pending → preview == effective again); G4 the clamp (the composed row runs lorRowClamp_ identically); G5 the Stage-C suspend (the suspended item's effective HOLDS while its preview keeps tracking base+pending — the drag-time divergence the wireframe shows; per-item, the reducer's zone map); G6 read-only (previewing writes nothing). Reproduce-first: G2/G3/G5 had no accessor before this stage (the suite does not compile against the pre-Stage-B engine — the compile failure IS the reproduce); NO audio path reads the preview — the battery staying byte-identical is the read-only proof
  "test_uas_abs1_mask_ring|$SE $GS $PE $CE"   # CC_PROMPT_UAS_ABS1_AND_MASK_RING — the abs1 + painted-overlay rulings on the CURRENT GLOBAL PHRASE ring: A-series (abs1: the gate [O,O+L) on G, content (s+R-O) mod G, the declared L never clamped, A7 the G 8->4 sweep drift-free) + P-series (the overlay ABSOLUTE on the G-ring: P1 mask-period==L => identical loop iterations; P2 period!=L => the iterations DIFFER — the phasing feature asserted as such, never an A==B failure; P3 abs2 R-invariant vs abs3 (k-Δ) mod G; P4 the overlay ANDs the abs1 region => non-contiguous sounding; P5 the G 8->4 dormancy — bits beyond G preserved on the 32-wide storage, restored on regrow, rotMaskRing wraps on G). Reproduce-first: P3/P5b fail on the 32-ring engine (the mute pushed off the phrase / no G-wrap). The storage stays 32-wide; only the EVALUATION ring changes
  "test_reverse_anchor_ring|$SE $GS $PE $CE"   # CC_PROMPT_REVERSE_ANCHOR_OFFBYONE — the reverse voice/lane anchors ONE CELL LEFT of rotation: laneTickFor(Reverse,1,L) = -1 ≡ L-1, so a reversed row at the parent's first step sat at R-1 walking R-1,R-2,... — contradicting the UAS "R is the cell the voice is at when the global is at its first step, ANY direction". THE FIX: the ONE helper anchorBias(dir) = {F:0,Rev:+1,Pend:0,PP:0} applied uniformly at EVERY rotation-anchored read (voiceFrameTickAt's abs1+CYCLE arms, the derive's macro/voice wnow arms + their wprev sign twins — the constant cancels in the differences so the cues are unchanged exactly — laneRecomp's cur/prv, the macroLaneDisplay twin): the reverse walk starts at 0 before +R. laneTickFor UNTOUCHED (the time-symmetric primitive the bounce walks + the STEPS_32 goldens depend on); Pendulum/PingPong untouched (already anchor at R). GATES: the reverse voice read == R at phrasePos=0 (R 0/2/6, windowed G<L + full G=L), the sequence R,R-1,... (R=0,G4,L8 -> 0,7,6,5); the abs1 reverse anchors like forward; a probability-LANE reverse read anchors at 0/its rotation cell; the regression — F/Pend/PingPong unchanged. Reproduce-first: 44 checks fail pre-fix (verified by stashing the engine edits)
  "test_phase_rotation_anchor|$SE $GS $PE $CE"   # CC_PROMPT_POSITION_RESOLVER_SLICE2B_PHASE — the PHASE-mode rotation anchor (slice 2's gate/clock fix REGRESSED phase: snapToPhaseStep -> pos_.snapTo set the COLUMN only, so the direction was STALE — decreasing the knob 'jumped forward' — and after a reverse gate movement even a forward sweep read one past R). THE FIX: pos_ stays the ONE authority in every mode — the snap feeds it the SWEEP DIRECTION (per snap, the sign of the absStep change between consecutive PPQN quantisations, hold-last-on-0) and the RAW PHRASE POSITION (forward wrapMod(absStep, lenG) == wG, bit-identical; backward wrapMod(-absStep, lenG) — the steps back to the CYCLE-0 entry: the phase entries are the 0% AND 100% crossings, not the gate traversal's endStep boundary). deriveHolders' sPos = dir*phrasePos law UNCHANGED. GATES (4 configs x each): 1+2+4 FORWARD — R at BOTH extremes (0% and 100%), counts up through the window == the pre-slice-2 wG fold BIT-IDENTICAL, the jump to R at the far extreme; 3 BACKWARD — counts DOWN from R (decreasing the knob reverses), the jump back to R LAST; 5 the STALE-DIRECTION repro — a reverse gate movement then a forward phase sweep walks the FORWARD sequence. Reproduce-first: gates 3+5 FAILED pre-fix (6 checks; the forward path was already wG-correct from fresh — the doc's direction-only question answered: forward needed nothing, backward needed the phrasePos reconciliation too)
  "test_phase_holder_bridge|$SE $GS $PE $CE"   # CA5 (CC_PROMPT_REVERSE_COMPLETIONS_THEN_CA5 Part 2) — the PhaseHolder extraction's BYTE-IDENTICAL bridge: the "maintain a walk PHASE congruent to a driver coordinate, re-seed when the walk KEY changes" lifecycle (five inline copies in tickHolders + the anchorTransport re-rolls) is ONE law in PositionResolver::PhaseHolder. THREE gates: (1) the closed-form grid — the moved law vs a VERBATIM copy of the shipped ternary, 705k cells over (phase x storedKey x key x t0 x k x period), both arms of both laws; (2) the engine-march congruence — every holder's phase stays congruent to its driver t0 mod its CURRENT period across forward, the RETRACE (advancePlayhead(-1)), the STOP (the offsets-only refresh, k=0), the ANCHOR (anchorTransport, the re-seed form) and the FREE-RUN (G=10 with a shorter lane — the 2026-11-21 carry-over's rig); (3) the resolver characterization (the doc's untested list) — the host stop/rewind/phase-snap effects on entryDir_/readCoord pinned AS SHIPPED: a stop moves nothing, a rewind walks the SAME coordinate backwards (the TRUE-RETRACE convention — the doc's cleaner read = f(t-t0, config) fold is NOT byte-identical under reversal, the retrace is path-dependent by design, so the entryDir_ model stays), a snap feeds its own raw phrase, a window change re-anchors entryDir_ while an in-window column survives. walkKeyOf UNCHANGED (the parent-cycle blind spot stays the engine's key policy — the gated, reproduce-first next step owns it)
  "test_reverse_rotation_anchor|$SE $GS $PE $CE"   # CC_PROMPT_POSITION_RESOLVER_SLICE2_DERIVE — THE ORACLE (the reverse-rotation acceptance test, the whole point of slice 2): the voice rotation must sync at the FIRST-PLAYED step of the phrase — forward startStep (the lower bound), reverse endStep (the O+L upper bound) — in BOTH directions and after a mid-run direction change. Was anchored to globalWalk_==0 (the FORWARD entry only) so in reverse the rotation landed mid-phrase: the REVERSE and FWD->REV gates FAILED on the pre-slice engine (15 checks — the honest reproduction; FORWARD passed, confirming the forward anchor). THE FIX (slice 2): the derive's CYCLE branches fold the resolver's TRANSPORT-SIGNED phrase coordinate (+phrasePos forward / -phrasePos reverse — 0 at the entry in BOTH directions by construction, the SAME traversal that produces the played column), so the rotation anchor is phrasePos==0, direction-agnostic. Gates: (1) the read never leaves the window; (2) at every phrase entry (t % lenG == 0) the read == rot (O + R%L ring-wrapped) — forward AND reverse; (3) FWD->REV: every reverse entry (stepIndex == endStep, the direction-stable truth) reads rot. The sweep: Rodney's config {8,4,8,0,3} + voice-shorter {8,4,7,1,4} + full-ring non-dividing {16,0,7,2,4} + odd window {12,5,5,2,3}
  "test_variation_centre_hold|$SE $GS $PE $CE"   # CC_PROMPT_VARIATION_CENTRE: knob 0.5 == repeat-in-place (no forward creep) — the gate-mode centre. THE BUG (verified): at p==0 the HOLD is correct but every held rise called scanHold_ (the freeze fix) unconditionally, and with |p|==0 the escape never comes (~1/|p| = inf) so scanOfsV_[0] grew without bound — the VARIATION lane / chevron creeping forward indefinitely at the neutral centre. THE FIX: scanHold_(p) self-gates on |p| > kVariationCentreEps (1e-3f — knob 0.5 maps to exactly 0; CV2/Junction noise to ~10mV holds cleanly; an intentional 1% knob = 0.01 still scans); the resolved mono p threads in from the two HOLD branches. GATES: p==0 — every rise HOLDS + scanOfsV_[0] stays 0 + stepAdvanceScanDelta == 0 (the chevron sits still) — FAILED pre-fix, PASSES after; p>0 — every held rise grows the scan +1 (mod varLen), motion re-anchors, the delta forward-signed (the freeze fix UNCHANGED); p<0 — the same law, the delta backward-signed (unchanged); the eps boundary — 5e-4 holds cleanly, 0.01 scans. Variation stays COUPLED to direction (the sign of p) — purely the centre. Reproduce-first: the p==0 gates failed on the pre-fix engine (the honest creep reproduction)
  "test_painted_mask_static|$SE $GS $PE $CE"   # PAINTED MASK IS STATIC (follow-R/abs3 RETIRED Rodney 2026-11-21, machinery deleted 2026-11-30, the accept-and-ignore params + save/load keys deleted 2026-12-08): the painted mask holds its absolute global steps for every R and every voice direction (the old re-pin shifted EARLIER for all directions — wrong for Reverse, undefined for Pendulum/PingPong). 8 failures before
  "test_abs_cycle_consistent|$SE $GS $PE $CE"   # CYCLE-CONSISTENT ABSOLUTE MODE (Rodney 2026-11-21, UAS doc RESOLVED block): abs1 (range base) == cycle + a mute. At every SOUNDING step the voice read AND the per-strand lane ticks equal cycle mode's; the probability-lane latch edge fires at the SAME steps as cycle (the voice range edge, not the global edge, not the mid-range entry); silent steps put the playhead on the global step; exactly min(L,G) steps sound per pass. Sweeps O/R/direction incl. O not a multiple of L, a ring-wrapping window and L not dividing G. 2886 failures on the old full-phrase abs1 read
  "test_polymeter_realignment|$SE $GS $PE $CE"   # CLAIM A7 (CLAIMS_EVIDENCE.md): per-lane LOR polymeter — length-7 vs length-5 in a 16/32 global: tick = t mod L, realign at lcm, 35 distinct joint states, reverse retraces. Observation recorded in the header (lanes restart at the global edge for G other than 16/32)
  "test_engine_reverse_roundtrip|$SE $GS $PE $CE"   # CLAIM A1: forward N then reverse N — column retraces in every config (4 directions x cycle/abs1 x O/R/L); lanes+read retrace exactly with no voice window. KNOWN GAP reported (not failed): with a voice window the read/lane ticks come back one step ahead under reverse transport (rotation-anchored convention)
  "test_lane_voice_matrix_shape|$SE $GS $PE $CE"   # CLAIM A2: 16 slots x 7 lanes — 1792 probability cells + 336 LOR values are each an independent store (guards the VAR->REST / lorStoreBank aliasing class). Mutation-checked: aliasing lane&3 fails it
  "test_abs_window_extent|$SE $GS $PE $CE"   # ABS1 window extent (Rodney 2026-11-21, ruling A): abs1 = cycle with the cycling off. Every SOUNDING step (global step inside [O,O+L), the output gate) reads a cell inside the window; rotation wraps INSIDE the window; a reverse voice enters at R and counts down. Exactly L steps sound. CYCLE control unchanged. FAILED 15 on the pre-fix abs1 derive (read ran O..O+G-1 past the window for R!=0 and mirrored over the G ring in reverse)
  "test_position_past_entry_pins|$SE $GS $PE $CE"   # CC_PROMPT_POSITION_RESOLVER_NETSTEPS - the past-entry read law. THE GAP (step 1): nothing pinned what the read does once the transport travels PAST its own phrase entry - test_reverse_rotation_anchor gate 3 marches forward lenG+3 then reverses down to fwdCol[0], stopping exactly ON the entry and never crossing it, so the whole past-entry region was unpinned (which is why the slice-4 readCoord swap was caught only by unrelated goldens, and only at lenG == L). THE LAW NOW (step 2): readCoord = netSteps % lenG, C++ truncated so the sign rides the count - no entryDir_, no direction field - which makes the read a PURE FUNCTION OF netSteps: where you are, not how you got there. Gates 1-2 pin that HISTORY INDEPENDENCE by tabulating a cold forward run and a cold reverse run as reference, then walking fwd-3-then-reverse (and its mirror) across the entry and a full lap beyond, asserting every step reads what a COLD run reads at the same net offset. REPRODUCE-FIRST: 140 checks FAIL on the pre-swap entryDir_ resolver and PASS after. What it REPLACED: readCoord signed its magnitude by entryDir_ (the first motion since reset/window change), making it a pure function of the played COLUMN - a retrace that held even past the entry, costing a bit of hidden entry history that could anchor only ONE entry point. Gate 3 is the invariant the swap must NOT touch (containment + rotation at every phrase entry; pure forward and cold-reverse runs are bit-identical under both laws). CONTROL config {8,0,4,0,1}: L divides lenG so both laws agree - if the control moves, a change did more than the past-entry one. GATE 4 (step 3) pins the EDGE law after atPhraseEdge() replaced the column-derived phrasePos()==0 at the five edge sites (draw edge, identity row, LOR latch, lane-offset COMMIT gate, atPhraseEdgeC1): (a) pure-run EQUIVALENCE - bit-identical to phrasePos()==0 forward and cold reverse; (b) the LIVE boundary - global 8->4 at step 8 puts boundaries at 12 AND 16 (C1 live-boundary + C2 keep-counting, so the emergent cadence property survives: each level still asks its parent "are you at your wrap THIS step?"); (c) history independence after a mid-run FLIP, where the edge tracks the NET position instead of re-anchoring onto the new direction entry. Pinned at the resolver because the engine goldens turned out not to cover flip edge timing AT ALL - migrating all five sites broke zero behavioural tests, only a source-shape grep gate. Needs Rack feel-test for BOTH the audible past-entry read delta and the flip cadence delta (dice/slew redraw, LOR latch, commit)
  "test_position_resolver_identity|$SE $GS $PE $CE"   # DESIGN_POSITION_UNIFICATION SLICE 1: the golden-identity harness — the PositionResolver resolver is a PURE MIRROR (advanced alongside stepIndex/globalWalk_, consumed by NOTHING) and this PROVES it reproduces both bit-identically: playedColumn()==stepIndex at EVERY step across the sweep (every window 16@0/8@4/12@5/10@3/32@0/7@0 x every direction program fwd/rev/fwd->rev/rev->fwd->rev, from reset, across mid-run flips, across setWindow re-authors + the park/re-anchor, and after the phase snap); phrasePos()==globalWalk_ in every FORWARD segment (the invariant col-startStep==globalWalk_ moves ±1 on both sides — survives the flips); phrasePos()==the direction-aware offset from the ENGINE's own bounds (the copies cannot drift); the entry law (phrasePos==0 exactly at startStep fwd / endStep rev — the direction-stable truth); the LaneDir matrix (F/R/P/PP at the voice+lane levels) does NOT disturb the mirror + the composed lane direction follows the MULTIPLICATIVE rule (F x F == R x R, the double-reverse composes to forward; F x R == R x F, the single reverse flips); CLOCK mode (the global forward-only); the DEFAULT cap window. FINDING (documented, not pinned): a mid-run setWindow re-author re-bounds globalWalk_ unilaterally while the column keeps its place — a THIRD desync class (beyond the reverse one the oracle reproduces); the re-author march pins only the column mirror. Slice 2 migrates the derive to phrasePos (test_reverse_rotation_anchor goes green there)
  "test_played_column_consumers|"   # DESIGN_POSITION_UNIFICATION SLICE 3 (CC_PROMPT_POSITION_RESOLVER_SLICE3_CONSUMERS.md): the CONSUMER-migration structural pin (grep-in-test, the D precedent — a pure source slurp, no engine units). The position CONSUMERS read pos_.playedColumn() and NO bare stepIndex: getStepLightBrightness/getBarLightBrightness (the ring lamp + trail + the inner-disc bar LEDs), shouldTriggerStep, executeStep (result.forStep at BOTH the MidNote early-return and the tail), MonsoonModeController::updateLastStepIndex, Monsoon's lock tick feed, MonsoonOutputGenerator's mask step (the two Rodney rulings — the lock feed is a one-token transport change not a widget read; the mask read fits the consumer definition). The AUTHORITY sites KEEP the working variable (setWindow/advancePlayhead/snapToPhaseStep — swapping would be circular, pos_ advances ALONGSIDE stepIndex inside them). Bit-identity is the identity harness + the goldens' proof; this pin guards the regression headlessly. Reproduce-first: the consumer gates FAIL on the pre-slice engine
  "test_warp_lock_gate|"   # G4 lock+undo sweep (#377): structural pin that the warpUiScope_ drain is lock-gated on lockManager.queueFires() and follows the tick (not an ungated pre-tick drain). Source slurp, no engine units (the D precedent). Sounding/boundary-commit behaviour is a Rack feel-test. Reproduce-first: FAILS on pre-G4 source (bare switch near setWarpBank)
  "test_position_holders|$SE $GS $PE $CE"   # POSITION_HOLDER_MODEL.md: the counter is DEAD — every walk owns a bounded phase — the pins: march equivalence vs the f(counter) closed forms (all four shapes, non-div 7/5/6, mono + per-voice), backward retraces forward, the re-anchor law (a mid-run len/dir change == f(t, newParams) exactly), the warm-phase law (pass-through → mapped → pass-through round-trip), the anchor law (reset / phase snap / the Beat-1 hard reset), the offset diff (a hand seed / the activation zeroing absorbed exactly), the write-site law (the transport's own position: ±1 on the events, verbatim on the refresh)
  "test_step_advance|$SE $GS $PE $CE"   # CC_PROMPT_GATE_STEP_ADVANCE_SPEC Stages 1+3 + CC_PROMPT_STEP_ADVANCE_CONSUMPTION Stage 2: the gate-mode probabilistic step-advance — decideAdvance table (incl. the Stage-2 bipolar branch, SOURCED: p<0 reachable, backward walk + wrap pinned, the candidacy/advance pair decoupled), the p=1 GOLDEN PIN (byte-identity with the pre-feature engine, digests captured pre-change), the trajectory == the mirrored rule per rise, the p=0 held repeat (no re-draw branch — Rodney 91b100c), the three-level main/ratchet/ghost hierarchy on the resolved ADVANCE columns behind subResLive, clock/phase untouched
  "test_subgate|$SE $GS $PE"
  "test_subgate_accent|$SE $GS $PE"   # the ACCENT verdict on subgate (ghost + ratchet) onsets - the coverage gap Rodney flagged 2026-11-24: subgate x legato/rest is asserted directly (test_subgate) but accent-on-ghost/ratchet was only IMPLICIT in the march digests. THE RULE: accented = (r_accent < accTh), accTh = subResLive ? subRes[subLevel][ACCENT] : accentProb, subLevel = RATCHET|GHOST; no accent on a rest; a tie carries the onset's accent. Robust thresholds (accTh 1 accents always, 0 never). G1 ratchet reads subRes[RATCHET][ACCENT]; G2 ghost reads subRes[GHOST][ACCENT]; G3 PER-LEVEL routing; G4 a rested ghost is never accented; G5 a tied sub-cell CARRIES the onset accent (LegatoMax at legTh=1); G6 non-subResLive fallback uses accentProb; G7 POLY per voice - every SOUNDING voice follows ITS OWN subRes[GHOST][ACCENT], flipping a voice flips only it. MUTATIONS (engine): mono accTh ignore subRes -> G1/G2/G3; mono onset accented=false -> G1/G2; rest accented=true -> G4; tie branch (:2065) stops carrying -> G5; poly accTh fixed to slot(1) -> G7.
  "test_subgate_knobs|"   # header-only: the subgate-tier consumer-group bank + the three-way resolver (CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC + STEP_ADVANCE_CONSUMPTION Stage 2) — byte-identity default, tier 1 / 2a-global / 2b-follow-main precedence, post-resolution delta clamp (per-decision range: [-1,+1] for ADVANCE, [0,1] for the rest), bank defaults, persistence round-trip (deltas session-lived), absent-keys ⟹ defaults, short/wrong-typed arrays
  "test_var_leg_rest|"
  "test_voice_channel_mapping|"   # header-only: pins poly output-channel(i+1)->V(i+2) and Lantern global-voice g->V(g+1) (the two off-by-ones: Rack showed row 2 missing / lane N drove row N+1 / V16 never output). RED on slot(i+1)/slot(pv_i+1).
  "test_voice_conventions|$SE $GS $PE"
  "test_voice_resolver|$SE $GS $PE"
  "test_warp_pool_guard|"   # header-only: a bad drawn-curve pool access (null pool, or idx past kWarpPoolCap) degrades to the IDENTITY warp instead of abort()ing. The guards used to be assert()s, and Rack's compile.mk never defines NDEBUG, so they shipped in release — a failed assert takes down the in-process host and the user's unsaved patch (the StrandLedger note in SequencerEngine.hpp records exactly that, on a load-time transient that cleared itself a frame later). Reproduce-first: every check SIGABRTs on the pre-fix header
  "test_warp_f_bank|"   # header-only: the per-voice warp-F variant bank (CC_PROMPT_02 — identity default, single-impl holders, branchless mix)
  "test_warp_stages|"   # header-only: FEEL-TEST MO rail-tilt + injected-atom stages (CC_PROMPT_TILT_AND_RAIL_FEELTEST) — neutral bit-exact, monotone, atom mass, tilt direction, edge continuity, persistence
  "test_phase_distribution|"   # header-only: the PHASE_DISTRIBUTION_SPEC acceptance battery — the gap stage's 8 spec tests (continuity/non-decreasing/G(1)=1 grid, width-zero BIT-identity, the a=0/b=1 clamp, the round trip, the jump at F_a/(1-p), the uniform rescale, atom-in-gap + the overlap rule) + the DUAL reading (the swap identity for EVERY member, atom<->gap exchange numeric, the bank's chained-CDF quantile, the slot-codec round-trip) + §10/§10b the EFFECTIVE plot law (the reading's guarded fill forms, the sign-sweep continuity incl. the −0.01 near-diagonal pin, the trace == warpedValue both signs, the fill integrates to ~1 — CC_FIX_PHASE_PLOT_NEGATIVE_WARP)
  "test_phase_distortion|"   # header-only: the PHASE-DISTORTION EXPANDER MODEL battery (PHASE_DISTRIBUTION_SPEC §14 + CC_PROMPT_PHASE_DISTORTION_EXPANDER) — G1 IDENTITY (a default store is eight identity sets; the primitive maps u to u BIT-EXACTLY over the sweep), G2 SAME INDEX (equal sets at different indices ⟹ bit-identical outputs), G3 DIFFERENT INDEX (the sets the readers read decide the output; the Sklar edges), G4 BLOCK CONSISTENCY (the Task-1 gate: two readers + a write BETWEEN blocks both flip at the SAME boundary, never one before the other; a mid-block write is invisible until the boundary; a multi-field commit never tears; the store's JSON round trip + the payload-less load), G6 SINGLE IMPLEMENTATION (phaseDistort(u, set) == WarpBank::warpedValue(u) BIT-EXACT over the roster x signed-w grid — the ONE extracted body), G7 SEMANTICS (the sign IS the reading vs the chain helpers directly, the ε clamp through the primitive, the atom plateau at ℓ, the [0,1] self-map range) + the CALIBRATION detent pins (the straight 24-PPQN list {96,48,24,12,6} pulses tiles the bar; the knob→detent map covers [0,1], 1.0 = bar)
  "test_phase_distortion_module|"   # header-only: the STANDALONE PHASE-DISTORTION MODULE battery (PHASE_DISTRIBUTION_SPEC §13 + CC_PROMPT_PHASE_DISTORTION_MODULE — the B comparison build, alongside A) — G1 IDENTITY the ADJUSTED gate (all-identity channels: out == the source SHIFTED ONE SAMPLE bit-exact over the ramp+wrap+jump+stall sweep; out(0)==0; unpatched stays 0; delegation alone stays raw), G2 CHANNEL SEPARATION (changing channel 3's set changes ONLY channel 3 — the others stay the bit-exact delayed raw, channel 3 == the primitive on its own set), G3 SAME OUTPUT SAME RESULT (two consumers of output k: two cores, same set + stream, bit-identical sample for sample), G4 SHARED PRIMITIVE (the core's output == phaseDistort(normPhase(delayed), cell) * phaseInMax BIT-EXACT over the roster x signed-w x u-grid — the ONE primitive, called not copied; the identity raw pass-through pinned), G6 A/B READY (B's stream == the expander build A's Mode E stream SHIFTED ONE SAMPLE, bit-exact over the roster x signed-w incl. 0 — the SAME PhaseEngine::normPhase/phaseInMax both sides share) + the §13 BLOCK CADENCE (the module's per-block snapshot at the kCtrlEvery=32 cadence: a write just before the boundary does NOT land mid-block, frame 32's boundary picks it up, the output follows the same frame)
  "test_phase_initial_sync|$SE $GS $PE $CE"   # the STARTUP DOWNBEAT: phase drive gates beat 1 (reproduce-first; priority: two Monsoons promoted as sync-able must not miss each other by beat 1). PhaseEngine's seed sample is contractually EDGE-LESS (the phase_tier oracle pins the edge stream; a first fix attempt inside PhaseEngine broke it and was reverted), so a ramp seated at phase 0 gates from step 1 while clock enters+plays step 0 (the netEntered latch). FIX at the TRANSPORT layer, copying gate mode's held-at-start: PhaseEngine::startupDownbeat(engineStarted) - pure predicate, true when the seeded ramp sits on a step boundary and the transport is parked - OR'd into the Monsoon step-edge dispatch. One-shot via started()==playedColumn()>=0 (the enter disarms it); repatch mid-run never fires (started; havePrev guards unpatched); DIRECTIONLESS (the entry latch counts nothing; direction resolves next PPQN pulse). A1 predicate fires at phase-0 seed AND the seed stays edge-less; A2 started -> false; A3 no seed -> false; A4 mid-step -> false; A5 direction resolves on the first real pulse; B dispatch simulation in Monsoon order (process -> dispatch -> execute -> drift snap): OLD misses beat 1 (pinned), NEW gates 0,1,2,... in LOCKSTEP with a clock engine (same columns, same samples), one-shot at the seed
  "test_warp_dist_mod|"   # header-only: the distribution send-bus fold (CC_PROMPT_SANDS_DISTRIBUTION_EXPANDER_SPEC) — flag-off/zero-plane neutrality bit-exact, global-vs-own reach, the delegated branch, the window clamp, the eval-side tilt clamp
  "test_sands_distribution_role|"   # header-only, rack-free: the distribution sub-expander's dual-role walk (host-on-first-hop, safe defaults, hop-through, the foreign boundary, first-host-wins, the depth guard, purity)
  "test_warp_mirror|$PE $SE $GS"   # CC_PROMPT_03: the warp mirror + consumer routing (STEP 4 adds the SequencerEngine accessor)
  "test_warp_all_lanes|$PE $SE $GS"   # CC_PROMPT_05: ONE uniform source (warpRow) for every lane × voice — default no-op, warp-reaches, no-raw-leak
  "test_warp_voice_isolation|$PE $SE $GS"   # CC_PROMPT_07: per-voice warp isolation + the delegation-SOURCE contract (manager fills owner rows; no Macro→East leak; V1/V2 distinguished)
  "test_fold_placement|"   # ui/FoldPlacementCore.hpp -- the composition ContainerWidget used to do inline: order the enabled bands, tile them, offset by the chrome, hand each band its absolute x. INDEPENDENT ORACLES. S1 pins the shape of the bug that landed: ids read as indices, so a one-band container placed nothing and SandsFold drew with none of its 98 knobs. UNREGISTERED until 2026-12-05 -- it compiled and passed by hand for weeks while guarding nothing
  "test_fold_port_plan|"   # FOLD_CONTAINER_ARCHITECTURE.md build order step 3, "freeze the union port enum (per group)". Pure core (ui/FoldPortPlanCore.hpp), independent oracles only. UNREGISTERED until 2026-12-05
  "test_fold_band_origin|"   # the three defects the 2026-12-02 screenshot showed: SandsFold rendered with NONE of its 98 knobs, at 42 HP instead of 40, with "42 HP" listed twice in the width menu. UNREGISTERED until 2026-12-05 -- a regression test for a bug the human found, that the suite was not running
  "test_fold_band_overhang|"   # CC_PROMPT_BAND_LEFT_OVERHANG: the container owns a band's LEFT widget overhang. The Distribution band's focus button is centred at ORIGIN_MM and FOCUS_SIZE_MM wide, so FOCUS_HALF_MM (2.7) pokes left of the origin -- it overlapped the Macro host band's prob-out jacks in Rack (Rodney 2026-12-08). The band declares a left overhang the container tiles as extra room on the left and starts the content that far in; ORIGIN_MM stays the authored SVG anchor (lint_dist_band_geometry). Pins the TWO rules the naive fixes break TOGETHER over the two real geometry headers: placeBands still tiles gaplessly AND Macro's COL_BOUND no longer falls inside Distribution's first widget -- run at overhang 0 (overlap -2.7mm, the bug) and FOCUS_HALF_MM (clears, 0) so the check bites
  "test_fold_column_groups|"   # FoldColumnGroupCore show/hide WITHIN a band (ui/FoldColumnGroupCore.hpp). RESTORED in step 1b from 3e86b85c^ (it went with the band code in step 0 and had never been registered, so deleting it changed no coverage). Sections 1-10 drive the core from a transcribed Macro table + a stateless oracle; section 13 pins the Distribution descriptor table. Sections 11/12/14/15 read the deleted Macro/East/Sends geometry headers and are dropped until those bands return
  "test_sands_band_site|"   # CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b: the Distribution fold band's REAL coordinate transform, rack-free. test_control_site pins siteFromBand's arithmetic with a fake; this pins the Distribution band wiring it from its real parts -- the column table, the one name->group map (sandsDist::colGroupOfAnchor), the group-shift/shown reads off FoldColumnGroupCore -- so a hidden column takes the groups right of it left by exactly its span, and the band origin lands at the container-given x0. The mechanical half of feel-test #1/#2
  "test_sands_macro_ports|"   # the Sands Macro group's FROZEN union port enum. SandsMacroIds.hpp declares the union by accumulating per-band counts; this checks it against FoldPortPlanCore::planPorts computing the same slices independently. A jackless band must consume no port id. UNREGISTERED until 2026-12-05
  "test_sands_east_ports|"   # the Sands EAST group's frozen union port enum: same shape as test_sands_macro_ports, different numbers, plus the checks that exist only because there are TWO groups -- that their port maps are independent. UNREGISTERED until 2026-12-05
  "test_store_param_probe|"   # the automation probe's verdict. Pins the regression where the readout painted green whenever StoreParamQuantity::bypassed() was false. UNREGISTERED until 2026-12-05
)

verbose=0; filter=""
for a in "$@"; do
  case "$a" in
    -v) verbose=1 ;;
    *)  filter="$a" ;;
  esac
done

pass=0; fail=0; failed_names=()
# Every lint that failed, by name. A lint registers itself where it fails, so
# adding one touches only its own block -- there is no shared condition to merge.
fails=()
note_fail() { case " ${fails[*]} " in *" $1 "*) ;; *) fails+=("$1");; esac; }

# ── Parallel execution ────────────────────────────────────────────────────────
# Each test (compile + run) is independent, so fan them out across cores. Set
# RDT_JOBS to override; default = CPU count. RDT_JOBS=1 forces the old serial order.
jobs="${RDT_JOBS:-$( (command -v nproc >/dev/null && nproc) || sysctl -n hw.ncpu 2>/dev/null || echo 4 )}"
workdir="$(mktemp -d /tmp/rdt_run.XXXXXX)"
trap 'rm -rf "$workdir"' EXIT

# ── Precompile shared sources once ────────────────────────────────────────────
# GateState/PatternEngine/SequencerEngine/ClockEngine are each linked by many tests
# (PE by 15, GS by 12, SE by 11). Compiling them per-test dominates runtime. Build
# each to a .o ONCE here (in parallel), with the IDENTICAL flags tests use, then the
# per-test compile links the .o instead of recompiling the .cpp. Set RDT_NO_PRECOMPILE=1
# to disable (falls back to compiling sources directly, as before).
SHARED_SRCS="$GS $PE $SE $CE"
declare -A OBJ_OF
if [ "${RDT_NO_PRECOMPILE:-0}" != "1" ]; then
  pcfail=0; pcrun=0
  for s in $SHARED_SRCS; do
    o="$workdir/$(printf '%s' "$s" | tr '/.' '__').o"
    OBJ_OF["$s"]="$o"
    ( g++ $STD $INCS -c "$s" -o "$o" 2>"$o.err" || { echo "PRECOMPILE FAIL: $s"; cat "$o.err"; } ) &
    pcrun=$((pcrun+1))
    if [ "$pcrun" -ge "$jobs" ]; then wait; pcrun=0; fi
  done
  wait
  # if any .o is missing (compile failed), abort precompile mode cleanly -> fall back to direct
  for s in $SHARED_SRCS; do [ -s "${OBJ_OF[$s]}" ] || pcfail=1; done
  if [ "$pcfail" = "1" ]; then
    echo "  (precompile failed; falling back to per-test source compile)"
    OBJ_OF=()
  fi
fi

# translate a test's source list into .o's where precompiled, else leave the .cpp
objs_for() {
  local out="" tok
  for tok in $1; do
    if [ -n "${OBJ_OF[$tok]:-}" ]; then out="$out ${OBJ_OF[$tok]}"; else out="$out $tok"; fi
  done
  printf '%s' "$out"
}

# Run one test: compile to a unique bin, run it, write a self-contained result record
# to $workdir/<idx>.res. Record format (one file per test):
#   line 1: status  (OK | FAIL | COMPILE | MISSING)
#   line 2: name
#   line 3: tally/message (what prints after the name)
#   rest:   captured stdout (for -v) OR compile errors (for COMPILE)
run_one() {
  local idx="$1" name="$2" srcs="$3"
  local res="$workdir/$idx.res"
  local src="test/$name.cpp"
  local bin="$workdir/bin_$idx"
  if [ ! -f "$src" ]; then
    printf 'MISSING\n%s\n(missing file)\n' "$name" > "$res"; return
  fi
  local link; link="$(objs_for "$srcs")"
  if ! g++ $STD $INCS "$src" $link -o "$bin" 2>"$workdir/cerr_$idx"; then
    { printf 'COMPILE\n%s\nCOMPILE ERROR\n' "$name"
      grep -iE "error:|undefined ref" "$workdir/cerr_$idx" | head -2; } > "$res"; return
  fi
  local out code tally
  out="$("$bin" 2>&1)"; code=$?
  tally="$(printf '%s' "$out" | grep -oiE "[0-9]+ (passed|pass)[a-z]*(,? *[0-9]+ fail[a-z]*)?" | tail -1)"
  if [ $code -eq 0 ]; then
    { printf 'OK\n%s\n%s\n' "$name" "${tally:-ok}"; printf '%s\n' "$out"; } > "$res"
  else
    { printf 'FAIL\n%s\n%s\n' "$name" "${tally:-RUNTIME FAIL (exit $code)}"; printf '%s\n' "$out"; } > "$res"
  fi
}

# dispatch in chunked batches of $jobs: launch up to $jobs, then plain `wait` for the
# WHOLE batch before the next. Uses only portable `wait` (no `wait -n`, which hangs on
# MSYS2/Git-Bash). Slightly less tightly packed than a rolling pool, but robust and
# guarantees every job finishes (and every .res exists) before collection.
idx=0; running=0
for spec in "${TESTS[@]}"; do
  name="${spec%%|*}"; srcs="${spec#*|}"
  [ -n "$filter" ] && [[ "$name" != *"$filter"* ]] && continue
  run_one "$idx" "$name" "$srcs" &
  idx=$((idx+1)); running=$((running+1))
  if [ "$running" -ge "$jobs" ]; then wait; running=0; fi
done
wait

# collect results IN ORDER (deterministic output, same as serial)
total=$idx
# map idx -> name (for reporting a result file that went missing)
nidx=0; declare -A NAME_OF
for spec in "${TESTS[@]}"; do
  nm="${spec%%|*}"
  [ -n "$filter" ] && [[ "$nm" != *"$filter"* ]] && continue
  NAME_OF[$nidx]="$nm"; nidx=$((nidx+1))
done
for ((i=0; i<total; i++)); do
  res="$workdir/$i.res"
  if [ ! -f "$res" ]; then
    printf "  \033[31m✗\033[0m  %-32s %s\n" "${NAME_OF[$i]:-?}" "NO RESULT (job did not complete)"
    fail=$((fail+1)); failed_names+=("${NAME_OF[$i]:-idx$i}"); continue
  fi
  status="$(sed -n '1p' "$res")"; rname="$(sed -n '2p' "$res")"; msg="$(sed -n '3p' "$res")"
  case "$status" in
    MISSING) printf "  \033[33m?\033[0m  %-32s %s\n" "$rname" "$msg" ;;
    COMPILE) printf "  \033[31m✗\033[0m  %-32s %s\n" "$rname" "$msg"
             sed -n '4,5p' "$res" | sed 's/^/       /'
             fail=$((fail+1)); failed_names+=("$rname") ;;
    OK)      printf "  \033[32m✓\033[0m  %-32s %s\n" "$rname" "$msg"
             pass=$((pass+1))
             [ $verbose -eq 1 ] && sed -n '4,$p' "$res" | sed 's/^/       /' ;;
    FAIL)    printf "  \033[31m✗\033[0m  %-32s %s\n" "$rname" "$msg"
             fail=$((fail+1)); failed_names+=("$rname")
             [ $verbose -eq 1 ] && sed -n '4,$p' "$res" | sed 's/^/       /' ;;
  esac
done

echo "-----"
echo "suites: $((pass+fail))  passed: $pass  failed: $fail  (test_MeloDicer excluded: needs real SDK)  [jobs: $jobs]"

# ── anchor-vs-bind audit (SvgPanelKit geometry guard) ─────────────────────────
# Every generated panel anchor must have a widget bind and vice-versa; catches the
# "control is missing / panel and widget drifted" bug class as a suite failure.
# Skipped by the name filter unless the filter matches "audit".
if [ -z "$filter" ] || [[ "audit" == *"$filter"* ]]; then
  echo "anchor/bind audit:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  anchor/bind audit SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/audit_anchor_bind.py"; then
    note_fail "anchor/bind audit"
  fi
  echo "-----"
fi

# ── plugin-TU compile smoke (the CI-build guard the rack-free battery cannot give) ──
# The unit tests compile the dsp headers rack-free; they NEVER see the widget-bearing
# plugin headers (MonsoonCantonment.hpp and friends need the real rack.hpp), so a scope
# bug there ships battery-green locally and only surfaces as a red CI build (2026-10-27:
# the containment widget's unqualified N_VERBS, red on all 3 platforms while the battery
# stayed 87/87). When a REAL Rack SDK is mounted at RACK_DIR (include/rack.hpp exists —
# always in CI; locally pass RACK_DIR=/path/to/Rack-SDK), -fsyntax-only every plugin TU
# with the Makefile's include set. Skips with a note when RACK_DIR is absent or carries
# only dep/include (the simde-only mount). Skipped by the name filter unless it matches
# "smoke".
smoke_fail=0
# AUTO-DISCOVER the SDK (2026-12-02). This gate is the only thing in the battery that type-checks
# the Rack-side TUs, and it had been SKIPPING for a whole working session because nobody exported
# RACK_DIR - while a Rack-SDK sat unpacked two directories away. A gate that reports nothing is the
# same defect as a lint that is never wired: it is assumed to be working. So look for an SDK before
# giving up, and make the give-up LOUD (see the else branch).
# The SDK need not match the host OS. The headers are platform-agnostic, this repo has NO per-OS
# conditionals in src/ (grep ARCH_WIN/ARCH_LIN/__APPLE__: none), and the gate only syntax-checks -
# it never links - so a Windows SDK type-checks exactly the code the Linux and macOS CI builds do.
RACK_SDK_HINT="${RACK_SDK_HINT:-}"   # optional: one more place to look, for an unusual layout
if [ -z "${RACK_DIR:-}" ] || [ ! -f "${RACK_DIR:-}/include/rack.hpp" ]; then
  # Candidates are RELATIVE to the repo first, then $HOME, then the system spots. Relative
  # matters: an SDK unpacked beside the checkout (or beside its parent) is the common layout and
  # does not depend on $HOME being what you expect - in this sandbox $HOME is /root while the
  # checkout and the SDK both live under /home/claude.
  for cand in "$RACK_SDK_HINT" \
              "$root/../Rack-SDK"       "$root/../rack-sdk/Rack-SDK"       "$root/../racksdk/Rack-SDK" \
              "$root/../../Rack-SDK"    "$root/../../rack-sdk/Rack-SDK"    "$root/../../racksdk/Rack-SDK" \
              "$HOME/Rack-SDK"          "$HOME/rack-sdk/Rack-SDK"          "$HOME/racksdk/Rack-SDK" \
              /opt/Rack-SDK /usr/local/Rack-SDK; do
    if [ -n "$cand" ] && [ -f "$cand/include/rack.hpp" ]; then
      RACK_DIR="$(cd "$cand" && pwd)"; export RACK_DIR; break
    fi
  done
fi
if [ -z "$filter" ] || [[ "smoke" == *"$filter"* ]]; then
  if [ -n "${RACK_DIR:-}" ] && [ -f "${RACK_DIR}/include/rack.hpp" ]; then
    echo "plugin-TU syntax smoke (RACK_DIR=${RACK_DIR}):"
    SMOKE_INCS="-Idep/include -isystem ${RACK_DIR}/include -isystem ${RACK_DIR}/dep/include"
    SMOKE_STD="-std=c++20 -Wno-c++17-extensions"
    case "$(uname -s)" in
      MINGW*|MSYS*|CYGWIN*) SMOKE_STD="$SMOKE_STD -D_USE_MATH_DEFINES -municode" ;;
    esac
    case "$(uname -m)" in
      x86_64|i686)    SMOKE_ARCH="-march=nehalem" ;;        # compile.mk ARCH_X64 baseline (SSE4.1/4.2)
      arm64|aarch64)  SMOKE_ARCH="-march=armv8-a+fp+simd" ;;
      *)              SMOKE_ARCH="" ;;
    esac
    smoke_idx=0; smoke_running=0
    for f in src/*.cpp src/dsp/engines/*.cpp src/dsp/managers/*.cpp src/dsp/gates/*.cpp; do
      extra=""
      case "$f" in *PatternEngine.cpp) case "$(uname -m)" in x86_64|i686) extra="-mavx" ;; esac ;; esac
      ( if ! g++ $SMOKE_STD $SMOKE_ARCH $extra $SMOKE_INCS -fsyntax-only "$f" 2>"$workdir/smoke_$smoke_idx.err"; then
          printf '%s\n' "$f" > "$workdir/smoke_$smoke_idx.bad"
        fi ) &
      smoke_idx=$((smoke_idx+1)); smoke_running=$((smoke_running+1))
      if [ "$smoke_running" -ge "$jobs" ]; then wait; smoke_running=0; fi
    done
    wait
    smoke_total=0
    for ((i=0; i<smoke_idx; i++)); do
      smoke_total=$((smoke_total+1))
      if [ -f "$workdir/smoke_$i.bad" ]; then
        printf "  \033[31m✗\033[0m  %s\n" "$(cat "$workdir/smoke_$i.bad")"
        grep -m 2 -E "error:" "$workdir/smoke_$i.err" | sed 's/^/       /'
        smoke_fail=$((smoke_fail+1)); note_fail "plugin-TU syntax smoke"
      fi
    done
    if [ $smoke_fail -eq 0 ]; then
      printf "  \033[32m✓\033[0m  %d plugin TUs syntax-clean against the real SDK headers\n" "$smoke_total"
    fi

    # ── LINK-SHAPE SWEEP: the one class of error -fsyntax-only cannot see ──────────────
    # A method DECLARED and never DEFINED compiles clean and fails at LINK. The syntax gate
    # above passes it, and with a Windows SDK (libRack.dll.a) a real link is not available
    # here, so compile the TUs to OBJECTS and ask nm which of OUR symbols nothing defines.
    # Rack's own symbols live in the host binary and are EXPECTED to be undefined in a plugin
    # object, so they are filtered by namespace rather than by guesswork.
    #
    # Added 2026-12-02 for the fold-container work: an IFoldBand override declared in a band
    # and never written is invisible to a syntax check, and surfaces as a CI link failure or,
    # worse, a pure-virtual call at runtime.
    if [ $smoke_fail -eq 0 ] && command -v nm >/dev/null 2>&1; then
      objdir="$workdir/obj"; mkdir -p "$objdir"
      obj_i=0; obj_running=0; obj_bad=0
      for f in src/*.cpp src/dsp/engines/*.cpp src/dsp/managers/*.cpp src/dsp/gates/*.cpp; do
        extra=""
        case "$f" in *PatternEngine.cpp) case "$(uname -m)" in x86_64|i686) extra="-mavx" ;; esac ;; esac
        ( g++ $SMOKE_STD $SMOKE_ARCH $extra $SMOKE_INCS -c "$f" -o "$objdir/$obj_i.o" \
            2>"$objdir/$obj_i.err" || printf '%s\n' "$f" > "$objdir/$obj_i.bad" ) &
        obj_i=$((obj_i+1)); obj_running=$((obj_running+1))
        if [ "$obj_running" -ge "$jobs" ]; then wait; obj_running=0; fi
      done
      wait
      for ((i=0; i<obj_i; i++)); do
        if [ -f "$objdir/$i.bad" ]; then
          printf "  \033[31m✗\033[0m  object compile failed: %s\n" "$(cat "$objdir/$i.bad")"
          grep -m 2 -E "error:" "$objdir/$i.err" | sed 's/^/       /'
          obj_bad=1
        fi
      done
      if [ "$obj_bad" -ne 0 ]; then
        smoke_fail=$((smoke_fail+1)); note_fail "plugin-TU syntax smoke"
      else
        # DEFINED: every symbol any object provides.  WANTED: every symbol any object needs.
        #
        # The want side runs through test/link_shape_filter.sh, which decides what counts as a
        # symbol of OURS.  That filter lives in its own file with its own fixture test
        # (test_link_shape_filter) because it has been wrong twice: an allow-list that missed
        # every global-scope name, then a "U "-only prefix strip that let MinGW's WEAK
        # undefined refs through while a "vtable" deny dropped undefined virtual overrides.
        # Read the reasons at the top of that script before changing it.
        #
        # A vtable the filter keeps comes out as the bare class name, which is what an
        # undefined virtual override looks like.  So the defined side gets its decorators
        # stripped too, or every class with a vtable would read as missing.
        nm -C --defined-only "$objdir"/*.o 2>/dev/null | sed 's/^[^ ]* [A-Za-z] //' | sort -u > "$objdir/defined.txt"
        sed -E 's/^(vtable|typeinfo name|typeinfo|VTT|guard variable) for //
                s/^(non-virtual thunk|virtual thunk|covariant return thunk) to //' \
            "$objdir/defined.txt" > "$objdir/defined.bare"
        sort -u "$objdir/defined.txt" "$objdir/defined.bare" > "$objdir/defined.all"
        nm -C -u "$objdir"/*.o 2>/dev/null \
          | bash "$here/link_shape_filter.sh" > "$objdir/ours.txt"
        missing="$(comm -23 "$objdir/ours.txt" "$objdir/defined.all" 2>/dev/null | head -12)"
        if [ -n "$missing" ]; then
          printf "  \033[31m✗\033[0m  declared but never DEFINED (this is what fails the CI link):\n"
          printf '%s\n' "$missing" | sed 's/^/       /'
          smoke_fail=$((smoke_fail+1)); note_fail "plugin-TU syntax smoke"
        else
          printf "  \033[32m✓\033[0m  link-shape sweep: every symbol our %d TUs need is defined by one of them\n" "$obj_i"
        fi
      fi
    fi
    echo "-----"
  elif [ -z "$filter" ]; then
    printf "  \033[33m!!\033[0m  \033[33mplugin-TU compile gate DID NOT RUN\033[0m — no Rack SDK found.\n"
    printf "      Nothing here type-checks the Rack-side TUs without it: widgets, managers and\n"
    printf "      Monsoon.cpp are invisible to the rack-free battery, so an error there reaches CI.\n"
    printf "      Looked in RACK_DIR, ~/rack-sdk, ~/racksdk, ~/Rack-SDK, ../Rack-SDK, /opt, /usr/local.\n"
    printf "      Any OS\x27s SDK will do — the gate syntax-checks and never links.\n"
    echo "-----"
  fi
fi

# ── array-guard lint (ARRAY_CONTAINER_AUDIT P-E) ──────────────────────────────
# Fail the battery on any NEW bare C-array declaration in src/dsp/** and src/ui/**
# outside test/lint_array_guard_allowlist.txt (char string buffers + label tables are
# exempt classes; the 137-entry baseline is the pre-gate residue outside the audit's
# named P-A/P-B/P-C scope). ARRAY_GUARD_STRICT=0 = local debug hatch (repo precedent).
# Skipped by the name filter unless it matches "array".
# The link-shape filter's own fixture test.  No python, no SDK, no object files, so it runs
# everywhere the suite runs — including the Windows runner, which is where the weak-symbol
# bug it pins was the only one to show up.
# Skipped by the name filter unless it matches "link".
if [ -z "$filter" ] || [[ "link_shape_filter" == *"$filter"* ]]; then
  echo "link-shape filter:"
  if ! bash "$here/test_link_shape_filter.sh"; then
    note_fail "link-shape filter"
  fi
  echo "-----"
fi

# ── declared-vs-bound port gate ──────────────────────────────────────────────
# The anchor/bind audit above proves the panel's anchors and the widget's binds agree
# with EACH OTHER. Nothing proved either agrees with the count Rack RESERVES in
# config(). That hole let two faults live: StraitsEast/Macro declared 8 outputs
# against 7 anchors (one jack reserved and never bound), and MonsoonCantonment
# reserved the HOST's 8 outputs while binding none, because its config() call passes
# an unqualified NUM_OUTPUTS and four headers do `using namespace MonsoonIds;` at
# file scope.
#
# The comparison has to happen in C++ — these counts are enum arithmetic over
# constants in several headers, and a Python re-implementation would be one more
# place the same number is spelled. So the audit EMITS a TU of static_asserts into a
# temp dir (never committed, so it cannot drift from the panels it came from) and we
# -fsyntax-only it against the real SDK.
#
# Deliberately its own block, not folded into the smoke above: it has its own SDK
# guard and its own skip, so neither one's wiring depends on the other's.
# Skipped by the name filter unless it matches "port".
if [ -z "$filter" ] || [[ "port_counts" == *"$filter"* ]]; then
  echo "declared-vs-bound ports:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  port gate SKIPPED (no python found)\n"
  elif [ -z "${RACK_DIR:-}" ] || [ ! -f "${RACK_DIR}/include/rack.hpp" ]; then
    printf "  \033[33m?\033[0m  port gate SKIPPED (needs a real SDK at RACK_DIR — it includes plugin headers)\n"
  else
    pg_dir="$(mktemp -d)"
    pg_src="$pg_dir/port_gate.cpp"
    if ! "$PYBIN" "$here/audit_anchor_bind.py" --emit-port-gate "$pg_src" >/dev/null; then
      printf "  \033[31m✗\033[0m  port gate: could not emit the TU\n"
      note_fail "declared-vs-bound ports"
    elif g++ -std=c++20 -march=nehalem -D_USE_MATH_DEFINES -I"$here/../src" -I"$here/../dep/include" \
             -isystem "${RACK_DIR}/include" -isystem "${RACK_DIR}/dep/include" \
             -fsyntax-only "$pg_src" 2>"$pg_dir/err"; then
      printf "  \033[32m✓\033[0m  port gate: %d module(s) reserve exactly the jacks they bind\n" \
             "$(grep -c '^static_assert' "$pg_src")"
    else
      printf "  \033[31m✗\033[0m  declared port count != jacks bound:\n"
      grep -oE 'static assertion failed: [^\n]+' "$pg_dir/err" | sed 's/static assertion failed: /       /' | head -8
      note_fail "declared-vs-bound ports"
    fi
    rm -rf "$pg_dir"
  fi
  echo "-----"
fi

# CA6 chokepoint: only SandsProbView composes a probability in the module layer, so a
# strip and its OUT jack cannot report different numbers for one cell.
# Skipped by the name filter unless it matches "prob".
if [ -z "$filter" ] || [[ "prob" == *"$filter"* ]]; then
  echo "prob-view chokepoint:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  prob-view chokepoint SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_prob_view_chokepoint.py"; then
    note_fail "prob-view chokepoint"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "deparam" == *"$filter"* ]]; then
  echo "de-param store law:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  de-param store law SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_deparam_store_law.py"; then
    note_fail "de-param store law"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "probmod" == *"$filter"* ]]; then
  echo "probmod vocabulary:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  probmod vocabulary SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_probmod_vocabulary.py"; then
    note_fail "probmod vocabulary lint"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "storeaxis" == *"$filter"* ]]; then
  echo "store-axis width:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  store-axis width SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_store_axis_width.py"; then
    note_fail "store-axis width lint"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "array" == *"$filter"* ]]; then
  echo "array-guard (P-E):"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  array-guard SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_array_guard.py"; then
    note_fail "array-guard (P-E)"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "bandcontent" == *"$filter"* ]]; then
  echo "band-content measure:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  band-content measure SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/test_band_content_measure.py"; then
    note_fail "band-content measure"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "edwidth" == *"$filter"* ]]; then
  echo "editor width authority:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  editor width authority SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_editor_width_authority.py"; then
    note_fail "editor width authority"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "polylanecoverage" == *"$filter"* ]]; then
  echo "poly lane coverage:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  poly lane coverage SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_poly_lane_coverage.py"; then
    note_fail "poly lane coverage"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "lanestrandtable" == *"$filter"* ]]; then
  echo "no lane->strand table:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  no lane->strand table SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_no_lane_strand_table.py"; then
    note_fail "no lane->strand table"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "folddpi" == *"$filter"* ]]; then
  echo "fold dpi vs SDK:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  fold dpi vs SDK SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_fold_dpi.py"; then
    note_fail "fold dpi vs SDK"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "monparam" == *"$filter"* ]]; then
  echo "monsoon param export:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  monsoon param export SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_monsoon_param_export.py"; then
    note_fail "monsoon param export"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "tunepresets" == *"$filter"* ]]; then
  echo "tuning presets:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  tuning presets SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/test_tuning_presets.py"; then
    note_fail "tuning presets"
  fi
  echo "-----"
fi

# container port config: the gate was removed in CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE
# step 0. Its only subjects were the config()-calling ContainerModule subclasses
# SandsFold / SandsEastFold, both deleted here; the lint would report "no ContainerModule
# subclass found to check" until steps 1-4 rebuild the containers, when this gate returns.

# band editor feed: RESTORED in CC_PROMPT_SANDS_STEP2_MACRO Part Two. SandsMacroHostBand builds
# a SandsVisualEditorV4 and wires feedMacroEditor as its descriptor's feed, so the gate has a
# subject again. (The East host band returns in a later step; the lint already covers it.)
if [ -z "$filter" ] || [[ "bandfeed" == *"$filter"* ]]; then
  echo "band editor feed:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  band editor feed SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_band_editor_feed.py"; then
    note_fail "band editor feed"
  fi
  echo "-----"
fi

# single editor construction: CC_PROMPT_SANDS_STEP2_FIXUP section 1 moved the editor's
# construction into the shared builder (buildSandsMacroEditor). `new SandsVisualEditorV4` must
# appear in exactly one live src/ file (the builder); a second is the drift this fixup removed.
if [ -z "$filter" ] || [[ "oneeditor" == *"$filter"* ]]; then
  echo "single editor construction:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  single editor construction SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_single_editor_construction.py"; then
    note_fail "single editor construction"
  fi
  echo "-----"
fi

# band editor ownership: CC_PROMPT_SANDS_STEP2_FIXUP fixup -- FoldBand::place must push the
# shared bandEditor_/bandTabs_ onto placed_ only when a pre-place snapshot diff shows THIS
# band built them, never an unconditional read of the slots (an earlier band's editor copied
# into this band's placed_ was the double-free on untick).
if [ -z "$filter" ] || [[ "editorowner" == *"$filter"* ]]; then
  echo "band editor ownership:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  band editor ownership SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_band_editor_ownership.py"; then
    note_fail "band editor ownership"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "lockstep" == *"$filter"* ]]; then
  echo "chain model lockstep:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  chain model lockstep SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_chain_model_lockstep.py"; then
    note_fail "chain model lockstep"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "rangestrip" == *"$filter"* ]]; then
  echo "macro range strip one home:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  macro range strip SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_macro_range_strip_one_home.py"; then
    note_fail "macro range strip one home"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "portcfg" == *"$filter"* ]]; then
  echo "container port config:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  container port config SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_container_port_config.py"; then
    note_fail "container port config"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "distgeom" == *"$filter"* ]]; then
  echo "dist band geometry:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  dist band geometry SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_dist_band_geometry.py"; then
    note_fail "dist band geometry"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "sendsgeom" == *"$filter"* ]]; then
  echo "sends band geometry:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  sends band geometry SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_sends_band_geometry.py"; then
    note_fail "sends band geometry"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "modarcpairing" == *"$filter"* ]]; then
  echo "mod-arc gate pairing:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  mod-arc gate pairing SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_mod_arc_gate_pairing.py"; then
    note_fail "mod-arc gate pairing"
  fi
  echo "-----"
fi

# ── macro host needs the tier surface ──────────────────
# A container hosting the Macro host band must implement redDot::MacroTierSurface, because
# that base is the ONLY route the engine has to the Macro tier. Without it the manager's
# dynamic_cast finds nothing, cachedMacroSandsVisual stays null and publishGlobalProduce_
# returns on its first line -- the global LOR and spread controls write the store and
# nothing reads them. Nothing crashes, so only a Rack session catches it, and one did
# (Rodney, 2026-12-11: "spread knob has no effect on folds macro").
# Skipped by the name filter unless it matches "macrohost".
if [ -z "$filter" ] || [[ "macrohost" == *"$filter"* ]]; then
  echo "macro host needs tier surface:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  macro host needs tier surface SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_macro_host_needs_surface.py"; then
    note_fail "macro host needs tier surface"
  fi
  echo "-----"
fi

# ── macro-surface null guard ───────────────────────────
# MacroTierSurface::asModule() is PURE VIRTUAL, so calling it on a null surface loads a
# vtable pointer from address 0 and segfaults. A null surface is the NORMAL case
# (CLAUDE.md): a fold can host the Macro tier with no standalone Macro visual in the
# chain. On 2026-12-11 that killed Rack on the first draw frame after a Straits East
# Sands Visual was added beside a fold -- the East spread arc's isActive lambda
# null-tested macroVis for one expression and dereferenced it in the next.
# Guard detection is brace-aware, not line-distance; see the lint's header.
# Skipped by the name filter unless it matches "macrosurface".
if [ -z "$filter" ] || [[ "macrosurface" == *"$filter"* ]]; then
  echo "macro-surface null guard:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  macro-surface null guard SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_macro_surface_null_guard.py"; then
    note_fail "macro-surface null guard"
  fi
  echo "-----"
fi

# ── fold theme one flag ───────────────
# A fold is a container, so light/dark is a container property: fold::ContainerWidget owns
# themeLight_, bands read it, and the host supplies the value via hostLightTheme(). It was
# declared on SandsBandHostWidget and read in two places and NEVER ASSIGNED, so light theme did
# nothing in a fold for the life of every patch -- invisible to the compiler and to every other
# gate here, because the field existed and the readers compiled. Skipped unless "foldtheme".
if [ -z "$filter" ] || [[ "foldtheme" == *"$filter"* ]]; then
  echo "fold theme one flag:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  fold theme one flag SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_fold_theme_one_flag.py"; then
    note_fail "fold theme one flag"
  fi
  echo "-----"
fi

# ── fold/standalone parity ──────────────
# SandsFold is a REFACTOR of the Sands panels into shared builders and feeds that two placements
# call -- the standalone widget and the fold band -- not a container that holds the panels. While
# that extraction is incomplete, anything still inline in a standalone's step()/process()/draw()
# silently does nothing in the fold. It fails OPEN, one feature at a time, found only by a Rack
# feel-test: that is what produced every fold bug between 2026-12-05 and 2026-12-14. This gate
# makes it fail CLOSED -- every effect must be shared, marked // STANDALONE-ONLY(<why>), or in
# test/goldens/fold_parity_baseline.txt, which is the remaining extraction and shrinks only.
# Empty baseline = the refactor is done, and then this gate and most of the fold/standalone
# agreement gates have nothing left to guard. Skipped by the name filter unless "foldparity".
if [ -z "$filter" ] || [[ "foldparity" == *"$filter"* ]]; then
  echo "fold/standalone parity:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  fold/standalone parity SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_fold_parity.py"; then
    note_fail "fold/standalone parity"
  fi
  echo "-----"
fi

# ── send voice one home ─────────────────
# Monsoon::macroViewVoice persists the Macro voice tab; PatternEngine::sendVoice_ is what every
# sends knob resolves its slot from, live. Two homes, one selection, and nothing in the type
# system ties them. The publish used to sit in StraitsSandsMacroVisualWidget::step() alone, so
# any panel that selects a voice without running that step() left sendVoice_ behind -- which is
# what a fold did, pinning every LOR/spread and distribution send knob to VOICE 1's row whatever
# tab was up (reported 2026-12-14). Monsoon::setMacroViewVoice is the one writer of both now.
# Skipped by the name filter unless it matches "sendvoice".
if [ -z "$filter" ] || [[ "sendvoice" == *"$filter"* ]]; then
  echo "send voice one home:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  send voice one home SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_send_voice_one_home.py"; then
    note_fail "send voice one home"
  fi
  echo "-----"
fi

# ── arming gate one scan ───────────────
# Arming gates (direction, delegation, dice, reverse) commit at a musical boundary, so what must
# be consistent is WHERE the edge is seen relative to mc.executeMode -- not how often. Four
# families used to detect four ways on two sides of the advance, so a gate on the sample a phrase
# wrapped got a different answer per jack. test_arming_gate_scan pins the detection (pure) and the
# phrase-latch tests pin the commit; only the ORDERING needs Rack, so it is pinned structurally.
# Skipped by the name filter unless it matches "armingscan".
if [ -z "$filter" ] || [[ "armingscan" == *"$filter"* ]]; then
  echo "arming gate one scan:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  arming gate one scan SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_arming_gate_one_scan.py"; then
    note_fail "arming gate one scan"
  fi
  echo "-----"
fi

# ── dist mod publish cadence ──────────────────────
# Rack calls process() PER SAMPLE. The distribution mod publish rebuilds the warp mirror
# (16 voices x 32 steps per dirty lane), so undivided it costs thousands of warp-cell
# evaluations per sample on the audio thread and the transport slows with it -- an external
# clock included, because the engine falls behind real time. Its consumers run at STEP rate
# (engine) and FRAME rate (display). CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md found this and left
# the divider as an open question long enough for it to be hit in Rack; hence a gate.
# BROADENED 2026-12-12: it now also enforces the spec's own ENFORCEMENT line -- "there is NO
# public 'compute now' and NO raw divider" -- across all of src/. A divider may FEED a tier
# (rateManager.advance(Rate::X, div.process())); it may not GATE work with an `if`, because
# then the module owns the cadence instead of the manager. Remaining holdouts live in
# test/lint_rate_manager_allowlist.txt with reasons, so the debt is visible and shrinks.
# Skipped by the name filter unless it matches "distcadence".
if [ -z "$filter" ] || [[ "distcadence" == *"$filter"* ]]; then
  echo "dist mod publish cadence:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  dist mod publish cadence SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_dist_publish_control_rate.py"; then
    note_fail "dist mod publish cadence"
  fi
  echo "-----"
fi

# single distribution publisher: CC_PROMPT_FOLD_DIST_MOD_NO_READER. The distribution mod planes
# (distGlobalDelta/distOwnDelta) must be PUBLISHED from exactly one place -- the manager's Control
# producer (publishDistProduce_). A second publisher (e.g. a fold given its own process()) is the
# exact drift this closed. Skipped unless the name filter matches "distpublisher".
if [ -z "$filter" ] || [[ "distpublisher" == *"$filter"* ]]; then
  echo "single distribution publisher:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  single distribution publisher SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_single_distribution_publisher.py"; then
    note_fail "single distribution publisher"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "globallorwriter" == *"$filter"* ]]; then
  echo "globalLor single writer:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  globalLor single writer SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_global_lor_single_writer.py"; then
    note_fail "globalLor single writer"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "deprecatediso" == *"$filter"* ]]; then
  echo "deprecated isolated:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  deprecated isolated SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_deprecated_isolated.py"; then
    note_fail "deprecated isolated"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "nofollowr" == *"$filter"* ]]; then
  echo "no follow-R:"
  if [ -z "$PYBIN" ]; then
    printf "  \x1b[33m?\x1b[0m  no follow-R SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_no_follow_r.py"; then
    note_fail "no follow-R"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "tierids" == *"$filter"* ]]; then
  echo "tier id formulas:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  tier id formulas SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_tier_id_formulas.py"; then
    note_fail "tier id formulas"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "gatespending" == *"$filter"* ]]; then
  echo "gates pending restore:"
  if [ -z "$PYBIN" ]; then
    printf "  [33m?[0m  gates pending restore SKIPPED (no python found)
"
  elif ! "$PYBIN" "$here/lint_gates_pending_restore.py"; then
    note_fail "gates pending restore"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "wiring" == *"$filter"* ]]; then
  echo "panel wiring goldens + pairs:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  panel wiring goldens SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/audit_anchor_bind.py" --check-wiring; then
    note_fail "panel wiring goldens + pairs"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "testreg" == *"$filter"* ]]; then
  echo "test registration:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  test registration SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_test_registration.py"; then
    note_fail "test registration"
  fi
  echo "-----"
fi

if [ -z "$filter" ] || [[ "runallgates" == *"$filter"* ]]; then
  echo "run_all gate registration:"
  if [ -z "$PYBIN" ]; then
    printf "  \033[33m?\033[0m  run_all gate registration SKIPPED (no python found)\n"
  elif ! "$PYBIN" "$here/lint_run_all_gates.py"; then
    note_fail "run_all gate registration"
  fi
  echo "-----"
fi

if [ $fail -gt 0 ] || [ ${#fails[@]} -gt 0 ]; then
  [ $fail -gt 0 ] && echo "FAILED: ${failed_names[*]}"
  for f in "${fails[@]}"; do echo "FAILED: $f"; done
  # A lint used to be able to fail the suite without naming itself: it had a term
  # in the exit condition and no line here. store-axis, probmod and de-param all
  # did. The loop above makes that impossible -- a lint registers its own name at
  # the point it fails, so there is no second place to forget.
  exit 1
fi
echo "all green"
