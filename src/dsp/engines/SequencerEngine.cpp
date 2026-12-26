#include "SequencerEngine.hpp"
#include "../SpreadInterp.hpp"   // Stage 2a: refreshPolyRandomCell -> applyPoly
#include "../VoiceResolver.hpp"  // CC_PROMPT_STRONG_TYPES: VoiceSlot minting (mono/slot) for the typed accessors
#include "../QuantiserPartitionCore.hpp"   // redDot::weightedQuantize — the weighted-partition quantiser
#include "../NoPreferenceFallbackCore.hpp" // redDot::buildActiveDegreeSet — no-preference (all-faders-down) fallback
#include <array>
#include <cmath>
#include <algorithm>
#include <cstdio>

using dotModular::VoiceResolver;   // the mint authority (VoiceSlot cannot be constructed here)

// RULE2_DEBUG is defined in SequencerEngine.hpp (shared with the manager). The trace uses
// Rack's INFO() logger (writes to log.txt); fprintf(stderr) is discarded under a GUI launch.
#if RULE2_DEBUG
#include <rack.hpp>
#endif

// Note-value data (fraction, allowedPPQN, label) lives in dsp/NoteValues.hpp as
// the single source of truth. The sequencer uses NOTE_VALUES[i].allowedPPQN to
// snap an unsupported selection (e.g. 1/4T at PPQN=4) to the nearest valid one.



// (DNA_LCM is DELETED — CC_PROMPT_KILL_DNA_LCM_UNBOUNDED_CLOCK_PARKED. So is the master
// clock itself — POSITION_HOLDER_MODEL.md.) There is NO global step counter: every walk
// owns a bounded PHASE — a position in its OWN cycle, congruent to its driver's t0 mod
// the walk's OWN period — advanced locally on each advance event by the driver's raw
// tick delta. Every lane position comes from the holder phases through laneTickFor (the
// lane's OWN local mod), so continuity for any length is by construction — including
// negative congruences (backward walks from a fresh start) and lengths beyond 16 — with
// no shared timeline that every read is a function of. What the old DNA_LCM wrap bought
// (every lane exactly back at t=0 when it wrapped) the local mods buy for EVERY t; what
// the old totalStepsElapsed bought (one synchronized timeline) the per-holder phases buy
// WITHOUT the artificial unification — per-voice advance and per-lane LOR are the walks'
// OWN parameters now, not lenses onto a shared clock.

// Closed-form window position for a lane at global tick t — the walk-SHAPE function.
// POSITION_HOLDER_MODEL: the holders evaluate this AT THEIR OWN PHASE (tick = phase+1 —
// the phase is congruent to the walk's t0, and this function is periodic in t0 with the
// walk's OWN period, so any congruent representative gives the identical value).
// Reproduces the accumulator's sequences exactly (verified in test_lane_direction):
//   Forward   t            -> 0,1,2,3,0,1,..
//   Reverse  -t            -> 0,3,2,1,0,3,..            (opposite-to-global; composes with Mode E)
//   Pendulum  triangle     -> 0,1,2,3,2,1,0,1,2,3       (bounce at the LOR endpoint, no repeat)
//   PingPong  triangle+hold-> 0,1,2,3,3,2,1,0,0,1       (endpoint repeats, then bounces)
// The caller feeds the result to getStrandIdx, which applies rot/off — matching the old code,
// where the bounce ran on the raw tick and rot was applied on read.
//
// CONTINUITY (post-DNA_LCM): t is the raw net-step counter and may be NEGATIVE (a backward
// walk from a fresh start) or arbitrarily large. Every branch below is periodic in t with
// the lane's OWN period and wraps negatively (the double-mods), so laneTickFor(d, t, len)
// equals laneTickFor(d, t mod period, len) for ANY t — the local-mod replacement for the
// old global wrap's divisibility argument. Forward/Reverse return the raw (t-1) / -t values;
// their ONLY consumers (getStrandIdx, calcPlayhead, the recomp wrap) mod by the lane length
// locally, so unbounded is safe by construction.
int64_t SequencerEngine::laneTickFor(LaneDir d, int64_t t, int len) {
    const int L = std::max(1, len);
    // The anchor is 1-based (the first advance evaluates the walks at tick 1).
    // Convert to 0-based position so laneTick_ matches stepIndex (also 0-based).
    // Without this, the Sands visual playhead is always 1 step ahead of the
    // Monsoon ring light (which reads stepIndex directly).
    int64_t t0 = t - 1;
    switch (d) {
        // Reverse: -(t0+1) = -t — same formula as before (the -1 and +1 cancel),
        // so Reverse behaviour is unchanged. For t=1: returns -1, wraps to L-1.
        case LaneDir::Reverse: return -(t0 + 1);
        case LaneDir::Pendulum: {
            if (L < 2) return 0;
            const int64_t P = 2 * (L - 1);
            const int64_t u = ((t0 + (L - 1)) % P + P) % P;
            const int64_t m = u - (L - 1);
            return (m < 0) ? -m : m;
        }
        case LaneDir::PingPong: {
            const int64_t P = 2 * L;
            const int64_t u = ((t0 % P) + P) % P;
            return (u < L) ? u : (P - 1 - u);
        }
        case LaneDir::Forward:
        default: return t0;
    }
}

// ── UNIFIED ADDRESSING Stage 1 (CC_PROMPT_UNIFIED_ADDRESSING_SPEC.md) ─────────────
// The GLOBAL-level LOR map: read_position(voice, lane) = laneLOR(voiceLOR(globalLOR(t))).
// Stage 1 inserts the top map; the lane machinery below it (laneTickFor + getStrandIdx)
// is UNTOUCHED — the re-base of lane R from "global step 1" to "voice step 1" is carried
// by the driver change itself (the lane's phase driver becomes the parent's walk).
//
// PASS-THROUGH at the default window (length 16, offset 0): the raw tick returns
// unchanged, so EVERY read — any lane length (incl. the non-divisive 7/5/6 pinned in
// test_unified_addressing), direction, poly voice — is bit-identical to the
// pre-unification engine. That is the Stage-1 GOLDEN PIN.
//
// MAPPED once the window is authored (length < 16 or offset > 0 — the KNOWN ISSUE
// config): the tick becomes the window walk — the 0-based count through
// [offset, offset+length), returned as a 1-based tick for laneTickFor. Default lanes
// (len 16, off 0) then read EXACTLY the global window's steps instead of the full 16;
// a lane with its own window phases against the window walk (the polymeter beat against
// the container length). The playhead's direction of motion is inherited automatically
// (the transport's motion composes with it — the same way lane direction composed with the
// playhead before), and t's motion direction is the only direction input here.
int64_t SequencerEngine::driverTickAt(int64_t t, int len, int off) {
    // (Rodney's correction of the prompt, CC_PROMPT_MACRO_RESOLVER_AND_IDENTITY):
    // this 16 is NOT the bug-23 identity sentinel — it is the RAW-TICK POLYMETER
    // LAW. A len-7 lane under a 16-step pattern free-runs (t−1)%7, DRIFTING
    // against the 16 and realigning only after 112 steps — the drift IS the
    // feature; folding it into a 16-walk ((t−1)%16)%7 realigns every 16 and
    // destroys the polymeter. The pass-through therefore keeps its
    // default-pattern arm AND gains the cap arm (the full-ring window imposes
    // no restriction; congruent for every reader either way). The identity
    // sentinel (voiceLorIdentity, the row seeds, the menus) is the OTHER 16 —
    // that one takes the cap.
    if (len == 16 && off == 0) return t;   // the default-pattern window: the RAW-TICK POLYMETER LAW (unchanged, Rodney's correction)
    if (len == kPatternLengthCap && off == 0) return t;   // (CC_PROMPT_16_TRIAGE bucket 1) the CAP arm — the full-ring window passes through too: it imposes no restriction (congruent for every reader; the raw tick IS the full-ring walk). A SEPARATE if so the 16 arm stays VERBATIM (the polymeter-law grep pin)
    int64_t w = (t - 1) % len;             // 0-based walk through the window
    if (w < 0) w += len;
    return w + off + 1;                    // 1-based tick: window start == tick 1
}

// The driver's musical predecessor (the value one step before tNow along the current
// motion), for the lane-sign derivation. At a window wrap the walk JUMPS (that jump IS
// the polymeter beat against the container), so the raw predecessor would read as a
// direction flip; the true neighbor is one step along the motion. Pass-through keeps
// today's exact expression (t - dir). tRawPrev is the driver evaluated at the raw-tick
// predecessor (t - dir), precomputed by the caller.
int64_t SequencerEngine::driverTickBefore(int64_t tNow, int64_t tRawPrev, int dir, int len, int off) {
    if (len == 16 && off == 0) {   // the default-pattern pass-through (the polymeter law): today's exact expression
        return tNow - dir;
    }
    if (len == kPatternLengthCap && off == 0) {   // (CC_PROMPT_16_TRIAGE bucket 1) the CAP arm — the full-ring window, the same pass-through law
        return tNow - dir;
    }
    const int64_t dd = tNow - tRawPrev;
    if (dd > 1 || dd < -1) return tNow - dir;   // window wrap: one musical step
    return tRawPrev;
}

void SequencerEngine::reset() {
    pe.reset();
    gs.reset();
    gsStep.reset();
    for (const VoiceSlot vs : VoiceResolver::allSlots()) {   // slots 1..15 = V2..V16 (V1 is gs/gsStep above)
        if (vs == VoiceResolver::mono()) continue;
        voices[vs].gs.reset(); voices[vs].gsStep.reset();
    }
    // restProb values are NOT reset — the caller re-applies them from expander knobs.
    for (int i = 0; i < kVoiceSlots; i++) wasHeldPolyPrev[i] = false;
    // F-1 (RHYTHM_DECISION_MANAGER_PLAN §3.1): the RDM reads the STAGED containment graph —
    // PatternEngine owns the array (the publish contract stages it every block from the
    // Containment module's editor graph; an absent module stages zeros = free voices, D2
    // INTENDED). The pointer is live: a re-staged graph is visible at the next edge with no
    // re-wiring. The source is GRAPH permanently — D2: no engine legacy mode; the
    // all-follow-V1 star is an AUTHORED graph (the Cantonment preset / the test seam), and
    // the suites that pin the legacy sound author it into pe.containmentParents explicitly.
    rdm.setParentSource(RhythmDecisionCore::ParentSource::GRAPH);
    rdm.graphWords = pe.containmentParents.data();
    // F-1 per-container capture state: a voice that has not executed this run is at Rest —
    // it offers no onset and closes its children (fail-closed). F-4: no ghost event either —
    // a voice that has not executed hosts no ghost cell for its children.
    for (int i = 0; i < kVoiceSlots; i++) { polyVerdict_[i] = MonoDecision::Rest; polyNv_[i] = 0; }
    for (int i = 0; i < kVoiceSlots; i++) polyGhostOnset_[i] = false;
    lastStepResult = StepResult{};
    pos_.reset();   // (STEP 4-final) THE park: the played column starts at -1 (the pre-start state) + the default window
    prevPhaseAbsStep_ = 0;    // (slice 2b) the phase-sweep history starts fresh
    hasPhaseAbsStep_  = false;
    lorCvStickyVoice_ = -1;       // (REMAINING BUGS 5) no sticky suspend across a reset
    lorCvStickyLane_  = -1;
    lorCvStickyLaneItems_.fill(false);
    startStep = 0;
    // (CC_PROMPT_16_TRIAGE bucket 2, option C's DO-NOW group) the transport default IS
    // the full ring: endStep/cachedLength derive from the cap (was the literal 15/16 —
    // the 16-era default). The pass-through's cap arm keeps the raw-tick law at this
    // default, so the reads stay the pass-through reads (the LANE seeds below stay
    // kDefaultPatternLen — the reads are bit-identical to the 16-era default); the
    // playhead walks the full ring (the twice-around display, D10/D15).
    endStep = kPatternLengthCap - 1;
    cachedLength = kPatternLengthCap;
    cachedOffset = 0;
    // (totalStepsElapsed is GONE — the holders anchor below, after every LOR store is
    // back at its reset value, so the phase periods match the walks that read them.)
    // PER-VOICE STEP-ADVANCE Stage 1: the offsets + per-voice scans re-anchor with
    // the transport (provably unobservable in the locked build — the offsets are
    // always 0, and scanOfsV_[0] is re-zeroed by the seed advance before any
    // decision reads it; Stage 2's divergence makes this the re-unification point).
    for (int i = 0; i < kVoiceSlots; ++i) { advanceOffset_[i] = 0; scanOfsV_[i] = 0; }
    for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
        lorRef(s, LOR_LEN) = kDefaultPatternLen;   // (CC_PROMPT_16_TRIAGE bucket 2, option C's STAY-16 group) the lane-window seed = the classic 16-step pattern, NAMED (was the anonymous 16 — the "full 16-step window" framing); moving it to the cap is the DEFERRED round
        lorRef(s, LOR_OFF) = 0;
        lorRef(s, LOR_ROT) = 0;
        laneTick_[s] = 0;          // per-lane direction: reset walk + default forward
        laneSign_[s] = 1;
        laneSignPending_[s] = 1;
        lanePendulum_[s] = false;
        macroDirLatch_.seed(s, LaneDir::Forward);   // CA1: seed pending+committed together
        lanePingPongHold_[s] = false;

        for (int v = 1; v <= numPolyVoices; ++v) {
            laneTickV_[v][s] = 0;   // per-voice tick: reset (inherits mono dir)
            laneSignV_[v][s] = 1;   // CRITICAL: must be +1, not 0 — -0 == 0 in integer
                                    // arithmetic, so a bounce flip on 0 is a no-op (the
                                    // Pendulum/PingPong bounce would never reverse direction).
            laneSignVPending_[v][s] = 1;
            voiceDirLatch_.seed(v, s, LaneDir::Forward);   // CA1: seed pending+committed together
            lanePingPongHoldV_[v][s] = false;
        }
    }
    for (int i = 1; i < kVoiceSlots; i++) {
        const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
        for (int l = 0; l < PL_LANES; ++l) {   // was l < 3 — PL_ACCENT(3) was never reset (pre-existing bug)
            polyLenERef(vs, LaneId{l}) = kDefaultPatternLen;   // (bucket 2, option C) the lane-window seed — kDefaultPatternLen (the deferred round moves it to the cap)
            polyOffERef(vs, LaneId{l}) = 0;
            polyRotERef(vs, LaneId{l}) = 0;
        }
        // VARIATION/LEGATO per-voice LOR were NEVER seeded (lorStore_ is zero-init, so len==0 →
        // getStrandIdx's max(1,len) pinned every step to index 0 — NOT identity). Editor-order
        // accessor: these lanes have no PL_ id.
        for (int el : { PL_VARIATION, PL_LEGATO }) {
            polyLORRef(vs, LaneId{el}, LOR_LEN) = kDefaultPatternLen;   // (bucket 2, option C) the lane-window seed — kDefaultPatternLen (the deferred round moves it to the cap)
            polyLORRef(vs, LaneId{el}, LOR_OFF) = 0;
            polyLORRef(vs, LaneId{el}, LOR_ROT) = 0;
        }
    }
    windowMask = kMaskLenMask;
    locked = false;
    muted = false;
    // UNIFIED ADDRESSING Stage 2: the voice LOR rows seed to IDENTITY (pass-through).
    // (bug 23) identity = the FULL voice window = the cap (was the literal 16).
    for (int v = 0; v < kVoiceSlots; ++v) {
        voiceLorStore_[v][LOR_LEN] = kPatternLengthCap; voiceLorStore_[v][LOR_OFF] = 0; voiceLorStore_[v][LOR_ROT] = 0;
        voiceLorDir_[v] = LaneDir::Forward;
        voiceLorLocalEast_[v] = false;
        voiceDriver_[v] = 0; voiceRead_[v] = 0;
        voiceSign_[v] = 0;   // Stage 3: the walk-sign cue re-derives on the first step
    }
    macroVoiceLor_[LOR_LEN] = kPatternLengthCap; macroVoiceLor_[LOR_OFF] = 0; macroVoiceLor_[LOR_ROT] = 0;
    macroVoiceLorDir_ = LaneDir::Forward;
    // (CC_PROMPT_MACRO_LANE_LOR_AUTHORITY) the Macro per-lane rows seed to the lane-window
    // default — kDefaultPatternLen, the SAME value the per-voice lane rows seed to above
    // (§3: one fresh-state default). The ungated per-block push overwrites this from
    // editor.globalLor; the seed is what a bare engine (or a test before any push) reads.
    for (int lane = 0; lane < PL_LANES; ++lane) {
        macroLaneLor_[lane][LOR_LEN] = kDefaultPatternLen;
        macroLaneLor_[lane][LOR_OFF] = 0;
        macroLaneLor_[lane][LOR_ROT] = 0;
        macroLaneLorDir_[lane]       = LaneDir::Forward;
        laneLorCvMacro_[lane][LOR_LEN] = 0; laneLorCvMacro_[lane][LOR_OFF] = 0; laneLorCvMacro_[lane][LOR_ROT] = 0;
    }
    macroFrameRead_ = 0; macroFrameSign_ = 0;   // Stage 3: the Macro frame's caches too
    // Stage 4: the output mask seeds to CYCLE everywhere (the all-on degenerate mask,
    // today's behaviour) — no gating at defaults, the goldens' output path untouched.
    for (int v = 0; v < kVoiceSlots; ++v) {
        maskKind_[v] = MASK_CYCLE; maskLocalEast_[v] = false;
        maskAnchored_[v] = kMaskLenMask; maskLastPushed_[v] = kMaskLenMask;
    }
    maskMacroKind_ = MASK_CYCLE;
    maskMacroAnchored_ = kMaskLenMask; maskMacroLastPushed_ = kMaskLenMask;
    runGateActive = false;
    resetArmed = false;
    prevGate1High = false;
    for (int i = 0; i < kVoiceSlots; ++i) pendingCheckpointArrivalV_[i] = false;
    modeSelect = 0;
    ppqnSetting = 24;
    noteVariationMask = 0b111;
    activeSemiCount = 0;
    for (int i = 0; i < dotModular::TuningTable::MAXN; ++i) faderCache[i] = -1.f;
    lastQuantIn = -100.f;
    lastQuantOut = 0.f;
    // THE POSITION-HOLDER ANCHOR (the t=0 congruence — every walk at its own start;
    // the read caches were zeroed above exactly as before, and the first
    // advancePlayhead derives them from the phases bit-identically to the old
    // f(counter) evaluation at t=1).
    anchorTransport(0);
    // (C1) the latches sample the freshly seeded stores — the reset state IS the
    // first frame's latch (the anchor above already ran the phrase-edge refresh
    // via the park law; this pins it against any seed-order change).
    refreshVoiceLorLatches();
    for (int v = 0; v < kVoiceSlots; ++v) refreshLaneLatchesForVoice(v, true, true);
    lorPrevLocked_ = locked;   // (C1b Stage A) the tracker seeds with the reset state
}

bool SequencerEngine::isStepInWindow(int idx) const {
    return (windowMask & (uint64_t(1) << (idx & (kMaskRing - 1)))) != 0;
}

void SequencerEngine::setWindow(int length, int offset) {
    cachedLength = length;
    cachedOffset = offset;
    startStep = offset;
    endStep = (offset + length - 1) & (kMaskRing - 1);

    uint64_t mask = 0;
    for (int i = 0; i < length; ++i) {
        mask |= (uint64_t(1) << ((offset + i) & (kMaskRing - 1)));
    }
    windowMask = mask;
    pos_.setWindow(length, offset);   // the resolver's own bounds + the re-anchor law (slices 1+4: the ONE copy)
    // (SLICE 5) the global walk's re-bind line is DELETED — pos_.phaseClock(transportTick_)
    // IS the re-bound value ((tick−1) mod the NEW len_, the resolver's own length, re-taken
    // on every read). The warm phases are untouched: they carry the RAW clock congruences,
    // which a window re-author does not move.
}

// ── Stage 2b: the voice-LOR authoring push (see the hpp decl) ──────────────────
// The EditorState float rows are the single authoring authority; this ONE copy per
// control block is the only path they reach the map through (same discipline as the
// lane LOR push in the Sands manager). The clamps mirror the lane LOR ranges exactly
// (L 1..kLaneLengthMax, O 0..kLaneOffsetMax, R 0..L-1, dir 0..3) and the rounding is std::lround — so an identity
// row (16/0/0/0, follow) lands byte-identically on the store the reset() seeded and
// the pass-through branch keeps the Stage-1 goldens verbatim. Pure: reads only its
// arguments, writes only the voice-LOR store (no recompute here — the next step's
// lane walk picks the rows up, the same one-block cadence every authored LOR uses).
void SequencerEngine::pushVoiceLorEditor(
    const float* macroLor, float macroDir,
    const float* eastLor, const float* eastDir, const float* localEast) {
    // STEPS_32 Stage 3 — the clamp domains mirror the AUTHORING SURFACES they serve:
    //   LEN  1..kPatternLengthCap — the plan's D-table row ("LOR_LEN value range | lane
    //        lengths 1..16 authored via the editor pushes | range -> 1..32"): the Sands
    //        grid draws the whole phrase, so a lane window may now span/land in bar 2.
    //   OFF 0..kMaskRing-1 — the grid's drag domain is the phrase (the strip wraps
    //        within STEP_COUNT == the cap); the old 0..15 clamp would SILENTLY DROP the
    //        bar-2 window starts the 32-column grid authors (the Lantern bar-blind
    //        write-path class — a display widening whose authoring path still truncated
    //        at 16). The classification's old "off/rot spans stay 0..15" calibration
    //        decision governed the KNOB/CV spans (applyMonoCV/applyMacroCV/eastDelta)
    //        until CC_FIX_VOICE_RANGE_STRIP_INTERACTION §F overturned it for the LANE
    //        CV paths (the midpoint snap — those spans now follow the named bounds,
    //        OFF 0..kLaneOffsetMax / ROT 0..L-1); the VOICE-LOR CV fold (Monsoon.cpp
    //        VL_HI) keeps the recorded calibration by decision. Either way, not this
    //        push: the push is the editor's own path and must not
    //        truncate what the editor's own surface can author. At <=16 windows the drags
    //        produce 0..15 and every clamp here is a no-op (the GOLDEN LAW domain).
    //   ROT 0..L-1 (CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION, Bug 2) — the voice rows
    //        now clamp R the same as EVERY OTHER LANE's rotation: the lane editor's
    //        convention clamp(R, 0, max(0, L-1)) (SandsVisualEditorV4's START/END resize
    //        and ROTATION drag all apply exactly that), window-RELATIVE — R is the phase
    //        into the window at global step 1 (UAS lines 13-20/22-37), so an R past the
    //        window's end has no meaning and is clamped HERE, at the authoring path —
    //        not silently folded at the read. LEN is clamped FIRST in the same push, so
    //        a window that shrinks below the authored R re-clamps R in the SAME block
    //        (the painted-mask follow then re-pins by the clamp delta — the declared
    //        consequence). At L=16 the clamp domain is 0..15 — byte-identical to the old
    //        ring clamp (the identity/abs1 goldens' precondition).
    auto lorInt = [](float x, float lo, float hi) -> int {
        return (int)std::lround(std::clamp(x, lo, hi));
    };
    // Row item order is the store's: LOR_LEN=0, LOR_OFF=1, LOR_ROT=2 — the editor rows
    // are authored {L,O,R} in the same order (documented at the EditorState arrays).
    macroVoiceLor_[LOR_LEN] = lorInt(macroLor[LOR_LEN], 1.f, (float)dotModular::kPatternLengthCap);
    macroVoiceLor_[LOR_OFF] = lorInt(macroLor[LOR_OFF], 0.f, (float)(dotModular::kMaskRing - 1));
    // R follows the LEN just clamped above (the lanes' convention: hi = max(0, L-1)) —
    // a shrink-below-R re-clamps R in the same push, the store never holds an
    // out-of-window R (the CC_FIX invariant; the CV-fold write path clamps too).
    macroVoiceLor_[LOR_ROT] = lorInt(macroLor[LOR_ROT], 0.f, (float)std::max(0, macroVoiceLor_[LOR_LEN] - 1));
    macroVoiceLorDir_       = (LaneDir)lorInt(macroDir, 0.f, 3.f);
    for (int v = 0; v < kVoiceSlots; ++v) {
        voiceLorStore_[v][LOR_LEN] = lorInt(eastLor[v * 3 + LOR_LEN], 1.f, (float)dotModular::kPatternLengthCap);
        voiceLorStore_[v][LOR_OFF] = lorInt(eastLor[v * 3 + LOR_OFF], 0.f, (float)(dotModular::kMaskRing - 1));
        voiceLorStore_[v][LOR_ROT] = lorInt(eastLor[v * 3 + LOR_ROT], 0.f, (float)std::max(0, voiceLorStore_[v][LOR_LEN] - 1));
        voiceLorDir_[v]            = (LaneDir)lorInt(eastDir[v], 0.f, 3.f);
        voiceLorLocalEast_[v]      = (localEast[v] != 0.f);
    }
}

// ── (CC_PROMPT_MACRO_LANE_LOR_AUTHORITY §4) the Macro lane DISPLAY SEAM ───────────
// FLIPPED (step 3): the seam reads the Macro tier's OWN per-lane authority
// (effectiveMacroLaneLor = macroLaneLor_ base + laneLorCvMacro_ committed CV), the store
// the Macro commit actually writes, instead of the per-voice row the populate loop only
// fills when effPolyVoices > 0. This is the fix — the window a Macro lane is dragged to is
// the window the editor shows, with or without a Straits attached. test_macro_lane_authority
// asserts it (same test as step 2, unedited: 16 before, 32 after).
//
// The PREVIEW seam reads the SAME accessor: the Macro lane CV is resolved live each block
// (publishGlobal), not latched behind a phrase edge, so committed == pending and the
// wireframe (previewDiverged) stays hidden — one window on the grid, as before.
void SequencerEngine::macroLaneDisplayLor(int lane, int& L, int& O, int& R, LaneDir& d) const {
    effectiveMacroLaneLor(lane, L, O, R, d);
}
// The wireframe read: the authored base plus the PENDING CV, against
// effectiveMacroLaneLor's base plus the COMMITTED one. The gap between the two is what
// the editor draws as the modulation arc, so this must not delegate to the effective
// read — doing so makes the two identical, the gap always zero, and the arcs invisible.
// Mirrors effectiveMacroRowPreview, which is the row's version of exactly this.
void SequencerEngine::macroLaneDisplayPreview(int lane, int& L, int& O, int& R, LaneDir& d) const {
    const int el = (lane >= 0 && lane < PL_LANES) ? lane : PL_REST;
    L = macroLaneLor_[el][LOR_LEN] + laneLorCvPendMacro_[el][LOR_LEN];
    O = macroLaneLor_[el][LOR_OFF] + laneLorCvPendMacro_[el][LOR_OFF];
    R = macroLaneLor_[el][LOR_ROT] + laneLorCvPendMacro_[el][LOR_ROT];
    lorRowClamp_(L, O, R);
    d = macroLaneLorDir_[el];
}

// ── Stage 4: the output-mask authoring push (see the hpp decl) ─────────────────
// The EditorState mask rows are the single authoring authority; this ONE copy per
// control block is the only path they reach the output layer through (the push
// runs AFTER pushVoiceLorEditor so the base rotation it re-pins against is the
// current one). Clamps: kind 0..2; the pattern bits arrive as the DECIDED uint64
// integer representation, ring-masked (the store boundary clamps on write).
// local != 0. The ALL-CYCLE default (kinds 0, patterns all-on) lands
// byte-identically on the reset() seed — no gating anywhere, the goldens' output
// path is untouched. The ANCHOR LAW lives here (the push IS the per-block
// "per step" check): a pushed pattern that differs from the last pushed pattern is
// a PAINT (or a patch load) and the working copy re-anchors. There is no R term —
// the painted mask is fixed to absolute phrase steps, so nothing re-pins on a base
// knob turn.
void SequencerEngine::pushMaskEditor(
    const uint64_t* macroPatternBits, float macroKind,
    const uint64_t* eastPatternBits, const float* eastKind,
    const float* localEast) {
    auto kindInt = [](float x) -> int {
        return (int)std::lround(std::clamp(x, 0.f, 2.f));
    };
    // STEPS_32 Stage 2a (the DECIDED block): the editor mask rows ARE the integer
    // representation now (uint64, ring-masked at the store boundary) — the float clamp
    // (0..65535 lround) is gone with the float wall it guarded.
    // Macro tier first (the GLOBAL mask every follower reads).
    {
        const uint64_t painted = macroPatternBits[0] & kMaskLenMask;
        const int kind         = kindInt(macroKind);
        // (FOLLOW-R RETIRED 2026-11-21 — UAS "[RESOLVED] CYCLE-CONSISTENT ABSOLUTE MODE";
        // machinery DELETED 2026-11-30; the accept-and-ignore PARAMETERS and the saved
        // keys DELETED 2026-12-08) the painted mask is STATIC: fixed to global-step
        // positions, independent of R and voice direction. There is no anchor R and no
        // re-pin: maskMacroLastPushed_ alone decides when to re-anchor (repaint or load).
        if (painted != maskMacroLastPushed_) {              // repaint / load: re-anchor
            maskMacroAnchored_    = painted;
            maskMacroLastPushed_  = painted;
        }
        maskMacroKind_ = kind;
    }
    for (int v = 0; v < kVoiceSlots; ++v) {
        const uint64_t painted = eastPatternBits[v] & kMaskLenMask;
        const int      kind    = kindInt(eastKind[v]);
        maskLocalEast_[v]      = (localEast[v] != 0.f);
        if (painted != maskLastPushed_[v]) {                    // repaint / load: re-anchor
            maskAnchored_[v]    = painted;
            maskLastPushed_[v]  = painted;
        }
        maskKind_[v] = kind;
    }
}

