// src/Monsoon.cpp
// Monsoon - full implementation with clean Mode A stepping logic
// C++11 compatible
//
// Patched: separate Philox streams for melody & rhythm (counter-based, stateless),
// SEED CV input/output, RESET input, deferred reseed at phrase boundary, JSON serialization,
// two-part 64-bit seeding, widget ports for RESET/SEED, and preserved behavior.
#include <chrono>
#include <rack.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cassert>
#include <cstring>
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
  #include <pmmintrin.h>   // _MM_SET_DENORMALS_ZERO_MODE (SSE3)
  #include <xmmintrin.h>   // _MM_SET_FLUSH_ZERO_MODE (SSE)
#endif

//#include "MonsoonSandsExpander.hpp"
#include "MonsoonInterchangeExpander.hpp"
#include "MonsoonStraitsExpander.hpp"
#include "MonsoonCausewayPolyExpander.hpp"
#include "MonsoonChangiExpander.hpp"
#include "MonsoonChangiT2Expander.hpp"
#include "MonsoonChangiT3Expander.hpp"
#include "MonsoonShophouseExpander.hpp"
#include "MonsoonChangeAlleyV2.hpp"   // full type needed: reseedCorrKeys/seedCorrKeysInternal called in handleRestart
#include "dsp/VoiceResolver.hpp"   // CC_PROMPT_STRONG_TYPES: VoiceSlot minting (mono/slot)

using dotModular::VoiceResolver;   // the mint authority (VoiceSlot cannot be constructed here)
// West retired (Straits redesign): #include "MonsoonStraitWestExpander.hpp"
//#include "MonsoonStraitsSands.hpp"            // NEW (Macro): global DNA controls
//#include "MonsoonDeepStraitsSands.hpp"        // NEW (Deep): per-voice DNA controls
#include "StraitsEastSandsVisual.hpp"         // Visual DNA editor (East)
#include "StraitsSandsMacroVisual.hpp"        // Visual DNA editor (Macro)
#include "SandsPhaseDistSubpanel.hpp"         // THE §14 STORE's owner (CC_FIX_PHASE_STORE_ON_SUBPANEL:
                                              // full type: the snapshot reads it)
#include "MonsoonWidget.hpp"
#include "Monsoon.hpp"
#include "ui/IntertropicalPairing.hpp"   // assignPairIdT / resolveFollowedT — host identity + shared-CA (template forms; the calls below carry the gate marker)
#include "ui/ModuleLookup.hpp"   // THE module-lookup authority: the topology epoch (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "dsp/managers/MonsoonConfigurator.hpp"
#include "dsp/SandsTopology.hpp"   // CA4: singletonEastOwns — the ONE singleton-ownership law, shared with the engine push
#include "dsp/engines/PatternEngine.hpp"
#include "dsp/gates/GateState.hpp"
#include "MonsoonProfile.hpp"   // CC_PROMPT_cpu_section_profile: MONSOON_PROFILE section timers (no-op flag-off)

using namespace rack;
using namespace MonsoonIds;

#ifdef MONSOON_PROFILE
// CC_PROMPT_cpu_section_profile — DIAGNOSTIC SCAFFOLDING (never ships; delete together with
// the MONSOON_PROF_* call sites in Monsoon::process). Section accumulators in TSC ticks;
// the control-rate log (every ~50000 samples) converts to ns/sample via calibrateNsPerTick.
// Aggregate across Monsoon instances — read RELATIVE SHARES, not absolutes: the dominant
// section is the fix target regardless of bracketing overhead (the safe pattern — the old
// 124% was a per-sample std::chrono; now() runs only AROUND sections, LOGS at control rate).
static uint64_t monsoonProfAcc_head = 0;         // warp-mirror wire + input fetch
static uint64_t monsoonProfAcc_clockPhase = 0;   // clock.process + phase.process
static uint64_t monsoonProfAcc_gatesTrig = 0;    // run/reset + gate edge detect + assignments
static uint64_t monsoonProfAcc_shophouse = 0;    // every-frame shophouse scale-override block
static uint64_t monsoonProfAcc_stepExec = 0;     // mode dispatch: shouldExecute -> executeMode/jump/drift (gross of the nested boundary shophouse)
static uint64_t monsoonProfAcc_cvModeB = 0;      // CV routing + Mode-B gate-state drive
static uint64_t monsoonProfAcc_outputGen = 0;    // outputGenerator->drive — PRIME SUSPECT B (per sample)
static uint64_t monsoonProfAcc_lightDiv = 0;     // lightDivider block
static uint64_t monsoonProfAcc_controlDiv = 0;   // controlDivider block
// Finer brackets INSIDE controlDiv (this round — decompose the ~21µs/tick block; the
// outer controlDiv accumulator stays and measures the whole block incl. the scaffolding
// between these five). Same safe pattern: rdtsc brackets, logged only at the 50k window.
static uint64_t monsoonProfAcc_ctrl_raf = 0;     // controlDiv: updateExpanderPointers + Raffles gate loop
static uint64_t monsoonProfAcc_ctrl_pat = 0;     // controlDiv: modeController->updatePatternInput
static uint64_t monsoonProfAcc_ctrl_dna = 0;     // controlDiv: spreadTargetMode mirror + dnaManager.processDNA
static uint64_t monsoonProfAcc_ctrl_sync = 0;    // controlDiv: lockManager.tick + expanderManager.sync
static uint64_t monsoonProfAcc_ctrl_rest = 0;    // controlDiv: cached* reads + CV logic + updateWindow + CV3/Raffles tail
static uint64_t monsoonProfWindow = 0;           // samples since the last section log
#endif

// Plugin* pluginInstance and init(Plugin*) now live in src/plugin.cpp (Rack convention: a dedicated
// entry-point TU). The extern declaration remains in Monsoon.hpp.

void Monsoon::onSampleRateChange(const SampleRateChangeEvent& e) {
    // RATE MANAGER (S7): the SR-aware divisions live INSIDE the manager now — the old
    // lightDivider/controlDivider setDivision pair, generalized (fixed Hz regardless
    // of SR; the raw divider members are DELETED — deletion is the enforcement).
    rateManager.setSampleRate(e.sampleRate);
}

Monsoon::Monsoon() {
        MonsoonConfigurator::setup(this);

        // Unified LOR base store: identity default (len=16, off=0, rot=0) for every voice
        // slot and bank, matching the old per-voice configParam defaults.
        for (int slot = 0; slot < 16; ++slot)
            for (int bank = 0; bank < dotModular::SandsGrid::MONO_LANES; ++bank)
                editor.lorBase[slot*21 + bank*3 + 0] = (float)dotModular::kPatternLengthCap;  // stride 21 = 7 banks × 3 — (bug 23) the identity length is the FULL window (the cap; was the literal 16)

        // Per-voice send-tap bank: default 1.0 (POST) for every voice/lane/kind — the old
        // single-tap behaviour at its default, so un-touched patches sound identical
        // (MacroTapBank::kDefault; the P9b per-voice send-tap fix).
        for (int i = 0; i < dotModular::MacroTapBank::N; ++i)
            editor.macroTap[i] = dotModular::MacroTapBank::kDefault;

        // Seed RNGs with a random value — safe to call here (uses rack::random, not inputs[])
        rhythmSeedFloat = rack::random::uniform() * 10.f;
        melodySeedFloat = rack::random::uniform() * 10.f;
        engine.pe.seedRhythmPhilox(rhythmSeedFloat);
        engine.pe.seedMelodyPhilox(melodySeedFloat);
        engine.pe.seedBridgeRhythmPhilox(rhythmSeedFloat);
        engine.pe.seedBridgeMelodyPhilox(melodySeedFloat);
        rhythmSeedPendingFloat = rhythmSeedFloat;
        melodySeedPendingFloat = melodySeedFloat;

        // Initialize managers
        scaleManager = std::unique_ptr<ScaleManager>(new ScaleManager(this));
        paramManager = std::unique_ptr<ParameterManager>(new ParameterManager(this, &expanderManager.cachedScaleExpander, &expanderManager.cachedPolyVoiceExpander));
        modeController = std::unique_ptr<ModeController>(new ModeController(this, engine, clock, rateManager, *paramManager));
        uiManager = std::unique_ptr<UIManager>(new UIManager(this));
        timingController = std::unique_ptr<TimingController>(new TimingController(this));
        cvRouter = std::unique_ptr<CVRouter>(new CVRouter());
        outputGenerator = std::unique_ptr<OutputGenerator>(new OutputGenerator());

        // RATE MANAGER (CC_PROMPT_RATE_MANAGER_START): declare the Control producers
        // ONCE. ORDER IS LOAD-BEARING — dispatch runs producers in declaration order:
        // publishGlobal FIRST (it writes the macroBase...), then the sync-population
        // (the measured Macro-only 3% fix), which reads it.
        dnaManager.declareRateProducers(rateManager, *this);
        expanderManager.declareRateProducers(rateManager, *this);

        // Initialize dividers
        onSampleRateChange({APP->engine->getSampleRate(), APP->engine->getSampleRate()});

        initialize();
    }

void Monsoon::updateExpanderPointers() {
    expanderManager.update(this);

    // ── Host identity self-assign (CONNECTION_MODEL_SPEC.md §2 + §14 8-cap) ──────────────────────
    // Lowest-free pairId (1..8) across all Monsoons, once per lifetime (mirrors Intertropical/CA),
    // NOT in the ctor (getModuleIds re-lock). Runs at control rate (this is the control-rate scan).
    // 8-cap: assignPairIdT returns the lowest gap, which can exceed 8 with a 9th+ Monsoon; in that
    // case leave pairId = 0 (NOT participating — no colour/slot, and crucially NEVER colour 1, which
    // a wrap would reuse). Re-checks each time until a slot frees (pairChecked latches only a SUCCESSFUL
    // assignment) so a 9th promotes automatically when an earlier Monsoon is removed.
    if (!pairChecked) {
        bool clash = false;
        if (APP && APP->engine) {
            for (int64_t mid : APP->engine->getModuleIds()) {
                rack::Module* om = APP->engine->getModule(mid);
                if (!om || om == this) continue;
                if (auto* mm = dynamic_cast<Monsoon*>(om))
                    if (mm->pairId > 0 && mm->pairId == pairId) { clash = true; break; }
            }
        }
        if (pairId <= 0 || pairId > kMaxParticipatingMonsoons || clash) {
            int cand = redDot::assignPairIdT<Monsoon>(this);   // lowest 1..N free  — LOOKUP-AUTHORITY (the event-driven identity settle: updateExpanderPointers runs on onExpanderChange / the epoch guard)
            pairId = (cand <= kMaxParticipatingMonsoons) ? cand : 0;   // >8 → unparticipating (no colour)
        }
        if (pairId > 0) pairChecked = true;   // latch only on success; a capped-out Monsoon keeps retrying
    }

    // ── THE PHASE-DISTORTION SOURCE (PHASE_DISTRIBUTION_SPEC §14, amended by
    // CC_FIX_PHASE_STORE_ON_SUBPANEL — the store's owner resolved at control rate,
    // epoch-memoized) ───────────────────────────────────────────────────────────────
    // RACK-WIDE first-found (the LOWEST module id — deterministic under any module
    // order, the same determinism resolveFollowedT's scan gives pairId matches): the
    // model serves the WHOLE Monsoon network from ONE subpanel's store, so a Monsoon
    // in another segment must still find it — the segment walk (the
    // expanderManager's adjacency caches) is the wrong tool here. The scan is keyed
    // to the SUBPANEL model (the phase authoring surface — the Distribution
    // expander is no longer involved at all). If several phase subpanels exist, the
    // lowest id wins (documented; one store, one reading). nullptr = no subpanel:
    // both tiers run the raw path (bit-identical). Runs inside
    // updateExpanderPointers → the epoch guard fires it ONLY on a topology event
    // (the lookup authority's law: event-driven, never polled).
    phaseDistPanel_ = nullptr;
    if (APP && APP->engine) {
        int64_t bestId = INT64_MAX;
        for (int64_t mid : APP->engine->getModuleIds()) {
            rack::Module* om = APP->engine->getModule(mid);
            if (!om || om == this) continue;
            if (auto* e = dynamic_cast<SandsPhaseDistSubpanel*>(om)) {
                if (mid < bestId) { phaseDistPanel_ = e; bestId = mid; }
            }
        }
    }

    // THE DYNAMIC DEFAULT PAIRING (Task 3: "DEFAULT 2N-1 and 2N for Monsoon N"): N is
    // the pairId (the lowest-free 1..8 identity latched above). Applied ONCE per
    // module LIFETIME, at the latch, and ONLY on a fresh module (phaseSetsFresh_ —
    // dataFromJson cleared it): a loaded patch keeps its authored picks ("the picks
    // persist with that Monsoon"), and a later pairId re-assignment (an earlier
    // Monsoon removed) never re-defaults. A capped-out Monsoon (pairId 0) reads as
    // N=1 for the formula — the defaults are only defaults. 2N−1 / 2N can exceed the
    // eight sets for N ≥ 5: the range clamps (the param quantity is [1,8] anyway).
    if (phaseSetsFresh_ && pairChecked && pairId > 0) {
        const int n = pairId;
        const int phDef = std::min(2 * n - 1, 8);
        const int sbDef = std::min(2 * n,     8);
        params[PHASE_SET_PARAM].setValue((float)std::max(1, phDef));
        params[SUBPHASE_SET_PARAM].setValue((float)std::max(1, sbDef));
        phaseSetsFresh_ = false;
    }
    // Shared Change Alley (CA_SHARED_EXPANDER_BUILD §Step4): followCA>0 OVERRIDES the adjacency-cached
    // CA with the rack-wide pairId match, so a second (reader) Monsoon can bind a CA on another row.
    // followCA==0 keeps the adjacency result (today's behaviour). Runs at control rate (this is called
    // from the controlDivider block), so the rack-wide scan in resolveFollowedT is not per-sample.
    if (followCA > 0) {
        expanderManager.cachedChangeAlleyV2 =
            redDot::resolveFollowedT<MonsoonChangeAlleyV2>(this, followCA);  // nullptr if no match present  — LOOKUP-AUTHORITY (event-driven)
    }

    // ── Tuning-source resolution (microtonal Phase 1 Sikit + Phase 2 Micro-12) ───────────────────
    // ONE tuning-authoring expander per Monsoon. First-found across BOTH types wins; extras grey their
    // ConnectMark + fail claimAsTuningSource. Preference is order-of-discovery: Sikit's cache slot is
    // filled first in the scan, so if both are present we take whichever the scan cached — resolve by
    // a single "first present" rule (Sikit slot, else Micro-12 slot). A Micro-12 that loses returns
    // false from claim and stays inert. Control-rate (controlDivider block) => swaps at a block
    // boundary, no mid-block glitch.
    rack::Module* prevSource = tuningSourceExpander_;
    tuningSourceExpander_ = expanderManager.cachedSikitExpander
                          ? expanderManager.cachedSikitExpander
                          : expanderManager.cachedColonnadesExpander;   // nullptr if neither present
    if (!tuningSourceExpander_ && prevSource) {
        // Source just detached: drop back to equal-division 12-TET (glitchless, next block). This also
        // clears maskAuthored, so Monsoon's own scale system re-owns the mask.
        revertTuningToDefault();
    }
    // maskAuthored is set TRUE by a Micro-12 in its own process() (together with the weight[] write, so
    // the mask and its flag are always consistent — avoids an empty-scale race). Here we only ensure it
    // is CLEARED whenever the current claimant is NOT the mask-authoring Micro (a Sikit claimant, or a
    // stale flag after switching Micro->Sikit), so Monsoon's own scale mask resumes authority.
    if (tuningSourceExpander_ != expanderManager.cachedColonnadesExpander)
        engine.pe.tuning.maskAuthored = false;
}

  void Monsoon::initialize(){
        cv1Mode = 0;
        cv2Mode = 5;   // MODE_COLLAPSE_6_TO_3: default "Quantiser in" (CV2 = mono quantise pitch)
        gate1Assign = 0;
        gate2Assign = 1;
        invertMuteLogic = false;
        restartOnUnmute = false;
        reseedOnRestart = false;
        lastModeSelect = -1;
        
        if (scaleManager) {
            scaleManager->reset();
        }

        engine.reset();
        // (2026-11-29f, Rodney) DRIFT is the product DEFAULT: "the default should be the
        // 'follow' mode which is the only one honest without a panel." The reason is what each
        // mode needs from the voice lane - Drift needs NOTHING (the transport is the cycle),
        // Phrase needs rotation and direction, Custom needs L/O/R and direction. With no Macro
        // or East panel attached there is no surface to see or edit those with, so Phrase and
        // Custom would both be following values the user cannot reach. Drift is defined
        // entirely by the transport, so it is the only default that means what it says on a
        // bare module. A fresh Monsoon therefore free-runs its lanes against the transport and
        // re-syncs on reset, instead of re-anchoring every lap.
        // The engine itself still defaults to Custom so the bare-engine tests and goldens are
        // unchanged; the module opts every row in here. Patch compatibility is deliberately not
        // a concern (Rodney, 2026-11-29f). NEEDS A RACK FEEL-TEST: nothing here can verify what
        // a fresh module sounds like.
        engine.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v)
            engine.setVoiceCycleMode(v, SequencerEngine::CycleMode::Follow);

        bpm = 120.f;
        clock.reset();
        prevExtGate = false;
        currentPitchV = 0.f;
        melodySeedCached = false;
        rhythmSeedCached = false;
        updateExpanderPointers();
  }

    // --- serialization ---
    json_t* Monsoon::dataToJson() {
        return PersistenceManager::toJson(this);
    }
  
    void Monsoon::dataFromJson(json_t* root) {
        PersistenceManager::fromJson(this, root);
        // THE §14 PICKS: a loaded patch carries its own authored values — the dynamic
        // 2N−1/2N default (a FRESH module's pairing) must never overwrite them.
        phaseSetsFresh_ = false;
    // Finalize state. Seeding re-keys Philox and ZEROES the draw counter — so snapshot
    // the counter the persistence layer restored, seed, then put it back, then regenerate
    // candidate B at that exact stream position (Option 3: A restored, B regenerated).
    int64_t savedR = engine.pe.rhythmDrawCtr, savedM = engine.pe.melodyDrawCtr;
    engine.pe.seedRhythmPhilox(rhythmSeedFloat);
    engine.pe.seedMelodyPhilox(melodySeedFloat);
    engine.pe.seedBridgeRhythmPhilox(rhythmSeedFloat);
    engine.pe.seedBridgeMelodyPhilox(melodySeedFloat);
    if (pendingRegenB) {
        engine.pe.rhythmDrawCtr = savedR;
        engine.pe.melodyDrawCtr = savedM;
        engine.pe.regenerateRhythmB();
        engine.pe.regenerateMelodyB();
        pendingRegenB = false;
    }
    // scaleManager is guaranteed to be valid after construction
    scaleManager->updateScaleMask();
    }

//return semitone parameter value with CV input added (if connected)
    float Monsoon::getSemitoneParam(int sem) {
        return (scaleManager && paramManager) ? scaleManager->getSemitoneWeight(sem, *paramManager) : 0.f;
    }

    //return octave parameter value with CV input added (if connected)
    // Now delegated to ParameterManager - see wrapper functions below

// ── Parameter getters (delegated to ParameterManager) ──────────────────────
// These wrapper functions maintain backward compatibility while delegating
// to the centralized ParameterManager.