bool SequencerEngine::advancePlayhead(int dir, const int8_t* voiceMotion) {
    // (STEP 4-final) wasStarted replaces the prevStep capture — the only thing the
    // phrase-boundary test needs (was the transport playing before this advance).
    const bool wasStarted = (pos_.playedColumn() != -1);
    lastPlayDir = (dir < 0) ? -1 : +1;
    scanOfsV_[0] = 0;   // THE FREEZE FIX: any motion re-anchors — each arrived step is judged on its own value first

    // ── Per-lane direction — the HOLDER model ───────────────────────────────────
    // Only the flip QUANTIZATION keeps pending state: promote the pending dir at the step edge
    // (Phrase promotion still happens at the wrap, below). Everything else — the position of
    // every lane — advances LOCALLY from the lane's own phase (the holder law; the old
    // recompute-from-the-counter is gone, and no lane carries an accumulator that can drift
    // away from the transport — the phases are congruent to their drivers by construction).
    // See laneTickFor().
    // Promote pending direction -- BUT NOT while locked. Direction is LATCH (LOCK_SEMANTICS §9):
    // a direction change made under lock must freeze and take effect at unlock, not commit at the
    // next edge. SCOPE (LOCK_SCOPE_MENU): a strand promotes under lock IFF its Sands scope bit is
    // set (direction opted out of the freeze for that axis) — LaneDirPolicy::scopeLive.
    //
    // CA1 — StepEdge commit, PRE-ADVANCE (this is one of the direction control's TWO commit
    // points, and the timing is load-bearing, NOT collapsible to a single post-advance tick):
    // tickHolders (below) reads the committed direction through effectiveMonoLaneLor /
    // effectiveLaneLor / effectiveMacroRowLor and feeds it to walkKeyOf/walkPeriod, so a StepEdge
    // flip must be committed HERE to take effect on THIS tick's walk (matching the pre-holder
    // code). The Phrase commit is post-advance (it depends on `wrapped`). Both go through the ONE
    // mechanic — LatchedControl/Bank2D::tick + the ONE LaneDirPolicy (edge + scope) — and the ctx
    // flags make each quant commit at exactly one of the two points (StepEdge here only, Phrase
    // post only), so no control is ever double-committed. Only the DIR is promoted; laneSign_* are
    // derived from position each step. Slot-0 poly row promotes for store consistency (no reader).
    {
        redDot::LatchCtx dirCtx;
        dirCtx.stepEdge      = true;    // StepEdge quant: every advance is its edge
        dirCtx.wrapped       = false;   // Phrase quant does NOT commit pre-advance
        dirCtx.locked        = locked;
        dirCtx.scopeLiveMask = scopeLiveMask;
        macroDirLatch_.policy.quant = laneFlipQuant;
        voiceDirLatch_.policy.quant = laneFlipQuant;
        macroDirLatch_.tick(dirCtx);
        voiceDirLatch_.tick(dirCtx, (std::size_t)numPolyVoices + 1);
    }

    // ── THE POSITION-HOLDER TICK (POSITION_HOLDER_MODEL.md) ─────────────────────
    // There is no global counter to bump. The advance event is the transport MOTION:
    // every holder advances ITSELF — the global walk ±1 (mod the window), each voice's
    // frame by its effective-clock delta k_v (its OWN motion + its advanceOffset_ diff),
    // every lane walk by its driver's raw tick delta — and all read caches re-derive
    // from the phases. With unchanged parameters this reproduces the old
    // f(totalStepsElapsed) closed forms bit-identically: the walks are periodic in t0
    // and the phases carry exactly that congruence (see tickHolders in the machinery
    // block below). laneSign_* are derived for the UI cue only — nothing reads them to
    // decide position.
    //
    // Why holders and not the old f(counter) (docs/design/POSITION_HOLDER_MODEL.md):
    //   * Every position being a function of ONE global counter conflated VOICE, LANE
    //     and POSITION into one timeline — every per-voice/per-lane feature was fighting
    //     the architecture. The holders are the natural model: independent tracks each
    //     owning their position.
    //   * The old "no drift / reproducible randomness" defenses do not survive scrutiny:
    //     Philox draws are counter-addressed in their OWN space (unchanged here); local
    //     positions are deterministic from decisions + anchor.
    //   * A mid-run LENGTH re-author now re-bounds the wrap WITHOUT teleporting the walk
    //     (length = the wrap point, not part of the address) — which is exactly what
    //     makes 32 steps nearly free later: no global-modulus audit, no wrap-mask hunt.
    // (SLICE 2) the resolver advances FIRST — the derive (inside tickHolders, below)
    // reads pos_.phrasePos() as the event's position, the SAME timing the transport clock
    // has (advanced at the head of tickHolders).
    // (SLICE 4 + 4-final) THE ONE WALK: pos_.advance is the traversal (the hand
    // stepIndex walk was its line-for-line duplicate — deleted in slice 4; the mirror
    // write deleted in 4-final with the field). The phrase boundary reads the
    // resolver's phrase coordinate: phrasePos() == 0 is EXACTLY col == startStep
    // (forward) / col == endStep (reverse) by the resolver's own definition —
    // direction-agnostic (the reverse + phase oracles pin the boundary).
    pos_.advance(dir);
    tickHolders(dir, dir, voiceMotion);

    const bool wrapped = (wasStarted && pos_.atPhraseEdge());

    writeLedger.noteWrite(WriteRole::ENGINE, WriteField::Wrapped); // STEP1 WriteLedger: wrapped (W1/W2) — confirms single ENGINE writer

    // Pendulum/PingPong now bounce at the LOR window endpoint (handled above in the tick
    // advance loop), NOT at the phrase boundary. The old phrase-boundary auto-flip is removed
    // — it was the legacy lanePendulum_ mechanism, superseded by the per-lane endpoint check.
    // (If a lane's LOR length == the phrase length, the endpoint coincides with the wrap, so
    // the behaviour is the same. If the LOR is shorter, the bounce happens sooner — correct.)

    // ── CA1 — Phrase commit, POST-ADVANCE (the direction control's second commit point) ──
    // Deferred to the wrap so the NEXT phrase plays the new direction; gated on `wrapped`, which
    // is only known after pos_.advance. The ctx here sets stepEdge=false so a StepEdge flip is
    // NOT re-committed (it already committed pre-advance) — the policy edge thus fires exactly one
    // of the two sites per quant. Same ONE mechanic + ONE policy as the pre-advance site above.
    {
        redDot::LatchCtx dirCtx;
        dirCtx.stepEdge      = false;   // StepEdge already committed pre-advance; no double commit
        dirCtx.wrapped       = wrapped; // Phrase quant commits iff the phrase wrapped
        dirCtx.locked        = locked;
        dirCtx.scopeLiveMask = scopeLiveMask;
        // REVERSE MODE commits HERE and nowhere else — the phrase-wrap edge, the same
        // post-advance site the Phrase-quant direction commit uses. One commit site, so an
        // armed flip cannot land mid-phrase (Rodney's cadence ruling).
        reverseLatch_.tick(dirCtx);
        macroDirLatch_.policy.quant = laneFlipQuant;
        voiceDirLatch_.policy.quant = laneFlipQuant;
        macroDirLatch_.tick(dirCtx);
        voiceDirLatch_.tick(dirCtx, (std::size_t)numPolyVoices + 1);
    }

    return wrapped;
}

// STEP-ADVANCE (CC_PROMPT_GATE_STEP_ADVANCE_SPEC Stages 1-3; the draw source FIXED per
// CC_PROMPT_STEP_ADVANCE_FIX_DRAW_SOURCE) — the gate-mode advance DECISION for one rise.
// GATE MODE ONLY (Mode B): in clock/phase mode p_advance is not used and Variation keeps
// its existing meaning (executeModeA never calls this).
dotModular::StepAdvance::Decision SequencerEngine::decideStepAdvance_(VoiceSlot vs, int subLevel, int drawTickDelta) {
    namespace SK = dotModular::SubgateKnobs;
    // The threshold, by LEVEL (the three-level hierarchy): a MAIN gate rise resolves to
    // the VARIATION probability (the per-voice resolver path — warps/correlates/CAs like
    // every lane, NOT the raw knob; BIPOLAR since Stage 2 — the signed advance value,
    // negative = p(backward)); a ratchet/ghost rise resolves to THIS slot's subgate
    // ADVANCE column (the Straits consumer-group store, three-way: own-subpanel claim >
    // {global | follow-main}). subResLive gates the subgate read exactly like the
    // rest/legato/accent reads in executeStep: an engine that has never been through
    // ModeController keeps reading the main value verbatim (rack-free byte-identity).
    const float p = (subLevel < 0 || !voices[vs].subResLive)
                  ? voices[vs].variationProb
                  : voices[vs].subRes[subLevel][SK::ADVANCE];
    // THE SCAN LOOKS WHERE THE PLAYHEAD IS GOING (the backward fix, Rodney): the draw
    // delta is SIGNED by p — p's sign IS the travel direction — so p must be computed
    // FIRST (the old order read u before p existed to sign it, so the scan always
    // walked forward even while the playhead walked backward). Forward travel (p >= 0)
    // reads +delta — byte-identical to the pre-fix engine; backward travel (p < 0)
    // reads -delta: a held rise scans the window BACKWARD for the escape value, and
    // the fall's +1 target becomes -1 (the incoming-rest step BEHIND — where a
    // backward advance would land). ONE signing site covers every caller (the rise
    // scan and the fall target both arrive here as raw deltas/magnitudes).
    // (CC_PROMPT_VARIATION_CENTRE) the three-way sign: p == 0 yields 0 — the centre is
    // a clean repeat, not a forward creep. Moot once the scan is gated off at the
    // centre (the centre never scans), but it documents the intent at the sign site.
    const int signedDelta = (p < 0.f) ? -drawTickDelta : (p > 0.f) ? drawTickDelta : 0;
    // THE DRAW SOURCE (the fix): u is the VARIATION LANE's step-addressed draw — the
    // same r_vary every lane-style compare reads — NOT a fresh Philox draw (the reserved
    // chunk is DELETED; the advance consumes ZERO new draws). HELD STEP IS CORRECT, NOT
    // A WALL: rereading a held step's r_vary gives the same comparison — to advance OFF
    // a held step you MOVE the Variation knob/CV toward ±1 until it crosses that step's
    // draw. The step-addressed draw is the PER-STEP THRESHOLD (different steps naturally
    // stickier/looser) — the intended live control. At |p|=1 every step's draw is crossed
    // → always move (the pre-feature identity); at p=0 → always hold. All levels read the
    // SAME current-step variation draw — the playhead is singular, mirroring how the
    // subgate rest/legato reads address their level: the THRESHOLD is level-specific,
    // the draw is the shared lane.
    // The draw addressing, parameterized by the SIGNED tick delta (the ONE expression,
    // also exposed as stepAdvanceDrawAt for the test mirror): 0 = the current step
    // (bit-identical to getVariationStep(), sign-irrelevant); +1 = the incoming-rest
    // step forward, -1 the one behind (the fall-advance, CC_PROMPT_TIE_INTO_REST_
    // PROBABILISTIC_ADVANCE — unscanned, the travel-signed target's own value); the
    // RISE passes the accumulated scanOfsV_[0] magnitude — THE FREEZE FIX
    // (CC_PROMPT_STEP_ADVANCE_FREEZE_AND_BIPOLAR): a held rise scans the variation
    // window IN THE TRAVEL DIRECTION (signed above), so a step whose own draw fails
    // the compare is NOT a permanent wall (the escape comes within ~1/|p| held rises,
    // either direction). getStrandIdx wraps by the variation lane's own length,
    // negative ticks included (the double-mod wrap) — the LOCAL window scan, never
    // the global clock.
    const float u = stepAdvanceDrawAt(vs, signedDelta);
    // SCOPE (the ONE PLAYHEAD law, the twin-collapse reading — CC_FIX_PER_VOICE_
    // ADVANCE_WANDER's DRY audit): ONE decision function, N voices — the transport
    // sites pass VoiceResolver::mono() (the ONE clock), the per-voice fold passes the
    // voice (its own threshold + its own window draw → the per-voice offsets). Mono is
    // the special case, not a separate implementation; never a second playhead.
    return dotModular::StepAdvance::decide(p, u);
}

// ── PER-VOICE STEP-ADVANCE: the fold ────────────────────────────────────────────
// Runs at every advance site (both rise executors + the tie-into-rest fall) AFTER the
// mono decision dMain (the transport decision) and BEFORE the transport call
// (advancePlayhead/recomputeLaneTicks) so the recompute sees the new offsets.
// THE EVERY-LANE PRINCIPLE (CC_FIX_PER_VOICE_ADVANCE_WANDER — the fix): advance
// resolves EXACTLY like rest/legato/accent/qmix — every voice v = 1..numPolyVoices
// ALWAYS decides on its OWN window draw (decideStepAdvance_(vs, …): its own resolved
// threshold — the store the resolver already folded global-vs-per-voice into, exactly
// restProb's pattern — and its own draw at its own scan depth (perVoiceScan) or the
// +1 fall target). ONE threshold control, many draws, many outcomes: even on a GLOBAL
// threshold the voices WANDER independently (different own-window draws).
// advanceOffset_[v] += d_v − dMain, so a voice's NET position change across the event
// is its OWN decision. A moved voice re-anchors its scan (0); a held voice scans its
// own window deeper (scanHoldV_); a per-voice arrival latch (its own fall advance)
// clears + rides 0 — "one advance, one arrival" per voice. Delegation NEVER gates the
// decision — it selects only the THRESHOLD source, upstream in the resolver (no lane
// has a "delegated → skip the decision" path, and advance no longer is the exception).
// Reads laneTickV_ PRE-advance (the decision sees the voice's current position); zero
// new draws.
bool SequencerEngine::foldPerVoiceAdvance_(int subLevel, bool perVoiceScan,
                                           dotModular::StepAdvance::Decision dMain, int8_t* motionV) {
    const int dMainStep = (dMain == dotModular::StepAdvance::FORWARD) ? +1
                        : (dMain == dotModular::StepAdvance::BACKWARD) ? -1 : 0;
    for (int i = 0; i < kVoiceSlots; ++i) motionV[i] = (int8_t)dMainStep;
    bool anyMoved = false;
    for (int i = 1; i <= numPolyVoices && i < kVoiceSlots; ++i) {
        const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
        int dStep = 0;                                     // a latched arrival rides 0 (moved at the fall)
        if (pendingCheckpointArrivalV_[i]) {
            pendingCheckpointArrivalV_[i] = false;
        } else {
            const int delta = perVoiceScan ? scanOfsV_[i] : 1;
            const dotModular::StepAdvance::Decision dv = decideStepAdvance_(vs, subLevel, delta);
            dStep = (dv == dotModular::StepAdvance::FORWARD) ? +1
                  : (dv == dotModular::StepAdvance::BACKWARD) ? -1 : 0;
            if (dStep != 0) scanOfsV_[i] = 0;              // moved: re-anchor (its own value first)
            else            scanHoldFor_(vs);              // held: scan its own window deeper
        }
        advanceOffset_[i] += (int64_t)(dStep - dMainStep);
        if (dStep != dMainStep) anyMoved = true;
        motionV[i] = (int8_t)dStep;
    }
    return anyMoved;
}

// ── THE POSITION-HOLDER MACHINERY (POSITION_HOLDER_MODEL.md) ─────────────────────
// The walk engine under the holder model. Every walk owns a bounded PHASE — a position
// in its OWN cycle, congruent to its driver's t0 (the 0-based walk coordinate) modulo
// the walk's OWN period — and the read caches derive from the phases through
// laneTickFor evaluated AT the phase (tick = phase + 1). No walk is a function of any
// shared counter; the only absolute-tick math left is the ANCHOR (reset / phase snap),
// where an absolute step legitimately seeds the congruences through the closed forms.
//
// THE CONGRUENCE LAW (why this is bit-identical to the old f(totalStepsElapsed)):
// each closed form is periodic in its t0 with the walk's own period P. A phase that
// stays ≡ t0 (mod P) therefore evaluates to the identical value FOREVER, provided it
// (a) was seeded congruent at an anchor and (b) advances by the driver's raw t0 delta
// each event. (b) is the whole game: a window wrap or an offset seed is a JUMP in the
// driver's tick value, and the phase absorbs the jump mod P — exactly what the closed
// form "sees" when it evaluates the jumped tick. Transport reversals need no extra
// state either: a backward march unwinds the same congruence (the bounce walks are
// time-symmetric — retracing the triangle IS the bounce walk with the phase running
// backward, verified step-for-step against laneTickFor).
//
// THE DRIVER CHAIN: global window walk (pos_.phaseClock — the retired globalWalk_) → voice frame (the voiceLOR row
// walk; the effective clock t + advanceOffset_[v] rides INSIDE the frame's driver
// delta) → the lane walks (lanePhase_/lanePhaseV_). The per-voice
// effective-clock delta is k_v = the transport motion + the voice's advanceOffset_
// diff vs advOffSeen_ — which reproduces the old bridge expression driverTickAt(t +
// advanceOffset_[v]) EXACTLY, including hand-seeded offsets (the PLUMB pins) and the
// activation zeroing (the diff absorbs the jump: the voice re-enters at the macro
// position, as the old f(t+0) read did).
//
// THE SIGN LAW (the old recomp's, verbatim): the cue reads the walk value at the phase
// minus the walk value one NORMALIZED musical step back — a driver wrap is a BEAT, not
// a bounce (the cue must not flip there); delta 0 (the PingPong endpoint repeat) keeps
// the previous sign. Evaluated on the phases this is bit-identical to the old
// f(tN) − f(tP) because the normalized predecessor's t0 ≡ phase − (musical step) and
// the walk formulas are evaluated RAW at the congruent representatives (the difference
// of the formula values is congruence-shift-invariant).

int SequencerEngine::wrapMod(int64_t v, int m) {
    int64_t r = v % m;
    if (r < 0) r += m;
    return (int)r;
}

int SequencerEngine::walkPeriod(LaneDir d, int len) {
    const int L = std::max(1, len);
    if (d == LaneDir::Pendulum) return (L < 2) ? 1 : 2 * (L - 1);
    if (d == LaneDir::PingPong) return 2 * L;
    return L;   // Forward / Reverse: the lane's own length IS the period
}

// (CC_PROMPT_CADENCE_C1B STAGE B) THE CV COMMITS — the only writers of the
// committed CV deltas, called at the Stage A gates (the advance head + the derive
// head + the anchor + reset). The base is LIVE (the managers write it through the
// stores); what the boundary freezes is the CV CONTRIBUTION: the pending deltas
// (the manager's last push) become the committed sample. Under lock the pending
// may churn — the committed holds until the gate opens (the Stage A pend, CV-ward).
void SequencerEngine::refreshVoiceLorLatches() {
    // (C1b Stage C) the suspended scopes HOLD their committed sample (the pending
    // churns underneath): the Macro row's dragged items, and the ONE edited voice's
    // dragged items. On release the suspend clears and the next boundary resumes.
    for (int item = 0; item < LOR_ITEMS; ++item)
        if (!lorCvSuspendMacro_[item]) voiceLorCvMacro_[item] = voiceLorCvPendMacro_[item];
    // The Macro tier's per-lane CV commits on the same boundary and under the same
    // suspend as its row. It latches HERE rather than in refreshLaneLatchesForVoice
    // because that one runs per voice: with no Straits attached there are no poly
    // voices, so a lane sample parked there would never commit and the Macro lane
    // window would freeze at zero CV.
    for (int el = 0; el < dotModular::NUM_STRANDS; ++el)
        for (int item = 0; item < LOR_ITEMS; ++item)
            if (!lorCvSuspendMacro_[item]) laneLorCvMacro_[el][item] = laneLorCvPendMacro_[el][item];
    for (int v = 0; v < kVoiceSlots; ++v)
        for (int item = 0; item < LOR_ITEMS; ++item)
            if (!(v == lorCvSuspendVoice_ && lorCvSuspendVoiceItems_[item]))
                voiceLorCv_[v][item] = voiceLorCvPend_[v][item];
}

void SequencerEngine::refreshLaneLatchesForVoice(int v, bool atPhraseEdge, bool unlockNow) {
    for (int el = 0; el < dotModular::NUM_STRANDS; ++el) {
        // (C1b Stage A) per-lane scope gate: the lane's axis (MEL/OCT melody, the
        // rest rhythm) must be live at the commit edge — else the lane's committed
        // CV HOLDS (the pend; the pending churns underneath, the effective read of
        // the CV contribution is frozen).
        if (!lorLaneCommitGate_(el, atPhraseEdge, unlockNow)) continue;
        // (REMAINING BUGS 5) the sticky ORs into the gate: a released item's CV
        // waits for the frame edge on EVERY path — the release-path immediate
        // accept (the defaulted-args call) included.
        for (int item = 0; item < LOR_ITEMS; ++item)
            if (!(v == lorCvSuspendVoice_ && el == lorCvSuspendLane_ && lorCvSuspendLaneItems_[item])
                && !(v == lorCvStickyVoice_ && el == lorCvStickyLane_ && lorCvStickyLaneItems_[item]))
                laneLorCv_[v][el][item] = laneLorCvPend_[v][el][item];
    }
}

// (C1b Stage C) the suspend push — the manager's per-block snapshot. Absent scopes
// (voiceIdx/laneIdx < 0) clear; present scopes set exactly the dragged items.
// (REMAINING BUGS 5 — the STICKY suspend, model B1) THE DROP: an item leaving the
// suspend (the gesture released it — this push went absent for it) ZEROES its
// committed CV sample at once: the drop IS the new base, so the edit takes effect
// immediately (the effective reads the hand) and ONLY the CV waits, disconnected,
// until the scope's boundary reconnects it (the lane scopes: the sticky overlay +
// the voice's next frame edge; the macro/row scopes: the next
// refreshVoiceLorLatches — the phrase edge / the unlock flush, their only callers).
void SequencerEngine::setLorCvSuspend(const bool* macro3, int voiceIdx, const bool* voice3, int laneIdx, const bool* lane3) {
    // the macro row's released items: the zero is the whole row-scope law (above)
    for (int item = 0; item < LOR_ITEMS; ++item)
        if (lorCvSuspendMacro_[item] && !macro3[item])
            voiceLorCvMacro_[item] = 0;
    // the voice row's released items (the scope's voice changed OR the item went
    // absent — either way that voice's item is no longer under the hand)
    if (lorCvSuspendVoice_ >= 0) {
        const bool sameVoice = (voiceIdx == lorCvSuspendVoice_);
        for (int item = 0; item < LOR_ITEMS; ++item)
            if (lorCvSuspendVoiceItems_[item] && !(sameVoice && voice3[item]))
                voiceLorCv_[lorCvSuspendVoice_][item] = 0;
    }
    // the lane scope's released items: the sticky latch (the commit gate that
    // holds the CV past every mid-cycle path) + the zero (the read-side drop)
    if (lorCvSuspendVoice_ >= 0 && lorCvSuspendLane_ >= 0) {
        const bool sameLane = (voiceIdx == lorCvSuspendVoice_ && laneIdx == lorCvSuspendLane_);
        std::array<bool, LOR_ITEMS> released = {};
        bool any = false;
        for (int item = 0; item < LOR_ITEMS; ++item) {
            released[item] = lorCvSuspendLaneItems_[item] && !(sameLane && lane3[item]);
            any = any || released[item];
        }
        if (any) {
            if (lorCvStickyVoice_ != lorCvSuspendVoice_ || lorCvStickyLane_ != lorCvSuspendLane_) {
                lorCvStickyVoice_ = lorCvSuspendVoice_;   // a new sticky scope replaces an un-reconnected one
                lorCvStickyLane_  = lorCvSuspendLane_;
                lorCvStickyLaneItems_.fill(false);
            }
            for (int item = 0; item < LOR_ITEMS; ++item)
                if (released[item]) {
                    lorCvStickyLaneItems_[item] = true;
                    laneLorCv_[lorCvSuspendVoice_][lorCvSuspendLane_][item] = 0;
                }
        }
    }
    for (int item = 0; item < LOR_ITEMS; ++item) lorCvSuspendMacro_[item] = macro3[item];
    lorCvSuspendVoice_ = voiceIdx;
    for (int item = 0; item < LOR_ITEMS; ++item) lorCvSuspendVoiceItems_[item] = (voiceIdx >= 0) ? voice3[item] : false;
    lorCvSuspendLane_ = laneIdx;
    for (int item = 0; item < LOR_ITEMS; ++item) lorCvSuspendLaneItems_[item] = (laneIdx >= 0) ? lane3[item] : false;
}

// (C1b Stage B) the CV-delta pushes — the PENDING side. The manager computes
// delta = combined − base_only (the SAME fold law resolved twice, the same
// rounding) and pushes per control block; the engine never sees a pre-combined
// value. The pending overwrites each push (last-writer-wins per block).
void SequencerEngine::pushVoiceLorCv(const int* macroDelta3, const int* eastDelta) {
    for (int item = 0; item < LOR_ITEMS; ++item) voiceLorCvPendMacro_[item] = macroDelta3[item];
    for (int v = 0; v < kVoiceSlots; ++v)
        for (int item = 0; item < LOR_ITEMS; ++item)
            voiceLorCvPend_[v][item] = eastDelta[v * LOR_ITEMS + item];
}

void SequencerEngine::pushLaneLorCvPoly(dotModular::VoiceSlot bank, int lane, const int* delta3) {
    if (bank.v < 0 || bank.v >= kVoiceSlots) return;
    const int el = editorLane(lane);
    for (int item = 0; item < LOR_ITEMS; ++item)
        laneLorCvPend_[bank.v][el][item] = delta3[item];
}

// THIS voice's LOR length for a strand (the walk's wrap point) — the same table the
// old recomp carried as a lambda in two places; one mechanism now.
// (C0 FAMILY 2) the length reads through the lane chokepoint (effectiveLaneLor) —
// the same value each polyLenE/polyLOR case returned; the invalid-strand fallback
// stays here (the full phrase), outside the accessor.
int SequencerEngine::polyStrandLenOf(int v, int strand) const {
    if (strand < 0 || strand >= dotModular::NUM_STRANDS) return kPatternLengthCap;   // (CC_PROMPT_16_TRIAGE bucket 2) the invalid-strand fallback window = the full phrase (was the literal 16)
    int L, O, R; LaneDir d;
    effectiveLaneLor(VoiceResolver::slot(v + 1), strandLaneId(strand), L, O, R, d);
    return L;
}

// The voice-frame walk at an effective tick (the A6 row law, UNIFIED ADDRESSING
// Stage 2/A6 + CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION): identity rows pass the
// global-window walk through verbatim. Mapped rows split by base mode:
//   ABS1 (voiceFrameReadsFullPhrase) — UNCHANGED: the walk runs the FULL PHRASE
//   (L→ring) over the GLOBALLY-WRAPPED driver tick, the rotation folded in the old
//   anchor form rho = (R-O) mod L — the one mode that cycles the global pattern
//   length (the doc's keep-exactly law).
//   CYCLE — the window walk folds the UNWRAPPED transport tick through the voice's
//   OWN L (Bug 1: the period is exactly L — the global window's wrap does not touch
//   it; a 12-step voice under a 16-step global no longer resets at the global wrap),
//   and R IS the window-relative phase at global step 1: rho = R (Bug 2, the anchor
//   law — independent of O; R is clamped to 0..L-1 at the authoring paths, so the
//   fold never sees an out-of-window R). The window's PLACEMENT rides the parent
//   frame (voiceRead_ = wnow + offG + O in the derive — the global offset is
//   placement, UAS lines 64/186-187).
// (CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC) THE LIVE ROTATION ANCHOR — see the hpp
// declaration. The CYCLE arm's coordinate is the derive's own fold input, verbatim:
// the transport-signed phrase position (+ the voice's advance offset, mod the CURRENT
// global length). Byte-identical to BUG 6's raw-congruence landing test whenever the
// global length is a multiple of the walk period (vCoord ≡ t0Eff then); under a
// shorter or non-dividing global the edge follows the READ's wrap instead of
// free-running past it — the commit, the re-anchor and the read all land together.
bool SequencerEngine::voiceFrameEdgeLive_(int v) const {
    if (v < 0 || v >= kVoiceSlots) return false;
    int L, O, R; LaneDir d;
    effectiveVoiceLor(v, L, O, R, d);
    if (voiceLorIdentity(v))
        return pos_.phrasePos() == 0;   // FOLLOW: the row has no cycle, so the commit rides the
                                        // global phrase entry (unchanged from the old sentinel): the global phrase ENTRY (the COLUMN edge, not the free-running counter — so the commit lands on the live anchor after a window re-author; retire-reseed)
    if (L < 1) L = 1;
    const int lenG = std::max(1, cachedLength);
    if (voiceFrameReadsFullPhrase(v))
        // ABS1: the CURRENT GLOBAL PHRASE on the RAW congruence (transport-synced by
        // design; the ring = the global phrase per the doc's abs1 ruling — was the
        // 32-ring, which read past a short global's phrase).
        return wrapMod(pos_.phaseClock(transportTick_) + advanceOffset_[v],
                       walkPeriod(d, lenG)) == 0;
    // CYCLE: the commit fires when the voice is ON ITS RANGE EDGE.
    //
    // ── GAP 3, 2026-12-26: THE LANDMARK MOVED, THE INTENT DID NOT ──────────────────
    // This gate read the voice's ROTATION CELL until today, and everything below this
    // block is the record of why — read it, because the reasoning was right for the
    // anchor of its time and only the anchor changed.
    //
    // The 2026-11-29c ruling's own stated reason was that "at rotation the windows
    // change exactly when the lanes restart their laps". THE LANE RESTART IS THE
    // INTENT; rotation was how you reached it, because a lane then re-anchored when
    // the voice read its rotation cell. The UAS anchor law (2026-12-17, #540, merged
    // 2026-12-26) moved the lane's re-anchor to the voice's RANGE EDGE, so the gate
    // stayed put while the restart moved out from under it — leaving the commit
    // R_voice steps from the restart, mid-lap, which is the exact symptom ("inexplicable
    // mid-run modulation event time") the 11-29c ruling was written to cure.
    //
    // Adding rho to the comparison is the whole change. At R == 0 the two landmarks are
    // the same instant, so that configuration is byte-identical and every suite built on
    // it is untouched.
    //
    // ON THE BOUNCE MEASUREMENT RECORDED BELOW: it found the edge form's commit count
    // varying with R (Pendulum 9 / 12 / 15 at R = 0 / 2 / 5) where the rotation form's
    // did not, and read that as the edge form being worse. Under the anchor law it is
    // the edge form being FAITHFUL: a lane re-anchors at every visit to the voice's
    // range edge, and a bouncing voice visits its range edge a number of times per
    // period that depends on R. The commit count tracking R is the gate reporting the
    // re-anchors that actually happen. The rotation form's R-independence was the
    // coincidence, not the invariant.
    //
    // ── the pre-2026-12-26 reasoning, kept because its measurements still stand ────
    // (It read: the commit fires at the voice's ROTATION MOMENT — the step at which the
    // voice READS its rotation cell, read cell == O + R. THE PHASE FORM: the walk's own
    // zero, wrapMod(walkFold(...), L) == 0, which is identically wnow == R mod L.)
    //
    // (ROTATION-SYNC take 2, 2026-11-29c — Rodney's ruling: "please wire the modulate
    // at rotation ... better than inexplicable mid-run modulation event time".) THIS
    // REVERSES CC_FIX_CYCLE_COMMIT_WINDOW_EDGE, which moved the gate OFF the rotation
    // tick (vCoord==0) and ONTO the window edge after an earlier feel-test. That fix
    // was right for the world it lived in: an EDGE-anchored lane frame, where the
    // lanes started their laps at the voice's edge, so an edge commit coincided with
    // the lanes' lap boundary and a rotation commit did not. The frame anchor is now
    // the ROTATION (wnow - rho), so the coincidence has moved with it: the edge
    // commit landed (L - R) ticks after the rotation-sync moment going forward and
    // (R + 1) going reverse — MEASURED, and it tracks both R and the transport length
    // through Phrase's normRot(R, L), which is why the cadence read as unworkable-out
    // and the lane windows jumped MID-LAP. At rotation the lanes' windows change
    // exactly when the lanes restart, and in Phrase that is global step 1 (the
    // transport's phrase boundary — the pre-UAS place).
    //
    // DIRECTION-SYMMETRIC BY CONSTRUCTION: no walkEdge term, so the reverse +1 goes
    // with it (the fold already carries the reverse anchorBias, so the phase zero IS
    // the rotation cell in both directions) — MEASURED across L {8,12,16,32} x offset
    // {0,5,8} x R {0,1,5,20}: the commit tick set EQUALS the set of ticks at which the
    // voice reads its rotation cell, displacement 0 everywhere.
    //
    // BOUNCE (insurance only — the voice is FWD/REV by ruling; the lanes keep all four
    // and do not drive this gate). MEASURED in a mapped Custom window (L=6/8 inside a
    // 32 phrase, so the bounce really bounces), counting commits per 96 ticks at L=8:
    //   rotation form: Pendulum 9, no adjacent hits; PingPong 12 with 5 adjacent — and
    //                  both counts are the SAME for R = 0, 2, 5.
    //   edge form:     Pendulum 9 / 12 / 15 at R = 0 / 2 / 5; PingPong 12, adjacent
    //                  only at R == 0 (where the edge IS the rotation).
    // So the rotation form's bounce cadence is R-INDEPENDENT where the edge form's was
    // not — one commit per bounce period under Pendulum whatever the rotation. The
    // PingPong adjacency is REAL and not a defect of the gate: its period 2L repeats
    // each endpoint, so the voice genuinely reads its rotation cell on two consecutive
    // ticks and a faithful gate must fire on both. If the voice ever regains bounce,
    // de-duplicating an adjacent repeat is the fix, and it belongs in the gate rather
    // than in the law.
    //
    // The read anchor (anchorBias, 7aae5ee9) is unchanged, and the identity branch
    // above already gates on the phrase entry — which IS the rotation moment there,
    // since identity requires R == 0.
    // (POSITION_RESOLVER_CONSOLIDATION) the signed phrase coordinate = the resolver's
    // ONE definition (signedPhraseCoord — byte-identical to the inline it replaces:
    // wrapMod((dir>0 ? phrasePos : -phrasePos) + advanceOffset, lenG)); the fold =
    // walkFold (the WalkResolver<Policy> skeleton — the ONE laneTickFor+anchorBias
    // fold); the edge = walkEdge (the policy-declared direction-entry box-offset).
    // The commit EDGE rides the COLUMN (phrasePos, transport-signed), NOT readCoord: the
    // edge must land on the live window anchor through a global re-author, while readCoord
    // (netSteps) keeps its path-independent role for the READ only. These agree whenever the
    // window is stable; decoupling them lets the in-window re-seed retire (the read and edge
    // no longer need forcing into congruence). The reverse anchor still rides walkFold/walkEdge.
    const int64_t sPosV_e = (pos_.direction() > 0) ? (int64_t)pos_.phrasePos() : -(int64_t)pos_.phrasePos();
    const int64_t vCoord = wrapMod(sPosV_e + advanceOffset_[v], lenG);
    const int64_t wPhase = wrapMod(walkFold(d, vCoord + 1, L), L);
    // + rho (== R on the CYCLE path, :981) turns the walk's own zero into the voice's
    // READ, so == 0 is the voice on its RANGE EDGE. Without the term it was the voice on
    // its rotation cell. Identical at R == 0.
    return wrapMod(wPhase + (int64_t)R, L) == 0;   // the voice ON its RANGE EDGE
}

// effTick1based may be ANY value congruent to the true 1-based effective clock modulo
// the relevant periods (the walk formulas mod locally). framePhaseOut (when non-null)
// receives the frame phase congruent to the frame walk's t0 (mod the row walk's
// period) — the RAW effective clock's congruence, which the ABS1 fold's pass-through
// arm consumes; the CYCLE paths key off the live rotation anchor
// (voiceFrameEdgeLive_), not this phase. Returns the 1-based frame tick the voice's
// LANES hang under.
int64_t SequencerEngine::voiceFrameTickAt(int v, int64_t effTick1based,
                                          int64_t* framePhaseOut) const {
    const int  lenG = std::max(1, cachedLength);
    const int  offG = cachedOffset;
    // (Rodney's correction) the default-pattern pass-through is the POLYMETER LAW (a
    // non-divisive lane free-runs against the pattern) — NOT the identity sentinel
    // (the other 16, which takes the cap in voiceLorIdentity). (CC_PROMPT_16_TRIAGE
    // bucket 1) the FULL-RING window (len == cap, off 0) passes through HERE too: the
    // full ring imposes no restriction, and with the default pattern AT the cap (the
    // bucket-2 ruling) the default config keeps the raw-tick law — a len-7 lane
    // free-runs against the 32 exactly as it did against the 16.
    const bool passG = (lenG == 16 && offG == 0)
                    || (lenG == kPatternLengthCap && offG == 0);
    const int64_t tNowV = passG ? effTick1based
                                : driverTickAt(effTick1based, lenG, offG);
    if (voiceLorIdentity(v)) {
        if (framePhaseOut) *framePhaseOut = tNowV - 1;   // (identity rows have no frame walk — the lanes hang off this tick)
        return tNowV;
    }
    int L, O, R; LaneDir vd;
    effectiveVoiceLor(v, L, O, R, vd);
    if (L < 1) L = 1;
    // (A6 + the DESYNC abs1 ruling) ABS1: the window walk runs the FULL PHRASE — the
    // CURRENT GLOBAL PHRASE, for the READ only (was the 32-ring: absolute means
    // absolute-WITHIN-PHRASE; the global-phrase ring bounds what sounds, and the
    // declared L stays as authored — no cached min).
    if (voiceFrameReadsFullPhrase(v)) {
        L = lenG;   // the FULL PHRASE = the current global phrase
        const int64_t rho  = ((((int64_t)(R - O) % L) + L) % L);
        const int64_t wnow = ((((walkFold(vd, tNowV, L) + rho) % L) + L) % L);
        if (framePhaseOut) *framePhaseOut = wrapMod(tNowV - 1, walkPeriod(vd, L));
        return wnow + 1;
    }
    // CYCLE (Prompt 2 — the phrase anchor; the derive's twin carries the law): the
    // walk folds the PHRASE-RELATIVE position (the transport's position within the
    // pattern, 0 at global step 1 — the voice's effective-clock copy, ≡ wGv in the
    // derive; the ONE phrase-start notion, reusing the global walk), NOT the
    // free-running tick: R is the voice's position when the transport hits step 1
    // (the UAS nesting reference), so the read RETURNS TO R at every global step 1 —
    // a non-dividing L restarts its cycle from R each phrase instead of drifting
    // across the boundary. Dividing-L is congruent either way (the goldens); the
    // abs1 branch above is UNCHANGED (the full phrase, transport-synced by design).
    // The phase stays the RAW congruence (the abs1 read + the warm-phase law).
    const int64_t phrasePos = wrapMod(effTick1based - 1, lenG);
    const int64_t rho  = (int64_t)R;
    const int64_t wnow = ((((walkFold(vd, phrasePos + 1, L) + rho) % L) + L) % L);
    if (framePhaseOut) *framePhaseOut = wrapMod(effTick1based - 1, walkPeriod(vd, L));
    return wnow + 1;
}

// THE ANCHOR LAW. Seeds every holder's congruence from the transport's own position
// (the one absolute value the write sites maintain — see transportTick_): the phases
// all take the RAW clock congruence (config-independent — a window or row re-author
// never touches the raw clock, so the warm phases stay valid through any config
// round-trip), and the global walk holder takes (tick-1) mod the CURRENT window
// length (re-taken by setWindow on a mid-run re-author). reset() anchors at 0, the
// Mode E phase snap at the phase-derived tick, Monsoon's Beat-1 hard reset at 0.
void SequencerEngine::anchorTransport(int64_t tick1based) {
    transportTick_ = tick1based;   // THE WRITE SITE: the anchor IS the transport's own position update
    // (C1) the anchor lands the phrase entry when it points at the window's start —
    // the voice-family edge fires there (the re-entry law: the latch samples at the
    // re-anchor, so the seeds below read the freshly latched rows). The lane latches
    // re-check in the next derive's edge loop.
    // (C1b Stage A) the re-entry commit is scope-gated too (no unlock flush here —
    // that belongs to the step event's advance head).
    if (pos_.atPhraseEdge() && lorLive_(false)) refreshVoiceLorLatches();
    // (SLICE 5) the globalWalk_ seed line is DELETED — pos_.phaseClock(transportTick_)
    // yields wrapMod(tick−1, len_) on every read: the same value this seeded.
    const int64_t t0 = tick1based - 1;
    {
        // (C0 FAMILY 2) the global walk's window reads through the mono lane chokepoint.
        int rl, ro, rr; LaneDir rd;
        effectiveMonoLaneLor(dotModular::STRAND_RHYTHM, rl, ro, rr, rd);
        const int rLen = std::max(1, rl);
        // (CA5) the ONE re-anchor law — was the global walk's inline re-roll.
        globalT0Phase_ = PositionResolver::PhaseHolder::reseed(globalT0Key_, rLen, t0, rLen);
    }
    for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
        // (C0 FAMILY 2) the mono lanes' seeds read the mono chokepoint, the Macro
        // lanes' the macro chokepoint — the same len/dir values the raw reads gave.
        int lm, lom, rm; LaneDir dm;
        effectiveMonoLaneLor(s, lm, lom, rm, dm);
        const int len = std::max(1, lm);
        // (CA5) the ONE re-anchor law — was the mono lane's inline re-roll.
        lanePhase_[s] = PositionResolver::PhaseHolder::reseed(laneKey_[s], walkKeyOf(dm, len), t0, walkPeriod(dm, len));
        // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the macro lanes' phase seeds are GONE
        // with the holder — macroLaneDisplay re-derives the congruence on demand.
    }
    // ── (CC_FIX_MACRO_LANE_SEED Part 2) the MACRO ROW's frame phase, seeded at the
    //    anchor like every mapped voice row's (the raw transport congruence under the
    //    row walk's own period — the macro frame IS the transport, no advance offset;
    //    the abs1 row walks the FULL PHRASE, the ring). The identity row has no frame
    //    walk (the derive's identity arm hangs the lanes off the global window), so it
    //    is not seeded — the walk-key re-anchor law covers a mid-run identity→mapped
    //    flip (the never-seeded key ≠ the new key → the closed form re-seeds) ──
    if (!macroRowIdentity()) {
        // (C0 FAMILY 1) the seed reads the row through effectiveMacroRowLor — the
        // same values the raw macroVoiceLor_/macroVoiceLorDir_ reads returned.
        int ML, MO, MR; LaneDir md;
        effectiveMacroRowLor(ML, MO, MR, md);
        int mL = ML;
        if (mL < 1) mL = 1;
        if (kRangeBaseReadsFullPhrase && maskMacroKind_ == MASK_DYNAMIC) mL = kMaskRing;   // the macro row's abs1: the full phrase
        // (CA5) the ONE re-anchor law — was the Macro row's inline re-roll.
        macroFramePhase_ = PositionResolver::PhaseHolder::reseed(macroFrameKey_, walkKeyOf(md, mL), t0, walkPeriod(md, mL));
    }
    for (int v = 0; v < kVoiceSlots; ++v) {
        // The voice's RAW effective clock: tEffV = tick + offset (the old bridge
        // expression — the divergence rides THROUGH the anchor exactly as the old
        // f(t + offset) recompute did).
        const int64_t tEffV = tick1based + advanceOffset_[v];
        {
            int L, O, R; LaneDir vd;
            effectiveVoiceLor(v, L, O, R, vd);
            if (L < 1) L = 1;
            if (voiceFrameReadsFullPhrase(v)) L = std::max(1, cachedLength);   // (DESYNC abs1) the FULL PHRASE = the current global phrase
            // (CA5, completed 2026-11-30) the ONE re-anchor law — this was the LAST of the
            // eight holder sites still rolling its own: the phase came from
            // voiceFrameTickAt's out-param and the key was written separately below it.
            // voiceFrameTickAt's fp is exactly wrapMod(tEffV - 1, walkPeriod(dir, L)) — what
            // the old comment here asserted and what reseed() computes. Measured equal over
            // 4800 configurations (lenG x L x all four directions x offset), pinned in
            // test_position_holders.
            voiceFramePhase_[v] = PositionResolver::PhaseHolder::reseed(
                frameKey_[v], walkKeyOf(vd, L), tEffV - 1, walkPeriod(vd, L));
        }
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
            // (C0 FAMILY 2) the per-voice lane seeds read the poly chokepoint — the
            // same len/dir polyStrandLenOf/laneDirV_ returned (polyStrandLenOf itself
            // now routes through the same accessor).
            int lv, lov, rv; LaneDir dv;
            effectiveLaneLor(VoiceResolver::slot(v + 1), strandLaneId(s), lv, lov, rv, dv);
            const int vlen = std::max(1, lv);
            // (CA5) the ONE re-anchor law — was the per-voice lane's inline re-roll.
            lanePhaseV_[v][s] = PositionResolver::PhaseHolder::reseed(laneKeyV_[v][s], walkKeyOf(dv, vlen), tEffV - 1, walkPeriod(dv, vlen));
        }
        advOffSeen_[v] = advanceOffset_[v];   // the transport's shadow syncs at the anchor
    }
}

// THE ADVANCE EVENT. Advances every holder LOCALLY (no walk reads the transport tick —
// it only moved at the anchor), then derives every read cache. The phases advance by
// their RAW clock deltas (the transport motion / the voice's effective-clock delta k_v)
// so each phase stays congruent to its raw t0 mod its OWN period through any config;
// the derives pick the representative per config (the warm-phase law — see the hpp).
void SequencerEngine::tickHolders(int transportMotion, int signMotion, const int8_t* voiceMotion) {
    // THE WRITE SITE (the spec's law): the transport's own position advances with the
    // clock event — the ONE absolute value in the engine, consumed only by the anchors.
    // The offsets-only refresh (motion 0) leaves it verbatim.
    transportTick_ += transportMotion;
    const int64_t t0Now = transportTick_ - 1;   // the post-event raw t0 (the re-anchor coordinate)
    // (C1) THE VOICE-FAMILY LATCH EDGE — the GLOBAL phrase, re-read LIVE each
    // advance (the 8→6 trace: the boundary moves with the parent's length). The
    // holder reads below (the Macro row's frame, the voice frames) consume the
    // latched rows for this step; the lane latches re-check in the derive.
    // (C1b Stage A) the edge is the SHARED boundary-commit now: the unlock edge is
    // consumed here ONCE per step event (the direction template's shadow law), and
    // the commit is gated by the axis's ScopeBit (lorLive_ — the liveNow(Control::Lor)
    // twin). Under lock the latch pends; at the unlock edge it flushes.
    const bool lorUnlockNowC1b = (lorPrevLocked_ && !locked);
    lorPrevLocked_ = locked;
    if (lorCommitGate_(false, pos_.atPhraseEdge(), lorUnlockNowC1b)) refreshVoiceLorLatches();
    // (SLICE 5) the globalWalk_ increment line is DELETED — the congruence it maintained
    // (≡ (t−1) mod len) is pos_.phaseClock's closed form, read on demand.
    // ── the raw-clock congruences (config-independent; the RE-ANCHOR LAW on a walk-key
    //    change: a live len/dir change re-bounds the period, the old congruence is
    //    meaningless for it, so the holder takes the closed form's exact value at the
    //    change — f(t, newParams) — from the transport's own position and continues
    //    locally from there, bit-identical to the old recompute in every case) ──
    {
        // (C0 FAMILY 2) the global walk's window reads through the mono lane chokepoint.
        int rl, ro, rr; LaneDir rd;
        effectiveMonoLaneLor(dotModular::STRAND_RHYTHM, rl, ro, rr, rd);
        const int rLen = std::max(1, rl);
        // (CA5) the ONE phase-holder law — was the global walk's fifth inline copy.
        globalT0Phase_ = PositionResolver::PhaseHolder::advance(globalT0Key_, globalT0Phase_, rLen, t0Now, transportMotion, rLen);
    }
    // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the Macro lanes' phase advance is GONE
    // with the holder — the display view re-derives the congruence from the transport
    // (the arrays were ≡ t0 mod the walk period by construction, the maintenance
    // bought nothing).
    // ── (CC_FIX_MACRO_LANE_SEED Part 2) the MACRO ROW's frame phase — the mapped row's
    // walk congruence, the container the Macro lanes hang under. Mirrors the mapped
    // voice rows' voiceFramePhase_ maintenance above, for the ONE shared row (the
    // follower voices' rows resolve to it; the Macro lanes need it independently of
    // any voice being live). The abs1 row reads the FULL PHRASE (the ring), same law.
    // (C0 FAMILY 1) the identity guard + the walk reads go through
    // effectiveMacroRowLor — the guard is the same four compares (the accessor's
    // outputs), the walk values the same the raw reads returned.
    {
        int ML, MO, MR; LaneDir md;
        effectiveMacroRowLor(ML, MO, MR, md);
        if (ML != kPatternLengthCap || MO != 0 || MR != 0 || md != LaneDir::Forward) {
            int mL = ML;
            if (mL < 1) mL = 1;
            if (kRangeBaseReadsFullPhrase && maskMacroKind_ == MASK_DYNAMIC) mL = kMaskRing;   // the macro row's abs1: the full phrase
            // (CA5) the ONE phase-holder law — was the Macro row's inline copy.
            macroFramePhase_ = PositionResolver::PhaseHolder::advance(macroFrameKey_, macroFramePhase_, walkKeyOf(md, mL), t0Now, transportMotion, walkPeriod(md, mL));
        }
    }
    // ── the voice frames + their lane phases (the RAW effective-clock deltas) ──
    // (F1) slot 0's composed delta is captured for the MONO lane loop below, whose driver
    // IS slot 0's row — so a reversed Follow Macro row reaches the mono lanes too, instead
    // of the poly lanes composing and the mono ones staying forward.
    int64_t kMono = (int64_t)transportMotion;
    for (int v = 0; v < kVoiceSlots; ++v) {
        // THE EFFECTIVE-CLOCK DELTA: the transport motion + this voice's offset diff.
        // The fold accumulates advanceOffset_ BEFORE the transport call, so the diff
        // here is exactly (d_v − dMain) and k_v = d_v — the voice's OWN decision. A
        // hand-seeded or activation-zeroed offset jumps the diff — the same jump the
        // old f(t + offset) read saw. [0] ≡ 0 ALWAYS: k_0 = the transport motion.
        int64_t kV = (int64_t)transportMotion + (advanceOffset_[v] - advOffSeen_[v]);
        // (F1, Rodney 2026-12-18: "it should multiply with voice and transport") A FOLLOW
        // row's direction composes into its lanes HERE. The lane phases below advance by kV,
        // so handing a reversed Follow row a reversed delta makes its lanes free-run the other
        // way without any re-seat — the lanes keep their own congruence (the 2026-11-21
        // polymeter ruling) and their own direction is still applied on top through
        // walkKeyOf, which is what multiplies the tiers: Forward lane under a Reverse parent
        // descends, Reverse lane under a Reverse parent ascends. Forward parents are
        // untouched, so every mapped row and every forward Follow row keeps its exact clock.
        if (voiceLorIdentity(v)) {
            int Lk_, Ok_, Rk_; LaneDir fdK;
            effectiveVoiceLor(v, Lk_, Ok_, Rk_, fdK);
            if (fdK != LaneDir::Forward) {
                // (2026-12-24) The row's EFFECTIVE length, not cachedLength. Identical today,
                // because resolveCycle hands a Follow row the transport's L — but Rodney's
                // intent is that Follow is the VOICE range with no resync ("follow was supposed
                // to be voice, same as cycle but no resync"), and as-built Follow sits in the
                // global-range cell instead. Reading the effective length is correct under both
                // definitions, so correcting Follow's range will not need this touched again.
                const int  lenK = std::max(1, Lk_);
                const int64_t tA = transportTick_ + advanceOffset_[v];
                const int64_t dw = wrapMod(walkFold(fdK, tA, lenK), lenK)
                                 - wrapMod(walkFold(fdK, tA - kV, lenK), lenK);
                // A lap wrap reads as ±(lenK-1); normalise to one step the walk's own way.
                // PingPong repeats its end cell, so dw == 0 at a turn is real and the lanes
                // dwell with the parent for that tick.
                kV = (dw > 1 || dw < -1) ? (dw > 0 ? -1 : +1) : dw;
            }
        }
        if (v == 0) kMono = kV;
        advOffSeen_[v] = advanceOffset_[v];
        const int64_t t0EffNow = t0Now + advanceOffset_[v];   // this voice's raw walk coordinate
        // (C1) THE VOICE-FRAME LATCH EDGE for this voice's lane rows — the LANDED
        // entry (the phase THIS call's frame advance lands on), checked BEFORE the
        // lane advances consume the row: a MAPPED row at its holder entry; an
        // IDENTITY row rides the global phrase edge (its pass-through cycle IS the
        // phrase). Refreshing here means the lane advances below re-bound at the
        // edge step itself — the re-anchor law fires with the key change, no
        // transition step. (C1b Stage A) the per-lane commit gate lives inside the
        // refresh (each lane's axis); the unlock flush reaches every voice
        // regardless of its frame edge.
        // (REMAINING BUGS 6 + CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC) THE LIVE
        // ROTATION ANCHOR: the edge is the frame's re-entry at the global's first
        // step, evaluated LIVE each step against the CURRENT global length (see
        // voiceFrameEdgeLive_). BUG 6 made it the LANDED phase (the wrap step,
        // not the departure); this re-bases it on the phrase coordinate the cycle
        // READ folds, so the commit lands where the read wraps and STAYS there
        // through any global change: identical to the landed-phase test whenever
        // the global length is a multiple of the walk period (the standard rigs),
        // re-anchoring at every live phrasePos==0 under a shorter or non-dividing
        // global — a dip leaves no residue.
        // (THREE-WAY 2026-11-29d) this was a THIRD, INLINE copy of the identity test, written
        // out in VALUES (eL == cap && eO == 0 && eR == 0 && Forward) instead of calling
        // voiceLorIdentity. It agreed with the other two only while identity WAS those values.
        // Once identity became the Follow MODE it stopped agreeing: a Follow row authored at
        // anything other than cap/0/0 read as a "mapped row" here and advanced its frame phase,
        // though it is a pass-through with no frame. That is what moved
        // test_global_dip_differential's lane-CV commit timing when the Follow window was
        // resolved to the transport's (eL became 16, so the cap compare failed) - the test was
        // right and the duplicate was the bug. ONE definition now.
        const bool vIdentityRow = voiceLorIdentity(v);
        const bool vLaneEdgeC1b = voiceFrameEdgeLive_(v);
        // (REMAINING BUGS 5) the TRUE frame edge is the lane sticky's reconnect
        // point — clear it on the same pass the commit runs, so the held-off pend
        // lands exactly here. The unlock flush alone does NOT clear it (and the
        // defaulted-args release-path call must not either — that is the bug).
        if (vLaneEdgeC1b) clearLorCvStickyLaneFor_(v);
        if (vLaneEdgeC1b || lorUnlockNowC1b)
            refreshLaneLatchesForVoice(v, vLaneEdgeC1b, lorUnlockNowC1b);
        if (!vIdentityRow) {
            // Mapped row: the frame phase advances by the RAW delta too (its congruence
            // is the raw effective clock's), and the mapped frame's read path derives
            // from it under the pass-through window (in deriveHolders). The row is
            // RE-READ here: the commit above may have just changed it (the CV).
            int L, O, R; LaneDir vd;
            effectiveVoiceLor(v, L, O, R, vd);
            if (L < 1) L = 1;
            if (voiceFrameReadsFullPhrase(v)) L = std::max(1, cachedLength);   // (DESYNC abs1) the FULL PHRASE = the current global phrase
            // (CA5) the ONE phase-holder law — was the voice frame's inline copy.
            voiceFramePhase_[v] = PositionResolver::PhaseHolder::advance(frameKey_[v], voiceFramePhase_[v], walkKeyOf(vd, L), t0EffNow, kV, walkPeriod(vd, L));
        }
        for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
            // (C0 FAMILY 2) the per-voice lane advance reads the poly chokepoint —
            // the same len/dir polyStrandLenOf/laneDirV_ returned.
            int lv, lov, rv; LaneDir dv;
            effectiveLaneLor(VoiceResolver::slot(v + 1), strandLaneId(s), lv, lov, rv, dv);
            const int vlen = std::max(1, lv);
            // (CA5) the ONE phase-holder law — was the per-voice lane's inline copy.
            lanePhaseV_[v][s] = PositionResolver::PhaseHolder::advance(laneKeyV_[v][s], lanePhaseV_[v][s], walkKeyOf(dv, vlen), t0EffNow, kV, walkPeriod(dv, vlen));
        }
    }
    // ── the MONO lane phases (V1's frame is their driver; k_0 = the transport motion:
    //     the offsets never move on slot 0 — the mono slot IS the transport) ──
    for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
        // (C0 FAMILY 2) the mono lane advance reads the mono chokepoint.
        int lm, lom, rm; LaneDir dm;
        effectiveMonoLaneLor(s, lm, lom, rm, dm);
        const int len = std::max(1, lm);
        // (CA5) the ONE phase-holder law — was the mono lane's inline copy.
        lanePhase_[s] = PositionResolver::PhaseHolder::advance(laneKey_[s], lanePhase_[s], walkKeyOf(dm, len), t0Now, kMono, walkPeriod(dm, len));
    }
    // ── derive every read cache from the (new) holders ──
    deriveHolders(signMotion, voiceMotion);
}

// (CC_FIX_MACRO_LANE_SEED Part 1) THE ONE SEED LAW — see the hpp declaration. The
// three lane loops' len + t0, computed once here: the lane's OWN length + raw
// congruence (the pass-through arm) and the driver ROW's frame value (the mapped
// arm), with the driver's identity test and advance offset per window.
SequencerEngine::LaneSeed SequencerEngine::laneSeed(LaneWin win, int l, int v, bool passG,
                                                    int wG, int offG, int lenG,
                                                    const int* frameT0, int64_t macroFrameT0) const {
    LaneSeed s;
    int64_t phase;       // the lane's own raw t0 congruence (the pass-through arm's seed)
    int64_t frameValue;  // the driver ROW's frame value (the mapped arm's seed)
    bool    identity;    // the driver row's identity test (pass-through vs mapped)
    int64_t advOff;      // the driver's advance offset into the global walk
    LaneDir dir;         // this lane's walk direction — the bounded arm's MODULUS depends on it
    // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the LaneWin::Macro arm is GONE with the
    // holder — the display view (macroLaneDisplay) carries the same law derived.
    if (win == LaneWin::Mono) {
        // (C0 FAMILY 2) the mono strand length reads through the mono lane chokepoint.
        int lm, lom, rm; LaneDir dm;
        effectiveMonoLaneLor(l, lm, lom, rm, dm);
        s.len      = std::max(1, lm);   // the mono strand length (the mono tick)
        dir        = dm;
        phase      = (int64_t)lanePhase_[l];
        frameValue = (int64_t)frameT0[0];
        identity   = voiceLorIdentity(0);
        advOff     = advanceOffset_[0];
    } else {
        // (C0 FAMILY 2) the per-voice strand length reads through the poly lane
        // chokepoint (polyStrandLenOf itself routes through the same accessor).
        int lv, lov, rv; LaneDir dv;
        effectiveLaneLor(VoiceResolver::slot(v + 1), strandLaneId(l), lv, lov, rv, dv);
        s.len      = std::max(1, lv);   // THIS voice's LOR length
        dir        = dv;
        phase      = (int64_t)lanePhaseV_[v][l];
        frameValue = (int64_t)frameT0[v];
        identity   = voiceLorIdentity(v);
        advOff     = advanceOffset_[v];
    }
    // THE LAW (East's, verbatim — one expression for all three windows): an IDENTITY
    // driver row passes through — the lane's raw congruence under the pass-through
    // global, the bounded GLOBAL window walk (+ the driver's advance offset) under a
    // mapped global; a MAPPED driver row hangs the lane off the row's frame VALUE,
    // so the lane folds over its OWN window, hung under its driver's walk. Macro's
    // non-pass arm was the raw global walk (wG+offG) with no branch at all — the
    // located bug (the lane folding over the global pattern); it now takes the same
    // branch East's lanes always had (the macro frame value, advOff ≡ 0).
    // RULED 2026-11-21 (Rodney): a lane at its DEFAULT (length >= the global length, rotation 0) IS the
    // global window — it walks the bounded global walk (so an untouched lane plays exactly the G cells).
    // A lane SHORTER than the global window is a polymeter and FREE-RUNS (t mod L): folding it by the
    // bounded walk restarted it at every global edge. Under passG (16/0, 32/0) both arms coincide.
    // THE BOUND IS THE WALK'S PERIOD, NOT THE LENGTH (fixed 2026-12-15, Rodney in Rack:
    // "pendulum/pingpong only work if the probability lane length is less than the voice lane
    // length"). Bounding the coordinate by lenG is only safe for a walk that is PERIODIC IN ITS
    // LENGTH, which Forward and Reverse are (walkPeriod == L) and the bouncing directions are
    // not: Pendulum is 2*(L-1) and PingPong is 2*L. Wrapped into [0, lenG) a bounce can never
    // traverse its own period, so it degenerated to PURE FORWARD -- the direction setting did
    // nothing at all on a lane at or past the global length, which is why only short lanes
    // bounced. walkPeriod(dir, lenG) still walks the GLOBAL window, exactly as the 2026-11-21
    // ruling above requires; it only gives the bounce room to come back. For Forward and Reverse
    // the two bounds are congruent and the sequences are bit-identical, which
    // test_lane_seed_walk_period pins at L = 4, 7, 16 and 32 so this cannot touch them.
    //
    // `dir` was being fetched by both arms above and thrown away -- the missing term was always
    // in scope.
    s.t0 = identity
        ? ((passG || s.len < lenG)
               ? phase
               : (int64_t)(wrapMod((int64_t)wG + advOff, boundedWalkModulus(dir, lenG)) + offG))
        : frameValue;
    return s;
}

// THE FRAME READ CELL — the ONE law for the strip playhead cell (voiceRead_ /
// macroFrameRead_): the frame VALUE folded into the window, read = frameValue + O.
// It derives from the SAME frame value the lanes seed off (frameT0 / macroFrameT0 =
// wnow), so the strip read can NEVER drift from the lanes again. The global offset
// is NOT added here: a windowed voice's rotation is window-relative — it lands on
// O + R%L at global step 1 for ANY offset (Rodney, Rack). offG rides the GLOBAL /
// identity-follower read, and for abs1 it is already inside wnow (the phrase walk).
// (CC_FIX_VOICE_FRAME_READ_OFFSET — this retires the "read = wnow + offG + O"
// second representation that the OPEN in CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION
// speculatively routed into the CYCLE read; abs1 already used wnow + O.)
static inline int frameReadCell(int64_t frameValue, int windowOffset, int ring) {
    return (int)((frameValue + (int64_t)windowOffset) & (int64_t)(ring - 1));   // ring is a power of two
}