float Monsoon::getNoteValueParam()  { return paramManager->getNoteValue(); }
float Monsoon::getVariationParam()  { return paramManager->getVariation(); }
float Monsoon::getLegatoParam()     { return paramManager->getLegato(); }
// Mono BASE (RAW KNOB, unmodulated) rest/accent — the arc's 'set' value. Must be the raw param, NOT
// paramManager->getRest()/getAccent() (those already fold in Junction + CV2 offsets, which would make
// Junction modulation invisible to the arc). Matches Monsoon's own arcs, which read pq->getScaledValue().
// The arc therefore spans raw knob → fully-modulated (Junction + CV2 + Causeway), showing ALL modulation.
float Monsoon::getMonoRestBase()    { return params[REST_PARAM ].getValue(); }
float Monsoon::getMonoAccentBase()  { return params[ACCENT_KNOB].getValue(); }
float Monsoon::getMonoQmixBase()    { return params[QMIX_LEVEL_PARAM].getValue(); }
float Monsoon::getMonoVariationBase() { return params[VARIATION_PARAM].getValue(); }
float Monsoon::getMonoLegatoBase()    { return params[LEGATO_PARAM].getValue(); }
// Mono EFFECTIVE (Causeway ch0-modulated) rest/accent/q-mix — the arc's 'mod' value, and what the
// engine consumes (see ModeController).
float Monsoon::getRestParam()       { return getEffectiveMonoRest(paramManager->getRestUnclamped()); }
float Monsoon::getAccentParam()     { return getEffectiveMonoAccent(paramManager->getAccentUnclamped()); }
float Monsoon::getQmixParam()       { return getEffectiveMonoQmix(paramManager->getQmixLevel()); }

float Monsoon::getOctaveLoParam()   { return paramManager->getOctaveLo(); }
float Monsoon::getOctaveHiParam()   { return paramManager->getOctaveHi(); }

float Monsoon::getPolyRestParam(int voiceIdx) {
    return paramManager->getPolyRest(voiceIdx);
}

// ── Effective per-voice poly rest/accent — SINGLE SOURCE OF TRUTH ────────────
// Every consumer (the engine's per-voice decision, the Straits mod arcs, and any future
// reader) pulls the effective value from HERE. There are no cached "effective" copies to
// keep in sync — that push-to-multiple-copies pattern caused three separate drift/clobber
// bugs (scale-lock faders, dice-scale-gate, Causeway CV). Effective = base knob (on Straits,
// via paramManager) + Causeway per-voice CV × (per-voice att + global att), clamped 0..1.
// Base-only accessors give the arcs their "set" reference without a second copy.
// Read a Causeway modulation CV for a given voice CHANNEL, following the standard VCV convention:
// a cable with fewer channels than requested normals channel 0 to all voices. So a 1-channel (mono)
// LFO patched into the Causeway CV in modulates EVERY voice; a 16-channel poly cable modulates each
// voice from its own channel (ch0 = mono voice, ch1..15 = poly voices 2..16). Without this, a mono
// cable modulated nothing (ch >= getChannels()) and no mod arcs ever drew.
static inline float causewayCv_(rack::engine::Input& in, int ch) {
    if (!in.isConnected()) return 0.f;
    const int n = in.getChannels();
    if (n <= 0) return 0.f;
    return in.getVoltage(ch < n ? ch : 0);
}

float Monsoon::getBasePolyRest(int voiceIdx) {
    return paramManager ? paramManager->getPolyRest(voiceIdx) : 0.f;
}
float Monsoon::getBasePolyAccent(int voiceIdx) {
    return paramManager ? paramManager->getPolyAccent(voiceIdx) : 0.f;
}
float Monsoon::getEffectivePolyRest(int voiceIdx) {
    float base = getBasePolyRest(voiceIdx);
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway && voiceIdx >= 0 && voiceIdx < 15) {
        const int ch = voiceIdx + 1;   // INTENTIONAL cable-boundary +1 (not debt): voiceIdx is 0-based poly (0=V2, 14=V16); cable ch0 = mono/V1, so poly voice k → channel k+1
        auto& in = cway->inputs[CausewayIds::REST_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::POLY_REST_ATT_START + voiceIdx].getValue()
                      + cway->params[CausewayIds::POLY_REST_ATT_GLOBAL].getValue();
            base += causewayCv_(in, ch) * att * 0.1f;
        }
    }
    return math::clamp(base, 0.f, 1.f);
}
float Monsoon::getEffectivePolyAccent(int voiceIdx) {
    float base = getBasePolyAccent(voiceIdx);
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway && voiceIdx >= 0 && voiceIdx < 15) {
        const int ch = voiceIdx + 1;   // INTENTIONAL cable-boundary +1 (not debt): voiceIdx is 0-based poly (0=V2, 14=V16); cable ch0 = mono/V1, so poly voice k → channel k+1
        auto& in = cway->inputs[CausewayIds::ACCENT_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::POLY_ACCENT_ATT_START + voiceIdx].getValue()
                      + cway->params[CausewayIds::POLY_ACCENT_ATT_GLOBAL].getValue();
            base += causewayCv_(in, ch) * att * 0.1f;
        }
    }
    return math::clamp(base, 0.f, 1.f);
}
// [QMIX-ARC] interaction log (interaction-gated diagnostic — fires only with expanders
// attached). ONE shared line counter for BOTH sites: getEffectivePolyQmix CALLS
// getBasePolyQmix, so the old per-site 20-caps double-logged every effective call and
// together allowed up to 40 lines (two bursts, 2 lines/voice) — not the "first 20" the
// old code claimed; function-local statics never reset, so the caps were simply
// per-site. One counter = a hard 20-line cap: a single burst, then silent for the
// process lifetime.
static int qmixArcLogLines = 0;

// Per-voice q-mix LEVEL — mirrors rest/accent. The Causeway q-mix CV (QMIX_CV_INPUT, 16ch poly) is
// attenuated by the per-voice + global q-mix attenuators and added to the Straits knob (the
// threshold the engine compares against the q-mix probability draw from Sands). Exactly the rest/
// accent pattern: base = Straits knob; effective = base + Causeway CV × att, clamped to [0,1].
float Monsoon::getBasePolyQmix(int voiceIdx) {
    float base = paramManager ? paramManager->getPolyQmixLevel(voiceIdx) : 0.f;
    if (qmixArcLogLines < 20) {
        auto* s = expanderManager.cachedPolyVoiceExpander;
        bool qc = s && s->inputs[StraitsIds::QUANT_CV_INPUT].isConnected();
        INFO("[QMIX-ARC] base v=%d knob=%.3f straits=%p quantCv=%d cv2=%d",
             voiceIdx, base, (void*)s, (int)qc, (int)cachedCv2Connected);
        ++qmixArcLogLines;
    }
    // Apply the SAME patched-detection as getEffectivePolyQmix, so base == effective
    // at rest (no Causeway modulation). Without this, the mod-arc shows on poly QMIX
    // knobs whenever the knob is non-zero and no quantiser CV is patched (effective
    // returns 0 via patched-detection, base returns the knob value → they diverge).
    auto* straits = expanderManager.cachedPolyVoiceExpander;
    if (straits && straits->inputs[StraitsIds::QUANT_CV_INPUT].isConnected()) {
        int n = std::max(1, straits->inputs[StraitsIds::QUANT_CV_INPUT].getChannels());
        int ch = voiceIdx + 1;                       // INTENTIONAL cable-boundary +1 (not debt): ch0 = mono/V1; poly voice i (0=V2) → channel i+1
        return (ch < n) ? base : 0.f;                 // beyond source channels → generate
    }
    // CV2 ROLE CLASH (MODE_COLLAPSE_6_TO_3 §"CV2 role clash", mirrored from the MONO path):
    // CV2 is a quantise-pitch source ONLY in cv2Mode 5 ("Quantiser in"). In modes 0..4 it is a
    // modulation target — treating it as patched here made every poly voice quantise the
    // MODULATION voltage (idling near 0 V ⇒ constant C, the green-C feel-test bug).
    if (cv2Mode == 5 && cachedCv2Connected) return base;   // CV2 (quantiser mode) is mono → broadcasts
    return 0.f;                                       // nothing patched → generate
}
float Monsoon::getEffectivePolyQmix(int voiceIdx) {
    float base = getBasePolyQmix(voiceIdx);
    if (qmixArcLogLines < 20) {
        INFO("[QMIX-ARC] eff  v=%d base=%.3f cway=%p",
             voiceIdx, base, (void*)expanderManager.cachedCausewayPolyExpander);
        ++qmixArcLogLines;
    }
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway && voiceIdx >= 0 && voiceIdx < 15) {
        const int ch = voiceIdx + 1;   // INTENTIONAL cable-boundary +1 (not debt): voiceIdx is 0-based poly (0=V2, 14=V16); cable ch0 = mono/V1, so poly voice k → channel k+1
        auto& in = cway->inputs[CausewayIds::QMIX_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::POLY_QMIX_ATT_START + voiceIdx].getValue()
                      + cway->params[CausewayIds::POLY_QMIX_ATT_GLOBAL].getValue();
            base += causewayCv_(in, ch) * att * 0.1f;
        }
    }
    float eff = math::clamp(base, 0.f, 1.f);
    // PATCHED-DETECTION (MODE_COLLAPSE_6_TO_3 §60): with polarity 0=generated/1=quantised, an
    // unpatched pitch input must force q-mix to 0 (generate) so the knob up is silent, not nonsense.
    // Poly voice i reads channel i+1 of the pitch input (ch0 = mono). Voices BEYOND the source
    // channel count GENERATE (no silent wrap/fold). A mono source broadcasts to every voice.
    // The quantise pitch source is the Straits QUANT_CV_INPUT if a Straits is attached, else CV2.
    auto* straits = expanderManager.cachedPolyVoiceExpander;
    if (straits && straits->inputs[StraitsIds::QUANT_CV_INPUT].isConnected()) {
        int n = std::max(1, straits->inputs[StraitsIds::QUANT_CV_INPUT].getChannels());
        int ch = voiceIdx + 1;                       // INTENTIONAL cable-boundary +1 (not debt): ch0 = mono/V1; poly voice i (0=V2) → channel i+1
        return (ch < n) ? eff : 0.f;                 // beyond source channels → generate
    }
    // CV2 counts only in quantiser mode (cv2Mode 5) — see the role-clash note in getBasePolyQmix.
    if (cv2Mode == 5 && cachedCv2Connected) return eff;   // CV2 (quantiser mode) is mono → broadcasts
    return 0.f;                                      // nothing patched → generate
}
// Voice-1 / MONO q-mix — apply the Causeway MONO_QMIX_ATT (+ global) to CV channel 0 of the q-mix
// CV input, added onto the mono base (QMIX_LEVEL_PARAM). Mirrors getEffectiveMonoRest/Accent.
// Is this voice's quantiser pitch SOURCE patched (port presence, per channel — never the
// value; 0 V is a valid pitch)? Mirrors the degree's patched-detection exactly so the octave
// axis generates when unpatched, the SAME way the degree already does. storageSlot 0 = mono
// (ch0, always within a patched source); i>=1 = poly channel i (ch = voiceIdx+1 = i).
bool Monsoon::qmixSourcePatched(int storageSlot) {
    auto* straits = expanderManager.cachedPolyVoiceExpander;
    const bool straitsOn = straits && straits->inputs[StraitsIds::QUANT_CV_INPUT].isConnected();
    if (storageSlot <= 0) {
        // mono: mirror getEffectiveMonoQmix's pitchPatched (Straits ch0, or CV2 only in mode 5)
        return straitsOn || (cv2Mode == 5 && cachedCv2Connected);
    }
    // poly: mirror getEffectivePolyQmix — channel storageSlot < channel count, else CV2 broadcast
    if (straitsOn) {
        int n = std::max(1, straits->inputs[StraitsIds::QUANT_CV_INPUT].getChannels());
        return storageSlot < n;
    }
    if (cv2Mode == 5 && cachedCv2Connected) return true;   // CV2 counts only in quantiser mode (role clash)
    return false;                          // nothing patched → generate
}

float Monsoon::getEffectiveMonoQmix(float base) {
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway) {
        auto& in = cway->inputs[CausewayIds::QMIX_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::MONO_QMIX_ATT].getValue()
                      + cway->params[CausewayIds::POLY_QMIX_ATT_GLOBAL].getValue();
            base += causewayCv_(in, 0) * att * 0.1f;
        }
    }
    float eff = math::clamp(base, 0.f, 1.f);
    // PATCHED-DETECTION (§60): the mono voice reads channel 0 of the pitch input. With nothing
    // patched, force q-mix to 0 (generate). Presence from the PORT, never the value (0V is a
    // valid pitch). The pitch source is the Straits QUANT_CV_INPUT (ch0 = mono) or — only when
    // cv2Mode == 5 ("Quantiser in") — Monsoon's CV2. When CV2 is a modulation target (cv2Mode 0..4)
    // it is NOT a quantise-pitch source, so with no Straits there is nothing to quantise -> generate.
    // (MODE_COLLAPSE_6_TO_3 §"CV2 role clash".)
    auto* straits = expanderManager.cachedPolyVoiceExpander;
    const bool pitchPatched = (straits && straits->inputs[StraitsIds::QUANT_CV_INPUT].isConnected())
                           || (cv2Mode == 5 && cachedCv2Connected);
    if (!pitchPatched) return 0.f;                   // nothing to quantise → generate
    return eff;                                      // mono ch0 is always within a patched source
}

// Voice-1 / MONO counterparts: apply the Causeway MONO attenuator to CV channel 0 (the mono
// channel) of the Causeway CV inputs, added onto the mono base rest/accent. Mirrors the poly
// path above but for ch0 + the MONO_*_MOD_ATT params (voice-1's own attenuator). The GLOBAL
// attenuator sums in too, matching the poly convention.
float Monsoon::getEffectiveMonoRest(float base) {
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway) {
        auto& in = cway->inputs[CausewayIds::REST_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::MONO_REST_ATT].getValue()
                      + cway->params[CausewayIds::POLY_REST_ATT_GLOBAL].getValue();
            base += causewayCv_(in, 0) * att * 0.1f;
        }
    }
    return math::clamp(base, 0.f, 1.f);
}
float Monsoon::getEffectiveMonoAccent(float base) {
    auto* cway = expanderManager.cachedCausewayPolyExpander;
    if (cway) {
        auto& in = cway->inputs[CausewayIds::ACCENT_CV_INPUT];
        if (in.isConnected()) {
            float att = cway->params[CausewayIds::MONO_ACCENT_ATT].getValue()
                      + cway->params[CausewayIds::POLY_ACCENT_ATT_GLOBAL].getValue();
            base += causewayCv_(in, 0) * att * 0.1f;
        }
    }
    return math::clamp(base, 0.f, 1.f);
}

// Per-voice VARIATION/LEGATO — mirrors rest/accent. No Causeway VAR/LEG CV inputs exist yet,
// so effective = base (clamped). Mono base = raw VARIATION_PARAM / LEGATO_PARAM knob.
float Monsoon::getBasePolyVariation(int voiceIdx) {
    return paramManager ? paramManager->getPolyVariation(voiceIdx) : 0.5f;
}
float Monsoon::getBasePolyLegato(int voiceIdx) {
    return paramManager ? paramManager->getPolyLegato(voiceIdx) : 0.0f;
}
float Monsoon::getEffectivePolyVariation(int voiceIdx) {
    // BIPOLAR — CC_FIX_PER_VOICE_ADVANCE_WANDER: unipolar poly VAR was a mono/poly
    // special case (the mono gate-mode write is (2*knob - 1) + CV2 + Junction under
    // ONE clamp [-1,+1]; poly could only go forward). SAME formula shape per voice:
    // the knob maps bipolar (centre = 0 = stutter, down = backward). No Causeway poly
    // VAR CV input yet — when one lands it joins the sum here exactly as the mono
    // write adds CV2/Junction, under the same clamp. getBasePolyLegato stays
    // unipolar (LEGATO is a probability, not the advance value).
    return math::clamp(2.f * getBasePolyVariation(voiceIdx) - 1.f, -1.f, +1.f);
}
float Monsoon::getEffectivePolyLegato(int voiceIdx) {
    // No Causeway LEG CV input yet — effective = base, clamped.
    return math::clamp(getBasePolyLegato(voiceIdx), 0.f, 1.f);
}

// --- switch melody/rhythm mode (dice/realtime), caching/restoring state as needed ---
void Monsoon::switchMelodyMode() { engine.pe.switchMelodyMode(); }

// --- switch melody/rhythm mode (dice/realtime), caching/restoring state as needed ---
void Monsoon::switchRhythmMode() { engine.pe.switchRhythmMode(); }

// --- switch q-mix mode (dice/realtime), caching/restoring state as needed ---
void Monsoon::switchQmixMode() { engine.pe.switchQmixMode(); }


// pick a semitone (0..11) using weighted random, or -1 if no semitone is selected
// uses melody RNG
// returns -1 if no semitone is selected (all weights zero)
int Monsoon::pickSemitoneWeighted() {
    float w[12];
    for(int i=0; i<12; ++i) w[i] = getSemitoneParam(i);
    int idx = engine.getMelodyStep();
    // Warp mirror (CC_PROMPT_03): the degree map reads the effective w-mixture — the
    // faderMap∘F⁻¹ seam where melody warp lands (no raw melody/octave OUTPUT reads).
    return engine.pe.pickSemitone(w, 12, engine.pe.warpRow(VoiceResolver::mono(), dotModular::LaneId{PatternEngine::PL_MELODY})[idx]);   // Monsoon's own 12 faders → n=12 (mono ROLE, typed)
}

// generate a pitch V in 1V/oct format, returnh semitone via out parameter
//applies octave range and transpose
// uses melody RNG
// returns 0V and -1 semitone if no semitone is selected
// (should be rare, only if all semitone weights are zero)
float Monsoon::genPitchV(int& outSemitone) {
    // Warp mirror (CC_PROMPT_03): same consumer contract as pickSemitoneWeighted.
    return engine.pe.genPitchLive(outSemitone, modeController->currentPatternInput,
                                  engine.pe.warpRow(VoiceResolver::mono(), dotModular::LaneId{PatternEngine::PL_MELODY})[engine.getMelodyStep()],
                                  engine.pe.warpRow(VoiceResolver::mono(), dotModular::LaneId{PatternEngine::PL_OCTAVE})[engine.getOctaveStep()]);
}

    // allowed note lengths depend on noteVariationMask - note we defined NoteLength enum and allowednoteLengths function
    //so this could be changed to use that
    // (bit0: 1/8T, bit1: 1/16T, bit2: 1/32 & 1/32T)
    // e.g. mask=0b101 allows 1/8T, 1/4, 1/2, 1, 2, 4, 1/32, 1/32T
    //      mask=0b010 allows 1/16T, 1/4, 1/2, 1, 2, 4
    //      mask=0b000 allows only 1/4, 1/2, 1, 2, 4
    //      mask=0b111 allows all note lengths