// THE DERIVATION PASS: all read caches from the CURRENT holders, no phase advance.
// THE REPRESENTATIVE LAW: under the PASS-THROUGH window (16/0) the walks read the raw
// clock congruences (the phases — the only carrier of the raw congruence mod a length
// that need not divide 16); under a MAPPED window every driver coordinate is the
// bounded window walk (exact — the phase clock + the offsets), so the walks read those and
// the warm phases wait for a pass-through round-trip. Either representative yields the
// exact values the old f(counter) recompute produced at the same instants.
void SequencerEngine::deriveHolders(int signMotion, const int8_t* voiceMotion) {
    // (C1) THE LATCH EDGES, re-checked per derive (covers the anchor-only and the
    // offsets-only refresh flows): the global phrase edge for the voice family
    // (idempotent — the advance head already sampled it this step), and the
    // VOICE-FRAME edge per voice for the lane latches — a MAPPED row's holder
    // phase AT its entry; an IDENTITY row's pass-through cycle IS the global
    // phrase, so its lanes latch with the phrase edge. The refinement's negative
    // holds: a mapped voice's lanes do NOT latch at the phrase edge unless its
    // own frame is at its entry.
    const bool atPhraseEdgeC1 = pos_.atPhraseEdge();
    // (C1b Stage A) idempotent re-check under the same gate — the unlock edge was
    // already consumed at the advance head this step event, so no flush here.
    if (atPhraseEdgeC1 && lorLive_(false)) refreshVoiceLorLatches();
    // (CC_FIX_GLOBAL_BELOW_VOICE_PHASE_DESYNC) the lane-edge re-check — the SAME
    // LIVE rotation anchor the head tested (voiceFrameEdgeLive_: a pure function
    // of the transport's phrase position + the voice's offset, so the head and
    // the derive agree within an event with NO snapshot — the BUG-2 pre-advance
    // snapshot is RETIRED with this; a latched phase reference is exactly what a
    // live global change would strand). Idempotent within the event: the pend is
    // unchanged between the two fires, so the re-check lands the same commit.
    // The anchor-only / offsets-only flows (no advance this event) test the same
    // live truth — the re-check's original purpose.
    for (int v = 0; v < kVoiceSlots; ++v) {
        if (voiceFrameEdgeLive_(v)) {
            clearLorCvStickyLaneFor_(v);   // (REMAINING BUGS 5) the edge is the sticky's reconnect point — the same pass as the commit
            refreshLaneLatchesForVoice(v, true, false);
        }
    }
    const int  lenG = std::max(1, cachedLength);
    const int  offG = cachedOffset;
    // (Rodney's correction) the default-pattern pass-through is the POLYMETER LAW —
    // NOT the identity sentinel (the other 16). + the cap arm (CC_PROMPT_16_TRIAGE
    // bucket 1): the full-ring window passes through too — REQUIRED at the cap
    // default, else the non-divisive lanes would FOLD over the 32 instead of
    // free-running (the representative twin of driverTickAt's law).
    const bool passG = (lenG == 16 && offG == 0)
                    || (lenG == kPatternLengthCap && offG == 0);
    const int  wG = pos_.phaseClock(transportTick_);   // (SLICE 5) the retired globalWalk_ — the closed form, a resolver view
    // ── the MACRO frame (the MACRO ROW's walk — no voice map, it IS the frame; the
    //    container the Macro lanes + the Macro strip hang under). CC_FIX_MACRO_LANE_SEED
    //    Part 2: the row gains the identity/mapped branch its seed lacked — the MAPPED
    //    row's frame VALUE is the bounded walk under macroVoiceLor_ (the voice rows'
    //    twin, off the macroFramePhase_ congruence — macroFrameT0 below seeds every
    //    Macro lane through laneSeed), and the strip's read cell + sign hang off it;
    //    the IDENTITY row keeps the global-walk read, RING-folded (the %16 fold was
    //    bug 17's twin at this tier — the 16-era leftover that pulled the playhead out
    //    of bar 2; every ≤16 configuration is bit-identical either way) ──
    int64_t macroFrameT0 = 0;   // the row's frame VALUE (the Macro lanes' mapped seed)
    if (macroRowIdentity()) {
        macroFrameRead_ = (int)((((int64_t)wG + offG) % kMaskRing + kMaskRing) % kMaskRing);
        const int64_t gd = signMotion;   // the normalized global walk step (the wrap is a BEAT)
        if (gd > 0)      macroFrameSign_ = +1;
        else if (gd < 0) macroFrameSign_ = -1;   // 0 = held repeat: keep the previous cue
    } else {
        // (C0 FAMILY 1) the mapped arm reads the row through effectiveMacroRowLor —
        // the same L/O/R/dir the raw macroVoiceLor_/macroVoiceLorDir_ reads returned.
        int ML, MO, MR; LaneDir md;
        effectiveMacroRowLor(ML, MO, MR, md);
        int L = ML;
        const int O = MO;
        const int R = MR;
        if (L < 1) L = 1;
        // The base-mode split (the voice rows' law, one tier up): ABS1 walks the FULL
        // PHRASE (the ring) with rho = (R−O) over the globally-wrapped driver; CYCLE
        // walks the row's OWN L over the raw congruence (macroFramePhase_) with
        // rho = R (window-relative; clamped 0..L−1 at the authoring paths).
        const bool abs1Read = kRangeBaseReadsFullPhrase && (maskMacroKind_ == MASK_DYNAMIC);
        int64_t rho, ft0, frameBack;
        if (abs1Read) {
            L = kMaskRing;   // the FULL PHRASE = the ring
            rho = ((((int64_t)(R - O) % L) + L) % L);
            ft0 = passG ? (int64_t)macroFramePhase_ : (int64_t)(wG + offG);
            frameBack = passG ? (int64_t)signMotion
                : (int64_t)wG - (int64_t)wrapMod((int64_t)wG - signMotion, lenG);
        } else {
            // (SLICE 2 — the resolver's phrase coordinate, the macro row's twin — "East
            // and Macro share this path; one fix") ft0 = the TRANSPORT-SIGNED steps
            // since the phrase entry (+phrasePos forward, -phrasePos reverse; the
            // macro frame IS the transport, no advance offset): R anchors at the ENTRY
            // in whichever direction it is played (phrasePos == 0 — forward
            // startStep / reverse endStep), counting in the travel direction.
            // Forward it equals wG BIT-IDENTICALLY; reverse it replaces the drifting
            // wG with the traversal-tied coordinate — the reverse-rotation fix.
            const int64_t sPos = pos_.readCoord();   // (TRUE-RETRACE) entry-anchored
            rho       = (int64_t)R;                    // window-relative; clamped 0..L-1 at the authoring paths
            ft0       = sPos;                           // the transport-signed phrase coordinate (the resolver's)
            frameBack = sPos - (int64_t)wrapMod(sPos - signMotion, lenG);
        }
        const int64_t wnow = ((((walkFold(md, ft0 + 1, L) + rho) % L) + L) % L);
        // (CC_PROMPT_REVERSE_PROBLANE_ROTATION_EDGE, UPDATE 2) the same PHASE-COUPLING
        // ANCHOR as the voice rows' frameT0 below — the Macro row IS the Macro lanes'
        // voice row: the lanes (and macroLaneDisplay's derived view, which re-runs the
        // same walk law off macroFrameT0_) hang off wnow - walkEdge(md, L), so a lane's
        // rotation-hit phase tracks the row's DIRECTIONAL first step (the LEFT extreme
        // read forward / the RIGHT extreme read reverse — the UAS core, mirrored).
        // Forward byte-identical (edge 0); abs1 (MASK_DYNAMIC) keeps the raw value.
        // macroFrameRead_ (the strip read) stays wnow-based — untouched.
        // (ROTATION-ALIGNMENT EXPERIMENT 2026-11-29) the lanes hang off the voice's ROTATION,
        // not its entry EDGE. walkEdge is direction-dependent (0 forward, L-1 reverse), so the
        // lane's rotation-hit tracked a cell that MOVED with direction - the measured symptom
        // being the probability playheads sitting exactly one step behind the voice strip in
        // reverse (offset = R_lane forward, R_lane + 1 reverse). The rotation cell O+R is a
        // FIXED position, identical in both directions, so anchoring there is direction-
        // symmetric by construction and the playheads coincide either way. Forward is NOT
        // byte-identical any more (edge 0 vs rho), which is the point: rotation now means the
        // same thing in both directions. abs1 (MASK_DYNAMIC) keeps the raw value.
        // (ROTATION-SYNC, take 2 - 2026-11-29c) back to the PURE rotation law: wnow - rho,
        // no window term. The +O attempt (take 1) made the playheads coincide by DISPLACING
        // the lanes from their own rotation cells by O (Rodney's feel-test: "they offset from
        // their rotation by the transport offset"). Position-coincidence and rotation-sync are
        // incompatible while the lane's window stands still under a sliding voice window - so
        // the FRAMES move together instead: in Phrase mode the lanes' windows slide with the
        // transport too (laneFrameSlide(), composed in the effective lane LOR resolvers).
        // (2026-11-30) WRAP the rotation anchor into [0, L). wnow - rho goes NEGATIVE
        // whenever wnow < rho, which is the back half of every lap once R > 0, and a
        // negative seed folded by a lane's own length lands on the wrong cell: at L=8,
        // R=3, a len-7 lane read 0,1,2,3,4,4,5,6 instead of 0,1,2,3,4,5,6,0, because
        // -3 mod 7 == 4 repeats the 4. The anchor IS the walk phase, so it belongs in
        // [0, L) by definition. Caught by test_macro_lane_seed gate 5b, which reads the
        // derived display view; the holder path maintains its phase incrementally and
        // hid it.
        // (THE UAS ANCHOR RULING, Rodney 2026-12-17) the Macro twin of the per-voice anchor
        // below: the child's rotation aligns to the PARENT'S RANGE EDGE, and wnow is 0 there.
        // Both sites must carry the same law or the Macro strip drifts from the per-voice
        // lanes -- the twin drift this file has been bitten by before.
        const int64_t macroLaneAnchor = (int64_t)wnow;
        macroFrameT0    = macroLaneAnchor;   // every Macro lane's mapped seed (the laneSeed twin)
        macroFrameT0_   = macroLaneAnchor;   // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the display view's authority (macroLaneDisplay re-derives off this)
        macroFrameRead_ = frameReadCell(wnow, O, kMaskRing);   // ONE law: the frame value folded into the window (no offG — see frameReadCell)
        if (maskMacroKind_ == MASK_DYNAMIC && !maskWindowContains(MO, std::max(1, ML), pos_.playedColumn(), std::max(1, cachedLength)))
            macroFrameRead_ = frameReadCell(pos_.playedColumn(), 0, kMaskRing);   // range base: the global strip's playhead follows the global step outside the window (the voice rows' twin)
        // The mapped frame's sign: the walk's musical step, the wrap-is-a-beat law (the
        // voice rows' twin — the raw motion only when the walk jumped).
        const int64_t wprev  = ((((walkFold(md, wrapMod(ft0 - frameBack, walkPeriod(md, L)) + 1, L) + rho) % L) + L) % L);
        const int64_t dd     = wnow - wprev;
        const int64_t mdSign = (md == LaneDir::Reverse) ? -1 : +1;
        const int64_t dstep  = (dd > 1 || dd < -1) ? (int64_t)signMotion * mdSign : dd;
        if (dstep > 0)      macroFrameSign_ = +1;
        else if (dstep < 0) macroFrameSign_ = -1;   // 0 = held repeat: keep the previous cue
    }
    // ── the per-voice frames + the sign shifts their lanes read ──
    // (PART A, CC_PROMPT_MACRO_RESOLVER_AND_IDENTITY — bugs 19-21's mandate) the
    // loop goes through VoiceResolver: the VOICE NUMBER is the iteration domain
    // (kMonoVoice..kLastVoice), the storage slot is MINTED via voiceSlot(vn),
    // and the liveness is the resolver's isMono/isPoly — no raw v==0, no literal
    // slot 0 (a mono-specific value comes from the resolver, never a literal).
    // BEHAVIOUR-IDENTICAL: the body already resolved every live slot through
    // effectiveVoiceLor/voiceLorIdentity (the EFFECTIVE row), so all followers
    // share the Macro window (test_macro_shared_state gates 1-3 pin it — they
    // PASS on the pre-refactor branch); this is the mandated hygiene so the
    // loop can never diverge from the one addressing convention.
    int frameStep[kVoiceSlots] = {};   // the frame's NORMALIZED musical step (the lane-sign shift)
    LaneDir frameDir[kVoiceSlots];     // (GAP 2) the driver row's direction — goes in the lane's COORDINATE
    int     frameLen[kVoiceSlots];     // (GAP 2) the driver row's window length, to count steps since its anchor
    for (int i = 0; i < kVoiceSlots; ++i) { frameDir[i] = LaneDir::Forward; frameLen[i] = 1; }
    int frameT0[kVoiceSlots]   = {};   // the frame's t0 representative for the lane derives
    for (int vn = dotModular::VoiceResolver::kMonoVoice; vn <= dotModular::VoiceResolver::kLastVoice; ++vn) {
        const int v = dotModular::VoiceResolver::voiceSlot(vn);   // the storage slot (V1→0 … V16→15)
        const int motionV = voiceMotion ? (int)voiceMotion[v] : signMotion;
        const int wGv = wrapMod((int64_t)wG + advanceOffset_[v], lenG);
        const bool live = dotModular::VoiceResolver::isMono(vn)
                       || (dotModular::VoiceResolver::isPoly(vn) && v <= numPolyVoices);
        const int64_t tNowV = passG ? (int64_t)(wGv + 1) : (int64_t)(wGv + offG + 1);
        if (!live) { voiceDriver_[v] = tNowV; voiceRead_[v] = 0; continue; }
        if (voiceLorIdentity(v)) {
            voiceDriver_[v] = tNowV;
            // (bug 17, LOR_EDITING_BUG_LIST) the RING fold — was % 16 (the 16-era
            // leftover): an identity voice's read cell FOLDED to bar 1, so with the
            // global window placed in bar 2 the strip's playhead left the window.
            // The ring fold keeps the read where the walk put it; for every ≤16
            // configuration the value is < 16 either way (bit-identical, goldens).
            // (F1, 2026-12-18) A FOLLOW ROW HONOURS ITS DIRECTION. This line used to be the
            // whole story and never read the row's LaneDir, so Reverse, Pendulum and PingPong
            // were all silently pure forward — Rodney: "So far I never saw ping pong or
            // pendulum working for voice lane." Follow is resync ∞ (UAS V3 §2) and its own
            // L/O/R are inert, so there is no rotation and no window of its own: the walk runs
            // over THE TRANSPORT'S window, and because nothing re-anchors a Follow row a
            // BOUNCE SPANS THE WINDOW BOUNDARY rather than being truncated at it (that
            // truncation is the separate Phrase defect the resync multiple addresses). The
            // walk therefore needs an UNWRAPPED tick: wGv is folded to lenG and would reset a
            // pendulum every window, collapsing it back to forward.
            //
            // FORWARD IS UNTOUCHED BY CONSTRUCTION — the original expression is kept verbatim
            // in its own arm rather than re-derived through walkFold, so no algebraic identity
            // has to hold for the path every other suite depends on.
            int Lf_, Of_, Rf_; LaneDir followDir;
            effectiveVoiceLor(v, Lf_, Of_, Rf_, followDir);
            const bool    followWalks = (followDir != LaneDir::Forward);
            int           cueSign     = 0;   // set only at a bounce turn; see below
            // (2026-12-24) The ROW'S EFFECTIVE length, not the transport's. Identical today,
            // since resolveCycle hands a Follow row the transport's L — but Rodney's intent is
            // that Follow is the VOICE range with no resync ("follow was supposed to be voice,
            // same as cycle but no resync"), and as-built Follow sits in the global-range cell.
            // Reading the effective length is right under both definitions.
            const int     lenF        = Lf_ > 0 ? Lf_ : lenG;
            const int64_t tAbsV       = transportTick_ + advanceOffset_[v];
            const int64_t wIdxV       = followWalks
                                      ? wrapMod(walkFold(followDir, tAbsV, lenF), lenF) : 0;
            const int64_t wPlacedV    = wIdxV + (passG ? 0 : (int64_t)offG);
            if (!followWalks) {
                voiceRead_[v] = (int)(((tNowV - 1) % kMaskRing + kMaskRing) % kMaskRing);
            } else {
                voiceRead_[v] = (int)wrapMod(wPlacedV, kMaskRing);
            }
            // The identity frame's sign: the walk's musical step with the wrap folded —
            // the driverTickBefore law on the bounded pair (the raw clock never jumps,
            // so pass-through reduces to motionV; the mapped window's jump normalizes).
            int64_t gd = motionV;
            if (!passG) {
                const int64_t tRawPrev = (int64_t)wrapMod((int64_t)wGv - motionV, lenG) + offG + 1;
                const int64_t dd = tNowV - tRawPrev;
                gd = (dd > 1 || dd < -1) ? (int64_t)motionV : dd;
            }
            if (followWalks) {
                // (F1, Rodney 2026-12-18: "it should multiply with voice and transport") The
                // frame's STEP is what laneRecomp advances the lanes by, so putting the WALK's
                // delta here is how a Follow row's direction composes into its lanes — the same
                // positional composition every other tier uses, with no direction-enum algebra
                // and no re-seat: the lanes keep free-running on their own congruence (the
                // 2026-11-21 polymeter ruling), they just free-run in the composed direction.
                const int64_t wPrevV = wrapMod(walkFold(followDir, tAbsV - motionV, lenF), lenF);
                const int64_t dw     = wIdxV - wPrevV;
                // A lap wrap reads as ±(lenG-1); normalise it to one step the walk's own way.
                // PingPong genuinely REPEATS its end cell, so dw == 0 at a turn is real and the
                // lanes dwell with the parent for that tick — the one judgement call here.
                gd = (dw > 1 || dw < -1) ? (dw > 0 ? -1 : +1) : dw;
                if (gd == 0) {
                    // (Rodney 2026-12-19) PINGPONG'S DOUBLE TAP: "one tap in first direction and
                    // another in next direction ... should just be seen as fwd then rev or rev
                    // then fwd. If fwd and rev are ok so must ping pong." The walk repeats its end
                    // cell, so the POSITION delta is 0 — but the second tap is the FIRST STEP of
                    // the new run, so the cue takes the new run's sign rather than the stale one
                    // left standing from the tick before (the sign assignment below has no else,
                    // so a hold used to keep its old value). VERIFIED: with netSteps reset at each
                    // turn and each run read with its own entry edge (0 forward, L-1 reverse), the
                    // net-steps law reproduces the pingpong read exactly — see
                    // test_netsteps_model T11.
                    const int64_t wNextV = wrapMod(walkFold(followDir, tAbsV + motionV, lenF), lenF);
                    const int64_t dn     = wNextV - wIdxV;
                    const int64_t dnNorm = (dn > 1 || dn < -1) ? (dn > 0 ? -1 : +1) : dn;
                    cueSign = (dnNorm > 0) ? +1 : (dnNorm < 0) ? -1 : 0;
                }
            }
            if (cueSign != 0) voiceSign_[v] = cueSign;   // the turn's NEW-run direction
            else if (gd > 0) voiceSign_[v] = +1;
            else if (gd < 0) voiceSign_[v] = -1;
            frameStep[v] = (int)gd;
            // (F1 NOTE) NOT touched. laneSeed gives an identity row's lanes `phase` — their own
            // free-running congruence (the 2026-11-21 polymeter ruling), so frameT0 is dead for
            // this arm and writing the walk here would be unverifiable. Whether a reversed Follow
            // row should reach its lanes at all is the open collision between that ruling and
            // §6B; see test_follow_voice_direction section 3.
            frameT0[v]   = passG ? lanePhaseV_[v][0] : (wGv + offG);   // per-strand below; this is the default
            continue;
        }
        int L, O, R; LaneDir vd;
        effectiveVoiceLor(v, L, O, R, vd);
        if (L < 1) L = 1;
        // CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION — the base-mode split. ABS1 keeps the
        // landed fold EXACTLY (the globally-wrapped driver representative + rho=(R-O),
        // the one mode that cycles the global length). CYCLE folds the voice's OWN L
        // over the RAW effective-clock congruence (voiceFramePhase_[v] — maintained by
        // the raw kV advance for every mapped row, seeded raw by voiceFrameTickAt), so
        // the period is exactly L and the GLOBAL WINDOW'S WRAP IS A NON-EVENT (Bug 1 —
        // the old bounded representative wGv+offG jumped at the global wrap, making the
        // period the global length); rho = R (Bug 2 — the window-relative phase at
        // global step 1, independent of O; R arrives 0..L-1 from the authoring clamp).
        // The READ cell is the frame value folded into the window (frameReadCell: wnow
        // + O, NO offG) — the OPEN above ("the global offset is placement") is RESOLVED:
        // Rack showed offG in the cycle read slid the rotation by the offset, so a
        // windowed voice's rotation is window-relative and the read derives from the
        // same frame value the lanes use (CC_FIX_VOICE_FRAME_READ_OFFSET).
        const bool abs1Read = voiceFrameReadsFullPhrase(v);
        int64_t rho, ft0, frameBack;
        if (abs1Read) {
            L = lenG;   // (DESYNC abs1) the FULL PHRASE = the current global phrase (was the 32-ring)
            rho = ((((int64_t)(R - O) % L) + L) % L);
            // The frame walk's t0 representative: the RAW effective-clock congruence under
            // the pass-through window (the frame phase), the bounded window walk under the
            // mapped window — the same value laneTickFor evaluated in the old recompute.
            ft0 = passG ? (int64_t)voiceFramePhase_[v] : (int64_t)(wGv + offG);
            // The RAW predecessor's walk value: the effective clock one motionV step back —
            // its t0 representative is (ft0 − frameBack), where frameBack is the true t0
            // gap (the raw clock: exactly motionV; the mapped window: the walk gap).
            frameBack = passG ? (int64_t)motionV
                : (int64_t)wGv - (int64_t)wrapMod((int64_t)wGv - motionV, lenG);
        } else {
            // (SLICE 2 — the resolver's phrase coordinate, CC_PROMPT_POSITION_RESOLVER_
            // SLICE2_DERIVE) CYCLE folds the voice's own L over the TRANSPORT-SIGNED
            // steps since the phrase entry: +phrasePos forward, -phrasePos reverse —
            // the travel-signed coordinate (the multiplicative composition's transport
            // factor: the row's walk moves WITH the transport, entering at R and
            // counting in the travel direction — forward enters at R and counts up,
            // reverse enters at R and counts down). The voice's offset folds mod lenG
            // exactly as the wGv shape did. Forward this equals wGv BIT-IDENTICALLY
            // (the slice-1 identity: phrasePos == globalWalk_ with no reverse history);
            // reverse it anchors at the ENTRY (phrasePos == 0, the first-played step —
            // stepIndex == endStep) instead of the drifting wGv — the reverse-rotation
            // fix (test_reverse_rotation_anchor). frameBack stays the true gap in the
            // phrase coordinate (the wrap jumps lenG — a BEAT).
            const int64_t sPosV = pos_.readCoord();   // (TRUE-RETRACE) entry-anchored; == the old dir-signed phrasePos unless the transport flipped mid-phrase
            const int64_t vCoord = wrapMod(sPosV + advanceOffset_[v], lenG);
            rho       = (int64_t)R;              // window-relative; clamped 0..L-1 at the authoring paths
            ft0       = vCoord;                  // the transport-signed phrase coordinate (the resolver's, + the voice's offset)
            frameBack = vCoord - (int64_t)wrapMod(vCoord - motionV, lenG);
        }
        const int64_t wnow = ((((walkFold(vd, ft0 + 1, L) + rho) % L) + L) % L);
        voiceDriver_[v] = wnow + 1;
        voiceRead_[v]   = frameReadCell(wnow, O, kMaskRing);   // ONE law: the frame value folded into the window (no offG — see frameReadCell)
        if (voiceBaseIsRange(v)) {
            // (CYCLE-CONSISTENT ABS1, Rodney 2026-11-21) the content above IS the cycle read.
            // The range base only MUTES (outputMaskPasses). OUTSIDE the window the voice is
            // silent and its playhead — the strip reads voiceReadPosition — follows the GLOBAL
            // step, so the lane sweeps 1..G under the global's and holds data only under its
            // own range. The membership test is the output gate's own (maskWindowContains on
            // the played column), so the read and the gate cannot disagree.
            int Lw, Ow, Rw; LaneDir dw;
            effectiveVoiceLor(v, Lw, Ow, Rw, dw);
            if (Lw < 1) Lw = 1;
            const int col = pos_.playedColumn();
            if (!maskWindowContains(Ow, Lw, col, std::max(1, cachedLength)))
                voiceRead_[v] = frameReadCell(col, 0, kMaskRing);
        }
        const int64_t wprev = ((((walkFold(vd, wrapMod(ft0 - frameBack, walkPeriod(vd, L)) + 1, L) + rho) % L) + L) % L);
        const int64_t dd    = voiceDriver_[v] - (wprev + 1);
        // A wrap (the voice's own window, or the global window beneath it) is a BEAT,
        // not a bounce: the musical predecessor is one step along the current motion.
        const int64_t vdSign  = (vd == LaneDir::Reverse) ? -1 : +1;
        const int64_t dstep   = (dd > 1 || dd < -1) ? (int64_t)motionV * vdSign : dd;
        if (dstep > 0)      voiceSign_[v] = +1;
        else if (dstep < 0) voiceSign_[v] = -1;
        frameStep[v] = (int)dstep;
        frameDir[v]  = vd;   // (GAP 2) the parent's travel — see laneCoord below
        frameLen[v]  = L;
        // (CC_PROMPT_REVERSE_PROBLANE_ROTATION_EDGE, UPDATE 2) THE PHASE-COUPLING
        // ANCHOR: the mapped row's lanes hang off the ENTRY-ANCHORED frame value —
        // wnow minus the direction-entry edge (walkEdge: 0 forward / L-1 reverse) —
        // so a lane's rotation-hit phase (its tick ≡ 0 mod its length: the drawn
        // playhead AND the probability read sit on the rotation cell O+R exactly
        // then) tracks the voice's DIRECTIONAL first step — the LEFT extreme read
        // (O) forward, the RIGHT extreme read (O+L-1) reverse: the UAS core,
        // mirrored. The pre-fix tie hung the lanes off wnow itself, whose read
        // image is the LEFT extreme in BOTH directions — the measured bug
        // (diag_problane_phase_coupling: reverse's rotation-hit sat on the voice's
        // LEFT-extreme steps for every R_v and lane R; the anchored candidate sat
        // on the RIGHT-extreme steps). Forward is byte-identical (edge 0); ABS1
        // keeps the raw frame value (its geometry is the full phrase — a separate
        // feel-test). frameT0 feeds ONLY the lane seeds (laneSeed's mapped arm):
        // the strip read (voiceRead_), the sign cues, the commit edge and
        // voiceFrameEdgeLive_ all read wnow/pos_, untouched.
        // (THE UAS ANCHOR RULING, Rodney 2026-12-17 — test_lane_anchor_range_edge)
        //   "prob lane playhead is at the start of its rotation step (end of step before)
        //    when voice lane playhead is at its edge ... voice lane playhead is at start of
        //    its rotation step when transport is at its edge"
        // The child's rotation aligns to the PARENT'S RANGE EDGE, with direction deciding
        // which side of the boundary is read. wnow is the voice's READ position (the walk
        // plus rho), so it is 0 exactly at the voice's range edge — hanging the lanes off
        // wnow IS that rule, and it is the whole of this change.
        //
        // GAP 2 IS NOT FIXED HERE. A reversed lane should enter the far side of its OWN
        // rotation boundary (its R-1, in its own length) - #537's boundary law carried down
        // to this tier. That is a term at the LANE tier, not this one: subtracting the
        // voice's entry edge in the VOICE's length was tried here and moved all 18 reverse
        // cases without landing any of them on the ruling. Forward is unaffected either way
        // (walkEdge is 0 forward), which is why this change is forward-only in effect.
        //
        // THIS REPLACES the rotation-alignment experiment, `wnow - rho`. That subtracted the
        // rotation back out, which anchored the lanes to the voice's LAP edge instead — so
        // the lane read identically at every voice rotation, and the voice's rotation did
        // not reach the lanes at all. It was adopted to work around an off-by-one seen in
        // voice reverse; #537 removed that off-by-one at its source (a reversed voice is now
        // the exact retrograde), so the reason for it no longer holds. Rodney, 2026-12-17:
        // "the reason we switched from edge to rotation alignment ... is now disproven."
        //
        // Consequence, intended: rotation COMPOSES down the tiers — the voice's rotation
        // moves the lane's anchor — the additive analogue of the multiplicative direction
        // composition ruled in DIRECTION_COMPOSITION_AUDIT.md §6B. Length and offset stay
        // per-tier. ABS1 keeps the raw frame value: its geometry is the full phrase.
        // Both entry terms are needed and they live at different tiers. walkEdge is the
        // VOICE's: under reverse the voice crosses its range-edge boundary into cell L, so
        // wnow is L-1 there, not 0 — subtracting it puts the anchor on the boundary in both
        // directions. The LANE's own entry (its R-1 in its own length) is the netRev shift
        // in laneRecomp below. Measured 2026-12-17: either term alone leaves reverse wrong;
        // together all 36 configurations match the ruling.
        frameT0[v]   = (int)(abs1Read ? wnow : wrapMod(wnow - walkEdge(vd, L), L));
    }
    // (GAP 2 — THE UAS ANCHOR RULING, Rodney 2026-12-17) THE LANE'S COORDINATE.
    //
    // A lane under a REVERSED driver was walking FORWARD over a coordinate that counted
    // DOWN — and frameT0 is a position wrapped into [0, L), so it ran 0, L-1, L-2, … and
    // jumped by L one step after the anchor. A lane whose length divides L steps over the
    // jump onto the same cell and nothing shows; at 3 or 5 under an 8 it lands wrong either
    // side of it, every lap. That was gap 2, and it is not an entry offset: it is the
    // coordinate, so no shift at the tick could fix it (two were tried and measured).
    //
    // The composition belongs in different places. The PARENT's direction goes in the
    // COORDINATE — negate it and the lane's own walk runs backward through the lap,
    // monotonically, with the only jump at the lap boundary where the re-anchor belongs
    // (the 3 3 2 truncation, which is the ruling). The LANE's own knob stays in `d`.
    // Together they give the multiplicative rule of §6B for free: parent Rev x lane Rev is
    // net forward because the two negations cancel, with nothing testing for it.
    //
    // The -(k+1) rather than -k is the boundary law: a row travelling backward enters the
    // FAR side of its rotation boundary. A Reverse-KNOB lane already gets that from
    // walkFold (walkFold(Rev,1,len) == -1 == R-1); this gives it to a lane reversed by its
    // PARENT, which is the half #537 never reached. Checked over all four monotone
    // combinations and over Pendulum and PingPong, which are evaluated at the negated
    // coordinate rather than special-cased.
    auto laneCoord = [&](int v, int64_t t0) -> int64_t {
        if (voiceLorIdentity(v) || frameDir[v] != LaneDir::Reverse) return t0;   // pass-through, or forward driver
        const int Lp = frameLen[v] > 0 ? frameLen[v] : 1;
        const int64_t k = wrapMod(-t0, Lp);     // steps since the driver's range-edge anchor
        return -(k + 1);
    };
    // ── the lane walks (the positions every reader consumes + the UI sign cues) ──
    // (GAP 2 — THE UAS ANCHOR RULING, Rodney 2026-12-17) netRev is the lane's NET travel:
    // its own knob composed with its driver row's, the multiplicative rule ruled in
    // DIRECTION_COMPOSITION_AUDIT.md §6B. The boundary law (#537) says a row travelling
    // backward enters the FAR side of its rotation boundary — its R-1, in its OWN length —
    // so a net-reverse lane's whole walk shifts one cell back. Forward is untouched
    // (shift 0), which is why gap 1 and gap 2 are separable and were measured separately.
    // Without this the lane sat on its R at the voice's LEFT extreme in BOTH directions,
    // which test_problane_phase_coupling's header calls "the bug" for the reverse half.
    auto laneRecomp = [&](LaneDir d, int len, int64_t t0rep, int motionNorm, int& tickOut, int& signOut) {
        const int P = walkPeriod(d, len);
        // The position: the walk formula AT the driver's t0 representative, wrapped by
        // the lane's OWN length (the old recomp's local wrap; pendulum/pingpong are
        // already in [0, L−1]).
        const int64_t cur = walkFold(d, t0rep + 1, len);
        tickOut = (int)(((cur % len) + len) % len);
        // The sign: the walk value one NORMALIZED musical step back (the raw formula
        // values — the difference is congruence-shift-invariant, so this is the old
        // f(tN) − f(tP) exactly). delta 0 = the endpoint repeat: keep the previous sign.
        const int64_t prv = walkFold(d, (int64_t)wrapMod(t0rep - motionNorm, P) + 1, len);
        const int64_t delta = cur - prv;
        if (delta > 0)      signOut = +1;
        else if (delta < 0) signOut = -1;
    };
    // (CC_FIX_MACRO_LANE_SEED Part 1) the three loops seed through THE ONE SEED LAW
    // (laneSeed — the single place the window→seed map lives; the identity/mapped
    // branch inside, identical for all three). East's two loops are BIT-IDENTICAL to
    // the inline law they computed before (the same expressions); Macro's loop gains
    // the branch it lacked (the mapped arm was the raw global walk wG+offG — the lane
    // folding over the global pattern, the doc's located cause).
    for (int l = 0; l < dotModular::NUM_STRANDS; ++l) {
        // The MONO lanes hang under V1's frame (LaneWin::Mono: strandLen + lanePhase_,
        // the row's identity/mapped branch inside the helper).
        // (C0 FAMILY 2) the walk directions ride the lane chokepoints too — the same
        // laneDir_/laneDirV_ values the raw reads returned.
        const LaneSeed mono = laneSeed(LaneWin::Mono, l, 0, passG, wG, offG, lenG, frameT0, macroFrameT0);
        int lm, lom, rm; LaneDir dm;
        effectiveMonoLaneLor(l, lm, lom, rm, dm);
        laneRecomp(dm, mono.len, laneCoord(0, mono.t0), frameStep[0], laneTick_[l], laneSign_[l]);
        for (int v = 1; v <= numPolyVoices; ++v) {
            const LaneSeed vs = laneSeed(LaneWin::Poly, l, v, passG, wG, offG, lenG, frameT0, macroFrameT0);
            int lv, lov, rv; LaneDir dv;
            effectiveLaneLor(VoiceResolver::slot(v + 1), strandLaneId(l), lv, lov, rv, dv);
            laneRecomp(dv, vs.len, laneCoord(v, vs.t0), frameStep[v], laneTickV_[v][l], laneSignV_[v][l]);
        }
    }
    // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the Macro lanes' derive loop is GONE with
    // the holder — the display view (macroLaneDisplay) re-derives the walk on demand
    // from the frame value cached below. No audio reader ever consumed the ticks.
}

// (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) THE DERIVED VIEW — the Macro strip's lane
// playhead + direction cue, replacing the deleted display-only holder. Option (a)
// (confirmed): the POSITION is the macro tier's own frame authority; the walk law is
// laneSeed's Macro arm + laneRecomp verbatim, computed on demand; the LEN/DIR come
// from the lane's FULL latched LOR on the per-voice path (effectiveLaneLor — what the
// audio walks; all macro-following voices share the authored base, so the
// lowest-indexed follower is the LOR representative; fallback V2, whose store the
// managers author regardless of delegation).
void SequencerEngine::macroLaneDisplay(int lane, int& tick, int& sign) const {
    tick = 0; sign = 1;
    if (lane < 0 || lane >= dotModular::NUM_STRANDS) return;
    // The derive-head globals, verbatim (the same derivations deriveHolders runs).
    const int64_t effTick1based = pos_.phaseClock(transportTick_) + 1;
    const int  lenG = std::max(1, cachedLength);
    const int  offG = cachedOffset;
    const bool passG = (lenG == 16 && offG == 0)
                    || (lenG == kPatternLengthCap && offG == 0);
    const int  wG = pos_.phaseClock(transportTick_);
    // The FULL lane LOR from the per-voice path: the lowest macro-following voice
    // (the row delegation), falling back to V2 — the ONE representative
    // (macroLaneRepVoice), shared with the lane-RANGE display reads.
    const int rep = macroLaneRepVoice();
    int lv, lov, rv; LaneDir dv;
    effectiveLaneLor(dotModular::VoiceResolver::slot(rep + 1), strandLaneId(lane), lv, lov, rv, dv);
    const int len = std::max(1, lv);
    // The seed, derived on demand (the holder arrays were ≡ these values): the raw
    // transport congruence under the walk's period; the identity row passes through
    // (the pass-through global law), the mapped row hangs off the frame authority.
    // The raw congruence is the MAINTAINED lane phase (G-independent). effTick1based is the
    // global-WRAPPED clock, so deriving the phase from it restarted the lane at every global edge.
    const int64_t phase = (passG || len >= lenG)
        ? wrapMod(effTick1based - 1, walkPeriod(dv, len))
        : (int64_t)lanePhaseV_[rep][lane];
    const int64_t t0 = macroRowIdentity()
        ? ((passG || len < lenG) ? phase
                         // Same bound the engine walks (#534 fixed laneSeed and left this
                         // twin behind, so the engine bounced on a long lane and the drawn
                         // cell did not). walkPeriod, not lenG: pendulum is 2*(L-1).
                         : (int64_t)(wrapMod((int64_t)wG, boundedWalkModulus(dv, lenG)) + offG))   // RULED 2026-11-21: short lane free-runs
        : macroFrameT0_;
    // The walk law, inlined (laneRecomp is deriveHolders-local; the same expressions):
    // the position = the walk formula at the driver's t0 representative, wrapped by
    // the lane's OWN length; the sign = the walk's SLOPE one phase cell back (the
    // derive's law with the normalized motion = 1 — congruence-shift-invariant, the
    // old f(tN) − f(tP) exactly). The stateless difference from the retired holder:
    // at a bounce-hold step the holder KEPT its previous sign; the view points the
    // direction actually being travelled (the slope at the phase cell).
    const int P = walkPeriod(dv, len);
    const int64_t cur = walkFold(dv, t0 + 1, len);
    tick = (int)(((cur % len) + len) % len);
    const int64_t prv = walkFold(dv, (int64_t)wrapMod(t0 - 1, P) + 1, len);
    const int64_t delta = cur - prv;
    if (delta > 0)      sign = +1;
    else if (delta < 0) sign = -1;
}

void SequencerEngine::recomputeLaneTicks(const int8_t* voiceMotion) {
    // THE OFFSETS-ONLY REFRESH: the clock held (transportMotion 0) but diverged voices
    // moved — the holders tick by the per-voice offset diffs alone, then everything
    // re-derives. The sign cues read lastPlayDir (the edge's motion direction), exactly
    // what the old recompute passed as dirMotion after external events.
    tickHolders(0, lastPlayDir, voiceMotion);
}

// PHASE TIER Stage 1 — THE PHASE-STEP RULE (one rule, both sites).
// The phase addresses the pattern by its MUSICAL CYCLE position: the unwrapped absStep
// (pulsePos/p16 — grows across span wraps) is reduced mod the ACTIVE length, then seated
// in the window at startStep. This is the generalisation of the spec's hardcoded
// `phaseStep = absStep % 16` (on the old 16-ring, ring == length == cycle and all three
// reductions coincided; on the 32-ring they are three different numbers and the cycle
// reduction is the one that closes the loop with the transport walk, which cycles the
// window). Consequences, both pinned in test_phase_tier:
//   - at the default window (16 / offset 0) this == absStep % 16 EXACTLY — bar-1
//     landings bit-identical, and the drift check stays consistent with the walk
//     advance in every bar (no per-sample re-snap);
//   - at 32 the cycle runs 0..31 — the full-span sweep covers all 32 steps, period 32;
//   - a bar-2+ jump lands on the MUSICAL step (cycle k -> window cell k) instead of
//     parking at startStep — the pre-Stage-1 behaviour here was a steps-32 regression:
//     the kMaskRing flip left snapToPhaseStep reducing mod 32, so a bar-2 landing fell
//     outside a 16-window, the walk parked it at startStep, and the drift check (still
//     mod 16) disagreed with the parked step every sample — an endless per-sample
//     re-snap strobe. The cycle rule repairs it.
// startStep + cycle is always in-window by construction (the window IS
// [startStep, startStep+length) ring-wrapped); the caller's window walk below stays as
// defence-in-depth and never fires.
int SequencerEngine::phaseStepFor(long absStep) const {
    const int len = cachedLength > 0 ? cachedLength : 1;
    int cycle = (int)(((absStep % len) + len) % len);      // the musical cycle position
    return (startStep + cycle) & (kMaskRing - 1);          // seated in the window (ring is a power of two)
}

void SequencerEngine::snapToPhaseStep(long pulsePos, int pps) {
    // Snap the transport (stepIndex + the holder congruences) to the phase-derived
    // pulse position, then re-derive the lane caches from the anchor. Used after a Mode
    // E phase jump to eliminate the rounding drift from jumpSteps: the replay
    // advances by the ROUNDED step count, but the actual phase position is at
    // pulsePos/pps (which may be fractional). Without this snap, each sweep of the
    // phase knob lands on a different step.
    // CC_PROMPT_PPQN_48: the divider is PULSES_PER_STEP (6, fixed) — the STEP-indexed
    // division at any PPQN (at 24 the old p16, bit-identical).
    long absStep = pulsePos / pps;               // absolute step (unwrapped, 0-based; grows across span wraps)
    // PHASE TIER Stage 1: the landing step resolves through THE PHASE-STEP RULE (above)
    // — the musical cycle position seated in the window. Was absStep % kMaskRing + the
    // window walk (which parked any out-of-window landing at startStep — the bar-2
    // strobe regression the cycle rule repairs).
    int phaseStep = phaseStepFor(absStep);
    // THE ANCHOR: the phase-derived tick is 1-based (the old counter was; the walks'
    // t0 = tick − 1). The per-voice offsets ride THROUGH the snap (the anchor seeds each
    // voice's phase at tick + offset — the divergence persists, exactly as f(t+offset) did).
    anchorTransport((int64_t)absStep + 1);
    // (SLICE 4) the landing computes into a LOCAL: the window defence below never
    // fires (phaseStepFor is in-window by construction) but must test the LANDING,
    // not a stale stepIndex — and no site writes stepIndex from anything but
    // pos_.playedColumn() anymore. pos_ snaps to the post-defence column; stepIndex
    // derives from the resolver after the snap (same value — pos_ was just snapped).
    int snapCol = phaseStep;
    // Apply window checking (match advancePlayhead's behavior) — defence-in-depth;
    // phaseStepFor is in-window by construction, so this never fires.
    if (!isStepInWindow(snapCol)) {
        snapCol = startStep;
        for (int s = 0; s < kMaskRing && !isStepInWindow(snapCol); ++s)
            snapCol = (snapCol + 1) & (kMaskRing - 1);
    }
    // (SLICE 2b — the PHASE inputs, CC_PROMPT_POSITION_RESOLVER_SLICE2B_PHASE) pos_
    // stays the ONE authority in every mode: the phase snap feeds it the sweep
    // DIRECTION and the RAW PHRASE POSITION. The direction is known only between two
    // consecutive PPQN quantisations — per snap, as the sign of the absStep change
    // (hold the LAST direction when the delta is 0; the first snap after a mode switch
    // holds whatever the gate/clock traversal left — one possibly-off snap, corrected
    // at the next). The phrase entries in phase are the CYCLE-0 CROSSINGS (phase 0%
    // AND 100% both land on cycle 0), not the gate traversal's boundary crossings:
    //   forward  phrasePos = wrapMod(absStep, lenG)  == wG (bit-identical, gate 4);
    //   backward phrasePos = wrapMod(-absStep, lenG) — the steps back to the cycle-0
    //   entry: the walk R, R-1, ... with the jump back to R LAST.
    // deriveHolders' sPos = dir * phrasePos law is UNCHANGED (slice 2's).
    {
        int snapDir = pos_.direction();
        if (hasPhaseAbsStep_) {
            const long d = absStep - prevPhaseAbsStep_;
            if (d > 0)      snapDir = +1;
            else if (d < 0) snapDir = -1;   // d == 0: no PPQN crossing — hold the last
        }
        const int lenG = std::max(1, cachedLength);
        const int snapPhrase = (snapDir > 0)
            ? (int)wrapMod(absStep, lenG)
            : (int)wrapMod(-absStep, lenG);
        pos_.snapTo(snapCol, snapDir, snapPhrase);   // the column (post-defence) + the sweep direction + the raw phrase
        prevPhaseAbsStep_ = absStep;
        hasPhaseAbsStep_  = true;
    }
    deriveHolders(lastPlayDir, nullptr);   // (STEP 4-final) the mirror write deleted with the field — pos_ IS the position
}

void SequencerEngine::updateWindow(float lenParam, float lenCv, bool lenPatched, float offParam, float offCv, bool offPatched) {
    // STEPS_32 Stage 1 close-out (Rodney's PR #310 review): the knob's range derives from
    // kPatternLengthCap (the USABLE bound — MonsoonConfigurator configures 1..cap), so every
    // request is deliverable; the clamp stays as defence-in-depth for the CV path and any
    // future caller. Identical at cap 16.
    int length = pe_clamp<int>((int)std::round(lenParam), 1, dotModular::kPatternLengthCap);
    int offset = (int)std::round(offParam) & (kMaskRing - 1);   // Stage 2a: the offset domain derives from the ring (0..ring-1)

    if (lenPatched) {
        float cv = pe_clamp(lenCv, 0.f, 10.f);
        // STEPS_32 Stage 1: cap-derived — *15 at the storage bound 16 (bit-identical mapping);
        // D1's *31 rescale lands automatically when Stage 2 flips kPatternLengthCap.
        length = pe_clamp<int>((int)std::round(cv / 10.f * (dotModular::kPatternLengthCap - 1)) + 1, 1, dotModular::kPatternLengthCap);
    }
    if (offPatched) {
        float cv = pe_clamp(offCv, 0.f, 10.f);
        offset = ((int)std::round(cv / 10.f * (float)(kMaskRing - 1))) & (kMaskRing - 1);   // cap-derived (was *15)
    }
    setWindow(length, offset);
}

int SequencerEngine::computeNoteLengthIdx(int requestedIdx, int ppqnMask) const {
    int idx = pe_clamp(requestedIdx, 0, NUM_NOTE_VALUES - 1);
    while (idx > 0 && !(NOTE_VALUES[idx].allowedPPQN & ppqnMask)) {
        idx--;
    }
    return idx;
}

int SequencerEngine::getNoteLenIdx(float baseNoteParam, const PatternInput& input, float r) {
    int baseIdx = pe_clamp<int>((int)std::round(baseNoteParam), 0, NUM_NOTE_VALUES - 1);
    // CC_PROMPT_PPQN_48: the availability mask reflects the REAL ppqnSetting (the
    // old note hardcoded 4 = PPQN24 while the stale comment claimed 24/48/96 — the
    // PPQN_48_96_NOT_SAFE reconciliation). At 48 every one of the 13 values
    // resolves to an integer pulse count (bit 8), so the mask unlocks nothing new
    // there; at 24 it is the same bit-4 set as today. (The legacy 1/4 PPQN
    // settings map to their own bits; they are unreachable — the menu offers
    // 24/48 and persistence migrates anything below 24.)
    int ppqnMask = ppqnBitOf(ppqnSetting);
    baseIdx = computeNoteLengthIdx(baseIdx, ppqnMask);
    return pe.varyNoteIndex(baseIdx, input, r);
}

void SequencerEngine::rebuildScaleCache(const float weights[], int n, const bool members[]) {
    // The quantize() one-entry memo (lastQuantIn/Out) is keyed on the INPUT VOLTAGE only, so it must die
    // with the active-degree set: a held CV (a chord-pad / Scaler note) kept returning a degree whose
    // weight had just been zeroed — the quantised note (and its green flash) landed on a muted fader.
    lastQuantIn = -100.f;
    // faderCache keeps the RAW (clamped) weights for the module-side dirty check — the no-preference
    // substitution below never leaks back into it (faders are the STORE; this cache mirrors them).
    std::array<float, dotModular::TuningTable::MAXN> clamped{};
    for (int s = 0; s < n; ++s) {
        clamped[(size_t)s] = pe_clamp<float>(weights[s], 0.f, 1.f);
        faderCache[s] = clamped[(size_t)s];
    }
    // Weighted regime when any weight is up (byte-identical to the legacy w>0 filter); otherwise the
    // no-preference fallback: uniform weight 1 over the MEMBERSHIP set (the selected scale / enabled[]
    // mask), so quantizeResolve snaps to the nearest note of the selected scale through the same
    // pairwise partition (uniform ⇒ midpoint boundaries ⇒ exact nearest-note). members == nullptr
    // means all n degrees; an all-false members[] degrades to all n (FB6) — see NoPreferenceFallbackCore.
    activeSemiCount = redDot::buildActiveDegreeSet(clamped.data(), members, n,
                                                   activeSemiList, activeSemiWeight);
}

float SequencerEngine::getStepLightBrightness(int lightIdx) const {
    // ── STEPS_32 Stage 3 — the twice-around-16 display lap (D10 as amended by D15) ──
    // lightIdx is the LAMP index (0..15 — the panel's 16 ring lamps STAY, the D15
    // 16-stay form). Lamp k carries masters k and k+16, and the rendered master is the
    // CURRENT LAP's: the lap is D10's split test on the playhead itself (the played
    // column >= 16), the SAME variable the BAR LEDs consume — one gate, two surfaces,
    // no second lap source exists. At a ≤16 pattern the playhead never leaves bar 1,
    // so lapBase is 0 and master == lightIdx — bit-identical to the pre-twice-around
    // read (the GOLDEN LAW's display face). (SLICE 3: the display reads the resolver's
    // played column — pos_.playedColumn() == stepIndex, the identity harness.)
    const int lapBase = (pos_.playedColumn() >= kRingLamps) ? kRingLamps : 0;
    const int master  = lapBase + lightIdx;
    bool inWindow = isStepInWindow(master);
    float baseActive = 0.0f;

    if (inWindow) {
        // Calculate distance from current playhead to map physical LED to drifting DNA content
        int relCurrent = (pos_.playedColumn() - startStep + kMaskRing) % kMaskRing;
        // relLight reads the CURRENT-LAP master (was lightIdx — the D15 re-scope: the
        // lamp shows the content of the master it carries on the lap being rendered).
        int relLight = (master - startStep + kMaskRing) % kMaskRing;
        // POSITION_HOLDER_MODEL: the light's DNA-content tick is the GLOBAL window
        // walk's t0 shifted by the phrase offsets — a congruence no mod-16 walk
        // carries (the RHYTHM lane's own length need not divide 16), so it has its
        // OWN holder: globalT0Phase_ ≡ the offset-less global walk coordinate (mod
        // rLen), advanced by the same deltas the global walk takes. The read adds
        // the window offset (pass-through: 0 — the expression below is then the old
        // f(counter) read verbatim). Subtract nothing else: the phase IS the 0-based
        // walk coordinate (matching laneTick_, which laneTickFor returns 0-based).
        // getStrandIdx mods by the same len below, so this is congruent, negative-safe,
        // read-identical.
        // (C0 FAMILY 2) the light walk's window reads through the mono lane chokepoint.
        int rl, ro, rr; LaneDir rd;
        effectiveMonoLaneLor(dotModular::STRAND_RHYTHM, rl, ro, rr, rd);
        const int rLen = std::max(1, rl);
        const int64_t tick64 = (int64_t)globalT0Phase_ + cachedOffset - relCurrent + relLight;
        const int tickForLight = (int)(((tick64 % rLen) + rLen) % rLen);

        int dnaIdx = getStrandIdx(tickForLight, rl, ro, rr);
        // (ITEM 1) The step LED's "is this a note" — the corrected LIVE prediction
        // (POLARITY_TABLE §3, Rodney-confirmed): the COMPLEMENT of the audio's rest
        // law (`r_rest < restTh` → rest), i.e. `draw >= restTh` is a note — evaluated
        // on the LIVE warp row + the live resolved per-voice threshold, so the LEDs
        // track REST edits, LOR moves and warp as they happen. The old precomputed
        // rhythmPattern cache (a stale generation-time prediction, persisted
        // pointlessly) is DELETED. The subgate's per-subLevel tier is a play-time
        // refinement the prediction does not chase — the base threshold is shown.
        const VoiceSlot dispV = pe.displayedVoice();
        bool isNote = pe.warpRow(dispV, LaneId{PL_REST})[dnaIdx] >= voices[dispV].restProb;
        baseActive = isNote ? 0.35f : 0.07f;
    } else {
        // THE GHOST ARC (D10 (1)): an out-of-window lamp lights a dim ghost instead of
        // the dead 0.0. The four standing levels keep their values VERBATIM — playhead
        // 1.0 > comet trail 0.5 > in-window note 0.35 > in-window rest 0.07 — and the
        // ghost pins STRICTLY BELOW the in-window rest, so a ghost can never read as a
        // rest (the hierarchy is the law; the exact value is a P5 calibration lever).
        // Live/post-CV for free: windowMask is rebuilt by setWindow from updateWindow's
        // post-CV values, and the ring feed re-renders every UI frame — knob, CV and
        // D3-wrap windows all render the same way.
        baseActive = kStepGhostBrightness;
    }

    // The moving playhead should always follow the global timeline index. Shown for
    // stepped modes A/B/C (0/1/2), the phase modes E/F (4/5); Mode D (3) is continuous
    // (no discrete playhead step). Mode F (5, Q3b) is a phase-1/16 stepped quantiser, so it
    // has a discrete playhead exactly like the phase origin.
    bool steppedMode = (modeSelect == 0 || modeSelect == 1 || modeSelect == 2);  // clock/gate/phase (collapse)
    // Playhead lamp: lightIdx == playedColumn % 16 — the ONE sanctioned display-path % 16
    // (the D15 ring-feed law). The playedColumn >= 0 guard keeps the pre-start park (-1)
    // dark: the old `lightIdx == stepIndex` comparison was accidentally -1-safe, the
    // & 15 landing is not (-1 & 15 == 15 would light lamp 15 before the first tick).
    float current = (steppedMode && pos_.playedColumn() >= 0 && lightIdx == (pos_.playedColumn() % kRingLamps)) ? 1.0f : 0.0f;

    // Direction cue (Mode E especially): a one-LED comet trail BEHIND the playhead in
    // the travel direction, so forward vs reverse is visibly distinct. The trailing
    // LED is the step the playhead just left: master (playedColumn - lastPlayDir) on the
    // ring; its LAMP is that master & 15 (twice-around), and its window test reads the
    // TRAIL MASTER itself — crossing the bar line backwards, the step just left belongs
    // to the other lap, whose master is not the lamp's current-lap one. (The 2b flip
    // widened kMaskRing to 32 and silently killed the trail on the whole second bar —
    // `lightIdx == trailIdx` could never match a 16..31 trailIdx; the lamp landing
    // repairs it. The playedColumn >= 0 guard makes the pre-start park deterministic.)
    if (steppedMode && pos_.playedColumn() >= 0 && current < 1.0f) {
        int trailMaster = ((pos_.playedColumn() - lastPlayDir) % kMaskRing + kMaskRing) % kMaskRing;
        if (lightIdx == (trailMaster % kRingLamps) && isStepInWindow(trailMaster))
            baseActive = std::max(baseActive, 0.5f);
    }

    return std::max(baseActive, current);
}

// ── STEPS_32 Stage 3 — the BAR 1/BAR 2 LEDs (D10 (2) as amended by D15) ──────────
// The inner-disc bar indicator's two lamps INSIDE the ring's unused center (upper =
// bar 1, lower = bar 2 — the disc's hemisphere cut; 16-step patterns keep the disc
// dark-except-when-playing: the playhead never leaves bar 1, so BAR 2 stays dim and
// BAR 1 carries the light — the "hidden disc" lean's two-LED form). Lit EXCLUSIVELY
// from the playhead's own gate and variable — the same steppedMode expression and
// the same played column (pos_.playedColumn()) the ring's current-step lamp consumes
// (one gate, two surfaces — the sync must never fork). Where no discrete playhead
// exists (mode D, 3) — and before the first tick (the pre-start park, -1) — BOTH
// are silent. The inactive bar's LED DIMS, never
// dark: the disc's "every other segment dims" law, clearly distinct from both the lit
// state and the unlit ring lamps. The exact dim is a P5 calibration lever.
float SequencerEngine::getBarLightBrightness(int bar) const {
    bool steppedMode = (modeSelect == 0 || modeSelect == 1 || modeSelect == 2);
    if (!steppedMode || pos_.playedColumn() < 0) return 0.f;
    const bool bar2 = pos_.playedColumn() >= kRingLamps;   // D10's split test — reads the bar layer, wraps nothing (the second lamp lap == bar 2)
    return ((bar == 1) == bar2) ? 1.f : kBarIndicatorDimBrightness;
}

int SequencerEngine::getOffsetStep() const {
    // Legacy support for global pattern engine visual lookups.
    // It now uses the Melody strand as the anchor for visualization.
    return getMelodyStep();
}

bool SequencerEngine::shouldTriggerStep(int ppqn) const {
    if (pos_.playedColumn() == -1) return false;
    if (ppqn <= 1) {
        // Only trigger on main 4 beats relative to startStep + offset
        int relative = (pos_.playedColumn() - startStep + kMaskRing) % kMaskRing;
        return (relative & 0x03) == 0;
    }
    return true; 
}