// Convert semitone (0..11) to volts (1V/oct)
// 12 semitones per octave
float Monsoon::semitoneToVolts(int semitone) {
    return semitone / 12.f;
}

    // regenerate rhythm pattern (uses Philox rhythm stream) — skipped when locked
    // Build a PatternInput snapshot from current params/CV state
    // This method is no longer needed as PatternInput is cached in ModeController
    // PatternInput Monsoon::makePatternInput() { ... }

    void Monsoon::redrawRhythmPattern() { engine.pe.redrawRhythm(modeController->currentPatternInput); }
    void  Monsoon::redrawMelodyPattern() { engine.pe.redrawMelody(modeController->currentPatternInput); }

    void Monsoon::rebuildSemiCache_() {
        // Feeds the Mode C/D quantizer cache (activeSemiList). Source of the scale mask + degree count:
        //   • Micro authoritative → the shared TuningTable's N weights, GATED by enabled[] (out-of-scale
        //     degrees excluded regardless of their loudness — ENABLED_MASK_BUILD_BRIEF: weight is pure
        //     loudness now, enabled is the mask). So the quantizer snaps only to in-scale degrees, and an
        //     in-scale weight-0 degree stays a legitimate snap target.
        //   • otherwise → Monsoon's own 12 ScaleManager-gated faders (byte-identical to legacy).
        // MEMBERSHIP (fallback-ladder ruling): beside the weights, pass the governing SCALE SET so the
        // engine's no-preference fallback (all faders down ⇒ uniform over members ⇒ nearest-note snap)
        // has a target set independent of the weights. Micro path: enabled[] (dmtune/authored scale
        // within the tuning; all-true default = whole tuning). Host path: the ScaleManager mask (the
        // context-menu scale; Chromatic/all-12 arbiter fall-through when none selected). Lock does NOT
        // enter the fallback: the menu scale is the user's declared preference whether or not it is
        // being enforced on the faders.
        if (engine.pe.tuning.maskAuthored) {
            float masked[dotModular::TuningTable::MAXN];
            const int nD = engine.pe.tuning.N;
            for (int i = 0; i < nD; ++i)
                masked[i] = engine.pe.tuning.enabled[i] ? engine.pe.tuning.weight[i] : 0.f;
            engine.rebuildScaleCache(masked, nD, engine.pe.tuning.enabled);
        } else {
            float weights[12];
            bool  members[12];
            const uint16_t mask = scaleManager ? scaleManager->activeScaleMask : 0x0FFF;
            for (int i = 0; i < 12; ++i) {
                weights[i] = scaleManager->getSemitoneWeight(i, *paramManager);
                members[i] = ((mask >> i) & 1u) != 0;
            }
            engine.rebuildScaleCache(weights, 12, members);
        }
    }

    float Monsoon::quantizeToScale(float vIn) { return engine.quantize(vIn); }

    // handle manual restart: place index so next increment lands on startStep, optionally redraw realtime patterns
    // If there are pending seeds and resetImmediate==true, apply them immediately (for RESET triggered reseed)
    void Monsoon::handleRestart(bool manual, bool resetImmediate) {
        // (STEP 4-final) the bare-alias park write (stepIndex = -1) is DELETED with the
        // field — the engine reset below (resetLaneWalk -> pos_.reset) parks the played
        // column at -1, so the UI shows no playhead until the first clock edge, and
        // advancePlayhead() seeds to (startStep-1) then increments to startStep — same
        // result as the old pre-increment, without the visual flash of step 16 between
        // reset and the first edge.
        // POSITION_HOLDER_MODEL: there is no counter to zero. resetLaneWalk() below
        // ANCHORS the holders to Beat 1 (the t=0 congruence — every walk back at its own
        // start), so Beat-1 sync is automatic. The old belt-and-braces note: when the
        // lanes had their own ACCUMULATORS, RESET zeroed the master clock while every
        // lane walked on, and polymeters silently stopped syncing — the anchor law
        // closes that class of bug by construction: the anchors ARE the reset.
        engine.resetLaneWalk();
        engine.gs.reset();          // clears gate, hold, pitch, pulse, semiPlayRemain
        prevExtGate = false;

        // Reseed scope (LOCK_SCOPE_MENU): rhythm and melody seed-arms are INDEPENDENT (setPendingRhythm*
        // vs setPendingMelody*), so the per-axis freeze is exact — each stream reseeds only if its bit
        // is live. CA corrKey reseed fires if EITHER axis reseeds (it re-keys the shared scatter streams,
        // which have no independent rhythm/melody split at the key level).
        const bool reseedR = dotModular::LockManager::liveNow(dotModular::Control::Reseed, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/false);
        const bool reseedM = dotModular::LockManager::liveNow(dotModular::Control::Reseed, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/true);
        // q-mix reseeds on its OWN axis (SB_ABRESEED_Q), no longer riding R-or-M. Reseed is LATCH, so
        // !locked OR the q-mix bit opted live. Evaluated on the bit directly (third axis, not melodyAxis).
        const bool reseedQ = !engine.locked
                           || (engine.scopeLiveMask & (1u << 10)) != 0;   // == dotModular::SB_ABRESEED_Q
        if (reseedR || reseedM || reseedQ) {
            if (reseedOnRestart) {
                // Only use the SEED-CV (reproducible, A=B) path when the SEED
                // input is actually present. Unpatched → internal entropy via the
                // morph-preserving reseed-roll path (no A=B collapse).
                if (inputs[SEED_INPUT].isConnected()) {
                    // ONE read of the single SEED jack (fixes the double-sample that made
                    // rhythm and melody derive from the same value). Stream separation now
                    // happens inside deriveKey (STREAM_RHYTHM/MELODY/CA). The SAME seed value
                    // feeds all three stream families -> one source, reproducible.
                    const float s = sampleSeedFromSource();
                    if (reseedR) engine.pe.setPendingRhythmSeed(s);
                    if (reseedM) engine.pe.setPendingMelodySeed(s);
                    if (reseedQ) engine.pe.setPendingQmixSeed(s);   // q-mix own axis (SB_ABRESEED_Q); shares the single SEED jack value
                    if (expanderManager.cachedChangeAlleyV2)
                        expanderManager.cachedChangeAlleyV2->reseedCorrKeys(s);
                } else {
                    if (reseedR) engine.pe.setPendingRhythmReseedRoll(0.f, /*full=*/true);
                    if (reseedM) engine.pe.setPendingMelodyReseedRoll(0.f, /*full=*/true);
                    // CA mirrors rhythm/melody: unpatched -> full internal entropy (not the
                    // lossy 0..10 float), keeping all three families consistent.
                    if (reseedQ) engine.pe.setPendingQmixReseedRoll(0.f, /*full=*/true);   // q-mix own axis (SB_ABRESEED_Q)
                    if (expanderManager.cachedChangeAlleyV2)
                        expanderManager.cachedChangeAlleyV2->seedCorrKeysInternal();
                }
            }
            if (resetImmediate) {
                engine.pe.applyPendingSeedsAndRedraw(modeController->currentPatternInput);
            }
        }
        resetArmed = false;
    }

    // Helper to sample a seed value (float 0..10) from either SEED input (if connected) or internal RNG.
    // Helper to sample a seed value (float 0..10) from either SEED input (if connected) or internal RNG.
    // The action of sampling is performed when user presses DICE (or dice is triggered via gate assignment).
    float Monsoon::sampleSeedFromSource() {
        // If SEED_INPUT is connected, use it (clamped) as sample-and-hold.
        if (inputs[SEED_INPUT].isConnected()) {
            float v = inputs[SEED_INPUT].getVoltage();
            v = clampv<float>(v, 0.f, 10.f);
            return v;
        }
        // Otherwise fall back to internal RNG. 
        float u = rack::random::uniform(); //  default internal RNG
        // scale to 0..10
        return (float)(u * 10.0);
    }

    // A MAIN dice gesture. Whether it RESEEDS is governed solely by the
    // "Reseed on roll" option — NOT by the SEED cable. The SEED cable only
    // determines the seed SOURCE when we do reseed (CV if patched, else full
    // 64-bit internal entropy). Neither source is privileged.
    // Shared by the panel dice buttons and gate "Re-dice". TRIAL dice never come
    // here (setPending*Trial directly) and never reseed.
    void Monsoon::diceRhythm() {
        // MAIN dice = plain roll: advance the draw stream, no reseed. Reseed is NOT a roll behavior
        // under the scrub model (it injects fresh entropy -> breaks counter-reproducibility past the
        // reseed point). Reseed lives on RESET instead (reseedOnRestart). (Step 6.)
        rhythmMode = 0;
        engine.pe.setPendingRhythmRoll();
    }
    void Monsoon::diceMelody() {
        melodyMode = 0;
        engine.pe.setPendingMelodyRoll();   // plain roll; reseed lives on RESET (Step 6)
    }
    void Monsoon::diceQmix() {
        // Task 4 (QMIX): mirror diceMelody — plain roll on the q-mix stream (own Philox stream).
        qmixMode = 0;
        engine.pe.setPendingQmixRoll();
    }

    // Single definition of every die-action. Fired by G3 (menu-routed) and by
    // Raffles's dedicated gates (and any future source) — DRY.
    void Monsoon::fireDieAction(int a) {
        switch (a) {
            case DA_REDICE_R:      diceRhythm(); break;
            case DA_REDICE_M:      diceMelody(); break;
            case DA_REDICE_Q:      diceQmix(); break;
            // (switch-qmix-mode) ONE path for every live/static toggle — the LOSSLESS
            // switch (cache + restore), not a bare flag flip: Gate 3's assignable and
            // Raffles's dedicated gates now behave identically to the context menu.
            case DA_LIVESTATIC_R:  switchRhythmMode(); break;
            case DA_LIVESTATIC_M:  switchMelodyMode(); break;
            case DA_LIVESTATIC_Q:  switchQmixMode(); break;
            case DA_RESEED_RESTART:reseedOnRestart = !reseedOnRestart; break;
            case DA_LASTDICE_R:    rhythmMode = 0; engine.pe.setPendingRhythmLastRoll();  break;
            case DA_LASTDICE_M:    melodyMode = 0; engine.pe.setPendingMelodyLastRoll();  break;
            case DA_LASTDICE_Q:    qmixMode = 0; engine.pe.setPendingQmixLastRoll();  break;
        }
    }



// ---------------- Helper: phrase boundary hook -------------------------------
// Called at phrase boundary (stepIndex wraps from endStep back to startStep).
// Seeds are applied FIRST so the subsequent redraw uses the new RNG state.

void Monsoon::onPhraseBoundary_() {
    // Per-stream behavior is handled inside the draw path via rhythmDrawDir()/
    // melodyDrawDir(): a REVERSIBLE stream under backward phase steps its signed index
    // -1 (regenerating the previous draw); a NORMAL stream always steps +1 ("keeps
    // rolling" even in reverse — no backward draw-tracking). So the same redraw path is
    // correct in both directions; we just drive it every boundary that has a pending
    // dice action, exactly as forward. Modes A-D always run forward.
    engine.pe.onPhraseBoundary(modeController->currentPatternInput);

    // Dice-undo (item 4): if this boundary committed a USER ROLL, applyPendingSeedsAndRedraw
    // filled pe.diceUndoPending with the before/after (seedFloat, counter). Publish it to the
    // lock-free ring for MonsoonWidget::step() to turn into a Rack history action (UI thread).
    if (engine.pe.diceUndoPending.valid) {
        const auto& c = engine.pe.diceUndoPending;
        DiceUndoSnapshot s;
        s.movedR = c.movedR;         s.movedM = c.movedM;         s.movedQ = c.movedQ;
        s.rSeedBefore = c.rSeedBefore; s.mSeedBefore = c.mSeedBefore; s.qSeedBefore = c.qSeedBefore;
        s.rSeedAfter  = c.rSeedAfter;  s.mSeedAfter  = c.mSeedAfter;  s.qSeedAfter  = c.qSeedAfter;
        s.rCtrBefore  = c.rCtrBefore;  s.mCtrBefore  = c.mCtrBefore;  s.qCtrBefore  = c.qCtrBefore;
        s.rCtrAfter   = c.rCtrAfter;   s.mCtrAfter   = c.mCtrAfter;   s.qCtrAfter   = c.qCtrAfter;
        publishDiceUndo(s);
        engine.pe.diceUndoPending.valid = false;   // consumed
    }
}

// ---------------- Helper: expander change hook -------------------------------
//
// Expander topology:
//   [ScaleExpander] — [Monsoon] — [DNAExpander] — [PolyVoiceExpander]
//
// The left expander is always the scale/CV expander.
// The right side is a chain: Monsoon checks its immediate right for DNA or
// PolyVoice.  If DNA is present, PolyVoice is expected to the right of DNA
// and is reached by walking one step further.  If no DNA is present,
// PolyVoice may attach directly to Monsoon's right.
// Deletion is the event onExpanderChange cannot see: removing a module with no
// adjacent neighbour fires no slot-change handler anywhere, so an event-only
// epoch keeps every memoized pointer to the removed Monsoon alive after free
// (ModuleLookupCore). onRemove is the missing bump (L6 grep-gate pins this).
void Monsoon::onRemove(const RemoveEvent& e) {
    Module::onRemove(e);
    redDot::bumpTopologyEpoch();
}

void Monsoon::onExpanderChange(const ExpanderChangeEvent& e) {
    // THE LOOKUP AUTHORITY (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START): the event is
    // the sole trigger — it bumps the global topology epoch (every consumer's memo
    // re-resolves on its next read).
    redDot::bumpTopologyEpoch();
    // DO NOT scan here. Rack fires onExpanderChange UNDER the engine mutex during module removal, and
    // updateExpanderPointers() calls getModuleIds(), which re-locks that non-recursive mutex → deadlock
    // (Rack hangs when a Monsoon neighbour is deleted — and when Monsoon itself is deleted next to a
    // neighbour, since the detach fires this handler too). The eager call was only a latency
    // optimisation: process() re-resolves on the next Control tick via lookupEpochStale() (see the
    // Control block, ~line 1749), the deferred pattern EVERY other family handler already uses
    // (MonsoonStraitsExpander / StraitsLaneExpander etc. only bump the epoch here). getModuleIds() is
    // documented elsewhere as the re-lock hazard (Intertropical.cpp "process() is the safe place").
    (void)e;
}

// ---------------- Helper: reset hook -----------------------------------------
void Monsoon::onReset() {
    Module::onReset();
    initialize();   // resets all module state to defaults
    clock.reset();  // resets ClockEngine timing
    phaseDistHold_[0].reset();   // the PPQN-cell holds re-seed on the next Mode-E sample (CC_FIX_PHASE_DISTORT_AT_PPQN)
    phaseDistHold_[1].reset();
}


// Returns note length index: NOTE VALUE sets the base, VARIATION randomly biases it.
// NOTEVALS.allowedPPQN bitmask: 1=PPQN1, 2=PPQN4, 4=PPQN24
// ppqnSetting raw values: 1, 4, 24 — must be converted to bitmask before use.
int Monsoon::computeNoteLengthIdx(int requestedIdx, int ppqnMask) { return engine.computeNoteLengthIdx(requestedIdx, ppqnMask); }


// ---------------- Replacement for process() ---------------------------------
// Full logic for all modes inline here
// Calls helper functions as needed
// ── THE ARMING-GATE SCAN ─────────────────────────────────────────────────────────────────────
// Every gate that ARMS something is detected here and nowhere else. See dsp/ArmingGateScan.hpp
// for why position matters more than rate: the value goes into a LatchedControl and commits at a
// musical boundary, so what has to be consistent is WHERE the edge is seen relative to
// mc.executeMode -- not how often it is looked for. Scanning after the advance misses that
// wrap however often it runs, which is what Raffles did.
//
// Counts only; it applies nothing. The consumers read the counters and diff them unsigned.
void Monsoon::scanArmingGates() {
    if (!rateManager.ticked(kArmingScanRate)) return;

    {   // G4: the reverse arm. Mono jack.
        auto& in = inputs[GATE4_INPUT];
        const float v = in.getVoltage(0);
        redDot::scanArmingJack(armG4_, in.isConnected() ? 1 : 0, in.isConnected() ? &v : nullptr);
    }

    // The Macro tier's direction gate-mod jacks, through the surface so this works whether the
    // tier is hosted by the standalone panel or by a fold container. Mono jacks.
    if (redDot::MacroTierSurface* sfc = expanderManager.cachedMacroSandsVisual) {
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            rack::engine::Input* in = sfc->macroDirModPort(l);
            const float v = in ? in->getVoltage(0) : 0.f;
            redDot::scanArmingJack(armMacroDir_[(std::size_t)l],
                                   (in && in->isConnected()) ? 1 : 0,
                                   (in && in->isConnected()) ? &v : nullptr);
        }
        rack::engine::Input* vin = sfc->macroVoiceLorDirModPort();
        const float vv = vin ? vin->getVoltage(0) : 0.f;
        redDot::scanArmingJack(armMacroVlorDir_,
                               (vin && vin->isConnected()) ? 1 : 0,
                               (vin && vin->isConnected()) ? &vv : nullptr);
    }

    // East's direction and delegation gate-mod jacks: 7 lanes each plus the two voice rows,
    // POLY -- a direction cycle on voice 7 is not one on voice 3, so these are scanned per
    // channel. East keeps the counters next to its jacks and applyGateMods consumes them from
    // the widget's step(), where the mono-authority resolution and the broadcast convention
    // live; this only detects. The channel count is recorded by the scan, which is what
    // applyGateMods reads to decide broadcast.
    if (StraitsEastSandsVisual* ev = expanderManager.cachedEastSandsVisual) {
        auto scanPoly = [](redDot::ArmingJack& j, rack::engine::Input& in) {
            if (!in.isConnected()) { redDot::scanArmingJack(j, 0, nullptr); return; }
            const int ch = std::min(in.getChannels(), redDot::kArmingMaxChannels);
            float v[redDot::kArmingMaxChannels];
            for (int c = 0; c < ch; ++c) v[c] = in.getVoltage(c);
            redDot::scanArmingJack(j, ch, v);
        };
        for (int l = 0; l < dotModular::SandsGrid::EAST_LANES; ++l) {
            scanPoly(ev->armDir_[(std::size_t)l],   ev->inputs[StraitsEastVisualIds::dirModId(l)]);
            scanPoly(ev->armDeleg_[(std::size_t)l], ev->inputs[StraitsEastVisualIds::delegModId(l)]);
        }
        scanPoly(ev->armVlorDir_,   ev->inputs[StraitsEastVisualIds::vlorDirModId()]);
        scanPoly(ev->armVlorDeleg_, ev->inputs[StraitsEastVisualIds::vlorDelegModId()]);
    }

    // Raffles's 11 die-action gates. Mono jacks on the expander, read straight off the resolved
    // pointer -- the zero-delay pattern, same sample, no message buffer.
    if (rack::Module* cw = expanderManager.cachedRafflesExpander) {
        for (int i = 0; i < 11; ++i) {
            auto& in = cw->inputs[MonsoonIds::RAFFLES_GATE_REDICE_R + i];
            const float v = in.getVoltage(0);
            redDot::scanArmingJack(armRaffles_[(std::size_t)i],
                                   in.isConnected() ? 1 : 0, in.isConnected() ? &v : nullptr);
        }
    }
}