StepResult SequencerEngine::executeStep(int nvIdx, float r_rest, float r_legato_tie, float r_accent, float r_qmix, const PatternInput& input, bool wasHeld, bool hadTail, int subLevel) {
    // Phase A: ALL V1 per-voice params (rest, legato, accent, qmix, variation) now read from
    // voices[monoSlot].* — no separate parameters. V1 = voice 0 of the unified per-voice system.
    // The mono slot is populated by the controller (updatePatternInput), not by the mode executors.
    // CC_PROMPT_STRONG_TYPES: the mono ROLE is TYPED — monoSlot is the minted anchor
    // (was the bare voices[0] hardcode, indistinguishable from residue).
    const VoiceSlot monoSlot = VoiceResolver::mono();
    // SUBGATE TIER (CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC): subLevel — −1 = the MAIN gate
    // edge (read the main thresholds, the pre-subgate behaviour verbatim); otherwise a
    // SubgateKnobs level (RATCHET/GHOST) whose edge this is — read the RESOLVED per-voice
    // subgate thresholds (voices[monoSlot].subRes, written by ModeController through the
    // three-way resolver). BYTE-IDENTITY: with nothing authored the resolved values EQUAL
    // the main values exactly, so a ratchet/ghost edge shapes bit-identically to before.
    // The variation-strand gates are NOT re-pointed here: ghost candidacy stays on the
    // main VARIATION lane, and the ADVANCE columns are consumed UPSTREAM of this call —
    // at the advance site (decideStepAdvance_, before advancePlayhead; the playhead
    // decision precedes this step's articulation). The rolls below stay
    // rest/legato/accent (the step-advance Stage 1/3 build).
    namespace SK = dotModular::SubgateKnobs;
    const float restTh = (subLevel >= 0 && voices[monoSlot].subResLive) ? voices[monoSlot].subRes[subLevel][SK::REST]
                                                                        : voices[monoSlot].restProb;
    const float legTh  = (subLevel >= 0 && voices[monoSlot].subResLive) ? voices[monoSlot].subRes[subLevel][SK::LEGATO]
                                                                        : voices[monoSlot].legatoProb;
    const float accTh  = (subLevel >= 0 && voices[monoSlot].subResLive) ? voices[monoSlot].subRes[subLevel][SK::ACCENT]
                                                                        : voices[monoSlot].accentProb;
    // ── Fractional notes (1/4T=2.667, 1/8T=1.333, 1/32=0.5 steps) & legato/tie ──
    // These notes end MID-STEP (closed by the gateSecRemain seconds-timer), not on
    // a 1/16 grid edge. Legato/tie decisions only happen AT an edge and require the
    // previous note to still be sounding (wasHeld). That gives three rules, all
    // verified to hold with the current engine — they are by-design, not bugs:
    //
    //  1. A fractional note CANNOT be the FIRST/source note of a legato or tie.
    //     It has already closed before the next edge, so wasHeld is false there and
    //     the legato/tie branch is unreachable — the next step starts fresh. This
    //     is musically correct: a sub-step note leaves a real gap, which is not
    //     legato. (Design choice "A": accepted, not patched.)
    //
    //  2. A fractional note CAN be the LAST/destination note of a legato or tie.
    //     The gate is already open from the held source note; continueNote()
    //     adds the fractional length and re-arms the gate on the summed hold,
    //     so it rides open to the exact sub-step end.
    //     e.g. 1/8→1/4T = 4.667 steps, 1/4→1/8T = 5.333, 1/8→1/32 = 2.5 (exact).
    //
    //  3. A fractional note CANNOT be a MIDDLE note of a 3-note tie. To be a middle
    //     note it would have to be both a destination (rule 2, OK) AND a source
    //     (rule 1, impossible). After it closes mid-step, the third note finds
    //     wasHeld=false at its edge and retriggers as a NewNote — the tie chain
    //     breaks cleanly at the fractional note, with no false reopened gate.
    StepResult result;
    result.nvIdx = nvIdx;

    // Mid-note: previous note's hold is still counting down.
    // Poly voices seeing MidNote will tick their own holds and return.
    //
    // The guard must also stay in MidNote while a fractional sub-step tail is
    // still sounding: a triplet (1/4T = 2.667 steps, 1/8T = 1.333) leaves
    // holdRemain < 1 on its final partial step while the precise gate timer
    // (gateSecRemain) is still open. Without the gateSecRemain check, that last
    // step fired a NEW note and cut the triplet to a whole-step length — 1/4T
    // played as 1/8, 1/8T as 1/16. (1/32 = 0.5 steps closes within its own step
    // before any edge, so it was unaffected — matching the observed scope.)
    if (gs.holdRemain >= 1.f || gs.gatePulseRemain > 0) {
        result.decision = MonoDecision::MidNote;
        result.accented = lastStepResult.accented;
        result.forStep = pos_.playedColumn(); lastStepResult = result;
        return result;
    }

    int   sem    = 0;
    // ── QMIX per-step source-select (mono/voice-0), CA-routed downstream of Change Alley ─────────
    // In quantiser modes, q-mix decides PER STEP whether the CV-out pitch comes from the quantised
    // external CV (default) or the internally generated melody. Per QMIX_LANE_PARITY §"The blend"
    // BOTH mux operands and the threshold are CA outputs (positioned AFTER CA):
    //   • THRESHOLD  — r_qmix is drawn from the q-mix probability array, which is scattered by the
    //     green qmixSrc plane (caQmixSrc): PatternEngine::remapSlewedByPins remaps slewedQmix by
    //     caSrcRow(row, STRAND_QMIX) → caQmixSrc, so the draw voice-0 thresholds on is already the
    //     CA-selected source voice's q-mix. No extra indexing here (would double-permute).
    //   • INPUT-CV operand — routed inside voicePitch via caInputCvSrcRow (CA melody plane).
    //   • GENERATED operand — genPitchLive, unchanged.
    // Level scales the probability; qmixSrc scatters WHICH voice's q-mix. Identity qmixSrc + level 0
    // → always GENERATED (safe default), level 1 → always quantised input. Gated by
    // quantiserPitchSource so it is inert outside quantiser modes (A/B byte-identical). Computed HERE
    // (before voicePitch) so it steers the pitch source; result.qmixHit below uses the SAME decision
    // on starting steps.
    // POLARITY (MODE_COLLAPSE_6_TO_3 §29): 0 = generated, 1 = quantised. The draw crosses UPWARD
    // (r >= level → use generated), so level 0 forces generated, level 1 forces quantised. (Pre-collapse
    // this was r < level, i.e. high q-mix = generated — the opposite.)
    const bool qmixUseGenerated = quantiserPitchSource && (r_qmix >= voices[monoSlot].qmixLevel);
    // QMIX_OCTAVE Stage 1 (CC_PROMPT_QMIX_OCTAVE): the SECOND read of the SAME r_qmix draw —
    // the octave axis's own threshold (the subgate pattern: multiple reads of one stream,
    // different thresholds). qmixOctResolved() == qmixLevel while the qmixOctLive gate is
    // closed (default, and Monsoon-alone), so this comparison IS the one above — bit-identical.
    // With the Straits qmix-octave bank live (Stage 2) the resolved level diverges and the
    // mixed rows (one axis generated, one external) become reachable per voice.
    const bool qmixOctUseGenerated = quantiserPitchSource && (r_qmix >= voices[monoSlot].qmixOctResolved());
    // QUANTISER (Q1): mono/voice-0 pitch = quantised external CV when in a quantiser mode, else the
    // internal melody+octave draw. voicePitch bypasses genPitchLive (no RNG/lane perturbation) when
    // quantiserPitchSource is set; off = byte-identical legacy path. qmixUseGenerated forces the
    // generated branch on a q-mix "use generated" step.
    // FADER_SEQ_QUANT_COLOURS: isQuant = this note's pitch came from the QUANTISED external CV (not
    // generated). Routes the fader flash to the green (quant) timer instead of red (seq). Per voice a
    // note is EITHER seq OR quant; q-mix selects one source. isQuant is threaded into the note-on calls.
    const bool isQuant = quantiserPitchSource && !qmixUseGenerated;
    float pitchV = voicePitch(monoSlot, sem, input,
                              // Warp mirror (CC_PROMPT_03 STEP 4a): the mono voice's
                              // sounding pitch reads the effective w-mixture (== the raw
                              // row when no warp is authored — byte-identical legacy).
                              pe.warpRow(monoSlot, LaneId{PL_MELODY})[getMelodyStep()],
                              pe.warpRow(monoSlot, LaneId{PL_OCTAVE})[getOctaveStep()],
                              /*forceGenerated(degree)=*/qmixUseGenerated,
                              /*octForceGenerated=*/qmixOctUseGenerated);

    // ── Leading-edge legato (STEP 2, the only legato model) ──
    // The PREVIOUS starting note recorded, at its own onset, whether it intends to hold
    // its gate forward into THIS note (gs.slurForward). It survives untouched through the
    // previous note's held steps (the MidNote guard above returns early). Capture it now,
    // BEFORE this note's cascade recomputes gs.slurForward at the bottom. This onset
    // commitment — not a fresh roll at the join — governs whether THIS note connects back.
    const bool prevSlur = gs.slurForward;

    // The previous PLAYED step's decision (lastStepResult is set at the end of each executeStep,
    // so here it is the step played immediately before this one — in PLAY ORDER, correct in both
    // directions because it is temporal, not step-numbered). A legato/tie means "connected to the
    // note played just before"; if that step was a REST (or the initial Inactive), there is no
    // note to connect to → this must NOT be a connection. This is the direction-correct
    // predecessor test. wasHeld alone is NOT sufficient: in reverse, wasHeld (a gate read) can be
    // true from a note that is not the play-order-adjacent predecessor, so a teal could otherwise
    // be emitted with a rest immediately before it in play order (the reverse isolated-teal bug).
    const MonoDecision prevPlayedDec = lastStepResult.decision;
    const bool prevPlayedSounded = (prevPlayedDec == MonoDecision::NewNote)
                                || (prevPlayedDec == MonoDecision::Legato)
                                || (prevPlayedDec == MonoDecision::LegatoMax)
                                || (prevPlayedDec == MonoDecision::Tie)
                                || (prevPlayedDec == MonoDecision::MidNote);

    // Structural Rest Roll:
    // canRest is true only if the previous note finished exactly on a step edge 
    // or was already silent. Fractional tails (e.g. triplets) block the rest roll
    // to ensure rhythmic alignment.
    bool canRest = (gs.holdRemain <= 0.0001f && !hadTail);

    // Whether THIS note connects (tie/legato) to the previous one: the previous note's onset
    // commitment — prevSlur — decides it (leading-edge). The joining onset does NOT re-roll;
    // r_legato_tie is consumed only at the LEAD commitment (gs.slurForward, at the bottom of
    // this cascade), i.e. by the note that produces the next note's prevSlur.
    // legatoProb>=0.999 (LegatoMax) still forces connection.
    const bool legatoConnects = (legTh >= 0.999f) || prevSlur;

    // A genuine committed slur reaching THIS note: it connects AND has a held predecessor to
    // connect to (exactly the condition the legato branch below uses). "Rest beats legato"
    // toggle: when OFF, such a slur IGNORES the rest roll here (slur wins → plays as Legato/
    // Tie); when ON (default), the rest branch takes priority (rest cancels the slur). A
    // fractional TAIL still always outranks rest (canRest, below), regardless of the toggle.
    const bool slurReachesHere    = legatoConnects && (wasHeld || hadTail) && prevPlayedSounded;
    const bool slurSuppressesRest = !generatedRestBeatsLegato && slurReachesHere;

    if (legTh >= 0.999f) {
        gs.slideMax(pitchV, sem, nvIdx, isQuant);
        gsStep.triggerNote(pitchV, sem, nvIdx, isQuant);            // STEP: re-strike (un-fused)
        result.decision = MonoDecision::LegatoMax;
    }
    else if ((r_rest < restTh) && !slurSuppressesRest) {
        // Rest precedence:
        //  - A fractional NOTE TAIL always outranks a rest (physical — !canRest). Unchanged.
        //  - "Rest beats legato" ON (default): a rest CANCELS an optional slur reach ("can't
        //    slur into silence") — even a committed prevSlur yields to the rest (N+1 silent).
        //    OFF: slurSuppressesRest skips this branch, so the slur wins and the note falls
        //    through to the legato branch below (rest ignored, N+1 plays as Legato/Tie with
        //    its own drawn pitch). See RHYTHM_BEHAVIOUR_POLICIES.md.
        if (canRest) {
            gs.gateHeld = false;
            gsStep.gateHeld = false;                       // STEP: mirror the rest (close)
            result.decision = MonoDecision::Rest;
        } else {
            // Precedence: note tail takes priority over pattern structural rest.
            gs.gateHeld = true; // Re-activate gate to allow the fractional tail to finish
            result.decision = MonoDecision::MidNote;
        }
    }
    else if (legatoConnects && (wasHeld || hadTail) && prevPlayedSounded) {
        // A slur can only CONNECT if the previous note actually held its gate into this step
        // (wasHeld || hadTail) — the documented invariant "legato/tie requires the previous
        // note still sounding". legatoConnects (== prevSlur, the predecessor's onset
        // commitment) expresses the INTENT to connect, but intent alone isn't enough:
        // prevSlur can be true while the predecessor left NO held gate (it ended / was cut),
        // which would otherwise slide into nothing — producing an isolated Legato cell (teal
        // note connected to no predecessor). Requiring a held predecessor here makes the
        // connection real; otherwise fall through to NewNote (the slur had nothing to land
        // on → a fresh note). (Supersedes master's standalone r_legato_tie<legatoProb form:
        // the joining onset no longer re-rolls — prevSlur carries the decision.)
        // (CC_PROMPT_POLY_TIE_EMERGENT, then the collapse) TIE IS EMERGENT and the
        // JOIN IS ONE CALL: continueNote writes the drawn pitch unconditionally and
        // DERIVES the label (same degree AND octave → Tie, else Legato). The guard
        // above already established a held predecessor (wasHeld || hadTail), which
        // is what wasHeld=true means here.
        const GateState::NoteType joined =
            gs.continueNote(pitchV, sem, nvIdx, /*wasHeld=*/true, isQuant);
        gsStep.triggerNote(pitchV, sem, nvIdx, isQuant);            // STEP: re-strike (un-fused)
        result.decision = (joined == GateState::NoteType::Tie) ? MonoDecision::Tie
                                                               : MonoDecision::Legato;
    }
    else {
        gs.triggerNote(pitchV, sem, nvIdx, isQuant);
        gsStep.triggerNote(pitchV, sem, nvIdx, isQuant);            // STEP: same as fused (fresh note)
        result.decision = MonoDecision::NewNote;
    }

    // Determine if this note is accented. 
    // Decision happens on NewNote, or Legato shifts from a dead state.
    bool monoStarting = (result.decision == MonoDecision::NewNote) || 
                        ((result.decision == MonoDecision::Legato || result.decision == MonoDecision::LegatoMax) && !wasHeld && !hadTail);

    if (monoStarting) {
        result.accented = (r_accent < accTh);
    } else if (result.decision == MonoDecision::Rest) {
        result.accented = false;
    } else {
        // Sustain/Inherit: Tie, MidNote, or Legato shift during an existing held note
        result.accented = lastStepResult.accented;
    }

    // Task 4 (QMIX): threshold the mono q-mix draw against QMIX_LEVEL, mirroring accent. A "hit"
    // fires when the draw crosses the level UPWARD (draw >= level → generated); on sustains it
    // inherits, on rests false. This is the SAME decision that steered the pitch source above
    // (qmixUseGenerated): on a starting step qmixHit == "this note used the GENERATED pitch". A
    // held/tied step reuses the prior note's pitch (no fresh voicePitch draw), so it inherits the
    // prior qmixHit — the source latches with the note. Outside quantiser modes qmixUseGenerated is
    // always false; qmixHit keeps its raw-draw semantics via the r_qmix>=qmixLevel form (behaviour-
    // inert there, matching prior code). POLARITY: 0 = generated, 1 = quantised (§29).
    if (monoStarting) {
        result.qmixHit = (r_qmix >= voices[monoSlot].qmixLevel);
    } else if (result.decision == MonoDecision::Rest) {
        result.qmixHit = false;
    } else {
        result.qmixHit = lastStepResult.qmixHit;
    }

    // ── LEAD COMMITMENT (leading-edge legato) — sets the next note's prevSlur ─────
    // A note that is STARTING commits here (at its own onset) to hold its gate forward into
    // the next note, iff BOTH: (a) its own legato draw fires (r_legato_tie < legatoProb, or
    // LegatoMax), AND (b) its length is grid-aligned so it can cleanly reach the next onset
    // (noteCanLeadLegato). This is the sole consumer of r_legato_tie: the roll happens once,
    // at the LEAD, and is recorded on gs.slurForward — which the NEXT step reads as prevSlur
    // to decide its connect (see legatoConnects above). Only meaningful on a starting note;
    // cleared otherwise.
    // A note "starts" (and may thus lead the chain FORWARD) if it is a real sounding note
    // at this onset: NewNote, Legato, LegatoMax — AND Tie. A Tie (same-pitch continuation)
    // is a sounding note that can carry a 3+ note legato chain onward to the next note, IF
    // its own length is grid-aligned and it rolls forward. Excluding Tie would break any
    // chain at a tie (chain of 3+ can only continue past note 2 if note 2 is itself an
    // eligible lead — see LEGATO_TIE_REDESIGN.md). MidNote (mid-hold, not an onset) and Rest
    // (silent) correctly do NOT start. slurForward set at a note's onset survives its held
    // steps (the MidNote guard returns early before this block).
    bool leStarting = (result.decision == MonoDecision::NewNote)
                   || (result.decision == MonoDecision::Legato)
                   || (result.decision == MonoDecision::LegatoMax)
                   || (result.decision == MonoDecision::Tie);
    bool leadsSlur = leStarting
                  && noteCanLeadLegato(nvIdx, ppqnSetting)
                  && (legTh >= 0.999f || r_legato_tie < legTh);
    gs.slurForward = leadsSlur;
    gs.slurMember  = prevSlur || leadsSlur;   // SLEG mask: this note leads OR continues a slur

    result.forStep = pos_.playedColumn(); lastStepResult = result;
    return result;
}

void SequencerEngine::handlePhraseBoundary(PatternInput input, bool isMelodyRealtime, bool isRhythmRealtime) {
    if (isMelodyRealtime) {
        pe.melodySeedPendingFloat = pe.melodySeedFloat; // Or sample from module
        pe.melodySeedPending = true;
    }
    if (isRhythmRealtime) {
        pe.rhythmSeedPendingFloat = pe.rhythmSeedFloat;
        pe.rhythmSeedPending = true;
    }
    pe.applyPendingSeedsAndRedraw(input);
}

StepResult SequencerEngine::executeModeA(const redDot::RateManager& rm, float noteVal, const PatternInput& input, int dir) {
    lastNoteVal_ = noteVal;   // poly voices derive their own nvIdx from this (stage 2)
    // Phase A: voices[0] (V1) is populated by the controller (updatePatternInput),
    // not here — same single-writer pattern as voices[1..15] (updatePolyVoiceRest_).
    resetActivatedPolyVoices_();  // Phase B: reset newly-activated voices' stale gs state
    StepResult result;
    // RATE MANAGER (S3b): the Step tier — the dispatch fed it from the same sixteenth
    // edge (clock or phase mode), so this is the old raw sixteenth-edge check without
    // the engine re-reading a clock object. Level-within-sample by design: the Mode E
    // jump replay calls this once per crossed 1/16, all legitimately stepping.
    if (!rm.ticked(redDot::Rate::Step) || muted) return result;

    bool wrapped = advancePlayhead(dir);

    // "Boundary interrupt" toggle: at the phrase boundary (wrap), force a fresh start by
    // clearing any held gate BEFORE wasHeld is captured — so the note at step 0 sees no held
    // predecessor and can't slur/tie across the loop. Result: every lap is identical (no
    // cross-lap memory). Default OFF = CONTINUE (gate carries across the loop, laps can differ
    // — see the lap-1-vs-lap-2 illustration in RHYTHM_BEHAVIOUR_POLICIES.md). Applied to mono
    // and all poly voices.
    if (wrapped && boundaryInterrupt) {
        gs.gateHeld = false;
        gs.holdRemain = 0.f;
        gs.slurForward = false;
        gsStep.gateHeld = false; gsStep.holdRemain = 0.f;      // STEP: stop with the fused gate
        for (int i = 1; i <= numPolyVoices; ++i) {
            const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
            voices[vs].gs.gateHeld   = false;
            voices[vs].gs.holdRemain = 0.f;
            voices[vs].gs.slurForward = false;
            voices[vs].participating = false;
            voices[vs].gsStep.gateHeld = false; voices[vs].gsStep.holdRemain = 0.f;
        }
    }

    // Warp mirror (CC_PROMPT_05): the mono feeders read EVERY lane through the ONE
    // uniform source pe.warpRow (mirror when a bank is wired, raw row otherwise —
    // byte-identical at the identity defaults). No per-lane gate, no mono/poly branch.
    const VoiceSlot monoSlot = VoiceResolver::mono();   // the mono ROLE, typed (was the bare [0])
    float r_vary   = pe.warpRow(monoSlot, LaneId{PL_VARIATION})[getVariationStep()];
    float r_rest   = pe.warpRow(monoSlot, LaneId{PL_REST})[getRhythmStep()];
    float r_legato = pe.warpRow(monoSlot, LaneId{PL_LEGATO})[getLegatoStep()];
    float r_accent = pe.warpRow(monoSlot, LaneId{PL_ACCENT})[getAccentStep()];  // New: accent strand
    float r_qmix   = pe.warpRow(monoSlot, LaneId{PL_QMIX})[getQmixStep()];      // Task 4: q-mix strand
    
    int nvIdx = getNoteLenIdx(noteVal, input, r_vary);

    float prevHold = gs.holdRemain;
    wasHeldMono = gs.gateHeld || (prevHold > 0.0001f);
    gs.tick(ClockEngine::pulsesPer16th(ppqnSetting));
    gsStep.tick(ClockEngine::pulsesPer16th(ppqnSetting));
    hadMonoTail = (prevHold > 0.0001f && prevHold < 0.999f);

    for (int i = 1; i <= numPolyVoices; ++i) {
        const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
        wasHeldPolyPrev[i] = voices[vs].gs.gateHeld || (voices[vs].gs.holdRemain > 0.0001f);
        float ph = voices[vs].gs.holdRemain;
        voices[vs].gs.tick(ClockEngine::pulsesPer16th(ppqnSetting));
        voices[vs].gsStep.tick(ClockEngine::pulsesPer16th(ppqnSetting));
        hadPolyTail[i] = (ph > 0.0001f && ph < 0.999f);
    }
    
    result = executeStep(nvIdx, r_rest, r_legato, r_accent, r_qmix, input, wasHeldMono, hadMonoTail);
    result.stepped = true;
    result.wrapped = wrapped;
    // executeStep already assigned lastStepResult (BEFORE wrapped/stepped were set on the local
    // result), so lastStepResult.wrapped was stale-false. Re-sync so consumers that read
    // engine.lastStepResult.wrapped (e.g. the Shophouse boundary sampler) see the real value.
    lastStepResult = result;
    return result;
}

// advanceOnTieIntoRest checkpoint (LEGATO_GATE_GAP_BUG.md §345). Called from the module layer on a
// Gate-1 FALL while a slur is pending (tieAcrossRests && advanceOnTieIntoRest).
//
// advanceOnTieIntoRest ON = PROBABILISTIC fall-advance (option 2,
// CC_PROMPT_TIE_INTO_REST_PROBABILISTIC_ADVANCE): the fall into a tie-rest advances
// the playhead with probability = the rest step's Variation draw (the SAME mechanism
// as the rise step-advance — decideStepAdvance_ with the incoming-rest step's
// r_vary), so the rest re-draws (and may end the slur chain) probabilistically. The
// flag is the ENABLE; OFF = never fall-advance (the module layer never calls here).
// OPTION 3 (future, if Rodney decides the flag isn't worth keeping): drop the flag,
// always probabilistically fall-advance.
//
// BIPOLAR by necessity (the SHARED playhead): the fall takes the FULL
// {BACKWARD, HOLD, FORWARD} decision — p>0 forward (the rest re-draws at the NEXT
// step), p<0 backward (advancePlayhead(-1), the 0->15 wrap), near 0 HOLD (no
// advance, the rest passive — the chain carries). A forward-only fall mid-backward
// passage would LURCH the playhead. Re-evaluates the slur candidacy at the landed
// step: the legato draw there decides whether the slur REMAINS a candidate
// (survives across the rest) or ENDS. NOT a note onset — a silent rest checkpoint
// (the gate stays low). Sets pendingCheckpointArrivalV_[0] so the next rise SKIPS its
// own advance ("one advance, one arrival" — no double-advance jump; direction-
// agnostic) + the per-voice latches for Local-East voices that moved on their own
// fall decisions (PER-VOICE STEP-ADVANCE Stage 2, the signoff's decision 2).
// HOLD sets NO arrival (nothing advanced — the next rise decides normally). The SOLE
// advance-on-fall (edge-driven-playhead violation), opt-in.
void SequencerEngine::legatoCheckpointOnFall() {
    if (muted) { pendingCheckpointArrivalV_[0] = true; return; }
    // THE DECISION (one mechanism): the incoming-rest step's variation draw vs the
    // resolved bipolar Variation — the same decideStepAdvance_ the rise uses, with
    // the draw addressed at the step being advanced into (targetTickDelta +1).
    // PER-VOICE (the signoff's decision 2 — the fall decision is the SAME stochastic
    // mechanism as the rise, so it goes per-voice WITH it): the fold runs the same
    // decision per voice at ITS OWN +1 target (its incoming-rest step) — the
    // every-lane principle (one threshold control, many own draws, many outcomes).
    // An offset moves only where a voice's own fall decision diverged from the mono one.
    const dotModular::StepAdvance::Decision d = decideStepAdvance_(VoiceResolver::mono(), -1, /*targetTickDelta=*/+1);
    std::array<int8_t, kVoiceSlots> motionV{};
    const bool anyVoiceMoved = foldPerVoiceAdvance_(-1, /*perVoiceScan=*/false, d, motionV.data());
    // The per-voice arrival latches: every voice that moved on its OWN fall decision
    // latches its own "one advance, one arrival" (its next rise is a no-decision
    // arrival for IT). [0] is the mono latch (below — unchanged semantics).
    for (int i = 1; i <= numPolyVoices && i < kVoiceSlots; ++i)
        if (motionV[i] != 0) pendingCheckpointArrivalV_[i] = true;
    bool wrapped = false;
    if (d == dotModular::StepAdvance::FORWARD) {
        wrapped = advancePlayhead(+1, motionV.data());
    } else if (d == dotModular::StepAdvance::BACKWARD) {
        wrapped = advancePlayhead(-1, motionV.data());
    } else {
        // HOLD: no advance — the rest stays passive (the chain carries,
        // slurForward stays pending; NO arrival: the next rise decides normally).
        // Per-voice: a voice that DID move on its own fall decision refreshes its
        // reads (the clock held — the offsets-only recompute).
        if (anyVoiceMoved) recomputeLaneTicks(motionV.data());
        return;
    }
    if (wrapped && boundaryInterrupt) {
        gs.slurForward = false;          // phrase boundary breaks the chain
        pendingCheckpointArrivalV_[0] = true;  // the fall still advanced; the rise plays this step, no 2nd advance
        return;
    }
    // The legato draw at the rested step decides slur survival (generatedRestBeatsLegato is
    // IRRELEVANT — the incoming rest already makes it silent; only the slur candidacy is in play).
    // Phase A: legato threshold read from the mono slot's legatoProb (V1 = voice 0, TYPED).
    const VoiceSlot monoSlot = VoiceResolver::mono();
    float r_legato = pe.warpRow(monoSlot, LaneId{PL_LEGATO})[getLegatoStep()];
    bool survives = (voices[monoSlot].legatoProb >= 0.999f) || (r_legato < voices[monoSlot].legatoProb);
    if (!survives) gs.slurForward = false;   // chain ENDS at the rest checkpoint
    // else slurForward stays pending across the rest (tieAcrossRests bridge carries it to the rise)
    pendingCheckpointArrivalV_[0] = true;
}

StepResult SequencerEngine::executeModeB(bool gate1Rise, bool gate1High, float noteVal, const PatternInput& input, int dir) {
    lastNoteVal_ = noteVal;
    // Phase A: voices[0] (V1) is populated by the controller (updatePatternInput).
    resetActivatedPolyVoices_();  // Phase B: reset newly-activated voices' stale gs state
    StepResult result;
    if (muted) {
        prevGate1High = gate1High;
        return result;
    }
    bool wrapped = false;
    bool triggered = false;

    if (gate1Rise) {
        if (pendingCheckpointArrivalV_[0]) {
            // advanceOnTieIntoRest: the falling edge already advanced one step into the incoming-rest
            // (legatoCheckpointOnFall). This rise is the ARRIVAL — play the already-stepped-to step,
            // do NOT advance again ("one advance, one arrival" — no double-advance jump).
            // PER-VOICE: the [0] latch governs the TRANSPORT skip (bit-identical); the
            // fold still runs — an unlatched voice decides at this rise, a latched one
            // clears + rides 0 (its position already moved at the fall). Voices that
            // move refresh via the offsets-only recompute (the clock does not move on
            // an arrival).
            pendingCheckpointArrivalV_[0] = false;
            std::array<int8_t, kVoiceSlots> motionV{};
            if (foldPerVoiceAdvance_(-1, /*perVoiceScan=*/true, dotModular::StepAdvance::REPEAT, motionV.data()))
                recomputeLaneTicks(motionV.data());
            wrapped = false;
        } else if (!started()) {
            // The seed: initialization, not a sequence-motion decision (no draw consumed).
            // Still honours dir, so a sequence started in reverse enters from the window's
            // far end rather than stepping forward once before reversing.
            wrapped = advancePlayhead(dir);
        } else {
            // REVERSE MODE: mirror the per-rise decision, so the probabilistic wander is
            // preserved and reversed rather than overridden. The fold and advancePlayhead
            // below both key off `d`, so they inherit it without knowing about reverse.
            const dotModular::StepAdvance::Decision d = dotModular::StepAdvance::mirror(
                decideStepAdvance_(VoiceResolver::mono(), -1, scanOfsV_[0]), dir);
            // STAGE 1 (CC_PROMPT_GATE_STEP_ADVANCE_SPEC): the main-gate advance is
            // PROBABILISTIC — u < the resolved Variation probability in gate mode moves
            // the playhead. p=1 is the GOLDEN PIN: decide(1, u) == FORWARD for every
            // u in [0,1) → the playhead moves on every rise, byte-identical to the
            // pre-feature engine (the identity-with-today regression gate).
            // STAGE 2 (CC_PROMPT_STEP_ADVANCE_CONSUMPTION): the resolved value is
            // BIPOLAR [-1,+1] (the unclamped knob+CV2+Junction sum) — p < 0 walks the
            // playhead BACKWARD this rise (probabilistic retrograde) through
            // advancePlayhead's reverse traversal, which wraps past step 0 to step 15
            // ((stepIndex - 1 + 16) & 0x0F) — the spec's wrap-at-boundary law, the
            // same machinery the deterministic dir parameter uses. ONE PLAYHEAD: the
            // direction is whatever THIS event's threshold sign gave.
            // PER-VOICE STEP-ADVANCE (the WANDER fix — the every-lane principle): the
            // fold decides per voice on its OWN window draw (the threshold is the
            // resolver-resolved store — global when delegated, the override when not,
            // exactly restProb's pattern) and accumulates the offsets BEFORE the
            // transport call, so the recompute inside advancePlayhead sees them. Even
            // on a GLOBAL threshold the voices wander independently.
            std::array<int8_t, kVoiceSlots> motionV{};
            const bool anyVoiceMoved = foldPerVoiceAdvance_(-1, /*perVoiceScan=*/true, d, motionV.data());
            if (d == dotModular::StepAdvance::FORWARD)
                wrapped = advancePlayhead(+1, motionV.data());     // resets the scan ([0])
            else if (d == dotModular::StepAdvance::BACKWARD)
                wrapped = advancePlayhead(-1, motionV.data());      // resets the scan ([0])
            else {
                // (CC_PROMPT_VARIATION_CENTRE) the resolved mono p threads in: at the
                // centre (|p| <= eps) scanHoldFor_ self-gates — HOLD with NO scan.
                scanHoldFor_(VoiceResolver::mono());   // HELD: scan the window forward (the freeze fix)
                if (anyVoiceMoved)
                    recomputeLaneTicks(motionV.data());            // the clock held; diverged voices refresh
            }
        }
        // else REPEAT (the corrected semantics, Rodney 91b100c): the playhead does not
        // move — the current step is unchanged, so every downstream read hits the SAME
        // step-addressed draw it would anyway. No re-draw branch exists; the held step
        // re-outputs itself identically for as long as the rises keep repeating.
        triggered = true;
    } else if (gate1High && !prevGate1High && !started()) {
        advancePlayhead(dir);   // the high-without-rise seed, same reverse treatment
        triggered = true;
    }

    if (triggered) {
        // Boundary interrupt (see executeModeA): clear held gate at wrap so every lap starts
        // fresh. Applied before wasHeld capture, mono + poly.
        if (wrapped && boundaryInterrupt) {
            gs.gateHeld = false; gs.holdRemain = 0.f; gs.slurForward = false;
            gsStep.gateHeld = false; gsStep.holdRemain = 0.f;      // STEP: stop with the fused gate
            for (int i = 1; i <= numPolyVoices; ++i) {
                const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
                voices[vs].gs.gateHeld = false; voices[vs].gs.holdRemain = 0.f;
                voices[vs].gs.slurForward = false; voices[vs].participating = false;
                voices[vs].gsStep.gateHeld = false; voices[vs].gsStep.holdRemain = 0.f;
            }
        }
        const VoiceSlot monoSlot = VoiceResolver::mono();   // the mono ROLE, typed (was the bare [0])
        float r_vary   = pe.warpRow(monoSlot, LaneId{PL_VARIATION})[getVariationStep()];
        float r_rest   = pe.warpRow(monoSlot, LaneId{PL_REST})[getRhythmStep()];
        float r_legato = pe.warpRow(monoSlot, LaneId{PL_LEGATO})[getLegatoStep()];
        float r_accent = pe.warpRow(monoSlot, LaneId{PL_ACCENT})[getAccentStep()];  // New: accent strand
        float r_qmix   = pe.warpRow(monoSlot, LaneId{PL_QMIX})[getQmixStep()];      // Task 4: q-mix strand
        
        // Mode B: the note DURATION is Gate 1's width, so the INTERNAL note length is nullified
        // to a single 1/16 step (index 6 in NoteValues.hpp = 1.0 step). Using the controller's
        // noteVal here armed a MULTI-step hold (holdRemain=16 for the 1/1 default), and the Lantern
        // renders each note's bar at that length -- so a played note's 16-step bar painted OVER all
        // the rest cells that followed it, hiding rests unless a long run of consecutive rests had
        // no preceding note to cover them (the "only very high rest shows some rests" symptom,
        // ground-truthed via the MODEB logs: dec/gateHeld were already correct, only the LENGTH was
        // wrong). One step = the bar occupies only its own cell; the audible gate width still comes
        // from Gate 1 (generateOutputs). Variation is intentionally bypassed in Mode B.
        int nvIdx = (modeSelect == 1) ? NV_GATE_NULLIFY : getNoteLenIdx(noteVal, input, r_vary);

        float prevHold = gs.holdRemain;
        wasHeldMono = gs.gateHeld || (prevHold > 0.0001f);
        gs.tick();
        gsStep.tick();
        hadMonoTail = (prevHold > 0.0001f && prevHold < 0.999f);

        for (int i = 1; i <= numPolyVoices; ++i) {
            const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
            wasHeldPolyPrev[i] = voices[vs].gs.gateHeld || (voices[vs].gs.holdRemain > 0.0001f);
            float ph = voices[vs].gs.holdRemain;
            voices[vs].gs.tick();
            voices[vs].gsStep.tick();
            hadPolyTail[i] = (ph > 0.0001f && ph < 0.999f);
        }

        // ── Mode B: nullify internal note-length (MODE_B_SPEC.md §3) ──────────────────────
        // In Mode B the note DURATION is Gate 1's width, NOT an internal note-length countdown.
        // The controller passes a neutral noteVal, so triggerNote (called by executeStep below)
        // would arm a MULTI-STEP hold. That hold makes executeStep's MidNote early-return
        // (holdRemain >= 1 || gatePulseRemain > 0, ~line 426) SWALLOW the next gate rise without
        // re-rolling rest/legato -> "every note a long held note; rest/legato have no effect".
        // gatePulseRemain only decays on the internal CLOCK pulse (tickPulse), which is async to
        // the external gate rate, so it cannot be relied on to clear on its own. Explicitly clear
        // the internal countdown HERE -- AFTER wasHeldMono/hadMonoTail were captured (so a genuine
        // legato still sees the previous note as sounding: wasHeldMono stays true across gates,
        // reducing legato to the leading-edge prevSlur MODEL 1; a REST leaves gateHeld=false so the
        // next note reads wasHeldMono=false and cannot connect into the rest) and BEFORE executeStep
        // (so the MidNote guard can't early-return). executeStep re-arms on its own articulation, so
        // this only defeats the swallow; the actual gate width comes from Gate 1 (see generateOutputs).
        // Confined to Mode B -- this is executeModeB; executeStep itself stays mode-agnostic.
        gs.holdRemain = 0.f;     gs.gatePulseRemain = -1;
        gsStep.holdRemain = 0.f; gsStep.gatePulseRemain = -1;

        result = executeStep(nvIdx, r_rest, r_legato, r_accent, r_qmix, input, wasHeldMono, hadMonoTail);
        result.stepped = true;
        result.wrapped = wrapped;
        lastStepResult = result;   // re-sync wrapped/stepped (executeStep set lastStepResult before they were known)
    }

    prevGate1High = gate1High;
    return result;
}

// ── Mode B + subGate (Gate 3) subdivision ─────────────────────────────────────
// subGate (Gate 3) is the fine-grid clock; the main gate (gate1 in Mode B, gate2 in Mode D)
// is the note-event stream.  At each subGate onset the playhead advances; where the main gate
// is HIGH, executeStep shapes the sub-cell (rest/legato/accent + all pitch lanes draw, Tie
// emergent from pitch equality — ratchet default).  Where the main gate is LOW (gap), the
// playhead still advances but no note shapes (forced Rest).  The two tie scopes — intra-gate
// (tie across subGate cells within one main gate) and inter-gate (slur across a main-gate
// boundary) — are BOTH handled by executeStep's existing wasHeld/prevSlur legato machinery;
// no forced re-articulation at a coincident main-gate + subGate edge (the spec's TRAP).
// See GATE_SUBDIVISION_STEP_GATE.md §"Two edge streams" + §"TWO tie scopes".
StepResult SequencerEngine::executeModeBSubdivided(bool mainGateRise, bool mainGateHigh, bool subGateRise,
                                                    float noteVal,
                                                    const PatternInput& input,
                                                    bool ghostRise, bool ghostHigh, int dir) {
    lastNoteVal_ = noteVal;
    // Phase A: voices[0] (V1) is populated by the controller (updatePatternInput).
    resetActivatedPolyVoices_();  // Phase B: reset newly-activated voices' stale gs state
    StepResult result;
    // Any of the three edge streams advances the playhead + shapes a step:
    //   mainGateRise (main onset), subGateRise (ratchet, in-gate), ghostRise (ghost, in-gap).
    // The module layer ensures ratchet fires only in-gate and ghost only in-gap; the engine is
    // region-agnostic — executeStep's wasHeld/prevSlur handle intra-gate, inter-gate, AND
    // ghost<->main legato uniformly (the leading-edge model composes across all boundaries).
    const bool anyEdge = mainGateRise || subGateRise || ghostRise;
    if (muted || !anyEdge) return result;
    (void)mainGateHigh; (void)ghostHigh;   // engine is region-agnostic; IMPL 2b (caller) uses these for width

    // STAGE 3 (CC_PROMPT_GATE_STEP_ADVANCE_SPEC): the THREE-LEVEL advance hierarchy.
    // Each edge decides on its OWN level's threshold — a MAIN rise: the resolved
    // Variation probability; a RATCHET rise: the resolved ratchet-advance column (the
    // burst WALKS through the sequence vs STUTTERS on one step); a GHOST rise: the
    // resolved ghost-advance column (the sequence DRIFTS FORWARD in the gaps vs ghosts
    // that fill without moving the playhead). ONE PLAYHEAD (the spec's constraint):
    // exactly ONE advance-or-repeat per edge event — the regions are exclusive (ratchet
    // in-gate, ghost in-gap), and a coincident main+ratchet rise IS the main onset (main
    // dominates: it is the event that starts the gate). p=1 everywhere is the GOLDEN PIN
    // (byte-identical to the pre-feature unconditional advance); REPEAT moves nothing
    // (the corrected held semantics — the step-addressed data re-outputs itself, no
    // re-draw branch exists).
    bool wrapped = false;
    if (!started()) {
        wrapped = advancePlayhead(dir);   // the seed: initialization, not a motion decision (no draw)
    } else {
        const int advLevel = mainGateRise ? -1
                           : (subGateRise ? dotModular::SubgateKnobs::RATCHET
                                          : dotModular::SubgateKnobs::GHOST);
        // REVERSE MODE: mirror the decision once, here. The subgate ratchet and ghost streams
    // walk the SHARED playhead through the fold and advancePlayhead below, both of which key
    // off `adv` — so mirroring it is what makes the ratchet advance -1 and the ghost in-gap
    // read look the other way, without either stream carrying its own reverse logic.
    const dotModular::StepAdvance::Decision adv = dotModular::StepAdvance::mirror(
        decideStepAdvance_(VoiceResolver::mono(), advLevel, scanOfsV_[0]), dir);
        // FORWARD advances; BACKWARD (Stage 2 bipolar — a negative threshold at ANY
        // level: the bipolar main through follow-main, or a bipolar mod delta into
        // the level's ADVANCE jack) walks the SHARED playhead backward with wrap
        // (advancePlayhead's reverse traversal — ONE PLAYHEAD, the direction set by
        // the last event that advanced); REPEAT moves nothing (the held semantics —
        // the step-addressed data re-outputs itself, no re-draw branch).
        // PER-VOICE STEP-ADVANCE (the WANDER fix — the every-lane principle): the
        // fold decides per voice at THIS level's threshold (its own
        // subRes[level][ADVANCE] — the poly ADVANCE columns' consumer) on its OWN
        // window draw, before the transport call; the threshold source is the
        // resolver-resolved store, exactly rest/legato's pattern.
        std::array<int8_t, kVoiceSlots> motionV{};
        const bool anyVoiceMoved = foldPerVoiceAdvance_(advLevel, /*perVoiceScan=*/true, adv, motionV.data());
        if (adv == dotModular::StepAdvance::FORWARD)
            wrapped = advancePlayhead(+1, motionV.data());     // resets the scan
        else if (adv == dotModular::StepAdvance::BACKWARD)
            wrapped = advancePlayhead(-1, motionV.data());      // resets the scan
        else {
            // (CC_PROMPT_VARIATION_CENTRE) the resolved mono p threads in: at the
            // centre (|p| <= eps) scanHoldFor_ self-gates — HOLD with NO scan.
            scanHoldFor_(VoiceResolver::mono());   // HELD: scan the window forward (the freeze fix)
            if (anyVoiceMoved)
                recomputeLaneTicks(motionV.data());            // the clock held; diverged voices refresh
        }
    }

    // Boundary interrupt (same as executeModeA/B): clear held gate at wrap so every lap
    // starts fresh.  Applied before wasHeld capture, mono + poly.
    if (wrapped && boundaryInterrupt) {
        gs.gateHeld = false; gs.holdRemain = 0.f; gs.slurForward = false;
        gsStep.gateHeld = false; gsStep.holdRemain = 0.f;
        for (int i = 1; i <= numPolyVoices; ++i) {
            const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
            voices[vs].gs.gateHeld = false; voices[vs].gs.holdRemain = 0.f;
            voices[vs].gs.slurForward = false; voices[vs].participating = false;
            voices[vs].gsStep.gateHeld = false; voices[vs].gsStep.holdRemain = 0.f;
        }
    }

    const VoiceSlot monoSlot = VoiceResolver::mono();   // the mono ROLE, typed (was the bare [0])
    float r_rest   = pe.warpRow(monoSlot, LaneId{PL_REST})[getRhythmStep()];
    float r_legato = pe.warpRow(monoSlot, LaneId{PL_LEGATO})[getLegatoStep()];
    float r_accent = pe.warpRow(monoSlot, LaneId{PL_ACCENT})[getAccentStep()];
    float r_qmix   = pe.warpRow(monoSlot, LaneId{PL_QMIX})[getQmixStep()];

    // Mode B nullification: the note DURATION is the main gate's width, not an internal
    // note-length.  NV_GATE_NULLIFY (a 1-step value) so the internal countdown does not
    // govern — the NAMED sentinel, immune to table reordering.
    int nvIdx = NV_GATE_NULLIFY;

    float prevHold = gs.holdRemain;
    wasHeldMono = gs.gateHeld || (prevHold > 0.0001f);
    gs.tick();
    gsStep.tick();
    hadMonoTail = (prevHold > 0.0001f && prevHold < 0.999f);

    for (int i = 1; i <= numPolyVoices; ++i) {
        const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
        wasHeldPolyPrev[i] = voices[vs].gs.gateHeld || (voices[vs].gs.holdRemain > 0.0001f);
        float ph = voices[vs].gs.holdRemain;
        voices[vs].gs.tick();
        voices[vs].gsStep.tick();
        hadPolyTail[i] = (ph > 0.0001f && ph < 0.999f);
    }

    // Nullify the internal note-length countdown (Mode B): the gate width comes from the
    // main gate (driven by the module layer's IMPL 2b), not holdRemain/gatePulseRemain.
    gs.holdRemain = 0.f;     gs.gatePulseRemain = -1;
    gsStep.holdRemain = 0.f; gsStep.gatePulseRemain = -1;

    // GHOST CANDIDACY (CC_PROMPT_STEP_ADVANCE_FIX_DRAW_SOURCE, the companion change):
    // there is NO separate candidacy gate anymore — the old variation-strand gate
    // (r_vary >= variationRateProb) is DELETED, and a ghost cell's existence IS its
    // SUBGATE REST decision below: executeStep (called with level GHOST) rolls the
    // rest lane against subRes[GHOST][REST] (or the main restProb un-primed) — ONE
    // rest authority per cell, no double silencing, no candidacy gate on top. This is
    // what frees r_vary (now consumed ONLY by the advance decision) — the freeing is
    // CAUSED by this move, not incidental.
    // REST<->SLUR (CC_PROMPT_SUBGATE_REST_SLUR_CONSISTENT, verified by the R-SLUR
    // suite): a rested ghost follows the SHARED rest branch's flag law —
    // generatedRestBeatsLegato ON (default): the rest cancels the slur (N+1 silent,
    // the chain ends); OFF: slurSuppressesRest bridges it (the ghost plays Legato/
    // Tie, the chain survives) — EXACTLY a rested main step. One flag, one logic,
    // every level (nothing subgate-specific is hardcoded here).
    // A main or ratchet onset ends any sustaining ghost (the ghost only lives in the gap).
    if (mainGateRise || subGateRise) ghostActive = false;

    // Shape this step.  A main onset, a ratchet sub-cell, or a ghost candidate all run executeStep —
    // rest/legato/accent + all pitch lanes draw, Tie/Legato emergent from pitch equality.  wasHeldMono
    // + prevSlur carry the predecessor state across ALL boundary types (intra-gate, inter-gate,
    // ghost<->main) — the leading-edge model composes, so legato flows both ways with no special
    // case (the spec's TRAP).  The gate width comes from whichever external gate is high (main or
    // ghost) via the module-layer IMPL 2b.
    result = executeStep(nvIdx, r_rest, r_legato, r_accent,
                         r_qmix, input, wasHeldMono, hadMonoTail,
                         ghostRise ? dotModular::SubgateKnobs::GHOST
                                   : (subGateRise ? dotModular::SubgateKnobs::RATCHET : -1));
    // POLY SUBGATE LEVEL: hand the cascade the same edge level (consumed + cleared
    // by executePolyVoices at entry; the controller calls it once per block after
    // the mode exec).
    polySubLevel_ = ghostRise ? dotModular::SubgateKnobs::GHOST
                              : (subGateRise ? dotModular::SubgateKnobs::RATCHET : -1);
    // The sustain latch, by the SHARED branch's outcome: a ghost that played
    // (decision != Rest — including the generatedRestBeatsLegato-OFF bridged
    // Legato/Tie) sustains; a rested one (ON) does not. One flag, one logic,
    // every level.
    if (ghostRise) ghostActive = (result.decision != MonoDecision::Rest);
    result.stepped = true;
    result.wrapped = wrapped;
    lastStepResult = result;   // re-sync (executeStep set lastStepResult before wrapped/stepped)
    return result;
}

// ── Poly voice execution ──────────────────────────────────────────────────────
//
// Rules (see design doc):
//   MidNote  — mono note still in progress; poly ticks its hold and returns.
//   Rest     — mono rested; poly cannot initiate a new note this step.
//   Tie      — mono held the same pitch; poly voices that are sounding extend
//              their own hold.  Voices already at rest remain silent.
//   Legato / LegatoMax / NewNote — mono played something new; each poly voice
//              independently rolls its own rest probability then draws its
//              own pitch (legacy note). Gate type (retrigger vs slide)
//              follows mono's decision.  Within the legato zone a poly-internal
//              tie still emerges naturally when the voice's random pitch
//              matches its own previous semitone.

// Stage 2a: refresh ONE cell of polyRandom at step advance, using the cached spread
// from the last control-rate sync(). If the lane's lock axis is not live, return without
// writing (frozen value persists — same as the old loop skipping when locked).
void SequencerEngine::refreshPolyRandomCell(VoiceSlot voice, LaneId engLane, int step) {
    // Which lock axis this lane rides — the ONE partition (CA2), with a compile-time
    // completeness proof in PatternEngine.hpp. The hand-switch this replaces had a
    // `default: return` that silently skipped any lane nobody had added to it.
    if (engLane.l < 0 || engLane.l >= PL_LANES) return;   // out of range, not unmapped
    const bool live = pe.spreadAxisLive(PatternEngine::spreadAxisOf(engLane.l));
    if (!pe.cachedSpreadInitialized || !live) return;   // not yet cached or frozen — leave existing value
    // VAR/LEG equal footing: this reader is generic over all 7 lanes, so a lane no
    // publisher wrote would silently apply amount 0 — which is exactly what happened to
    // VARIATION and LEGATO on the poly voices in MACRO_SOLE. Report it once instead.
    if (!pe.polySpreadWritten(voice.v, engLane.l)) pe.polySpreadUnwritten = true;
    pe.polyRandom(voice, engLane)[step & (kMaskRing - 1)] =
        redDot::SpreadInterp::applyPoly(pe, engLane.l, voice.v, step & (kMaskRing - 1),
                                        pe.cachedPolySpread[voice.v][engLane.l]);
    // Warp mirror (CC_PROMPT_03/05): this cell of random_ just moved — refresh exactly
    // that mirror cell so the next warpRow read (the same call sequence in
    // executePolyVoice) sees the effective w-mixture of the CURRENT value. One
    // warpedValue eval per step per lane; no-op without a bank.
    pe.rebuildWarpMirrorCell(voice.v, engLane.l, step & (kMaskRing - 1));
}

// Phase B (see the header): reset newly-activated voices' stale gs state. Definition
// lives here (not inline in the header) because the loop MINTS VoiceSlots — the
// header cannot include VoiceResolver.hpp (engine include cycle).
void SequencerEngine::resetActivatedPolyVoices_() {
    if (numPolyVoices > prevNumPolyVoices_) {
        for (int i = prevNumPolyVoices_ + 1; i <= numPolyVoices && i < kVoiceSlots; ++i) {
            const VoiceSlot vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
            voices[vs].gs.gateHeld = false;
            voices[vs].gs.holdRemain = 0.f;
            voices[vs].gs.slurForward = false;
            voices[vs].gs.gatePulseRemain = -1;
            voices[vs].gsStep.gateHeld = false;
            voices[vs].gsStep.holdRemain = 0.f;
            voices[vs].gsStep.gatePulseRemain = -1;
            voices[vs].participating = false;
            // PER-VOICE STEP-ADVANCE (Stage 1): a (re-)activated voice re-enters at
            // the macro position — no stale offset/scan from a previous activation
            // (the locked build never moves them; Stage 2's divergence makes this
            // live). Indexed by the voice slot, like laneTickV_.
            advanceOffset_[i] = 0;
            scanOfsV_[i] = 0;
        }
    }
    pe.syncPolyVoiceCount();  // Voice-count opt: fill delta voices' z in cache on increase
    prevNumPolyVoices_ = numPolyVoices;
}

// R-2 seam (RHYTHM_DECISION_MANAGER_PLAN §2.3): the mono voice as PARENT. The step's decision
// + note length (lastStepResult — written by executeStep, read-only from here on), the live
// mono gate (gs.gateHeld), and the pre-tick captures wasHeldMono/hadMonoTail (the "still
// sounding" read the executors made before ticking). The byte-identity gate for every
// Stage-R commit: test_rhythm_decision_differential.
ParentView SequencerEngine::monoParentView() const {
    // F-4 (D5): the mono's ghost event is its OWN stream latch (ghostActive, §8 — the mono
    // ghost machinery is the mono's own articulation; D7's drive bounds its audibility). At
    // the moment executePolyVoices reads this view, ghostActive is exactly "the mono's
    // this-edge onset was a played ghost": latched at the ghost rise (executeModeBSubdivided),
    // cleared at every main/ratchet onset BEFORE the cascade runs.
    return ParentView{ lastStepResult.decision, lastStepResult.nvIdx,
                       gs.gateHeld, wasHeldMono, hadMonoTail, ghostActive };
}

// ── F-1: the per-container view (RHYTHM_DECISION_MANAGER_PLAN §3.1) ─────────────────
// u is a STORAGE slot (0 = V1 … 15 = V16). Slot 0 is the mono voice — the R-2 producer,
// unchanged. Slots 1..15 are poly containers: the verdict + drawn length their own cascade
// captured THIS edge (polyVerdict_/polyNv_), the gate state read live from their VoiceBank
// slice (the same four scalars V1 exposes, per container).
// F-2 NOTE (supersedes the F-1 caveat): executePolyVoices visits voices in the MATERIALIZED
// topological order (rdm.materializeIfStale() at the top of the visit; the graph-change
// boundaries are the publish point per block and the edge visit itself). Every container —
// upward (u < v) or DOWNWARD (u > v) — has therefore already executed when its child runs, and
// containerView reads THIS-edge captures EVERYWHERE. The F-1 slot-order staleness (a higher-slot
// container read one edge stale) no longer exists; the forest suite's downward-edge row pins
// the fresh-read behavior via double-run determinism.
ParentView SequencerEngine::containerView(int u) const {
    if (u <= 0) return monoParentView();
    if (u >= kVoiceSlots) return ParentView{};     // defensive: fail-closed neutral view
    const VoiceSlot us = VoiceResolver::slot(u + 1);
    // F-4 (D5): the container's ghost event rides the view (the capture its own cascade wrote
    // this edge — the polyGhostOnset_ discipline) so a child's decideMask fold can require
    // every onsetting container to be ghosting (the ghost-cell ∀). Topo order guarantees the
    // capture is THIS-edge fresh (the same guarantee the verdict/length captures ride).
    return ParentView{ polyVerdict_[u], polyNv_[u],
                       voices[us].gs.gateHeld, wasHeldPolyPrev[u], hadPolyTail[u],
                       polyGhostOnset_[u] };
}