void Monsoon::process(const ProcessArgs& args) {

    // Flush denormals to zero on the audio thread. Decaying float state (pulses,
    // smoothing, pitch CV) can drift into the denormal range, where FPU ops cost
    // ~10-100x normal — a classic cause of sudden CPU spikes that scale with the
    // number of active voices. With -ffast-math and no software flushing, this
    // guard is the standard Rack-plugin fix and costs nothing in the normal case.
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
#endif

    MONSOON_PROF_BEGIN(head);   // head: warp-mirror wire + input fetch
    // Warp mirror (CC_PROMPT_03 STEP 4): wire the editor's warp bank into the engine
    // BEFORE any draw/consumer this block. Per-block pointer compare — a no-op after
    // the first block; the first wire triggers the initial full mirror rebuild (the
    // 02 defaults are all-Identity + w=0, so this is a byte-identical no-op today —
    // pinned by test_warp_mirror S7). Patch loads mutate the bank in place (same
    // address) and are covered by pendingRegenB → recomputeEffective* → rebuild.
    engine.pe.setWarpBank(&editor.warp);

    // CC_PROMPT_04 (warp UI): the bank POINTER is wired here (above), but the pending
    // UI warp-edit scope is now DRAINED in the control-rate block, gated on
    // lockManager.queueFires() — warp edits respect Lock and commit on the phrase
    // boundary, the same contract as the CA/Sands pending machinery (G4 lock-gating,
    // audit #377). See the gated drain after expanderManager.sync().

    // The distribution send-bus watchdog (see the state comment in Monsoon.hpp): the
    // SandsDistributionExpander republishes its deltas + bumps its role's heartbeat
    // every CONTROL TICK (/32-ish — 1.5 kHz, see its controlDiv_); the 0.5 s idle bound
    // below leaves ~750x margin over that tick, so dividing the publish cannot trip this
    // watchdog. A frozen heartbeat with deltas live means that publisher is gone
    // (deleted / bypassed) — drop its plane so nothing latches. Audio thread, same
    // writer discipline as the rebuild switch above.
    for (int pi = 0; pi < 2; ++pi) {
        if (editor.warp.distPublishSeq[pi] != distWatchSeq_[pi]) {
            distWatchSeq_[pi]  = editor.warp.distPublishSeq[pi];
            distWatchIdle_[pi] = 0.f;
        } else if (editor.warp.distDeltasActive) {
            distWatchIdle_[pi] += args.sampleTime;
            if (distWatchIdle_[pi] >= 0.5f) {
                distWatchIdle_[pi] = 0.f;
                if (pi == 0) clearDistGlobalDeltas();   // the cross-voice publisher died
                else         clearDistOwnDeltas();      // the per-voice publisher died
            }
        }
    }

    // The SUBGATE watchdog (the same law, the Straits subgate publishers): the
    // subgate BASE bumps editor.subgate.publishSeq[0] every block it lives
    // (global deltas); the SUBPANELS share slot 1 (per-voice deltas). A frozen
    // heartbeat with deltas live drops that plane — a deleted/unplugged surface
    // must not leave its mod component latched.
    for (int pi = 0; pi < 2; ++pi) {
        if (editor.subgate.publishSeq[pi] != subgateWatchSeq_[pi]) {
            subgateWatchSeq_[pi]  = editor.subgate.publishSeq[pi];
            subgateWatchIdle_[pi] = 0.f;
        } else if (editor.subgate.deltasActive) {
            subgateWatchIdle_[pi] += args.sampleTime;
            if (subgateWatchIdle_[pi] >= 0.5f) {
                subgateWatchIdle_[pi] = 0.f;
                if (pi == 0) clearSubgateGlobalDeltas();   // the base (globals) died
                else         clearSubgateOwnDeltas();      // the subpanels (per-voice) died
            }
        }
    }

    // --- Audio-rate Input Fetching ---
    InputState input;
    input.clk   = cachedClkConnected ? inputs[CLK_INPUT].getVoltage() : 0.f;
    input.gate1 = cachedGate1Connected ? inputs[GATE1_INPUT].getVoltage() : 0.f;
    input.gate2 = cachedGate2Connected ? inputs[GATE2_INPUT].getVoltage() : 0.f;
    input.gate3 = cachedGate3Connected ? inputs[GATE3_MOD_INPUT].getVoltage() : 0.f;
    input.run   = cachedRunConnected ? inputs[RUN_GATE_INPUT].getVoltage() : 0.f;
    input.reset = cachedResetConnected ? inputs[RESET_TRIGGER_INPUT].getVoltage() : 0.f;
    input.cv1   = cachedCv1Connected ? inputs[CV1_INPUT].getVoltage() : 0.f;
    // q-mix axis: CV2 is the quantise pitch source for ANY mode (collapse: pitch origin is no
    // longer a mode). Read it whenever patched; beginQuantiserSource_ consumes it per step.
    input.cv2   = cachedCv2Connected ? inputs[CV2_INPUT].getVoltage() : 0.f;
    // PHASE TIER Stage 2: CV3 at audio rate — the SUBPHASE input in the phase origin
    // (modeSelect == 2; Rodney: "Lets use cv3 in for subphase"). Outside Mode E the
    // assignable path below reads CV3 on its own throttled cadence and this fetch is inert.
    input.cv3   = cachedCv3Connected ? inputs[CV3_MOD_INPUT].getVoltage() : 0.f;

    // Logic References (Eliminate pointer indirection in hot path)
    TimingController& tc = *timingController;
    ModeController& mc = *modeController;
    CVRouter& cvr = *cvRouter;

    MONSOON_PROF_END(head);
    MONSOON_PROF_BEGIN(clockPhase);
    // ── Centralised clock tick (processes CLK IN once, before all mode handlers) ──
    // Derives bpm from external clock period or BPM knob, emits sixteenthEdge + quarterEdge.
    clock.process(
        input.clk,
        cachedClkConnected,
        cachedBpmParam,
        ppqnSetting,
        args.sampleTime
    );
    bpm = clock.bpm;  // keep module-level bpm in sync for note duration calculations

    // ── Mode E: external PHASE ramp on CV1 drives the pulse grid ──
    // In Mode E, CV1 is EXCLUSIVELY the phase input (it takes over CV1's meaning,
    // mirroring how Mode B repurposes gate1). The PhaseEngine emits the same
    // pulseEdge/sixteenthEdge/quarterEdge contract as the clock, plus a reverse flag.
    if (modeSelect == 2) {   // phase origin (was E/F) — phase-driven
        // Phase source: CV1 when patched, else the manual PHASE_PARAM knob (0..1 of the
        // knob = 0..phaseInMax volts = one bar ramp). The knob path reports connected=true
        // to the PhaseEngine so it drives the grid identically -- this is what lets a DAW
        // automate PHASE_PARAM to run Mode E with no CV cable (e.g. Bitwig Grid phase out).
        float phaseVolt;
        bool  phaseDriven;
        if (cachedCv1Connected) {
            phaseVolt   = input.cv1;
            phaseDriven = true;
        } else {
            // knob 0..1 -> 0..phaseInMax volts (one upward ramp cycle over the full range)
            phaseVolt   = params[PHASE_PARAM].getValue() * phase.phaseInMax;
            phaseDriven = true;
        }
        // PHASE TIER Stage 1: the phase span follows the ACTIVE pattern length (phase
        // 0→1 = patternLength steps — one bar at 16, two bars at 32). Default in the
        // engine is 16; this feed is what makes the span live. One block of latency
        // behind updateWindow (the throttled control block) — the same cadence every
        // other length-change consumer rides, absorbed by the snap/drift machinery.
        phase.patternLength = engine.cachedLength;

        // ── §14 TASK 3: THE PHASE TIER THROUGH ITS SET (the shared primitive) ──────
        // CC_PROMPT_PHASE_DISTORTION_EXPANDER: "Apply the shared primitive to the
        // phase and to the subphase with the selected sets." The snapshot's identity
        // flag (computed at the Control-tier snapshot) is the Stage-1 gate's bypass:
        // an identity set — or no expander at all — runs the RAW path VERBATIM (the
        // bit-identity gate holds because the voltage never round-trips through the
        // normalised domain: the original variable is handed to the engine as-is).
        // Non-identity: distort in the normalised domain [0,1) — the primitive is the
        // ONE implementation (dotModular::phaseDistort, the same composed chain + mix
        // the lane draws run) — and hand the engine the distorted voltage. The
        // quantise-to-pulses step is NOT repeated here: the existing machinery below
        // (PhaseEngine's pulse-grid mapping, snapToPhaseStep, the drift check) IS the
        // quantise ("as the existing snap does" — a second copy would break the §14
        // single-implementation gate). An ATOM on the path freezes the playhead
        // naturally: the distorted ramp sits still on the plateau, the engine sees no
        // motion, the escape is modulating warp/atom position/size (the decided edge
        // case); a GAP crossing is a single-sample jump over the grid — the EXISTING
        // jump contract (jumpSteps replay + snap) handles it, no new jump class.
        if (!phaseDistIdentity_[0]) {
            const double uT = phase.normPhase(phaseVolt);
            // CC_FIX_PHASE_DISTORT_AT_PPQN steps 1-2 (docs tip 9b900695): the transform
            // is evaluated ONCE PER PPQN CELL of the input and held until the next cell —
            // the input cell from the EXISTING quantisation (the plain path's own probe,
            // llround, the CC_FIX_PHASE_RUN_AT_PPQN adjudication), the fire at the cell's
            // OWN grid point (bit-identical to a per-sample evaluation there), the held
            // value reused between cells — no other per-sample transform call. The grid
            // mirrors the engine's own PPB (PULSES_PER_STEP·plen — the same expression
            // PhaseEngine::process derives from the same two feeds; CC_PROMPT_PPQN_48:
            // the STEP grid, 96 cells at any PPQN for a 16-step pattern). Steep stretches and
            // atom/gap edges narrower than a cell land on the next evaluation point —
            // the spec's PPQN-landing rule applied to the transform (the doc's WHAT
            // CHANGES). Identity keeps the raw path verbatim (step 3; the hold resets so
            // no stale set's value rides an identity episode). The DISPLAY path (the
            // curve widget + the phase markers) keeps its own video-rate evaluation —
            // step 4 — the two never cross.
            const long plen = (long)(phase.patternLength > 0 ? phase.patternLength : 16);
            // CC_PROMPT_PPQN_48: the held-cell grid is the SPAN's STEP grid —
            // PULSES_PER_STEP·plen (a step is 6 pulses, FIXED) — the same 96-cell
            // grid at 24 and at 48, and the SAME grid the standalone PhaseDistortion
            // runs (PhaseDistCore's kSpan) — the two consumers agree at every PPQN
            // (the doc's stage-5 held-cell gate). At 24 this is the old p16·plen
            // bit-for-bit (6 = PULSES_PER_STEP there).
            phaseVolt = phaseDistHold_[0].processTransport(uT, (long)PULSES_PER_STEP * plen,
                                                           phaseDistSnap_[0].cell(), phase.phaseInMax);
        } else {
            phaseDistHold_[0].reset();   // step 3: the raw path needs no held value
        }

        // ── PHASE TIER Stage 2: the SUBPHASE TIER via CV3 ──────────────────────────
        // In Mode E, CV3 is EXCLUSIVELY the subphase input (the exact mirror of Mode E
        // taking over CV1; Rodney: "Lets use cv3 in for subphase"). UNPATCHED = Stage 1 exactly (the bit-identical gate).
        // PATCHED: the quotient/remainder — the transport phase is QUANTISED to select
        // the region (regionSize = the SUBPHASE CALIBRATION knob, quarter .. bar), the
        // subphase positions WITHIN it. Inside PhaseEngine::processTiers; the same jump/
        // replay/snap/drift machinery consumes the composed position.
        bool effReverse;
        if (cachedCv3Connected) {
            // THE CALIBRATION SNAPS TO PULSES (Rodney, decided — the tier branch's
            // CC_PROMPT_PHASE_TIER CALIBRATION section: "The calibration snap-to-pulses
            // fix above is small and can ride with it"). The knob is a DETENT picker
            // over the straight 24-PPQN pulse list — bar/half/quarter/eighth/16th =
            // {96,48,24,12,6} pulses = {16,8,4,2,1} sixteenths — so the region index
            // and the within-region position always come from an INTEGER pulse count
            // (no fractional regions can return), region boundaries always fall on
            // pulse positions, and the list tiles the 96-pulse bar exactly. Knob 1.0
            // = bar (the shipped default unchanged); a persisted continuous value
            // lands on the NEAREST detent.
            static constexpr int kCalSixteenths[5] = {16, 8, 4, 2, 1};   // bar, half, quarter, eighth, 16th
            const float calV = params[SUBPHASE_CAL_PARAM].getValue();
            const int det = std::clamp((int)std::lround((1.0 - (double)calV) * 4.0), 0, 4);
            const double regionSixteenths = (double)kCalSixteenths[det];

            // ── §14 TASK 3: the SUBPHASE through ITS set (the same primitive; the
            // unpatched case never reaches here — the unpatched branch IS the
            // identity, "the Monsoon behaves exactly as today") ─────────────────────
            float subVolt = input.cv3;
            if (!phaseDistIdentity_[1]) {
                const double uS = phase.normPhase(subVolt);
                // CC_FIX_PHASE_DISTORT_AT_PPQN step 5: the subphase follows the same
                // rule with its OWN cell, on the REGION-RELATIVE grid — the fine term's
                // own quantisation (floor of s·regionPulses inside tierPulseFor; the
                // engine's within-region law — llround would leak one pulse across the
                // region boundary at s → 1⁻). regionPulses = rF·PPB =
                // regionSixteenths·pulsesPer16th — exactly the engine's fine-term scale
                // (the same detent list the calibration snaps to, times the pulse grid).
                const long regionPulses =
                    (long)kCalSixteenths[det] * (long)redDot::PhaseEngine::pulsesPer16th(ppqnSetting);
                subVolt = phaseDistHold_[1].processSubphase(uS, regionPulses,
                                                            phaseDistSnap_[1].cell(), phase.phaseInMax);
            } else {
                phaseDistHold_[1].reset();   // step 3: the raw path needs no held value
            }
            phase.processTiers(phaseVolt, subVolt, true, regionSixteenths,
                               args.sampleTime, ppqnSetting);
            // THE SIGN PRODUCT (the semantic direction, decided — "the same sign-product
            // composition as voice and lane direction (playhead × voice × lane)"):
            // dirT · dirS, and a FLAT tier carries NO direction ("no memory; decided") —
            // a neutral factor contributes no flip, the product degenerates to the other
            // tier's sign. Neutral maps forward, matching the stalled-ramp reading the
            // transport-only path has always had (reverse = (step < 0)). Unpatched, this
            // expression IS phase.reverse — the bit-identical bridge.
            int tDir = (phase.dirT == 0) ? 1 : phase.dirT;
            int sDir = (phase.dirS == 0) ? 1 : phase.dirS;
            effReverse = (tDir * sDir) < 0;
        } else {
            phaseDistHold_[1].reset();   // CV3 unpatched IS the identity — no held value rides an unpatched gap
            phase.process(phaseVolt, phaseDriven, args.sampleTime, ppqnSetting);
            effReverse = phase.reverse;
        }
        // (CC_FIX_PHASE_DERIVED_BPM: the sync that read the phase engine's derived bpm
        // into the module-level mirror is GONE — it was the ONLY reader of that
        // derivation, and the mirror itself has no readers of its own: a dead chain.
        // The internal clock's own mirror sync (bpm = clock.bpm, above) is untouched.)
        modeController->setPhaseReverse(effReverse);
        engine.pe.setReverseActive(effReverse);
    } else {
        // CLOCK / GATE origins (CC_PROMPT_CLOCK_GATE_REVERSE): the draw axis follows the
        // engine's COMMITTED reverse latch — armed by the panel or G4, promoted at the phrase
        // wrap — instead of the hardcoded false this used to force.
        //
        // ONE WRITER. The draw axis is set here and nowhere else: this site picks the source
        // by origin (phase.reverse above, the latch here) rather than each origin's path
        // writing it for itself. The controller only passes `dir` to the executors. Two
        // writers would have made the draw axis depend on which ran later in process(),
        // which is the kind of ordering dependency that does not survive a refactor.
        engine.pe.setReverseActive(engine.reverseActive());
    }

    MONSOON_PROF_END(clockPhase);
    MONSOON_PROF_BEGIN(gatesTrig);
    // ── Run/Reset Gate Processing ──
    runGateActive = tc.processRunGate(
        runGateActive,
        input.run,
        cachedRunBtn
    );
    
    tc.processResetGate(
        input.reset,
        cachedResetBtn
    );
    
    resetArmed = tc.isResetArmed();
    outputs[RESET_TRIGGER_OUTPUT].setVoltage(tc.getResetPulseOutput(args.sampleTime));
    
    // ── Handle Reset Trigger ──
    if (resetArmed && runGateActive) {
        handleRestart(/*manual=*/true, /*resetImmediate=*/true);
        tc.clearReset();
    } else if (!runGateActive) {
        tc.clearReset();
    }

    // ── Gate Edge Detection ──
    auto gateEdges = tc.processGateEdges(input.gate1, input.gate2);
    input.gate1Rise = gateEdges.gate1Rise;
    input.gate2Rise = gateEdges.gate2Rise;

    // ── Gate 2/3 routing (mode-dependent) — GATE_SUBDIVISION_STEP_GATE.md (ghost extension) ──
    // GATE origin (was B/D): Gate 1 = main, Gate 2 = ratchet (in-gate), Gate 3 = ghost (in-gap).
    //   The section-421 mode-agnostic invariant: gate topology is one path; only the pitch source
    //   differs (now the q-mix axis, not a mode).  clock/phase: Gate 3 = die-action (gate3Target menu).
    input.subGateConnected = false; input.subGateRise = false;
    input.ghostConnected = false; input.ghostRise = false; input.ghostHigh = false;
    const bool gate3Rise = cachedGate3Connected && gate3Trig.process(input.gate3, 0.1f, 1.f);
    // REVERSE MODE: cycle the direction flip from either source. The flip does NOT happen here —
    // cycleReverse only stages, and the engine's reverseLatch_ commits it at the next phrase
    // wrap, which is what keeps a mid-phrase jolt impossible. Mode-agnostic on purpose: the
    // phase origin has its own reverse source, and arming while in phase mode simply leaves
    // a staged value that applies when the user returns to clock or gate.
    //
    // RATE MANAGER (S7): tickClocks() — ONCE per sample, at the earliest consumer. It MOVED
    // here from the light/UI block below when scanArmingGates became an earlier consumer of
    // ticked(Control): read before this call and the Control tick is the PREVIOUS sample's. It
    // advances only the Control (~1500 Hz) and Frame (~90 Hz) tiers, and nothing between here
    // and the old site reads either, so moving it up only makes the same flags available
    // sooner within the same sample. Step and PPQN are advanced by the transport, not here.
    rateManager.tickClocks();

    // Both sources go through the ONE engine method, so a second press OR a second gate rise
    // before the boundary cancels the flip — see cycleReverse for why the cycle is the right
    // family here and dice is not.
    {
        // THE SCAN RUNS HERE, before the transport block below and therefore before
        // mc.executeMode -- that ordering is the whole point, and lint_arming_gate_one_scan
        // pins it. tickClocks() moved above this so the Control tick is THIS sample's.
        scanArmingGates();

        // G4's consumer sits beside the scan, so it consumes immediately. The counter still
        // earns its place: a second rise inside one scan period is invisible either way (the
        // low between them was never sampled), but the unsigned diff is the same shape East's
        // frame-rate consumer needs, and one shape beats two.
        const int  g4Edges = redDot::takeArmingEdges(armG4_, armG4Seen_, 0);
        const bool btnRise = reverseBtn.process(params[REVERSE_PARAM].getValue() > 0.5f);
        // cycleReverse is idempotent per the note above: a second rise before the boundary
        // cancels the flip. So N edges is N cycles, not one.
        for (int k = 0; k < g4Edges; ++k) engine.cycleReverse();
        if (btnRise) engine.cycleReverse();

        // MACRO DIRECTION GATE-MOD. This used to live in the Macro panel's own process(), which
        // is why a fold's dir-mod jacks were dead: a band is a widget in the container and has
        // no process() to run. Consuming here also fixes the ordering -- detected in the
        // expander, the edge had no defined position against mc.executeMode at all.
        // Each edge cycles Fwd -> Rev -> Pend -> PingPong -> Fwd; the commit is still the
        // macroDirLatch_'s, at laneFlipQuant (Phrase by default).
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {
            const int n = redDot::takeArmingEdges(armMacroDir_[(std::size_t)l],
                                                  armMacroDirSeen_[(std::size_t)l], 0);
            if (n <= 0) continue;
            // Editor row == engine lane (identity), so l indexes globalDir directly. They
            // differed once, and cycling the row advanced REST's direction.
            int cur = (int)std::lround(getGlobalDir(l));
            setGlobalDir(l, (float)((cur + n) % 4));
        }
        // The voice row's direction: the GLOBAL voiceLorMacroDir every follow-Macro voice reads,
        // so the whole locked ensemble moves together.
        if (const int n = redDot::takeArmingEdges(armMacroVlorDir_, armMacroVlorDirSeen_, 0)) {
            int cur = (int)std::lround(rack::math::clamp(getVoiceLorMacroDir(), 0.f, 3.f));
            setVoiceLorMacroDir((float)((cur + n) % 4));
        }
    }
    if (modeSelect == 1) {
        // GATE origin: TWO explicit subgate inputs, NO normalling (GATE_SUBDIVISION_STEP_GATE.md §271).
        // Gate 1 = main, Gate 2 = ratchet, Gate 3 = ghost (the §421 mode-agnostic invariant; pitch
        // source is the q-mix axis, not a mode).
        //   SUBGATE_RATCHET = Gate 2 — clocks IN-GATE subdivision (ratchet/tie/rest/legato within
        //     gates). Accepts a trigger OR gate (onset-only: the rising edge is all it needs; the
        //     cell length is bounded by the MAIN gate per the clip rule + the next ratchet onset).
        //   SUBGATE_GHOST   = Gate 3 — clocks GHOST-fill IN THE GAPS. Needs a gate (rise = onset,
        //     width = ghost length); a trigger renders as a short blip (the trigger's own short
        //     width — no invented duration, no stretching to the next event). Unpatched = no ghosts.
        // Region-select the edge: ratchet fires only in-gate, ghost only in-gap — so the engine can
        // tell which fired (ghost is variation-gated; ratchet is not).  Main (Gate 1) rise is
        // separate and always wins.  No Gate3->Gate2 fallback: each input does one job, explicitly.
        const bool inGate = tc.getGate1SchmittHigh();   // hysteresis-filtered (robust vs noisy gates)
        input.subGateConnected = cachedGate2Connected;
        input.ghostConnected = cachedGate3Connected;
        input.subGateRise = (inGate && cachedGate2Connected) ? input.gate2Rise : false;   // ratchet: in-gate, Gate 2 only
        // Ghost coincidence (GATE_SUBDIVISION_STEP_GATE.md §437): the main gate OWNS its edge
        // samples — a rise is a note-START, a fall is a note-END; neither is "gap", so a ghost is
        // IGNORED on BOTH main-gate edges and resumes >=1 sample into the gap. The rise edge is
        // already suppressed (!inGate false); the FALL edge needs the prev-sample state: a ghost
        // onset on the fall sample (prevInGate && !inGate) is suppressed. So a ghost fires iff the
        // gate was ALREADY low last sample AND this sample — genuinely in the gap, one sample clear
        // of the fall. (prevGate1SchmittHigh here is last sample's level — routing runs before
        // IMPL 2b refreshes it.)
        const bool genuinelyInGap = !inGate && !prevGate1SchmittHigh;
        input.ghostRise = (genuinelyInGap && cachedGate3Connected) ? gate3Rise : false;
        input.ghostHigh = cachedGate3Connected ? (input.gate3 >= 1.0f) : false;           // no fallback to Gate 2
    } else {
        // clock/phase: Gate 3 = die-action.
        if (gate3Rise) {
            static const int g3map[] = { DA_REDICE_R, DA_REDICE_M, DA_REDICE_Q,
                DA_LIVESTATIC_R, DA_LIVESTATIC_M, DA_LIVESTATIC_Q, DA_RESEED_RESTART };
            if (gate3Target >= 0 && gate3Target < (int)(sizeof(g3map)/sizeof(g3map[0])))
                fireDieAction(g3map[gate3Target]);
        }
    }

    // ── Gate Assignment Handling ──
    // The GATE origin (1) uses Gate 1 as the main gate + Gate 2 as the ratchet sub, so Gate 1 is NOT
    // assignable there (it drives the playhead); Gate 2 is the ratchet sub (left assignable in
    // clock/phase as before).
    if (modeSelect != 1) { // gate origin uses Gate 1 for input driving
        tc.handleGate1Assignment(gate1Assign, input.gate1Rise);
    }
    if (modeSelect != 1) { // gate origin uses Gate 2 as the ratchet sub
        tc.handleGate2Assignment(gate2Assign, input.gate2Rise, tc.getGate2High(), invertMuteLogic);
    }

    MONSOON_PROF_END(gatesTrig);
    MONSOON_PROF_BEGIN(shophouse);
    // --- Shophouse scale expander: sync + apply the ACTIVE front's scale EVERY process frame,
    //     independent of the clock (so editing a scale knob dims the faders immediately, and it
    //     works even when the sequencer is stopped). The boundary-quantised FRONT SWITCH (CV) is
    //     handled separately inside the clock-edge path. Recompute the mask only when it changes. ---
    if (auto* shop = expanderManager.cachedShophouseExpander) {
        shop->syncEntriesFromParams();
        scaleManager->lockScaleNotes =
            shop->params[ShophouseIds::CONSERVATION_PARAM].getValue() > 0.5f;
        const auto& e = shop->list.activeEntry();
        // MONSOON_SCALE_AUTHORING (Option B): the Shophouse pushes the active entry as a NON-DESTRUCTIVE
        // override mask — factory (scale,root) OR a loaded custom .dmtune mask (e.isCustom). Boundary-
        // quantised: the desired mask is computed every frame (so a knob/front edit dims the faders at
        // once) but only COMMITTED via setOverrideMask on the phrase boundary (wrapped), never mid-
        // phrase. The arbiter (resolveScaleMask) is the revert cache: clearOverrideMask() on detach
        // (else-branch) falls through to authored→factory→all-12, so the Monsoon's own scale returns.
        // A transposable custom is stored root-relative → rotate by the front root, exactly like a
        // factory scale. Non-transposable custom is absolute. Factory uses calculateMask(root,scale).
        uint16_t want;
        int      wantTonic;   // TONIC_TRANSPOSE: the override's tonic (front root), or -1 if none
        if (e.isCustom) {
            want      = e.customTransposable ? dotModular::rotateMask12(e.customMask, e.root)
                                             : e.customMask;
            wantTonic = e.customTransposable ? (((e.root % 12) + 12) % 12) : -1;   // non-transposable: no tonic
        } else {
            want      = ScaleManager::calculateMask(e.root, e.scaleIdx);
            wantTonic = ((e.root % 12) + 12) % 12;                                 // factory scale root = tonic
        }
        if (!scaleManager->overrideValid || scaleManager->overrideMask != want
            || scaleManager->overrideTonic != wantTonic) {
            shopPendingMask_  = want;
            shopPendingTonic_ = wantTonic;
            shopScaleChangePending_ = true;
        }
        if (shopScaleChangePending_ && engine.lastStepResult.wrapped) {
            scaleManager->setOverrideMask(shopPendingMask_, shopPendingTonic_);
            engine.writeLedger.noteWrite(WriteRole::SCALEMGR, WriteField::LastSelectedScale); // STEP1 WriteLedger: in-block scale-mask override (L1). L2 (UI menu) + L3 (JSON load) are out-of-block.
            shopScaleChangePending_ = false;
        }
    } else if (scaleManager->overrideValid) {
        // Shophouse detached → drop the override; the Monsoon reverts to its own base scale
        // (authored band mask, else factory scale, else all-12) via the arbiter.
        scaleManager->clearOverrideMask();
        shopScaleChangePending_ = false;
    }

    MONSOON_PROF_END(shophouse);
    MONSOON_PROF_BEGIN(stepExec);
    // --- Mode dispatch (only if running) ---
    if (runGateActive) {
        // RATE MANAGER (CC_PROMPT_RATE_MANAGER_START, S3): the PPQN + Step tiers, fed by the
        // EXISTING per-mode edges — a pure wrapper, behaviour-identical. Step's source is the
        // sixteenth edge in clock/phase modes and the composite gate-edge stream in gate mode
        // (the per-mode chains are declared in ONE place: ui/RateManager.hpp). The PPQN grid
        // pulse serves gate-width counting in EVERY mode (tickPulse below), so its feed is the
        // same phase-vs-clock ternary as before.
        bool gate1High = tc.getGate1SchmittHigh();   // hysteresis-filtered (robust vs noisy gates)
        // GATE modes (B + D): three edge streams — main (Gate 1) always wins; ratchet (Gate 2)
        //   drives in-gate; ghost (Gate 3) drives in-gap.  Other modes: their usual clock/phase edges.
        // B and D share the SAME shouldExecute gate (§421 mode-agnostic invariant): only the pitch
        //   source differs (D quantises CV2), handled downstream in executeModeD — NOT here. One branch
        //   for both PREVENTS the B/D drift bug (a205093 left D on the old : true continuous logic,
        //   which called executeMode every sample and jammed gate state — see
        //   plans/fix_gate_output_regression_a205093.md).
        const bool stepEdge = [&]{
            if (modeSelect == 1) {   // gate origin: event-driven (was B/D)
                const bool inGate = gate1High;
                return input.gate1Rise || (gate1High && !engine.started())               // main onset / held-at-start
                    || (inGate && input.subGateRise)                                     // ratchet in-gate (Gate 2)
                    || (!inGate && input.ghostRise);                                     // ghost in-gap (Gate 3)
            }
            // CC_PROMPT_PPQN_48: the STEP source is the 6-pulse step edge (a step is
            // PULSES_PER_STEP pulses, FIXED — decision 1), not the musical 1/16 edge.
            // At 24 the two coincide bit-for-bit (p16 = 6 there); at 48 the step rate
            // doubles at the same BPM (a step is a 1/32 of the 48 grid).
            if (modeSelect == 0) return clock.stepEdge;            // clock origin (was A/C)
            // phase origin (was E/F): OR in the STARTUP DOWNBEAT — the held-at-start
            // analogue for phase drive (see PhaseEngine::startupDownbeat). Without it a
            // ramp seated at phase 0 misses beat 1 (the seed sample is contractually
            // edge-less); with it the seated step gates once at the origin and a phase
            // Monsoon starts step-synced with a clock Monsoon. One-shot: entering flips
            // engine.started().
            return phase.stepEdge || phase.startupDownbeat(engine.started());
        }();
        rateManager.advance(redDot::Rate::PPQN,
                            (modeSelect == 2) ? phase.pulseEdge : clock.pulseEdge);   // phase origin vs clock
        rateManager.advance(redDot::Rate::Step, stepEdge);

        if (rateManager.ticked(redDot::Rate::PPQN)) {
            engine.gs.tickPulse();
            engine.gsStep.tickPulse();
            for (int i = 1; i <= engine.numPolyVoices; ++i) {
                const auto vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
                engine.voices[vs].gs.tickPulse();
                engine.voices[vs].gsStep.tickPulse();
            }
        }

        if (rateManager.ticked(redDot::Rate::Step)) {
            // PARKED SEAT-BEHIND (see PhaseEngine::parkedSeatBehind): a phase-drive
            // execute from the park would enter at col 0 regardless of where the ramp
            // sits — seat one pulse behind the ramp first, so the execute advances onto
            // the crossed/seated step. No-op at pulsePos 0 (the sync origin) and in
            // relative-origin mode (seed pulse is always 0).
            if (modeSelect == 2 && phase.parkedSeatBehind(engine.started()))
                engine.snapToPhaseStep((phase.pulsePos / PULSES_PER_STEP) * PULSES_PER_STEP - 1, PULSES_PER_STEP);
            mc.executeMode(modeSelect, input, tc.getGate2High());

            // Latch each poly voice's sounding decision (Mode B poly gate-width follow).  In Mode B
            // holdRemain is nullified so there is no MidNote — every shouldExecute carries a real
            // onset/landing/rest decision, and executePolyVoices (run inside executeMode) has just
            // set voices[i].gs.gateHeld to whether each voice plays or rests.  Hold that between
            // onsets; the IMPL 2b gate driver ANDs it with the mono envelope so poly gate WIDTH
            // follows Gate 1 / ghost (not a 1-step internal hold).  Mode B only.
            if (modeSelect == 1) {
                for (int i = 1; i <= engine.numPolyVoices; ++i)
                    polyVoiceActive[i] = engine.voices[VoiceResolver::slot(i + 1)].gs.gateHeld;
            }

            // ── Shophouse scale expander: boundary-quantised scale/root ──
            // Drive the attached Shophouse's ScaleList. The index CV is sampled at the phrase
            // boundary (wrapped) to pick the pending front; commitAtBoundary() then makes it the
            // active (scale, root), which we write into the existing ScaleManager slot. All scale
            // changes therefore land on the loop edge — never mid-phrase. If no Shophouse is
            // attached, the context-menu scale is left untouched.
            if (auto* shop = expanderManager.cachedShophouseExpander) {
                // Boundary-quantised FRONT SWITCH only (needs the phrase-boundary edge, which is why
                // this part stays inside the clock-edge path). Sampling the index CV picks the
                // pending front; commitAtBoundary() makes it active on the loop edge. The active
                // front's scale is applied every process frame in the block below (not here), so
                // editing a scale knob responds immediately without waiting for a boundary.
                if (engine.lastStepResult.wrapped) {
                    auto& cv = shop->inputs[ShophouseIds::INDEX_CV_INPUT];
                    if (cv.isConnected()) {
                        int n = shop->list.size();
                        float att = shop->params[ShophouseIds::INDEX_CV_ATT_PARAM].getValue();
                        float norm = clampv<float>((cv.getVoltage() / 10.f) * att, 0.f, 0.999f);
                        int idx = (int)std::floor(norm * n);
                        shop->list.setPending(idx);
                    }
                    shop->list.commitAtBoundary();
                }
            }
        }

        // ── Mode E jump/scrub: replay the event chain over the jumped STEPS ──
        // A jump moved the phase by >1 step in one sample. We replay executeModeE for
        // each crossed STEP in the jump direction, reusing the verified real-time path
        // (the replay unit is the STEP — PULSES_PER_STEP pulses at any PPQN; at 24 the
        // old 1/16 replay, the same numbers). Modulation is frozen automatically (whole
        // replay is one process() call).
        // WITHIN-DRAW: bounded to the current phrase (cap at the active length); a jump
        // that would cross the phrase boundary is clamped — cross-draw regeneration is a
        // later refinement.
        if (modeSelect == 2 && phase.jumped && phase.jumpSteps != 0) {
            bool jumpReverse = (phase.jumpSteps < 0);
            mc.setPhaseReverse(jumpReverse);
            // Bridge the jump DIRECTION to the draw-index direction: a boundary crossed
            // mid-jump fires onPhraseBoundary_ (inside executeModeE→postExecute_), which
            // for a reversible stream steps the index +1/-1 per reverseActive. Set it
            // from the jump sign for the replay, restore after. Live mode always rolls
            // at the crossing; armed dice rolls once; unarmed = reuse — all handled by
            // the existing boundary path. (Cap = the active phrase — at most one boundary,
            // PHASE TIER Stage 1.)
            bool savedReverse = engine.pe.reverseActive;
            engine.pe.setReverseActive(jumpReverse);
            int steps = jumpReverse ? -phase.jumpSteps : phase.jumpSteps;
            // PHASE TIER Stage 1: the within-draw cap is the ACTIVE phrase (the pattern
            // length), not a hardcoded 16 — "the replay is bounded to the current phrase".
            // At length 16 the number is the same (bit-identical); at 32 a full-pattern
            // scrub replays the whole 32.
            if (steps > engine.cachedLength) steps = engine.cachedLength;   // within-draw cap (one phrase)
            for (int s = 0; s < steps; ++s) {
                mc.executeMode(modeSelect, input, tc.getGate2High());   // Mode E or F — replay this mode's phase step
                // executeModeA advances holdRemain (step decisions) internally, but the
                // gate-CLOSE counter (gatePulseRemain) is normally driven by the pulse
                // burst we skip on a jump. Tick it PULSES_PER_STEP times per replayed
                // STEP (the grid pulses the jump skipped — 6 at any PPQN) so a gate
                // that should have closed during the jumped region does so, keeping the
                // post-jump gate state aligned with the landing position.
                for (int pu = 0; pu < PULSES_PER_STEP; ++pu) {
                    engine.gs.tickPulse();
                    engine.gsStep.tickPulse();
                    for (int i = 1; i <= engine.numPolyVoices; ++i) {
                        const auto vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
                        engine.voices[vs].gs.tickPulse();
                        engine.voices[vs].gsStep.tickPulse();
                    }
                }
            }
            // ── Snap transport to the phase-derived position ──────────────────────
            // The replay above advanced stepIndex and the holder congruences by the ROUNDED
            // step count. But the actual phase position is at pulsePos/PULSES_PER_STEP,
            // which is fractional. Without this snap, the rounding
            // error accumulates across jumps — each sweep of the phase knob lands on
            // a different step (non-deterministic, because frame-rate timing varies).
            // In Mode E the phase IS the transport, so we override with the exact
            // phase-derived position and recompute lane ticks from it.
            engine.snapToPhaseStep(phase.pulsePos, PULSES_PER_STEP);
            engine.pe.setReverseActive(savedReverse);
        }

        // ── Continuous drift correction (on PULSE CHANGES in Mode E) ───────────────
        // The jump snap above only fires on discontinuities. But the phase knob
        // updates at frame rate (60Hz), and per-frame phase deltas can cross
        // 1/16 boundaries via the continuous-motion path (not jumps). Over many
        // rotations, sub-pulse rounding in prevContPhase vs stepIndex accumulates
        // and the transport drifts (e.g., 0% knob lands on step 16 instead of 1).
        // This lightweight check snaps only when stepIndex != pulsePos/p16,
        // so the expensive recomputeLaneTicks() runs ONLY on actual drift.
        // CC_FIX_PHASE_RUN_AT_PPQN (step 3, docs tip 4cb1a749): the check now runs
        // ONLY on the engine's pulse-change signal (phase.pulseChanged). Nothing
        // moves between pulses — the engine holds pulsePos and the edges low, the
        // accumulator is the only thing living — so a per-sample re-check could
        // only re-read an unchanged (absStep, stepIndex) pair; at the pulse rate
        // the correction still lands the sample the position actually moves, and
        // the jump snap above rides the same signal (jumped ⟹ pulseChanged).
        // CRITICAL: gated by modeSelect == 2 — in clock/gate modes, phase.pulsePos
        // is stale (PhaseEngine not processing), so phaseStep=0 would snap stepIndex
        // to 0 every sample, freezing the sequencer. (pulseChanged is likewise
        // stale there — the conjunction keeps the old guard load-bearing.)
        if (modeSelect == 2 && phase.pulseChanged) {
            // CC_PROMPT_PPQN_48: the STEP-indexed division is PULSES_PER_STEP (6,
            // fixed) — the drift check asks the phase-STEP rule at the step grid, at
            // any PPQN (at 24 the old p16d, bit-identical).
            long absStep = phase.pulsePos / PULSES_PER_STEP;
            // PHASE TIER Stage 1: the drift check asks THE PHASE-STEP RULE — the SAME
            // resolution snapToPhaseStep lands through (the musical cycle position
            // seated in the window), so the two sites can never disagree. The pre-Stage-1
            // pair disagreed structurally at bar 2+: the snap reduced mod kMaskRing
            // (the steps-32 flip) while the drift check reduced mod 16, and with
            // pulsePos UNWRAPPED (prevContPhase grows across span wraps) any bar-2+
            // jump parked the landing at startStep (out of a 16-window) while the
            // drift check expected the musical step — an endless per-sample re-snap
            // strobe (positions stayed correct; anchorTransport + deriveHolders +
            // recomputeLaneTicks per sample were pure waste). The rule closes the loop:
            // at the default window this == absStep % 16 (bit-identical to the old
            // check), at 32 it cycles 0..31 with the full-span sweep.
            if (engine.phaseStepFor(absStep) != engine.playedColumn()) {
                engine.snapToPhaseStep(phase.pulsePos, PULSES_PER_STEP);
            }
        }

    }

    MONSOON_PROF_END(stepExec);
    MONSOON_PROF_BEGIN(cvModeB);
    // --- CV Routing (via CVRouter) ---
    // In Mode E, CV1 is EXCLUSIVELY the phase input (handled above), so its normal
    // pitch/BPM routing is suppressed — mirrors Mode B fully repurposing gate1.
    float cvOutVoltage = currentPitchV;
    bool cv1IsPhase = (modeSelect == 2);   // CV1 = phase ramp in the phase origin (was E/F)
    if (!cv1IsPhase && cachedCv1Connected && input.cv1 != 0.f && (cv1Mode == 0 || cv1Mode == 1)) {
        cvOutVoltage = cvr.processCV1Input(cv1Mode, input.cv1, *paramManager, currentPitchV, true);
    } else if (!cv1IsPhase && cachedCv1Connected && cv1Mode == 4) { // BPM Mod
        cvr.processCV1Input(cv1Mode, input.cv1, *paramManager, currentPitchV, true);
    } else {
        paramManager->clearCv1BpmOffset(); // Clear BPM offset if CV1 is not connected or not in BPM mode
    }
    if (outputs[CV_OUTPUT].isConnected()) outputs[CV_OUTPUT].setVoltage(cvOutVoltage);

    // ── Mode B: drive the gate STATE from Gate 1 (MODE_B_SPEC.md §3-§5) ───────────────────
    // The note DURATION in Mode B is Gate 1's high width, not an internal note-length. Rather
    // than override the OUTPUT (the old H4 stopgap, which left the Lantern reading stale internal
    // state), we set the engine's gate STATE from Gate 1 every sample. Then EVERY read-path —
    // GATE_OUTPUT (gs.process), STEP, CV, and the Lantern (which reads gs.gateHeld / holdRemain /
    // lastNoteType) — agrees by construction. This is spec §5's single source of truth.
    //   REST      -> gate LOW (rest punches its hole; §4b rest wins, even over a pending slur).
    //   gate1High -> gate HIGH (the note sounds for exactly the external gate's width).
    //   gap (low) -> governed by the "Incoming rest beats legato" toggle (two-toggle model,
    //                LEGATO_GATE_GAP_BUG.md RESOLVED §290): a STRUCTURAL gap (source sent no gate)
    //                is NOT a MonoDecision::Rest; this toggle controls whether the gate stays held
    //                across it so the next rise sees wasHeld and can tie in.
    //                  FALSE (default) = TIE ACROSS GAPS: the slurForward bridge holds the gate high
    //                    across the gap.  The tie forms because the PREDECESSOR committed (slurForward
    //                    -> prevSlur, unchanged across the gap); the arriving note's own legato roll
    //                    governs tying OUT only (it does NOT re-earn the incoming tie).  A REST decision
    //                    on the arriving note ENDS the chain.  No self-bound / no timer: a committed
    //                    slur ties into the next gate regardless of gap length; the only brake is rest.
    //                  TRUE = ABUTTING-GATES-ONLY (sample-accurate): hold the gate for ONE sample after
    //                    the fall (prevGate1SchmittHigh) so overlap / <=1-sample gap ties, then drop
    //                    it (a >=2-sample gap -> fresh).  No ms timer, no lookahead, no gate-end smear.
    //                Generated rests (rest lane) are a SEPARATE concern (generatedRestBeatsLegato);
    //                the two toggles are independent.  slurForward remains the leading-edge commitment
    //                for the Lantern/SLEG either way; only its gate-bridging differs by mode.
    if (modeSelect == 1 && runGateActive) {   // gate origin (was B/D)
        const bool gate1High = tc.getGate1SchmittHigh();   // hysteresis-filtered (robust vs noisy gates)
        const bool isRest    = restClose(engine.monoParentView());   // C2: the container rested
        // Ghost tie-through-rise (GATE_SUBDIVISION_STEP_GATE.md §352/§368): a ghost still high when
        // the main gate rises MAY continue with no re-attack (a ghost-led pickup; the output gate may
        // start before the main-gate rise) — but ONLY if the ghost committed slurForward at its own
        // onset (its legato roll). This is NOT a default: tie-vs-re-articulate at the rise is the
        // ghost's own legato decision, exactly like note->note. EMERGENT from the ghostSounding term
        // below — no special-case code: ghostSounding keeps gateHeld true across the rise so
        // executeStep reads wasHeld=true; then prevSlur (= the ghost's slurForward) decides — committed
        // -> Legato/Tie (no retrigger); not committed -> NewNote (the ghost ceases at the boundary,
        // main note re-attacks FRESH). (Covered by test_subgate G2 "ghost->main legatos".)
        const bool ghostSounding = engine.ghostActive && input.ghostHigh;
        // Gap bridge (tieAcrossRests, polarity-flipped from the old incomingRestBeatsLegato):
        //   TRUE (default) = TIE ACROSS GAPS: slurForward bridge to the next rise.
        //   FALSE = ABUTTING-GATES-ONLY (sample-accurate): 1-sample hold after the fall
        //           (prevGate1SchmittHigh) so overlap / <=1-sample gap ties, then drops.
        const bool gapBridge = engine.tieAcrossRests ? engine.gs.slurForward : prevGate1SchmittHigh;
        const bool gateOpen  = !isRest && (gate1High || ghostSounding || gapBridge);
        // advanceOnTieIntoRest checkpoint (LEGATO_GATE_GAP_BUG.md §345): on the falling edge
        // (prevGate1SchmittHigh && !gate1High), if a slur is pending and both toggles are on, advance
        // the playhead ONE step into the incoming-rest and re-evaluate the slur candidacy there. The
        // next rise then plays that step without a second advance. One-shot (only on the fall
        // transition; gated by slurForward so a non-slurring note's fall does nothing).
        if (prevGate1SchmittHigh && !gate1High && engine.gs.slurForward &&
            engine.tieAcrossRests && engine.advanceOnTieIntoRest && !engine.pendingCheckpointArrivalV_[0]) {
            engine.legatoCheckpointOnFall();
        }
        prevGate1SchmittHigh = gate1High;   // refresh per-sample (Mode B); used next sample for the 1-sample hold
        engine.gs.gateHeld     = gateOpen;
        // STEP mirror (un-fused): re-articulates every gate, so it NEVER bridges the gap.
        engine.gsStep.gateHeld = !isRest && (gate1High || ghostSounding);

        // CRITICAL (MODE_B_SPEC.md "REMAINING BUG"): the Lantern's sounding test is
        //   sounding = gs.gateHeld || gs.holdRemain > 0.0001f   (Lantern.cpp:347)
        // executeStep's triggerNote re-arms holdRemain on each RISE, and executeModeB only runs
        // on rises — so holdRemain lingers positive through the gap/rest and the Lantern would
        // show the note still sounding even though gateHeld (and the output) are correctly low.
        // Zero holdRemain when the gate is closed so the Lantern-read state matches the output.
        if (!gateOpen) {
            engine.gs.holdRemain          = 0.f;
            engine.gs.gatePulseRemain     = -1;   // ADD: prevents MidNote guard on next rise
            engine.gsStep.holdRemain      = 0.f;
            engine.gsStep.gatePulseRemain = -1;   // ADD: STEP mirror
        }

        // ── Forest gate-width follow (Phase 5 roll-out; F-3: the mono voice INSIDE the algebra) ──
        // Each voice's gate rides the INTERSECTION of its containers' envelope cells (C5, D1),
        // ANDed with its own envelope term — for the poly voices that is the latched sounding
        // decision (polyVoiceActive[], set after the last executePolyVoices); for the MONO voice
        // it is the own term written just above (gateOpen: !isRest && gate1/ghost/gapBridge).
        // D7 RULED (plan §3.6: "V1 inside the algebra, no privilege — all voices could be
        // contained in voice 2 to 16 as well"): the mono drive ANDs its materialized containers'
        // envelopes into its output gate — the same per-parent ∧ the poly drive performs,
        // applied to the root path. A PARENTLESS V1 (the star, the empty graph) takes no AND —
        // bit-identical to the pre-F-3 drive (the differential goldens pin it). The V1-as-leaf
        // graphs INVERT produces are first-class (D7).
        // Per D8 ("forest mod on phrase boundary, no per-sample work") NOTHING is derived here:
        // the container lists and the visit order are the RDM's MATERIALIZED state (refreshed
        // only at graph-change boundaries — the publish point per block, and per edge in
        // executePolyVoices). The per-sample shape and cost are today's: one ∧ per container
        // read off the materialized list, visited in the materialized topological order so a
        // container's gate is COMPLETE before its children read it (V1's position included).
        ParentView monoP = engine.monoParentView();   // C5 parent read: captured AFTER the
        // mono envelope write above, so monoP.gateHeld == gateOpen exactly; re-captured in the
        // V1 branch below when containers bound the root (children then read the BOUNDED
        // envelope — E(v) = Own(v) ∧ ∧ E(u) closed transitively). Once per sample (twice max).
        for (int k = 0; k < engine.rdm.topoCount; ++k) {
            const int i = engine.rdm.topoOrder[k];
            if (i == 0) {
                // D7: the mono voice inside the algebra. Own envelope term ∧ its containers.
                // An INERT container — a poly voice beyond numPolyVoices, which no poly
                // machinery drives — cannot bound the mono voice: skipped, symmetric with the
                // visit's own inert-voice guard below (a never-executed voice's stale gate
                // state must not silence the root).
                if (engine.rdm.parentCount[0] == 0) continue;   // parentless V1: the write above IS the envelope
                bool monoOpen = gateOpen;
                for (int p = 0; p < engine.rdm.parentCount[0]; ++p) {
                    const int u = engine.rdm.parentSlot[0][p];
                    if (u > engine.numPolyVoices) continue;     // inert container: cannot bound V1
                    monoOpen = monoOpen && engine.voices[VoiceResolver::slot(u + 1)].gs.gateHeld;
                }
                engine.gs.gateHeld = monoOpen;
                if (!monoOpen) {
                    // The container cut: the same zero-on-close the poly drive applies (the
                    // Lantern-read state matches the output; a cut note re-strikes at the next
                    // permission edge instead of resuming — the poly-voice treatment, D7).
                    engine.gs.holdRemain          = 0.f;
                    engine.gs.gatePulseRemain     = -1;
                    engine.gsStep.holdRemain      = 0.f;
                    engine.gsStep.gatePulseRemain = -1;
                }
                monoP = engine.monoParentView();   // re-capture: gateHeld == monoOpen exactly
                continue;
            }
            if (i > engine.numPolyVoices || engine.rdm.parentCount[i] == 0) continue;   // free voice: own envelope (D8)
            bool vOpen = polyVoiceActive[i];                            // the voice's own latch
            for (int p = 0; p < engine.rdm.parentCount[i]; ++p) {       // C5: ∧ containers (D1)
                const int u = engine.rdm.parentSlot[i][p];
                vOpen = vOpen && (u == 0 ? envelopeAnd(monoP)                     // V1, the mono voice
                                         : engine.voices[VoiceResolver::slot(u + 1)].gs.gateHeld);
            }
            const auto vs = VoiceResolver::slot(i + 1);   // i = voiceSlot; slot(V) takes the VOICE number
            engine.voices[vs].gs.gateHeld = vOpen;
            if (!vOpen) {
                engine.voices[vs].gs.holdRemain      = 0.f;
                engine.voices[vs].gs.gatePulseRemain = -1;
            }
        }
    }
    MONSOON_PROF_END(cvModeB);   // cv/modeB = CV routing + Mode-B gate-state drive (outputGen is its own section below)

    {
    //static uint64_t n = 0, ns = 0;
    //auto t0 = std::chrono::high_resolution_clock::now();
    // --- Output Generation (Delegated to OutputGenerator) ---
    // Mode B gate state was set from Gate 1 just above; generateOutputs' gs.process()/gsStep.process()
    // now emit the Gate-1-driven gate (the old post-drive GATE_OUTPUT override is removed — it could
    // not fix the Lantern, which reads engine state, and risked output/state divergence).
    MONSOON_PROF_BEGIN(outputGen);   // PRIME SUSPECT B: runs PER SAMPLE, outside the dividers
    outputGenerator->drive(engine, outputs.data(), expanderManager, args.sampleTime);
    MONSOON_PROF_END(outputGen);

     // auto t1 = std::chrono::high_resolution_clock::now();
    // ns += std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
    // if (++n % 50000 == 0) INFO("drive: calls=%llu avgNs=%llu", (unsigned long long)n, (unsigned long long)(ns / n));
    }

    // // Poly Sands editors (East visual, and the deprecated knob path) only do
    // // anything when the Straits BASE poly output expander is connected AND the
    // // user has requested at least one poly voice (numPolyVoices >= 1, i.e. more
    // // than the lone mono voice). Without the base expander there is nowhere for
    // // poly voices to come out, so the LOR/spread work would be inert anyway —
    // // this makes that explicit and keeps the editors no-op.



    // ── Modulation-viz snapshot (normalised effective big-6 values) ──
    // Published EVERY sample (not throttled) so the knob mod-arcs' modulated value
    // tracks the live param with ≤1-sample lag. When this was throttled, a manual
    // knob turn raced ahead of the snapshot by up to a throttle interval, and the
    // resulting set-vs-mod delta (≈1/7 per note step ≫ the 0.01 draw threshold)
    // drew a transient arc each frame that read as a red "trail" — even with no
    // modulator attached. Cheap (~17 scalar getters/sample).

    MONSOON_PROF_BEGIN(lightDiv);
    // ── Throttle UI and Light processing ──
    // RATE MANAGER (S7): tickClocks() — ONCE per sample, at the earliest consumer —
    // advances the internal SR-aware Control (~1500 Hz) + Frame (~90 Hz) tier sources
    // (the deleted lightDivider/controlDivider pair's divisions, generalized INTO the
    // manager). This block guards on ticked(Frame); the control block below reads
    // ticked(Control) (level-within-sample — the order of the two blocks is free).
    if (rateManager.ticked(redDot::Rate::Frame)) {
        // ── modViz: DISPLAY-ONLY modulation visualisation ────────────────────────────
        // Moved inside lightDivider. It was running EVERY SAMPLE, gated only on the
        // always-true if (paramManager), resolving ~35 modulated values per call purely
        // to fill a struct that ONLY MonsoonWidget reads. Audio-rate updates were pure
        // waste; frame rate is the correct rate for a visualisation.
        if (paramManager) {
            modViz.noteValue = paramManager->getNoteValueNorm();
            modViz.variation = paramManager->getVariationNorm();
            modViz.legato    = paramManager->getLegatoNorm();
            // Mono rest/accent take modulation from BOTH sources, summed:
            //   Junction (+ CV2) — folded in by paramManager->getRest/AccentUnclamped()
            //   Causeway ch0     — added on top by getEffectiveMono{Rest,Accent}()
            // ALL mods sum UNCLAMPED; the result is clamped exactly ONCE, at the end (in getEffectiveMono*).
            // modViz.rest/.accent carry the FULLY effective value (the arc's endpoint). The lane flags OR
            // the paramManager's junction/cv2 test with a Causeway test, so either source lights the arc.
            // (Previously modViz carried the unmodulated base and only tested junction/cv2, so a Causeway-
            // only mod compared base-vs-base and no arc ever drew.)
            const float restBase   = paramManager->getRestNorm();
            const float accentBase = paramManager->getAccentNorm();
            const float restEff    = getEffectiveMonoRest(paramManager->getRestUnclamped());
            const float accentEff  = getEffectiveMonoAccent(paramManager->getAccentUnclamped());
            modViz.rest      = restEff;
            modViz.accent    = accentEff;
            const bool causewayRestMod   = std::fabs(restEff   - restBase)   > 1e-4f;
            const bool causewayAccentMod = std::fabs(accentEff - accentBase) > 1e-4f;
            modViz.qmixLevel = paramManager->getQmixLevel();   // native 0..1, Junction row 5
            modViz.active    = paramManager->anyBig6Modulated() || causewayRestMod || causewayAccentMod;
            for (int i = 0; i < 6; ++i) modViz.big6Lane[i] = paramManager->big6LaneModulated(i);
            modViz.big6Lane[3] = modViz.big6Lane[3] || causewayRestMod;    // lane 3 = rest
            modViz.big6Lane[4] = modViz.big6Lane[4] || causewayAccentMod;  // lane 4 = accent
            modViz.rhythmSlew = paramManager->getRhythmSlewNorm();
            modViz.melodySlew = paramManager->getMelodySlewNorm();
            modViz.qmixSlew   = paramManager->getQmixSlewNorm();   // Task 4 (QMIX)
            modViz.rhythmMix  = paramManager->getRhythmMixNorm();
            modViz.melodyMix  = paramManager->getMelodyMixNorm();
            modViz.qmixMix    = paramManager->getQmixMixNorm();    // Task 4 (QMIX)
            modViz.activeCv3  = paramManager->anyCv3Modulated();
            // CV3 has SIX axes, not five, and not lanes: R slew, M slew, R mix, M mix,
            // Q slew, Q mix. cv3Offsets is [6] and cv3LaneModulated bounds at 5, so this
            // loop stopping at 5 left Q mix with an offset no arc could show.
            for (int i = 0; i < 6; ++i) modViz.cv3Lane[i] = paramManager->cv3LaneModulated(i);
            for (int i = 0; i < 12; ++i) modViz.semitone[i] = paramManager->getSemitoneNorm(i);
            modViz.octaveLo   = paramManager->getOctaveLoNorm();
            modViz.octaveHi   = paramManager->getOctaveHiNorm();
            modViz.activePitch = paramManager->anyPitchModulated();
            for (int i = 0; i < 14; ++i) modViz.pitchLane[i] = paramManager->pitchLaneModulated(i);
        }

        if (uiManager) {
            // Move these here from per-sample logic
            uiManager->updateDiceLights(engine.pe.isRhythmSeedPending(), engine.pe.isMelodySeedPending(), engine.pe.isQmixSeedPending(),
                                        engine.reversePending());
            uiManager->updateLockLight(locked);
            uiManager->updateMuteLight(muted);
            
            // Aggregate DNA and Poly counts for the status LEDs
            int totalDnaCount = expanderManager.dnaExpanderCount + expanderManager.straitsSandsExpanderCount + expanderManager.deepStraitsSandsEastExpanderCount + expanderManager.deepStraitsSandsWestExpanderCount;
            int totalPolyCount = expanderManager.polyExpanderCount;
            uiManager->updateExpanderLights(expanderManager.scaleExpanderCount, totalDnaCount, totalPolyCount);

            uiManager->updateRunGateLight(runGateActive);
            uiManager->updateResetLight(resetArmed, args.sampleTime * 512.f);
        }
        
        outputs[RUN_GATE_OUTPUT].setVoltage(runGateActive ? 10.f : 0.f);

        // Seed monitor out — outputs the most recently armed or committed seed.
        // Prefers a pending (armed) value if present; reflects both rhythm and
        // melody seeds so the output is useful regardless of which DICE is active.
        // Rhythm and melody seeds share the same output (last-armed wins).
        float outSeed = rhythmSeedFloat;
        if (engine.pe.isRhythmSeedPending())  outSeed = rhythmSeedPendingFloat;
        if (engine.pe.isMelodySeedPending())  outSeed = melodySeedPendingFloat;   // melody armed overrides rhythm
        outputs[SEED_OUTPUT].setVoltage(clampv<float>(outSeed, 0.f, 10.f));

        // ── Button Processing (via UIManager) ──
        if (uiManager) {
            bool rhythmTriggered, melodyTriggered, qmixTriggered;
            if (uiManager->processDiceButtons(rhythmTriggered, melodyTriggered, qmixTriggered)) {
                // A dice press ROLLS (advance RNG, A/B morph) unless SEED is
                // patched (then reproducible reseed). Shared with gate re-dice
                // via diceRhythm()/diceMelody()/diceQmix().
                if (rhythmTriggered) diceRhythm();
                if (melodyTriggered) diceMelody();
                if (qmixTriggered)   diceQmix();   // Task 4 (QMIX)
            }
            // LastDice: roll stepping the index OPPOSITE to plain dice (previous draw).
            // Normal-mode only — the setters no-op on reversible streams.
            bool lastDiceR, lastDiceM, lastDiceQ;
            if (uiManager->processLastDiceButtons(lastDiceR, lastDiceM, lastDiceQ)) {
                if (lastDiceR) { rhythmMode = 0; engine.pe.setPendingRhythmLastRoll(); }
                if (lastDiceM) { melodyMode = 0; engine.pe.setPendingMelodyLastRoll(); }
                if (lastDiceQ) { qmixMode = 0; engine.pe.setPendingQmixLastRoll(); }   // Task 4 (QMIX)
            }
            if (uiManager->processLockButton()) {
                locked = !locked;
            }
            
            if (uiManager->processMuteButton()) {
                muted = !muted;
                if (!muted && restartOnUnmute) {
                    handleRestart(/*manual=*/true, /*resetImmediate=*/true);
                }
            }
            
            if (uiManager->processModeButton(modeSelect)) {
                // Mode was changed by button
            }
            
            // Mode lamps (updated by UIManager)
            uiManager->updateModeLights(modeSelect, lastModeSelect);
        }

        // --- Ring LEDs (Steps) and Semitone LEDs ---
        {
            // Get step brightness values
            float stepBrightness[16];
            for (int i = 0; i < 16; ++i) {
                stepBrightness[i] = engine.getStepLightBrightness(i);
            }
            
            // Get semitone flash brightness values. When a Micro-12 owns the mask (Model A
            // delegation), Monsoon's own note faders are greyed/inert and the MICRO's faders show the
            // play flash instead — so suppress Monsoon's own flash here to avoid a flash on a delegated
            // (greyed) fader. (Sikit/no-Micro: maskAuthored false → normal flash.)
            // FADER_SEQ_QUANT_COLOURS: aggregate SEQ (red) + QUANT (green) flash brightness per degree,
            // max over mono + all poly voices. "Both" (blue) is decided in the UIManager from the pair.
            const bool micro = engine.pe.tuning.maskAuthored;
            float semiLedBrightness[12];
            float semiQuantLedBrightness[12] = {};
            for (int i = 0; i < 12; ++i) {
                float b = 0.f, q = 0.f;
                if (!micro) {
                    b = engine.gs.semiLedBrightness(i);
                    q = engine.gs.semiQuantLedBrightness(i);
                    for (int v = 1; v <= engine.numPolyVoices; ++v) {
                        const auto vs = VoiceResolver::slot(v + 1);   // v = voiceSlot; slot(V) takes the VOICE number
                        b = std::max(b, engine.voices[vs].gs.semiLedBrightness(i));
                        q = std::max(q, engine.voices[vs].gs.semiQuantLedBrightness(i));
                    }
                }
                semiLedBrightness[i] = b;
                semiQuantLedBrightness[i] = q;
            }
            
            // Update both via UIManager
            if (uiManager) {
                uiManager->updateStepLights(stepBrightness, 16);
                // BAR 1/BAR 2 (the inner-disc bar indicator, D10 (2) as amended by D15):
                // read in the SAME block that feeds the ring, from the playhead's own
                // gate and variable inside the engine — one gate, two surfaces.
                uiManager->updateBarLights(engine.getBarLightBrightness(0),
                                           engine.getBarLightBrightness(1));
                uiManager->updateSemitoneFlashLights(semiLedBrightness, semiQuantLedBrightness, 12);
            }
        }

        // ── Semitone fader cache ──
        {
            bool faderDirty = false;
            for (int i = 0; i < 12; ++i) {
                // NON-DESTRUCTIVE: do NOT snap out-of-scale faders to zero when locked. The lock is
                // enforced at READ time (ScaleManager::getSemitoneWeight returns 0 for out-of-scale
                // semitones while locked) and the out-of-scale faders are DIMMED in the UI. The
                // faders keep the user's stored values, so toggling lock / changing scale reveals
                // them unchanged. (Previously this loop called setValue(0) here, which destroyed the
                // user's values — the exact behaviour the non-destructive scale work removed.)
                float w = getSemitoneParam(i);
                if (std::fabs(w - faderCache[i]) > 1e-5f) {
                    faderDirty = true;
                    faderCache[i] = w; // Update the cache!
                }
            }
            // MEMBERSHIP dirty check (fallback-ladder ruling): the no-preference fallback set depends on
            // the governing scale membership, which can change with NO fader movement (menu scale change
            // with lock off, Shophouse override push, a Micro's enabled[] edit while all faders are
            // down). Fold a membership signature into the rebuild trigger so the fallback set follows.
            // Signature: host path = the 12-bit activeScaleMask; Micro path = bit 31 + N in bits 24..28
            // + enabled[] in bits 0..23 (MAXN = 24, so it fits).
            uint32_t membershipSig;
            if (engine.pe.tuning.maskAuthored) {
                membershipSig = 0x80000000u | ((uint32_t)engine.pe.tuning.N << 24);
                const int nD = engine.pe.tuning.N < 24 ? engine.pe.tuning.N : 24;
                for (int i = 0; i < nD; ++i)
                    if (engine.pe.tuning.enabled[i]) membershipSig |= (1u << i);
            } else {
                membershipSig = scaleManager ? scaleManager->activeScaleMask : 0x0FFFu;
            }
            if (faderDirty || activeSemiCount == 0 || membershipSig != lastMembershipSig_) {
                lastMembershipSig_ = membershipSig;
                rebuildSemiCache_();
            }
        }

        engine.pe.refreshVisualCache(modeController->currentPatternInput);
    }

    MONSOON_PROF_END(lightDiv);
    MONSOON_PROF_BEGIN(controlDiv);
    // ── Control-Rate DNA and Window Updates (Optimized CPU) ──
    // RATE MANAGER (S7): the Control tier's tick comes from the manager's INTERNAL
    // SR-aware source (tickClocks, above — the deleted controlDivider's division,
    // generalized). This block guards on ticked(Control); the Control producers
    // (publishGlobal, the Macro sync population) dispatch from this position.
    if (rateManager.ticked(redDot::Rate::Control)) {
        MONSOON_PROF_BEGIN(ctrl_raf);   // rafExp: expander-scan + Raffles gate edge loop
        // LOOKUP AUTHORITY: the expander scan re-runs ONLY when the topology epoch
        // moved (an onExpanderChange fired somewhere — the multi-hop fan-out; the
        // handler already resolved eagerly). The old control-rate poll re-walked
        // every tick even on a static rack.
        if (redDot::lookupEpochStale(lookupEpoch_))
            updateExpanderPointers();

        // ── §14 TASK 1: THE READER'S PER-BLOCK SNAPSHOT (the consistency mechanism's
        // reader half) ──────────────────────────────────────────────────────────────
        // ONCE per Control-tier tick (the block start), under the store's mutex: copy
        // THIS Monsoon's two sets (the phase tier's index, the subphase tier's) into
        // the private working copies the per-sample Mode E path reads. The mechanism
        // (dsp/PhaseDistStore.hpp): a write between blocks is picked up by every
        // reader at its same-indexed next boundary — never one before the other; a
        // mid-block write becomes visible at the boundary, never mid-block; the mutex
        // makes each set's multi-field write atomic (no torn set is ever copyable).
        // The identity flags ride the snapshot (the Stage-1 bypass's condition is
        // BLOCK-CONSISTENT with the values it guards). No expander → both flags
        // identity → the raw path. The index params round+clamp here too: an index
        // change lands at a block boundary like every set change.
        if (phaseDistPanel_) {
            const int phIdx = std::clamp((int)std::lround(params[PHASE_SET_PARAM].getValue()), 1, 8) - 1;
            const int sbIdx = std::clamp((int)std::lround(params[SUBPHASE_SET_PARAM].getValue()), 1, 8) - 1;
            phaseDistPanel_->phaseDistStore.snapshotSet(phIdx, phaseDistSnap_[0]);
            phaseDistPanel_->phaseDistStore.snapshotSet(sbIdx, phaseDistSnap_[1]);
            phaseDistIdentity_[0] = phaseDistSnap_[0].isIdentity();
            phaseDistIdentity_[1] = phaseDistSnap_[1].isIdentity();
        } else {
            phaseDistIdentity_[0] = true;
            phaseDistIdentity_[1] = true;
        }

        if (expanderManager.cachedRafflesExpander) {
            rack::Module* cw = expanderManager.cachedRafflesExpander;
            // Each Raffles gate routes to a DieAction via the co-located SoT map (kRafflesGateAction,
            // beside RafflesInputIds + DieAction in Monsoon.hpp). Fixes the old fireDieAction(i) that
            // treated the gate INDEX as a DieAction — two different orderings, so every gate misfired.
            // DA_NONE gates are inert by design (removed Trial / LiveSrc / reseed-on-roll).
            // Detection moved to scanArmingGates(), which runs BEFORE mc.executeMode. This is
            // only the consumer now, and it is the one user-visible change in the move: a dice
            // gate arriving on the sample a phrase wrapped used to be read here, after the
            // advance, and so waited for the next boundary. It now lands on that one.
            (void)cw;
            for (int i = 0; i < 11; ++i) {
                const int n = redDot::takeArmingEdges(armRaffles_[(std::size_t)i],
                                                      armRafflesSeen_[(std::size_t)i], 0);
                const int act = kRafflesGateAction[i];
                if (act == DA_NONE) continue;
                for (int k = 0; k < n; ++k) fireDieAction(act);
            }
        }
        MONSOON_PROF_END(ctrl_raf);

        MONSOON_PROF_BEGIN(ctrl_pat);   // patIn: throttled knob/CV sampling
        // Refresh Sequencer Parameters (Throttled sampling of all knobs/CV)
        modeController->updatePatternInput();
        MONSOON_PROF_END(ctrl_pat);
        // ACCENT now assembled inside updatePatternInput() as currentPatternInput.accentProb (single
        // writer, latches with the other Big-5). The control-rate engine.accentProb write + its
        // WriteLedger A1 tripwire are gone — the multi-writer hazard they policed is designed out.

        // Check for expander changes and update cached pointers
        MONSOON_PROF_BEGIN(ctrl_dna);   // dna: spreadTargetMode mirror + Sands pipeline
        // Mirror the per-lane spread target mode onto the engine so the spread path
        // (which only has PatternEngine&) can read it without a Monsoon pointer.
        // All seven: the store is spreadTargetMode[7], the accessors bound at < 7, and
        // PatternEngine's mirror is std::array<uint8_t, PL_LANES>. This loop ran to 5, so
        // VARIATION's and LEGATO's target mode never reached the engine and sat at their
        // init value whatever the UI said. (2026-12-08, the five-lane sweep.)
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l)
            engine.pe.spreadTargetMode[l] = getSpreadTargetMode(l);
        engine.beginStrandWriteBlock();   // reset the per-block strand-writer ledger (ships; logs only)
        // Back-pointer set BEFORE processDNA: the SandsManager gMon null-walk rescue
        // reads it (see MonsoonSandsManager.cpp hardening). Idempotent — sync() below
        // uses the same pointer instead of findMonsoonEitherSide.
        expanderManager.owner = this;
        dnaManager.processDNA(expanderManager);
        MONSOON_PROF_END(ctrl_dna);

        // ── Deep Straits Sands Expanders (Control Rate Orchestration) ──
        // Tick lock-manager boundary/unlock detection BEFORE expander sync so the CA QUEUE
        // trigger inside sync() reads this cycle's edges. Uses engine.pos_.playedColumn()
        // (the ONE position authority; == stepIndex by the identity harness -- SLICE 3's
        // consumer migration) -- replaces the old caV2PrevStep_/caV2PrevLocked_ shadow state.
        MONSOON_PROF_BEGIN(ctrl_sync);  // sync: lock boundary detect + expander sync
        lockManager.tick(engine.pos_.playedColumn(), engine.lastStepResult.wrapped);
        // RATE::PHRASE tier feed: the boundary edge (stepIndex wrap — the TickCount source per the
        // per-mode chains in ui/RateManager.hpp) advances the first-class Phrase tier. Containment's
        // pending machinery commits on THIS edge (fired from expanderManager.sync below — the CA
        // pattern: the module never owns a clock). Declaring the tier here makes the phrase
        // boundary a RateManager citizen for the producers that follow, not a CA-private shadow.
        rateManager.advance(redDot::Rate::Phrase, lockManager.boundaryNow());
        // RATE MANAGER (S0b): dispatch the Control producers at the population's old
        // position in the tick — after processDNA published macroBase + lockManager.tick,
        // before sync's remaining work (the extracted block ran at the tail of sync).
        // The Macro sync-population producer skips on unchanged inputs (the 3% fix).
        rateManager.dispatch(redDot::Rate::Control);
        expanderManager.sync(engine, lockManager.queueFires());

        // Warp UI edits respect Lock + commit on the phrase boundary — SAME gate as the
        // pending machinery above (lockManager.queueFires(): fire at a boundary while
        // unlocked, flush at the unlock edge, HOLD while locked between boundaries). The
        // UI wrote the warp store immediately (knob + undo stay live); only the sounding
        // mirror rebuild defers here. warpUiScope_ accumulates/widens to ALL while held.
        // Engine-internal rebuilds (regen / role-flip) bypass this — they call
        // rebuildWarpMirror* directly, not the UI request path. (G4 lock-gating, audit #377)
        if (warpUiScope_ != WarpUiScope::NONE && lockManager.queueFires()) {
            switch (warpUiScope_) {
                case WarpUiScope::VOICE_LANE:
                    engine.pe.rebuildWarpMirrorVoiceLane(warpUiV_, warpUiLane_); break;
                case WarpUiScope::LANE_DELEGATING:
                    engine.pe.rebuildWarpMirrorLaneDelegating(warpUiLane_); break;
                case WarpUiScope::ALL:
                    engine.pe.rebuildWarpMirrorAll(); break;
                default: break;
            }
            warpUiScope_ = WarpUiScope::NONE;
        }
        MONSOON_PROF_END(ctrl_sync);

        MONSOON_PROF_BEGIN(ctrl_rest);  // rest: cached* + CV logic + updateWindow + CV3 tail
        // Refresh Audio-Rate Caches (Throttled)
        cachedBpmParam = params[BPM_PARAM].getValue();
        cachedClkConnected = inputs[CLK_INPUT].isConnected();
        // Apply BPM CV modulation if CV1 is in BPM mode
        cachedBpmParam += paramManager->cv1BpmOffset;
        cachedBpmParam = clampv(cachedBpmParam, 20.f, 300.f); // Clamp to valid BPM range

        cachedCv1Connected = inputs[CV1_INPUT].isConnected();
        cachedCv2Connected = inputs[CV2_INPUT].isConnected();
        cachedCv3Connected = inputs[CV3_MOD_INPUT].isConnected();
        cachedGate3Connected = inputs[GATE3_MOD_INPUT].isConnected();
        cachedGate1Connected = inputs[GATE1_INPUT].isConnected();
        cachedGate2Connected = inputs[GATE2_INPUT].isConnected();
        cachedRunConnected = inputs[RUN_GATE_INPUT].isConnected();
        cachedResetConnected = inputs[RESET_TRIGGER_INPUT].isConnected();

        cachedRunBtn = params[RUN_GATE_PARAM].getValue();
        cachedResetBtn = params[RESET_BUTTON_PARAM].getValue();

        // (Per-voice rest/accent + Causeway CV modulation is applied in
        //  ModeController::updatePolyVoiceRest_(), which pulls from Monsoon::getEffectivePolyRest/
        //  Accent — the single resolver — right before executePolyVoices. The Straits mod arcs pull
        //  from the same resolver, so there are no cached-effective copies to drift or clobber.)

        // Handle Throttled CV1 Logic (Range Modulation)
        if (cachedCv1Connected) {
            if (cv1Mode == 2 || cv1Mode == 3) {
                cvRouter->processCV1Input(cv1Mode, inputs[CV1_INPUT].getVoltage(), *paramManager, 0.f, true);
            }
            paramManager->setCv1LoOffset(cvRouter->getLoOffset());
            paramManager->setCv1HiOffset(cvRouter->getHiOffset());
        } else {
            cvRouter->resetOffsets();
            paramManager->setCv1LoOffset(0.f);
            paramManager->setCv1HiOffset(0.f);
        }

        // (Unused poly voices are zeroed by the OutputGenerator, which writes all 16
        //  poly-cable channels each frame — gate-low/0V beyond numPolyVoices.)

        engine.updateWindow(
            params[PATTERN_LENGTH_PARAM].getValue(), inputs[LENGTH_INPUT].getVoltage(), inputs[LENGTH_INPUT].isConnected(),
            params[PATTERN_OFFSET_PARAM].getValue(), inputs[OFFSET_INPUT].getVoltage(), inputs[OFFSET_INPUT].isConnected()
        );

        // UNIFIED ADDRESSING Stage 2b: the voice-range authoring rows (editor stores,
        // the Macro/East surfaces author them) -> the engine's voice LOR store, ONE
        // push per control block — the same one-block cadence every authored LOR uses.
        // Identity defaults are byte-neutral (pass-through holds; the Stage-1/2a
        // goldens read the same store values). Runs here — the control-div block —
        // so the authoring works with or without any expander attached.
        // (CC_PROMPT_CADENCE_C1B STAGE B) the BASE push is live-when-unlocked and
        // PENDS under lock (the doc's answer 1A — the mono readStrand's existing
        // law): the editor state IS the pending; the next ungated block commits it.
        // The voice range rides the RHYTHM axis (the engine's Stage A family gate).
        // CA4: the engine is pushed the RESOLVED ownership, not the raw store flag.
        // SequencerEngine::eastOwnsElement reads this as a bare flag and is never told
        // whether a Macro is attached, so resolving it here is what keeps the engine's
        // answer equal to SandsTopology::owner's. Before this, with East alone and the
        // store at its default (0 = follow Macro), the UI let the voice range strip be
        // edited while effectiveVoiceLor read macroVoiceLor_ — a row no attached module
        // authors — so the edit was silently ignored. The mirror case was a patch saved
        // with East attached and the flag set, then reopened without East.
        //
        // The law is SandsTopology::Inputs::singletonEastOwns, the same one the topology
        // itself uses. The editor store stays the authoring surface: the menu checkmarks
        // read getVoiceLorLocalEast and persistence saves editor.voiceLorLocalEast, both
        // unchanged — only the engine's view is resolved.
        const bool eastHere_  = expanderManager.cachedEastSandsVisual  != nullptr;
        const bool macroHere_ = expanderManager.cachedMacroSandsVisual != nullptr;
        float resolvedVoiceLaneOwn_[16], resolvedMaskOwn_[16];
        for (int v = 0; v < 16; ++v) {
            resolvedVoiceLaneOwn_[v] = dotModular::SandsTopology::Inputs::singletonEastOwns(
                editor.voiceLorLocalEast[v] != 0.f, eastHere_, macroHere_) ? 1.f : 0.f;
            resolvedMaskOwn_[v] = dotModular::SandsTopology::Inputs::singletonEastOwns(
                editor.maskLocalEastMask[v] != 0.f, eastHere_, macroHere_) ? 1.f : 0.f;
        }
        if (dotModular::LockManager::liveNow(dotModular::Control::Lor, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/false))
            engine.pushVoiceLorEditor(
                editor.voiceLorMacro, editor.voiceLorMacroDir,
                editor.voiceLorEast, editor.voiceLorEastDir, resolvedVoiceLaneOwn_);

        // (CC_PROMPT_MACRO_LANE_LOR_AUTHORITY option C) the Macro tier's per-lane LOR
        // DISPLAY authority — the lane twin of the voice-range push above. UNGATED and
        // with no topology test: the two gates the old display path carried (the MACRO_SOLE
        // fan-out in the populate loop, bounded by effPolyVoices == 0 with no Straits) are
        // exactly what swallowed the authored value, so the Macro editor showed its 16 seed
        // forever. The authored base comes straight from editor.globalLor; the committed CV
        // delta is the macro CV publishGlobal ALREADY resolved this block (dispatch(Control)
        // ran above) — read off the surface's scratchpad as round(base+delta) − round(base),
        // not recomputed. The populate loop still fans the base into the per-voice rows for
        // PLAYBACK; this feeds the DISPLAY only. No lock gate: the display tracks the live
        // authored window (sight leads sound), and playback keeps its own LOR latch in the
        // populate loop.
        {
            auto* mVisLane = expanderManager.cachedMacroSandsVisual;
            int laneCvDelta[dotModular::SandsGrid::POLY_LANES * 3] = {0};
            if (mVisLane) {
                for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                    for (int item = 0; item < 3; ++item)
                        laneCvDelta[lane * 3 + item] =
                            (int)std::lround(mVisLane->macroBase[lane][item] + mVisLane->macroCVDelta[lane][item])
                          - (int)std::lround(mVisLane->macroBase[lane][item]);
            }
            engine.pushMacroLaneLorEditor(editor.globalLor, editor.globalDir,
                                          mVisLane ? laneCvDelta : nullptr);
        }

        // UNIFIED ADDRESSING Stage 4: the OUTPUT-MASK rows (the one output layer) ->
        // the engine's mask store, the same one-block cadence. Runs AFTER the LOR push
        // so the anchor law re-pins against the CURRENT base rotation (the mask's
        // mask-step-1 pinned to the row's R). All-cycle defaults are byte-neutral: no
        // gating anywhere, the output path is untouched at defaults.
        engine.pushMaskEditor(
            &editor.maskMacroPatternBits, editor.maskMacroKind,
            editor.maskEastPatternBits, editor.maskEastKind,
            resolvedMaskOwn_);   // CA4: resolved, like the voice lane above

        // (B) VOICE-LOR PARITY: the L/O/R CV fold — the voice range's mod jacks, applied
        // ON TOP of the pushed base (redDot::resolveVlorCv — the lanes' eastLorVal law,
        // ONE definition). ORDERING LAW: this runs AFTER both pushes — the mask's anchor
        // change-detection must re-pin against the UNMODULATED base R (the doc's rule:
        // rotation modulation offsets relative to the anchor, it never re-pins), and the
        // fold then lands base+cv on the store for every read (the voice map, the abs1
        // window, the strips — all track CV live, the UAS "shows LOR modulation live").
        // The MACRO row is GLOBAL (Macro's 3 mono jacks — every follow-Macro voice reads
        // the one modulated row); the EAST rows are per voice (East's 3 poly jacks,
        // channel == voiceSlot, per-voice depth — the macroAtten law, one axis over).
        // BOTH modes: the control block is mode-independent and the voice frame is
        // per-voice (mono = slot 0 = East's V1 tab). A tier with no jacks connected is
        // skipped — the pushed base stands (the byte-neutral default).
        // (CC_PROMPT_CADENCE_C1B STAGE C) THE EDIT-SUSPEND — the per-block push of
        // the active gesture's scope: a MACRO strip gesture suspends the Macro row's
        // dragged items (the followers all read the one row — "that lane across ALL
        // macro-following voices"); an EAST gesture suspends the ONE edited voice's
        // row items (the strip) or the lane's items (the lane strip). The committed
        // CV holds the pre-gesture sample through the gesture; on release the
        // suspend clears and the CV resumes at the NEXT boundary (the ordinary
        // commit gate). The zone→items law is SandsRangeGestureCore::lorGestureItemsFor
        // (THE ONE map, mirroring the reducer's per-zone writes: Z_WINDOW→offset,
        // Z_START→offset+length, Z_END→length, Z_ROTATION→rotation — the widgets'
        // snapshots are its output).
        {
            std::array<bool, 3> macS = {false, false, false};
            int voiceIdx = -1;
            std::array<bool, 3> vS = {false, false, false};
            int laneIdx = -1;
            std::array<bool, 3> lS = {false, false, false};
            auto* mVisS = expanderManager.cachedMacroSandsVisual;
            auto* eVisS = expanderManager.cachedEastSandsVisual;
            if (mVisS && mVisS->lorGestureActive) macS = mVisS->lorGestureItems;
            if (eVisS && eVisS->lorGestureActive) {
                voiceIdx = eVisS->lorGestureVoice;
                if (eVisS->lorGestureOwner == 2 && eVisS->lorGestureLane >= 0) { laneIdx = eVisS->lorGestureLane; lS = eVisS->lorGestureItems; }
                else vS = eVisS->lorGestureItems;
            }
            engine.setLorCvSuspend(macS.data(), voiceIdx, vS.data(), laneIdx, lS.data());
        }

        {
            auto* eVis = expanderManager.cachedEastSandsVisual;
            auto* mVis = expanderManager.cachedMacroSandsVisual;
            // The fold's CALIBRATION spans — the recorded knob/CV decision (L 1..16,
            // O/R 0..15), deliberately NOT the push's authoring clamps (L 1..kLaneLengthMax,
            // O 0..kLaneOffsetMax, R 0..L-1; the R row is re-clamped to L-1 right below
            // either way). Recorded in the §F audit as the one window-path literal kept
            // BY DECISION — the VOICE-LOR CV fold, outside the doc's lane-path site list.
            static const float VL_LO[3] = {1.f, 0.f, 0.f};
            static const float VL_HI[3] = {16.f, 15.f, 15.f};
            // CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION (Bug 2 fix 3): the CV fold is an
            // AUTHORING path — the R it writes clamps to 0..L-1 exactly like the push
            // (the lanes' convention hi = max(0, L-1)), against the LEN this same fold
            // wrote one item earlier (item order L,O,R — LEN lands first), so a CV-
            // modulated window shrink re-clamps R in the same block and the store's
            // invariant (no voice R outside its window) holds on EVERY write path.
            auto rotHiOf = [&](int len) { return std::max(0, len - 1); };
            bool anyMacro = false, anyEast = false;
            for (int item = 0; item < 3; ++item) {
                if (mVis && mVis->macroVoiceLorCvConnected(item)) anyMacro = true;
                if (eVis && eVis->inputs[StraitsEastVisualIds::vlCvId(item)].isConnected())  anyEast = true;
            }
            // (CC_PROMPT_CADENCE_C1B STAGE B) the fold no longer OVERWRITES the store
            // (that was the pre-combining) — the store keeps the pushed BASE row and
            // the fold's total contribution goes to the engine's pending CV push as
            // delta = combined − base (the same resolveVlorCv law, the same spans,
            // the same R clamp against the store's LEN). effective = base_live +
            // cv_committed reproduces today's folded row exactly when the commit gate
            // is open; with no jack patched the delta is 0 and the base stands (the
            // byte-neutral default). The pending pushes EVERY block (overwriting —
            // a disconnected jack's row reads 0 delta, today's revert-to-base law).
            std::array<int, 3> macroD = {0, 0, 0};
            std::array<int, SequencerEngine::kVoiceSlots * 3> eastD = {0};
            if (anyMacro) {
                for (int item = 0; item < 3; ++item) {
                    const bool inConnected = mVis->macroVoiceLorCvConnected(item);
                    const int baseRow = engine.macroVoiceLorRef(item);
                    const float v = inConnected
                        ? redDot::resolveVlorCv(editor.voiceLorMacro[item],
                                                mVis->macroVoiceLorCvVoltage(item) / 10.f,
                                                getVoiceLorAttenMacro(item),
                                                VL_LO[item], VL_HI[item])
                        : editor.voiceLorMacro[item];
                    int row = (int)std::lround(v);
                    if (item == SequencerEngine::LOR_ROT) row = std::clamp(row, 0, rotHiOf(engine.macroVoiceLorRef(SequencerEngine::LOR_LEN)));
                    macroD[item] = row - baseRow;
                }
            }
            if (anyEast) {
                for (const auto vs : dotModular::VoiceResolver::allSlots()) {
                    for (int item = 0; item < 3; ++item) {
                        auto& in = eVis->inputs[StraitsEastVisualIds::vlCvId(item)];
                        const int baseRow = engine.voiceLorRef(vs, item);
                        const float base = editor.voiceLorEast[vs.v * 3 + item];
                        const float val = in.isConnected()
                            ? redDot::resolveVlorCv(base,
                                                    in.getPolyVoltage(vs.v) / 10.f,
                                                    getVoiceLorAttenEast(vs.v, item),
                                                    VL_LO[item], VL_HI[item])
                            : base;
                        int row = (int)std::lround(val);
                        if (item == SequencerEngine::LOR_ROT) row = std::clamp(row, 0, rotHiOf(engine.voiceLorRef(vs, SequencerEngine::LOR_LEN)));
                        eastD[vs.v * 3 + item] = row - baseRow;
                    }
                }
            }
            engine.pushVoiceLorCv(macroD.data(), eastD.data());
        }

        // Update CV2 modulation offsets (Throttled)
        paramManager->clearCv2Offsets();
        // CV2 as a Big-5 modulation source (cv2Mode 0..4) in the clock/gate origins (modeSelect < 2).
        // MUTUALLY EXCLUSIVE with "Quantiser in" (MODE_COLLAPSE_6_TO_3 §"CV2 role clash"): cv2Mode==5
        // means CV2 is the mono quantise-pitch input (the q-mix axis, handled per-step in the
        // dispatch) and does NOT modulate. Only cv2Mode 0..4 routes CV2 to a modulation target.
        if (modeSelect < 2 && cv2Mode < 5 && inputs[CV2_INPUT].isConnected()) {
            float v    = clampv<float>(inputs[CV2_INPUT].getVoltage(), -5.f, 5.f);
            float norm = v / 5.f;   // now bipolar -1..+1 (was 0..1; rectified the negative half)
            if (cv2Mode == 0) paramManager->setCv2Offset(0, norm * 8.f);
            if (cv2Mode == 1) paramManager->setCv2Offset(1, norm);
            if (cv2Mode == 2) paramManager->setCv2Offset(2, norm);
            if (cv2Mode == 3) paramManager->setCv2Offset(3, norm);
            if (cv2Mode == 4) paramManager->setCv2Offset(4, norm); // New: Accent modulation
        }

        // ── Assignable CV3 & Raffles Modulation (Throttled) ──
        // cv3Mods indices match ParameterManager::cv3Offsets:
        //   0=R slew, 1=M slew, 2=R mix, 3=M mix, 4=Q slew, 5=Q mix
        float cv3Mods[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};

        // 1. Main Panel CV3 (bipolar offset to selected target; was unipolar 0..5
        //    which rectified the negative half — an attenuverter implies bipolar).
        //    PHASE TIER Stage 2: NOT in the phase origin — there CV3 is EXCLUSIVELY the
        //    subphase input (the mirror of Mode E owning CV1); its assignable role is
        //    suppressed for the whole mode, unpatched CV3 = no subphase (Stage 1).
        if (cachedCv3Connected && modeSelect != 2) {
            float v = inputs[CV3_MOD_INPUT].getVoltage();
            cv3Mods[cv3Target] = clampv<float>(v, -5.f, 5.f) / 5.f;
        }

        // 2. Raffles Expander (Summing bipolar attenuverted CVs)
        //    Raffles input/param order: SLEW_R(0), SLEW_M(1), SLEW_Q(2), MIX_R(3), MIX_M(4), MIX_Q(5)
        //    cv3Offsets order:           R slew(0), M slew(1), R mix(2), M mix(3), Q slew(4), Q mix(5)
        //    These DIFFER from index 2 — the old linear cv3Mods[i] mapping sent SLEW_Q → Rhythm Mix
        //    (cross-wiring qmix slew CV into rhythm mix, which triggers recomputeEffectiveRhythm at
        //    control rate → CPU spike + rhythm bars changing). Map explicitly.
        if (expanderManager.cachedRafflesExpander) {
            rack::Module* cw = expanderManager.cachedRafflesExpander;
            static constexpr int rafflesToCv3[6] = {
                0,  // SLEW_R → Rhythm slew
                1,  // SLEW_M → Melody slew
                4,  // SLEW_Q → Qmix slew
                2,  // MIX_R  → Rhythm mix
                3,  // MIX_M  → Melody mix
                5,  // MIX_Q  → Qmix mix
            };
            for (int i = 0; i < 6; ++i) {
                if (cw->inputs[RAFFLES_SLEW_R_CV + i].isConnected()) {
                    float v = cw->inputs[RAFFLES_SLEW_R_CV + i].getVoltage();
                    float att = cw->params[RAFFLES_SLEW_R_ATT + i].getValue();
                    cv3Mods[rafflesToCv3[i]] += (v / 5.f) * att;
                }
            }
        }

        // Apply final summed offsets to ParameterManager
        for (int i = 0; i < 6; ++i) {   // 6 slew/mix targets (R/M/Q × slew/mix)
            paramManager->setCv3Offset(i, clampv<float>(cv3Mods[i], -1.f, 1.f));
        }
        MONSOON_PROF_END(ctrl_rest);
    }
    MONSOON_PROF_END(controlDiv);