void SequencerEngine::executePolyVoice(VoiceSlot voiceIdx, const PatternInput& input, bool wasHeldPoly, bool hadPolyTail, int subLevel) {
    PolyVoice& v = voices[voiceIdx];
    // SUBGATE TIER (CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC): the voice's own three-way
    // thresholds at THIS edge's level (−1 = main — the main probs verbatim, the
    // pre-subgate behaviour). BYTE-IDENTITY: nothing authored ⟹ subRes == the main
    // values exactly. Same scope line as the mono path: the variation-strand gates
    // (ghost placement below) stay on the main lane; the ADVANCE columns have NO poly
    // consumer — the playhead is singular (ONE PLAYHEAD, the spec's law), the advance
    // decision is mono-only (decideStepAdvance_, V1's row), so this voice's ADVANCE
    // cell stays resolved + stored (a per-voice playhead is Stage-4/atom territory).
    namespace SK = dotModular::SubgateKnobs;
    const float restTh = (subLevel >= 0 && v.subResLive) ? v.subRes[subLevel][SK::REST]   : v.restProb;
    const float legTh  = (subLevel >= 0 && v.subResLive) ? v.subRes[subLevel][SK::LEGATO] : v.legatoProb;
    const float accTh  = (subLevel >= 0 && v.subResLive) ? v.subRes[subLevel][SK::ACCENT] : v.accentProb;
    // F-1 (plan §3.1): the fold runs over the REAL containment graph. parentsOf(v) reads the
    // staged containmentParents (MonsoonSandsManager::processDNA stages it every block; a
    // zero row is an uncontained voice). An EMPTY mask is a FREE voice (D2/R2): the
    // self-rooted tuple E(v) = Own(v) — the voice's own window drives its onset cadence
    // (mono's MidNote-guard predicate), its own rest draw thins it, its own slur commitment
    // slides it. A non-empty mask folds the per-container views (containerView); the star
    // graph (bit 0 only) reduces to the R-2 mono view exactly — the branches below are
    // unchanged by F-1 for every graph shape.
    const uint16_t parents = rdm.parentsOf(voiceIdx.v);
    const RhythmDecision rd = parents
        ? rdm.decideMask(parents, [this](int u) { return containerView(u); })
        : RhythmDecisionCore::freeDecision(
              (v.gs.holdRemain >= 1.f) || (v.gs.gatePulseRemain > 0),   // mono's MidNote guard
              v.gs.slurForward,
              wasHeldPoly || hadPolyTail);
    // F-4 (D5): the ghost-placed-onset capture — default NO ghost event this edge; the play
    // path below overwrites it when this onset was ghost-placed (the polyVerdict_ discipline:
    // every executed edge writes, children read THIS-edge truth). A rested/rested-ghost/
    // landing/mid-hold edge leaves it false — none of those host a child ghost cell.
    polyGhostOnset_[voiceIdx.v] = false;
    const bool inGhostCell = rd.ghostCell;   // F-4 (D5): read once, used by the placement
                                             // block and the play capture (the block may
                                             // return early on the rested-ghost path).
    // Stage 2a: refresh VARIATION cell before nvIdxForVoice reads it (nvIdxForVoice
    // reads the uniform via pe.warpRow at the voice's variation step to pick the note length).
    refreshPolyRandomCell(voiceIdx, LaneId{PL_VARIATION}, polyLaneStep(LaneId{PL_VARIATION}, voiceIdx));
    // Stage 2: this voice's note length. Identical to lastStepResult.nvIdx when the voice's VAR
    // LOR is identity. Clamped so the voice can never hold past
    // mono's next event — articulation is subtractive.
    const int nvV = nvIdxForVoice(voiceIdx, input);
    // F-1 capture: this voice's drawn window this edge — the C3 ceiling its children clamp
    // against (containerView reads polyNv_). Captured before the branches; the value is the
    // own draw under the parents' ceiling, exactly what nvIdxForVoice returned.
    polyNv_[voiceIdx.v] = nvV;

    // Start Detection (C1): the tuple's mayOnset — a new note/retrigger on NewNote, or a
    // Legato shift from a dead state (low gate and no tail); Stage F folds the union (D3).
    if (rd.mayOnset) {
        // This is the decision point for this entire mono gate.
        // Each strand indexes with ITS OWN lane LOR (rest/melody/octave).
        // Per-voice tick (inherits mono's per-lane direction) so a reversed mono lane reverses
        // this voice's read on the same lane.
        // (C0 FAMILY 2) each lane's L/O/R feeds come from the lane chokepoint — the
        // same values the raw polyLenE/polyOffE/polyRotE reads returned.
        int rstL, rstO, rstR; LaneDir rstD;
        effectiveLaneLor(voiceIdx, LaneId{PL_REST}, rstL, rstO, rstR, rstD);
        int melL, melO, melR; LaneDir melD;
        effectiveLaneLor(voiceIdx, LaneId{PL_MELODY}, melL, melO, melR, melD);
        int octL, octO, octR; LaneDir octD;
        effectiveLaneLor(voiceIdx, LaneId{PL_OCTAVE}, octL, octO, octR, octD);
        int restIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_REST}),   rstL, rstO, rstR);
        int melIdx  = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_MELODY}), melL, melO, melR);
        int octIdx  = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_OCTAVE}), octL, octO, octR);
        refreshPolyRandomCell(voiceIdx, LaneId{PL_REST}, restIdx);
        float r_rest = pe.warpRow(voiceIdx, LaneId{PL_REST})[restIdx];

        // ── Phase 5: per-voice ghost placement (§398/§227; F-4 = plan §3.3's D5 forest form) ──
        // At a GHOST CELL of the containers (rd.ghostCell: every ONSETTING container is itself
        // ghosting this edge), each poly voice rolls its OWN variation to decide if it ghosts
        // HERE. A voice whose variation does not pass is a RESTED GHOST — transparent (silent;
        // the slur passes through it, §458), not part of the chain.
        //
        // F-4 DE-PRIVILEGING (the "mono not special" objective, D5 RULED "agree
        // intersection"): this block keyed on the GLOBAL mono latch (engine.ghostActive) —
        // exact on the star (every voice's container IS the mono), wrong under a forest (a
        // voice under V2 would ghost-ride V1's stream). The key is now the RDM's ghostCell:
        // the containers' own ghost events (ParentView::ghostEvent — the mono's stream latch
        // for slot 0, the child's polyGhostOnset_ capture for poly containers), folded as
        // "every onsetting container is ghosting". Candidacy is UNCHANGED (D5): the voice's
        // OWN variation draw at its own VAR step. Delegated voices read mono's VAR cell (D6
        // RULED: the delegated default keeps reading the root's cell — the draw production is
        // not the decision structure) → the shared ghost rhythm (+1 correlation) rides the
        // DEFAULT delegation, not the graph; Local-East voices read their own East VARIATION
        // LOR step = independent placement (0). The graded [-1,+1] copula correlation is a
        // future refinement (variation is not yet a spread lane); this is the per-voice read
        // the doc says "already exists, just not read by anything today" (§227).
        // The ghost note's EXTENT is the landed C5 intersection (the per-sample drive — the
        // audibility bound: every container's fused envelope must hold the note open; a
        // container's ghost holds its own gate high via its ghost/ghost-placed-note term).
        // GHOST CANDIDACY (the companion change, poly side): the variation-strand
        // gate is DELETED — the voice's ghost cell plays iff its rest decision
        // passes (restTh below = subRes[GHOST][REST] when primed), the ONE rest
        // authority. REST<->SLUR: the SHARED branch's flag law applies here too —
        // generatedRestBeatsLegato ON: the rested ghost is transparent (silent,
        // not part of the chain); OFF + a slur reaching: the rest is suppressed
        // and the voice plays Legato/Tie (uniform with main + mono).

        if (r_rest < restTh) {
            // Decide to Rest: Stick with it until mono gate drops. No accent while resting.
            v.accented = false;
            if (v.gs.holdRemain > 0.0001f) v.gs.gateHeld = true; // allow previous note tail to finish
            else { v.gs.gateHeld = false; v.gsStep.gateHeld = false; }  // STEP: mirror rest close
            // Rule 2: a resting voice starts no note, so it commits no forward slur, and it
            // is NOT part of this chain — landings must skip it (distinct from an opted-out
            // voice whose gate merely closed).
            v.gs.slurForward = false; v.participating = false;
            v.gs.slurMember = false;   // SLEG: a resting voice is not part of a slur
            polyVerdict_[voiceIdx.v] = MonoDecision::Rest;   // F-1: a rest closes the children
            return;
        }
        
        // Decide to Play: Draw pitch and follow mono's triggering behavior.
        int sem = 0;
        // QMIX per-voice source-select (mirrors the mono path at executeStep), CA-routed downstream of
        // Change Alley. Per QMIX_LANE_PARITY §"The blend" BOTH operands + the threshold are CA outputs:
        //   • THRESHOLD  — r_qmix_voice is drawn from warpRow(v, PL_QMIX), which is ALREADY
        //     scattered by the green qmixSrc plane: remapSlewedByPins remaps slewedPolyQmix by
        //     caSrcRow(row, STRAND_QMIX) → caQmixSrc, so this voice thresholds on the CA-selected
        //     SOURCE voice's q-mix probability. No extra caQmixSrc indexing here (would double-permute).
        //   • INPUT-CV operand — routed inside voicePitch via caInputCvSrcRow (CA melody plane), so a
        //     voice can quantise another voice's input line.
        //   • GENERATED operand — melody+octave draw (also CA-remapped), unchanged.
        //   r_qmix_voice >= voice's qmixLevel → use GENERATED (mode-A pitch for this voice).
        //   otherwise                         → use CA-routed quantised external CV.
        // Level scales the probability; qmixSrc scatters WHICH voice's q-mix. Identity qmixSrc + level 0
        // → always GENERATED, level 1 → always quantised input (the knob reads as before at identity).
        // qmixUseGenerated is only ever true in quantiser modes (voicePitch gates forceGenerated on
        // quantiserPitchSource); outside them it's inert and byte-identical to the legacy poly path.
        // POLARITY (§29): 0 = generated, 1 = quantised (draw crosses upward: r >= level → generated).
        // (C0 FAMILY 2) the qmix L/O/R feeds come from the lane chokepoint.
        // (CC_PROMPT_POLY_LEGATO_QUANTISER) the ONE pitch-draw law — the q-mix
        // sequence + voicePitch, verbatim (qmixAlways: the onset's QMIX refresh is
        // UNCONDITIONAL, byte-identical to the shipped sequence). See polyPitchDraw.
        const PolyPitchDraw ppd = polyPitchDraw(voiceIdx, input, v, melIdx, octIdx, /*qmixAlways=*/true);
        sem = ppd.sem;
        const bool isQuant = ppd.isQuant;   // FADER_SEQ_QUANT_COLOURS (green flash)
        float pitchV = ppd.pitchV;
        // Accent as a poly lane (modelled after rest): this voice draws its OWN accent at
        // its own accent LOR and compares to its own accentProb — not shared from mono.
        // (C0 FAMILY 2) the accent L/O/R feeds come from the lane chokepoint.
        int acL, acO, acR; LaneDir acD;
        effectiveLaneLor(voiceIdx, LaneId{PL_ACCENT}, acL, acO, acR, acD);
        int accIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_ACCENT}), acL, acO, acR);
        refreshPolyRandomCell(voiceIdx, LaneId{PL_ACCENT}, accIdx);
        v.accented = (pe.warpRow(voiceIdx, LaneId{PL_ACCENT})[accIdx] < accTh);
        // (CC_PROMPT_POLY_TIE_EMERGENT, Rodney's ruling 2026-11-22; then the collapse)
        // the onset-path JOIN is the same ONE call: continueNote derives the label
        // against the voice's OWN held pitch and always writes the drawn pitch.
        bool onsetTie = false;
        if (rd.gateType == MonoDecision::NewNote)
            v.gs.triggerNote(pitchV, sem, nvV, isQuant);
        else if (wasHeldPoly || hadPolyTail) {
            // Mono is slurring/tying and THIS poly voice had a held predecessor →
            // derive against the voice's own held pitch.
            onsetTie = (v.gs.continueNote(pitchV, sem, nvV, /*wasHeld=*/true, isQuant)
                        == GateState::NoteType::Tie);
        }
        else
            // Mono slurs but this poly voice had NO held gate (it was resting/silent on its
            // previous played step) — sliding would produce an isolated Legato cell (teal note
            // with no predecessor on this lane), the poly analogue of the mono isolated-teal
            // bug. Trigger a fresh note instead. (Direction-independent; surfaced in reverse
            // mode but present forward too.)
            v.gs.triggerNote(pitchV, sem, nvV, isQuant);
        // STEP: every played onset re-strikes (un-fused) at the pitch just drawn — on a
        // tie that IS the held pitch (within kPitchEps, and now stored).
        v.gsStep.triggerNote(pitchV, sem, nvV, isQuant);
        // F-1 capture: what this onset WAS — a fresh trigger (NewNote), a true tie to a
        // held state (Tie), or a real slide (Legato). Children fold this as the
        // container's verdict (D4: an onsetting container names the opportunity type).
        polyVerdict_[voiceIdx.v] = (rd.gateType != MonoDecision::NewNote && (wasHeldPoly || hadPolyTail))
                                       ? (onsetTie ? MonoDecision::Tie : MonoDecision::Legato)
                                       : MonoDecision::NewNote;
        // F-4 (D5): this onset was ghost-placed (the voice PLAYED at a ghost cell of its
        // containers) — the ghost event its children will fold. A ghost-placed note that
        // SLID (the container's verdict was a Legato-from-dead offer) is still a ghost-cell
        // note: the event is "this note lives inside the containers' ghost cell", not "this
        // note re-struck". The rested-ghost / rest / landing / mid-hold paths leave the
        // top-of-edge false above.
        polyGhostOnset_[voiceIdx.v] = inGhostCell;

        // ── Rule 2 LEAD (per-voice leading-edge slur roll) ────────────────────────────────
        // Mirror mono's LEAD commitment (executeStep), per voice: this note commits to slur its
        // gate forward into the NEXT note iff its OWN legato draw fires. The draw reads the
        // legato strand at THIS voice's cell (polyLaneStep → always this voice's own cell
        // (default) so it matches V1, own cell when Local East). Phase A: the THRESHOLD is
        // per-voice (v.legatoProb, with the mono slot legatoProb = V1 threshold); mono/V1 reads
        // the same voice-0 cell. Rolled here at the leading edge and consumed at the NEXT landing
        // (v.gs.slurForward → prevSlur). Delegated voices read V1's legato cell → their slur
        // matches V1's; Local-East voices read their own.
        // NOTE: this ROLLS the commitment; the poly landing consumes it (Rule 2 CONSUME below).
        {
            // This voice played at the chain onset → it is part of the chain for its life.
            v.participating = true;
            bool leStartingV = (rd.gateType == MonoDecision::NewNote)
                            || (rd.gateType == MonoDecision::Legato)
                            || (rd.gateType == MonoDecision::LegatoMax)
                            || (rd.gateType == MonoDecision::Tie);
            int legIdx = polyLaneStep(LaneId{PL_LEGATO}, voiceIdx);
            refreshPolyRandomCell(voiceIdx, LaneId{PL_LEGATO}, legIdx);
            float r_polyLegato = pe.warpRow(voiceIdx, LaneId{PL_LEGATO})[legIdx];
            v.gs.slurForward = leStartingV
                             && noteCanLeadLegato(nvV)
                             && (legTh >= 0.999f || r_polyLegato < legTh);
            v.gs.slurMember = v.gs.slurForward;   // SLEG: onset member iff it leads a slur
#if RULE2_DEBUG
            // (C0 FAMILY 2) the logged LOR reads through the lane chokepoint — same values.
            int lgL, lgO, lgR; LaneDir lgD;
            effectiveLaneLor(voiceIdx, LaneId{PL_LEGATO}, lgL, lgO, lgR, lgD);
            INFO("[R2 roll ] v=%2d step=%3lld LE=%d legCell=%2d monoCell=%2d legLOR=(%2d,%2d,%2d) "
                 "r=%.3f prob=%.3f nvV=%d canLead=%d -> slur=%d",
                voiceIdx.v, (long long)pos_.phaseClock(transportTick_), 1,   // (varlegDelegated deleted: VAR/LEG always read their own position now)
                polyLaneStep(LaneId{PL_LEGATO}, voiceIdx), getLegatoStep(),
                lgL,
                lgO,
                lgR,
                r_polyLegato, voices[VoiceResolver::mono()].legatoProb, nvV, (int)noteCanLeadLegato(nvV),
                (int)v.gs.slurForward);
#endif
        }
        return;
    }

    // If mono is Sustaining or Resting, poly must stick to its current role.
    if (rd.forcedRest) {   // C2: a container rested → force-close, no draws
        v.gs.gateHeld = false;
        v.gsStep.gateHeld = false;   // STEP: mirror mono rest
        v.gs.slurMember = false;     // SLEG: mono rested
        v.participating = false;   // Rule 2: mono rested → the chain ends for this voice.
        polyVerdict_[voiceIdx.v] = MonoDecision::Rest;   // F-1: the rest propagates to children
    } else {
        // A LANDING = mono connects at this edge (Legato / LegatoMax / Tie). MidNote is a
        // mid-hold, not an onset edge, so it never consumes or rolls a slur.
        const bool monoConnectLanding = (rd.gateType == MonoDecision::Legato)
                                      || (rd.gateType == MonoDecision::LegatoMax)
                                      || (rd.gateType == MonoDecision::Tie);

        if (monoConnectLanding) {
            // ── Rule 2 CONSUME (per-voice landing) ────────────────────────────────────────
            // A participating voice decides its OWN connect at this edge from its OWN prevSlur
            // (committed at its previous onset): prevSlur → connect (slide/extend, tracking mono's
            // articulation shape); else RE-ARTICULATE a fresh note (clamped ≤ mono via nvV). A
            // rester (participating==false) stays silent — this is why the latch is explicit, not
            // read off the gate (an opted-out voice whose short note closed is still in the chain).
            // Then re-roll this voice's forward commitment for the NEXT landing, exactly as mono
            // re-rolls at every sounding onset, so 3+ note chains carry forward per voice.
            if (!v.participating) {
                v.gs.gateHeld = false;   // rested at the onset → not part of this chain
                v.gsStep.gateHeld = false; v.gs.slurMember = false;   // STEP/SLEG mirror
                polyVerdict_[voiceIdx.v] = MonoDecision::Rest;   // F-1: silent at the landing
            } else {
                const bool prevSlur = v.gs.slurForward;
                // Mono invariant: "a slur can only connect to a still-sounding predecessor."
                // A participating voice whose short note already closed via the Stage-2 clamp
                // (gatePulseRemain hit 0 mid-step) is NOT still sounding at this edge, so it must
                // RE-ARTICULATE rather than connect — even though it remains in the chain
                // (participating). Without this guard, a short legato lead followed by a clamp gap
                // (the visible/audible "rest") would draw a false teal/violet continuation at the
                // next landing, because prevSlur (committed at the lead) is only cleared by a real
                // rest DECISION (line ~568), not by an early gate close. wasHeldPoly/hadPolyTail
                // here are the still-sounding read, made accurate by the MidNote re-assert fix
                // (line ~712) which keeps a clamped voice's gateHeld from sticking high.
                const bool stillSounding = wasHeldPoly || hadPolyTail;
                const bool connect = prevSlur && stillSounding;
#if RULE2_DEBUG
                INFO("[R2 land ] v=%2d step=%3lld LE=%d part=%d prevSlur=%d sound=%d -> %s",
                    voiceIdx.v, (long long)pos_.phaseClock(transportTick_), 1,   // (LE: varlegDelegated deleted — always local now)
                        (int)v.participating, (int)prevSlur, (int)stillSounding,
                    connect ? "CONNECT" : "REARTICULATE");
#endif
                // (CC_PROMPT_POLY_TIE_EMERGENT) TIE IS EMERGENT: mono's verdict no
                // longer names this voice's tie. On a landing EVERY participating
                // voice draws its OWN pitch through the one pitch-draw law, then
                // derives tie-vs-slide against ITS OWN held pitch. The old
                // `connect && isTie` freeze coupled every voice to a coincidence
                // in MONO's draw (a mono tie only happens when mono's own draw
                // happened to repeat its last degree).
                int melL, melO, melR; LaneDir melD;
                effectiveLaneLor(voiceIdx, LaneId{PL_MELODY}, melL, melO, melR, melD);
                int octL, octO, octR; LaneDir octD;
                effectiveLaneLor(voiceIdx, LaneId{PL_OCTAVE}, octL, octO, octR, octD);
                int melIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_MELODY}), melL, melO, melR);
                int octIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_OCTAVE}), octL, octO, octR);
                // (CC_PROMPT_POLY_LEGATO_QUANTISER) S1 — the ONE pitch-draw law (the q-mix
                // work only under quantiserPitchSource: outside quantiser modes this is
                // exactly today's genPitchLive call, the RNG guard).
                const PolyPitchDraw ppd = polyPitchDraw(voiceIdx, input, v, melIdx, octIdx, /*qmixAlways=*/false);
                int sem = ppd.sem;
                float pitchV = ppd.pitchV;
                if (connect) {
                    // THE ONE JOIN (keep chain accent): continueNote derives Tie (same
                    // degree AND octave → hold, extend) vs Legato (slide to the new draw).
                    const GateState::NoteType joined =
                        v.gs.continueNote(pitchV, sem, nvV, /*wasHeld=*/true, ppd.isQuant);
                    v.gsStep.triggerNote(pitchV, sem, nvV, ppd.isQuant);   // STEP: re-strike (un-fused)
                    polyVerdict_[voiceIdx.v] = (joined == GateState::NoteType::Tie)
                                                   ? MonoDecision::Tie      // F-1: an extend names Tie
                                                   : MonoDecision::Legato;  // F-1: a connect-slide
                } else {
                    // re-articulate: a fresh onset, so draw this voice's OWN accent (its accent
                    // LOR vs its own accentProb), exactly as the chain onset does — a re-struck
                    // note isn't stuck with the accent the chain opened on.
                    // (C0 FAMILY 2) the accent L/O/R feeds come from the lane chokepoint.
                    int acL, acO, acR; LaneDir acD;
                    effectiveLaneLor(voiceIdx, LaneId{PL_ACCENT}, acL, acO, acR, acD);
                    int accIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_ACCENT}), acL, acO, acR);
                    refreshPolyRandomCell(voiceIdx, LaneId{PL_ACCENT}, accIdx);
                    v.accented = (pe.warpRow(voiceIdx, LaneId{PL_ACCENT})[accIdx] < accTh);
                    v.gs.triggerNote(pitchV, sem, nvV, ppd.isQuant);                   // re-articulate
                    v.gsStep.triggerNote(pitchV, sem, nvV, ppd.isQuant);   // STEP: re-strike
                    polyVerdict_[voiceIdx.v] = MonoDecision::NewNote;   // F-1: a re-strike
                }
                // Re-roll the forward commitment for the NEXT landing (mirror mono's LEAD, per voice).
                { int legIdx2 = polyLaneStep(LaneId{PL_LEGATO}, voiceIdx);
                  refreshPolyRandomCell(voiceIdx, LaneId{PL_LEGATO}, legIdx2);
                float r_polyLegato = pe.warpRow(voiceIdx, LaneId{PL_LEGATO})[legIdx2];
                v.gs.slurForward = noteCanLeadLegato(nvV)
                                 && (legTh >= 0.999f || r_polyLegato < legTh);
                v.gs.slurMember = prevSlur || v.gs.slurForward;  // SLEG: continues OR leads
                }
            }
        } else {
            // ── MidNote hold path (mono is sustaining mid-note, not at a landing edge) ─────
            // Poly follows mono gate presence strictly IF it was already active ("in").
            if (rd.holdFollow && wasHeldPoly) {   // C4: the tuple's hold-follow; own armed window below
                if (rd.gateType == MonoDecision::Legato || rd.gateType == MonoDecision::LegatoMax
                    || rd.gateType == MonoDecision::Tie) {
                    // (CC_PROMPT_POLY_TIE_EMERGENT) the merged HELD arm: mono chose at
                    // this edge, so this voice draws its OWN pitch through the one
                    // pitch-draw law and derives tie-vs-slide against ITS OWN held
                    // pitch, exactly as S1 does (the old code keyed the arms on
                    // mono's verdict — a slide arm and a freeze arm). Poly tracks
                    // mono's articulation SHAPE, never mono's actual notes.
                    // STRUCTURALLY UNREACHABLE today: monoConnectLanding routed on
                    // the same const rd.gateType, so gateType can never be
                    // Legato/LegatoMax/Tie here — kept uniform per Rodney's
                    // 2026-11-22 ruling (correct if the routing ever changes).
                    // (C0 FAMILY 2) the mel/oct L/O/R feeds come from the lane chokepoint.
                    int melL, melO, melR; LaneDir melD;
                    effectiveLaneLor(voiceIdx, LaneId{PL_MELODY}, melL, melO, melR, melD);
                    int octL, octO, octR; LaneDir octD;
                    effectiveLaneLor(voiceIdx, LaneId{PL_OCTAVE}, octL, octO, octR, octD);
                    int melIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_MELODY}), melL, melO, melR);
                    int octIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_OCTAVE}), octL, octO, octR);
                    // (CC_PROMPT_POLY_LEGATO_QUANTISER) S2 — the ONE pitch-draw law (the same
                    // RNG guard: no QMIX work outside quantiser modes).
                    const PolyPitchDraw ppd = polyPitchDraw(voiceIdx, input, v, melIdx, octIdx, /*qmixAlways=*/false);
                    int sem = ppd.sem;
                    float pitchV = ppd.pitchV;
                    // THE ONE JOIN (wasHeldPoly is true by this arm's guard).
                    const GateState::NoteType joined =
                        v.gs.continueNote(pitchV, sem, nvV, wasHeldPoly, ppd.isQuant);
                    v.gsStep.triggerNote(pitchV, sem, nvV, ppd.isQuant); v.gs.slurMember = true;  // STEP/SLEG
                    polyVerdict_[voiceIdx.v] = (joined == GateState::NoteType::Tie)
                                                   ? MonoDecision::Tie      // F-1: a mid-hold extend
                                                   : MonoDecision::Legato;  // F-1: a mid-hold slide
                } else {
                    // MidNote: mono is HOLDING a note still sounding — nothing was chosen this step
                    // (the executeStep guard returned early). Poly follows mono's hold ONLY while THIS
                    // voice's own armed gate window is still open. Setting gateHeld=true unconditionally
                    // here would RE-OPEN a gate that tickPulse already closed (gatePulseRemain == -1) for
                    // a short/Stage-2-clamped voice — and since tickPulse only closes gates it armed
                    // (gatePulseRemain >= 0), that re-opened gate would stick high and pollute
                    // wasHeldPolyPrev at the next landing, producing a false teal/violet continuation
                    // after a rest. So keep the gate high only if the voice is genuinely still sounding;
                    // otherwise honour the length clamp and leave it released.
                    v.gs.gateHeld = (v.gs.gatePulseRemain >= 0) || (v.gs.holdRemain > 0.0001f);
                    polyVerdict_[voiceIdx.v] = MonoDecision::MidNote;   // F-1: a mid-hold, nothing chosen
                }
            } else {
                // Mono gate is low OR poly chose to rest for this current high cycle.
                v.gs.gateHeld = false;
                v.gsStep.gateHeld = false; v.gs.slurMember = false;  // STEP/SLEG mirror
                polyVerdict_[voiceIdx.v] = MonoDecision::Rest;   // F-1: gate closed, no onset offer
            }
        }
    }
}

// (CC_PROMPT_POLY_LEGATO_QUANTISER) THE ONE POLY PITCH-DRAW LAW — the onset path
// and the S1/S2/S3 sites (the committed slide + re-articulate, the mid-hold
// follow, the re-strike arm) all draw through this, so the four cannot drift
// again. Per draw: the q-mix sequence verbatim from the onset path (the SAME
// r_qmix_voice draw, the degree threshold v.qmixLevel, the octave threshold
// v.qmixOctResolved() — each axis keeps its own quantiser decision, the MIXED
// rows included), then voicePitch. qmixAlways: the ONSET path refreshes/draws
// QMIX unconditionally (byte-identical to its shipped sequence, including
// outside quantiser modes); S1-S3 pass false — their QMIX work happens only
// under quantiserPitchSource, so outside quantiser modes they reduce to EXACTLY
// today's sequence (the mel/oct refreshes + genPitchLive, no QMIX draw, no
// RNG/lane movement — the byte-identity guard: an unguarded QMIX refresh could
// shift RNG state with the quantiser off).
SequencerEngine::PolyPitchDraw SequencerEngine::polyPitchDraw(
        dotModular::VoiceSlot voiceIdx, const PatternInput& input, const PolyVoice& v,
        int melIdx, int octIdx, bool qmixAlways) {
    PolyPitchDraw out;
    if (quantiserPitchSource || qmixAlways) {
        // (C0 FAMILY 2) the qmix L/O/R feeds come from the lane chokepoint.
        int qmL, qmO, qmR; LaneDir qmD;
        effectiveLaneLor(voiceIdx, LaneId{PL_QMIX}, qmL, qmO, qmR, qmD);
        int qmixIdx = getStrandIdx(polyLaneTick(voiceIdx, LaneId{PL_QMIX}), qmL, qmO, qmR);
        refreshPolyRandomCell(voiceIdx, LaneId{PL_QMIX}, qmixIdx);
        float r_qmix_voice = pe.warpRow(voiceIdx, LaneId{PL_QMIX})[qmixIdx];
        bool qmixUseGenerated = quantiserPitchSource && (r_qmix_voice >= v.qmixLevel);
        const bool qmixOctUseGenerated = quantiserPitchSource && (r_qmix_voice >= v.qmixOctResolved());
        out.isQuant = quantiserPitchSource && !qmixUseGenerated;   // FADER_SEQ_QUANT_COLOURS (green flash)
        out.pitchV = voicePitch(voiceIdx, out.sem, input,
                                (refreshPolyRandomCell(voiceIdx, LaneId{PL_MELODY}, melIdx), pe.warpRow(voiceIdx, LaneId{PL_MELODY})[melIdx]),
                                (refreshPolyRandomCell(voiceIdx, LaneId{PL_OCTAVE}, octIdx), pe.warpRow(voiceIdx, LaneId{PL_OCTAVE})[octIdx]),
                                /*forceGenerated(degree)=*/qmixUseGenerated,
                                /*octForceGenerated=*/qmixOctUseGenerated);
        return out;
    }
    // outside a quantiser mode (S1-S3): EXACTLY today's sequence — no QMIX work.
    refreshPolyRandomCell(voiceIdx, LaneId{PL_MELODY}, melIdx);
    refreshPolyRandomCell(voiceIdx, LaneId{PL_OCTAVE}, octIdx);
    out.pitchV = pe.genPitchLive(out.sem, input,
                                 pe.warpRow(voiceIdx, LaneId{PL_MELODY})[melIdx],
                                 pe.warpRow(voiceIdx, LaneId{PL_OCTAVE})[octIdx]);
    return out;
}

void SequencerEngine::executePolyVoices(const PatternInput& input) {
    // SUBGATE TIER: consume the edge level executeModeBSubdivided staged for this
    // block's cascade (−1 = main). Cleared immediately — one consume per cascade;
    // a stray call without a subdivided edge reads the main thresholds verbatim.
    const int subLevel = polySubLevel_;
    polySubLevel_ = -1;
    // F-2 (plan §3.2, D8): the forest materializes at the graph-change boundary — per block at
    // the publish point (MonsoonSandsManager::processDNA) and per edge HERE (which also covers
    // test sites that author pe.containmentParents directly). The visit order is the MATERIALIZED
    // topological order: every container — upward OR downward — executes before its children, so
    // each child's containerView reads THIS-edge captures everywhere (the F-1 slot-order caveat
    // is gone). The STAR's order is slot order (smallest-index-first Kahn) — byte-identical to
    // the pre-F-2 loop. The per-sample drive (Monsoon.cpp) reads the same materialized state and
    // does NO graph work (D8: no per-sample forest work).
    rdm.materializeIfStale();
    for (int k = 0; k < rdm.topoCount; ++k) {
        const int i = rdm.topoOrder[k];
        // F-3 (D7): the materialized order now includes slot 0 — the mono voice. Its cascade is
        // executeStep, which already ran (the mode executors call it before this visit); the
        // EDGE visit stays poly-only. V1's position in the order is the per-sample DRIVE's
        // concern (Monsoon.cpp: a poly container completes before V1's AND, V1 before its poly
        // children read the mono view).
        if (i == 0) continue;
        if (i > numPolyVoices) continue;   // voices beyond the active count are not executed
        // Use the state from BEFORE the tick to decide if we were active.
        // This ensures that if a note ended exactly at the boundary, 
        // we still consider it "active" for slaving to a continuing mono gate.
        // hadPolyTail is kept for safety with fractional start/ends.
        bool wasHeldPoly = wasHeldPolyPrev[i] || hadPolyTail[i];
        // i is the voiceSlot (V2..); slot(V) takes the VOICE number (= i+1)
        executePolyVoice(VoiceResolver::slot(i + 1), input, wasHeldPoly, hadPolyTail[i], subLevel);
    }
}

// Name the sounding DEGREE of a quantized pitch, for the flash LEDs / lastSemitone. At the 12-TET
// default this is the EXACT legacy expression (round(frac*12)%12) → byte-identical for N=12 / Sikit-
// at-default / standalone. Under a custom tuning (Micro publishing non-default cents, or a Micro-24)
// it's the table's nearest degree so the RIGHT fader flashes (a 24-tone degree isn't a 12-TET slot).
int SequencerEngine::degreeOf(float pitchV) const {
    float frac = pitchV - std::floor(pitchV);
    if (pe.tuning.isDefault12TET)
        return int(std::round(frac * 12.f)) % 12;
    return pe.tuning.nearestDegree(frac);
}

// Dead code removed (MODE_COLLAPSE_6_TO_3): the engine's executeModeC/D were never called by the
// controller (C→engine.executeModeA, D→engine.executeModeB) — the old fixed-quarter / sample-while-
// high Vermona logic. The quantiser is now the q-mix axis (engaged per-step in the dispatch), so these
// are gone.

// The quantiser is now a WEIGHTED PARTITION of the input axis (the Vermona Mode-C
// "fader = quantization range" semantics; docs/design/QUANTISER_WEIGHTED_PARTITION.md).
// The old fixed-radius + weight-ignoring nearest fallback let a 1%-fader degree win every
// CV for which it was merely nearest (~half a full sweep under qmix). The partition gives
// each active degree a slice proportional to its fader, so a 1% degree sounds ~1%. For
// UNIFORM weights every boundary is the midpoint => plain nearest-degree snapping, byte-
// identical to the old quantize for the default 12-TET / equal-weight case (the goldens'
// regime); only non-uniform weights change.
SequencerEngine::QuantPick SequencerEngine::quantizeResolve(float vIn) {
    QuantPick out;
    // DEFENSIVE-ONLY cold path: rebuildScaleCache's no-preference fallback guarantees at least one
    // active degree (uniform over the scale/tuning membership when all faders are down — the
    // fallback-ladder ruling), so this is reachable only on a fresh/reset engine before the first
    // rebuild. Raw clamp, never musical policy — that lives in the fallback set construction.
    if (activeSemiCount == 0) {
        out.volts    = pe_clamp<float>(vIn, redDot::kPitchWindowLo, redDot::kPitchWindowHi);
        out.octave   = (int)std::floor(out.volts);
        out.semitone = 0;
        return out;
    }
    // Within-octave voltage of each active degree: the EXACT legacy s/12 at the 12-TET default
    // (byte-identical), else the tuning's degreeVolts(s) so quantize snaps to the ACTUAL degrees.
    std::array<float, dotModular::TuningTable::MAXN> pos{};
    std::array<float, dotModular::TuningTable::MAXN> wt{};
    for (int ai = 0; ai < activeSemiCount; ++ai) {
        const int s = activeSemiList[ai];
        pos[(size_t)ai] = pe.tuning.isDefault12TET ? (s / 12.f) : pe.tuning.degreeVolts(s);
        wt [(size_t)ai] = activeSemiWeight[ai];
    }
    const redDot::QuantResult r = redDot::weightedQuantize(pos.data(), wt.data(), activeSemiCount,
                                                           vIn, redDot::kPitchWindowLo,
                                                           redDot::kPitchWindowHi);
    out.semitone  = activeSemiList[r.index];
    out.octave    = r.octave;
    out.volts     = r.volts;   // already within the pitch window [-4,+5] by construction
    out.wrapDelta = r.wrapDelta;
    return out;
}

float SequencerEngine::quantize(float vIn) {
    if (std::abs(vIn - lastQuantIn) < 1e-6f) return lastQuantOut;
    lastQuantIn  = vIn;
    lastQuantOut = quantizeResolve(vIn).volts;
    return lastQuantOut;
}
// Shared base index calculation with strand-specific phase and windowing
int SequencerEngine::getStrandIdx(int tickCount, int len, int off, int mutation) const
{
    int safeLen = std::max(1, len);
    // 1. (tickCount + mutation) % len  => Drift inside the DNA loop
    // Wrap properly for negative ticks (used by LED distance logic)
    int timelineIdx = ((tickCount + mutation) % safeLen + safeLen) % safeLen;
    // 2. ... + off                     => Slide the entire DNA window across the source buffer
    return (timelineIdx + off) % kMaskRing;
}

// (EAST_EXTRA_LANES stage 2's getVariationStepForVoice / getLegatoStepForVoice DELETED
// 2026-11-30 — Rodney: "var and legato should not be getting special treatment".) They were
// the VAR/LEG-only second read path, and their delegated default returned V1's position. The
// non-delegated bodies were identical to polyLaneStep(lane, voice), so the call sites moved
// onto that — the accessor all seven lanes share. See the note in the header.

int SequencerEngine::nvIdxForVoice(VoiceSlot bank, const PatternInput& input) const {
    if (bank.v < 1 || bank.v >= kVoiceSlots) return monoParentView().nvIdx;
    // The probability array stays MONO (one shared shape); only the reading position is per-voice.
    const int idx = polyLaneStep(LaneId{PL_VARIATION}, bank);
    const float r = pe.warpRow(bank, LaneId{PL_VARIATION})[idx];
    const int nv  = const_cast<SequencerEngine*>(this)->getNoteLenIdx(lastNoteVal_, input, r);
    // CLAMP to the parents' event grid (C3 lengthCeiling, F-1: the REAL fold over the staged
    // graph): a voice may release early, never hold past any container's next note.
    // DOTTED BUILD: the table is no longer index-monotone — lengthCeiling compares
    // FRACTIONS (noteShorterOf), so the SHORTER window wins by duration, not index.
    // A FREE voice (empty mask, D2) holds its own drawn window — nothing clamps it.
    const uint16_t parents = rdm.parentsOf(bank.v);
    if (!parents) return nv;
    int ceiling = nv;
    if (parents & 0x0001u) ceiling = lengthCeiling(ceiling, monoParentView());
    for (int u = 1; u < kVoiceSlots; ++u)
        if (parents & (1u << u)) ceiling = lengthCeiling(ceiling, containerView(u));
    return ceiling;
}

// (C0 FAMILY 2) the mono strand windows read through the lane chokepoint
// (monoLaneStep: effectiveMonoLaneLor feeds getStrandIdx — the same L/O/R the
// raw lor() triples returned; the transform unchanged).
int SequencerEngine::getRhythmStep() const    { return monoLaneStep(dotModular::STRAND_RHYTHM,    laneTick_[dotModular::STRAND_RHYTHM]); }
int SequencerEngine::getVariationStep() const { return monoLaneStep(dotModular::STRAND_VARIATION, laneTick_[dotModular::STRAND_VARIATION]); }
int SequencerEngine::stepAdvanceStrandIdx(VoiceSlot bank, int drawTickDelta) const {
    // THE ONE scanned-position expression (CC_PROMPT_VARIATION_SCAN_DISPLAY, factored
    // from stepAdvanceDrawAt — a PURE factoring; CC_FIX_PER_VOICE_ADVANCE_WANDER's DRY
    // audit collapsed the mono/per-voice twins): ONE function, N voices — the mono slot
    // (and any out-of-range slot) reads the MONO window (laneTick_ + lor), a poly voice
    // its OWN (laneTickV_[v] + its own LOR — the decision structure; draw production
    // keeps its delegation, the D6 SWEEP ruling). TWO reader kinds, ONE function: the
    // value-read (stepAdvanceDrawAt → the advance decision) and the display (the Sands
    // VAR chevron) — the chevron sits at EXACTLY the index the engine read.
    // Display-reads-engine: no parallel tick math anywhere.
    if (bank.v < 1 || bank.v >= kVoiceSlots) {
        // (C0 FAMILY 2) the mono window feeds come from the lane chokepoint.
        return monoLaneStep(dotModular::STRAND_VARIATION,
                            laneTick_[dotModular::STRAND_VARIATION] + drawTickDelta);
    }
    // (C0 FAMILY 2) the per-voice window feeds come from the lane chokepoint —
    // the same values the raw polyLOR triple returned (the decision structure's
    // own-window read; draw production keeps its delegation, the D6 SWEEP ruling).
    int pvL, pvO, pvR; LaneDir pvD;
    effectiveLaneLor(bank, LaneId{PL_VARIATION}, pvL, pvO, pvR, pvD);
    return getStrandIdx(laneTickV_[bank.v][dotModular::STRAND_VARIATION] + drawTickDelta,
                        pvL, pvO, pvR);
}
int SequencerEngine::stepAdvanceScanDelta(VoiceSlot bank) const {
    // The display's SIGNED scan (CC_PROMPT_VARIATION_SCAN_DISPLAY + the backward fix):
    // the scan magnitude, signed live by the SAME p the decision signs by (the slot's
    // variationProb — the travel direction). Mono/out-of-range reads [0]. No cached
    // sign member (nothing to desync); magnitude unchanged.
    if (bank.v < 1 || bank.v >= kVoiceSlots) bank = VoiceResolver::mono();
    return (voices[bank].variationProb < 0.f) ? -scanOfsV_[bank.v] : scanOfsV_[bank.v];
}
float SequencerEngine::stepAdvanceDrawAt(VoiceSlot bank, int drawTickDelta) const {
    // THE ONE advance-draw expression (decideStepAdvance_ delegates here; the test
    // mirror reads the same): the variation draw at the scanned position. Pure —
    // reading never mutates the ring (zero new draws).
    return pe.warpRow(bank, LaneId{PL_VARIATION})[stepAdvanceStrandIdx(bank, drawTickDelta)];
}
int SequencerEngine::getLegatoStep() const    { return monoLaneStep(dotModular::STRAND_LEGATO,    laneTick_[dotModular::STRAND_LEGATO]); }
int SequencerEngine::getAccentStep() const    { return monoLaneStep(dotModular::STRAND_ACCENT,    laneTick_[dotModular::STRAND_ACCENT]); }
int SequencerEngine::getMelodyStep() const    { return monoLaneStep(dotModular::STRAND_MELODY,    laneTick_[dotModular::STRAND_MELODY]); }
int SequencerEngine::getOctaveStep() const    { return monoLaneStep(dotModular::STRAND_OCTAVE,    laneTick_[dotModular::STRAND_OCTAVE]); }
int SequencerEngine::getQmixStep() const      { return monoLaneStep(dotModular::STRAND_QMIX,      laneTick_[dotModular::STRAND_QMIX]); }

void SequencerEngine::syncVisuals(const PatternInput& in) {
    pe.refreshVisualCache(in);
}