#ifdef MONSOON_PROFILE
    // CC_PROMPT_cpu_section_profile: the section log — every ~50000 samples (~1 s @ 48k).
    // ns/sample per section, RELATIVE SHARES only (bracketing's own rdtsc cost is inside
    // the numbers; the DOMINANT section is the target). stepExec is GROSS of the nested
    // boundary-quantised shophouse commit (rare; runs only on wrapped steps). The prompt's
    // "tail" section is empty in the current code (nothing follows controlDivider); the
    // pre-clock region is bracketed as "head" so the whole function is accounted.
    if (++monsoonProfWindow >= 50000) {
        monsoonProfWindow = 0;
        const double npt = monsoonProfile::calibrateNsPerTick(monsoonProfile::now());
        if (npt > 0.0) {
            const double n = 50000.0;
            const double sHead  = monsoonProfAcc_head       * npt / n;
            const double sClock = monsoonProfAcc_clockPhase * npt / n;
            const double sGates = monsoonProfAcc_gatesTrig  * npt / n;
            const double sShop  = monsoonProfAcc_shophouse  * npt / n;
            const double sStep  = monsoonProfAcc_stepExec   * npt / n;
            const double sCv    = monsoonProfAcc_cvModeB    * npt / n;
            const double sOut   = monsoonProfAcc_outputGen  * npt / n;
            const double sLight = monsoonProfAcc_lightDiv   * npt / n;
            const double sCtrl  = monsoonProfAcc_controlDiv * npt / n;
            // Finer controlDiv decomposition (this round): the five inner brackets. Each is
            // per-sample ns like the outer sections (the /32 control tick cost shows as
            // 32× a single tick's ns — read RELATIVE shares to find the fire).
            const double sRaf   = monsoonProfAcc_ctrl_raf   * npt / n;
            const double sPat   = monsoonProfAcc_ctrl_pat   * npt / n;
            const double sDna   = monsoonProfAcc_ctrl_dna   * npt / n;
            const double sSync  = monsoonProfAcc_ctrl_sync  * npt / n;
            const double sRest  = monsoonProfAcc_ctrl_rest  * npt / n;
            INFO("[MONSOON PROFILE] Monsoon ns/sample: head=%.0f clock/phase=%.0f gates/trig=%.0f "
                 "shophouse=%.0f step-exec=%.0f cv/modeB=%.0f outputGen=%.0f lightDiv=%.0f "
                 "controlDiv=%.0f | sum=%.0f",
                 sHead, sClock, sGates, sShop, sStep, sCv, sOut, sLight, sCtrl,
                 sHead + sClock + sGates + sShop + sStep + sCv + sOut + sLight + sCtrl);
            INFO("[MONSOON PROFILE] controlDiv ns/sample: rafExp=%.0f patIn=%.0f dna=%.0f "
                 "sync=%.0f rest=%.0f | innerSum=%.0f",
                 sRaf, sPat, sDna, sSync, sRest, sRaf + sPat + sDna + sSync + sRest);
        } else {
            INFO("[MONSOON PROFILE] Monsoon: TSC calibrating, ns/sample from the next window");
        }
        monsoonProfAcc_head = monsoonProfAcc_clockPhase = monsoonProfAcc_gatesTrig =
        monsoonProfAcc_shophouse = monsoonProfAcc_stepExec = monsoonProfAcc_cvModeB =
        monsoonProfAcc_outputGen = monsoonProfAcc_lightDiv = monsoonProfAcc_controlDiv = 0;
        monsoonProfAcc_ctrl_raf = monsoonProfAcc_ctrl_pat = monsoonProfAcc_ctrl_dna =
        monsoonProfAcc_ctrl_sync = monsoonProfAcc_ctrl_rest = 0;
    }
#endif
}


Model* modelMonsoon = createModel<Monsoon, MonsoonWidget>("Monsoon");

// init(Plugin*) and Plugin* pluginInstance now live in src/plugin.cpp (Rack convention: a
// dedicated entry-point TU, picked up by the Makefile's SOURCES += $(wildcard src/*.cpp)).
// The extern declarations remain in Monsoon.hpp (pluginInstance at line 47, modelMonsoon etc.
// at 1121+).