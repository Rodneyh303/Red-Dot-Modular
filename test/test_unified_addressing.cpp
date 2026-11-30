// test_unified_addressing.cpp — Stage 1 (CC_PROMPT_UNIFIED_ADDRESSING_SPEC.md)
//
// The unified pattern-addressing Stage-1 suite: the nested global->voice->lane chain
// with the GLOBAL map in place (driverTickAt) and the voice map still pass-through.
//
// TWO golden layers:
//   1. PASS-THROUGH IDENTITY (the Stage-1 GOLDEN PIN): the six UA_* digests below were
//      captured on the PRE-CHANGE engine (scripts/capture_unified_addressing_identity.cpp,
//      the test_rhythm_decision_differential discipline — the REAL executors, 24 seeded
//      marches x 64 steps x modes A/B/BS, the same capture stream). UA_IDENTITY_* are the
//      default config (and equal GOLDEN_A/B/BS — the harness is byte-faithful);
//      UA_NONDIV_* author NON-DIVISIVE lane lengths (mono REST len=7 off=2 rot=3, mono
//      MELODY Pendulum len=7, mono OCTAVE PingPong len=5, poly V3 MELODY len=5, poly V7
//      REST len=6) — the exact case where a bounded intermediate driver would change the
//      reads. The chain must pass the raw DNA tick through at the default window
//      (length 16, offset 0), so ALL SIX must hold bit-identically.
//   2. MAPPED RULES (the KNOWN-ISSUE fix): with an authored window (length < 16 or
//      offset > 0) the driver becomes the window walk, so
//        - a default lane (len 16, off 0) reads EXACTLY the global window's steps —
//          Sands reads the window, not the full 16;
//        - a lane with its own window composes against the walk (the polymeter beat
//          against the container length): read == ((walk + rot) mod L + off) every step;
//        - the walk is a pure function of the clock: reverse marches retrace forward
//          ones bit-exactly (reversibility), and re-authoring the window re-bounds the
//          reads from the next step.
//      These digests are NEW pins (the fix deliberately changes reads at authored
//      windows; no pre-change golden exists for length != 16 — verified: no suite drives
//      the real setWindow with length != 16).
//
// Build (test/run_all.sh entry "test_unified_addressing|$SE $GS $PE $CE").

#include <cstdio>
#include <cstdint>
#include <vector>

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "PhiloxRng.hpp"
#include "star_seam.hpp"

using redDot::PhiloxRng;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) { ++g_pass; }
    else    { ++g_fail; std::printf("  FAIL: %s\n", what); }
}

// ── FNV-1a 64 + capture stream (verbatim the differential oracle's domain) ─────
static uint64_t fnv1a(uint64_t h, uint8_t b) { return (h ^ (uint64_t)b) * 0x100000001b3ULL; }
struct Capture {
    std::vector<uint8_t> bytes;
    void u8(unsigned v)  { bytes.push_back((uint8_t)(v & 0xFFu)); }
    void i16(int v) {
        int16_t s = (int16_t)v;
        bytes.push_back((uint8_t)((s >> 0) & 0xFF));
        bytes.push_back((uint8_t)((s >> 8) & 0xFF));
    }
    uint64_t digest() const {
        uint64_t h = 0xcbf29ce484222325ULL;
        for (size_t i = 0; i < bytes.size(); ++i) h = fnv1a(h, bytes[i]);
        return h;
    }
};

// ── The Stage-1 golden pins (captured PRE-CHANGE — do not touch) ────────────────
// DOTTED BUILD re-pin: the capture records r.nvIdx, and the duration-interleave
// renumbered indices 2..7 — the representation moved, the music did not (the
// differential's NORMALIZATION PROOF: the whole stream byte-identical with the
// nvIdx byte mapped back; the marches' draws mapped through legacyNoteValueIndex).
// UA_IDENTITY_* still equal the differential's GOLDEN_* (byte-faithful harness).
static const uint64_t UA_IDENTITY_A  = 0x6a57a9766799c379ULL;   // UNMOVED (clock/phase — the wander fix touches gate-mode poly only)
static const uint64_t UA_IDENTITY_B  = 0xcfe19cde4fb3adf5ULL;   // re-pinned (per-voice wander, CC_FIX_PER_VOICE_ADVANCE_WANDER; then tie-emergent CC_PROMPT_POLY_TIE_EMERGENT — the mode-B trace moves: same-degree/different-octave mono joins slide to the drawn octave, poly S1 derives its own tie); then VARLEG RETIREMENT 2026-11-30 (VAR/LEG read their own position instead of V1's; every mode-A digest stayed put, which confines the move to the poly VAR/LEG path)
static const uint64_t UA_IDENTITY_BS = 0xa3c8e0c861f2d9ceULL;   // re-pinned (per-voice wander; then tie-emergent — same move as UA_IDENTITY_B; then VARLEG RETIREMENT 2026-11-30 (VAR/LEG read their own position instead of V1's; every mode-A digest stayed put, which confines the move to the poly VAR/LEG path))
static const uint64_t UA_NONDIV_A    = 0xe2726ae1498b2cc5ULL;   // UNMOVED (mode A)
static const uint64_t UA_NONDIV_B    = 0x477cbd8759a13c74ULL;   // re-pinned (per-voice wander; then tie-emergent — same move as UA_IDENTITY_B; then VARLEG RETIREMENT 2026-11-30 (VAR/LEG read their own position instead of V1's; every mode-A digest stayed put, which confines the move to the poly VAR/LEG path))
static const uint64_t UA_NONDIV_BS   = 0x9e446fb99b4b1ae1ULL;   // re-pinned (per-voice wander; then tie-emergent — same move as UA_IDENTITY_B; then VARLEG RETIREMENT 2026-11-30 (VAR/LEG read their own position instead of V1's; every mode-A digest stayed put, which confines the move to the poly VAR/LEG path))
// The MAPPED-mode digests (new behaviour — captured on the Stage-1 engine).
static const uint64_t UA_WIN10_A     = 0xc40b7ba28a8bc0baULL;   // re-pinned (1/16T insert)
static const uint64_t UA_WIN10_B     = 0xfc1d98e042356f07ULL;   // RE-CAPTURED 2026-11-30 (see below), then re-pinned the same day for the VARLEG RETIREMENT
// UA_WIN10_B, and only it, was re-captured on 2026-11-30. Its previous value
// (0x561c1a7f4c6799da) came from c8154aa8 on 2026-10-31, "re-pin the five mode-B digests
// post-merge (the documented step-advance moves)"; UA_WIN10_A and UA_WIN10O4_A were NOT
// touched by that commit and still carried their 2026-10-30 values from 6ef26edc. So the
// window-10 pins were captured on two different engines a day apart, and no single
// configuration could reproduce all three.
// The evidence that this re-capture is isolated rather than papering over the mode work:
// with the value-to-mode config migration applied (ua_applyLegacyIdentityModes, which
// reproduces the retired sentinel's configuration), EIGHT of the nine digests match
// bit-for-bit - all six identity/nondiv pins, UA_WIN10_A, and UA_WIN10O4_A, which had been
// FAILING before the migration. Only this one moved. That makes the migration faithful and
// this pin the stale one, rather than the other way round.
static const uint64_t UA_WIN10O4_A   = 0x7124d7417c03fa9fULL;   // re-pinned (1/16T insert)

static PatternInput makeInput(float variationAmount) {
    PatternInput in;
    for (int i = 0; i < 12; ++i) in.semiWeights[i] = 1.f;
    in.noteVariationMask = 0b111;
    in.variationAmount   = variationAmount;
    in.octaveLo = 0; in.octaveHi = 1;
    return in;
}

static const int kLanes[7] = {
    SequencerEngine::PL_MELODY, SequencerEngine::PL_OCTAVE, SequencerEngine::PL_QMIX,
    SequencerEngine::PL_REST,   SequencerEngine::PL_ACCENT, SequencerEngine::PL_VARIATION,
    SequencerEngine::PL_LEGATO
};

static void seedEngine(SequencerEngine& eng, PhiloxRng& rng) {
    for (int i = 0; i < 16; ++i) {
        eng.pe.melodyRandom[i]    = rng.nextFloat();
        eng.pe.octaveRandom[i]    = rng.nextFloat();
        eng.pe.qmixRandom[i]      = rng.nextFloat();
        eng.pe.rhythmRandom[i]    = rng.nextFloat();
        eng.pe.accentRandom[i]    = rng.nextFloat();
        eng.pe.variationRandom[i] = rng.nextFloat();
        eng.pe.legatoRandom[i]    = rng.nextFloat();
    }
    for (int v = 2; v <= 16; ++v) {
        const auto vs = dotModular::VoiceResolver::slot(v);
        for (int lane = 0; lane < 7; ++lane)
            for (int i = 0; i < 16; ++i)
                eng.pe.polyRandom(vs, dotModular::LaneId{kLanes[lane]})[i] = rng.nextFloat();
        eng.voices[vs].restProb      = 0.10f + 0.55f * rng.nextFloat();
        eng.voices[vs].accentProb    = 0.60f * rng.nextFloat();
        eng.voices[vs].legatoProb    = 0.85f * rng.nextFloat();
        eng.voices[vs].variationProb = 0.25f + 0.50f * rng.nextFloat();
        eng.voices[vs].qmixLevel     = rng.nextFloat();
    }
    const auto m1 = dotModular::VoiceResolver::slot(1);
    eng.voices[m1].restProb      = 0.10f + 0.55f * rng.nextFloat();
    eng.voices[m1].accentProb    = 0.60f * rng.nextFloat();
    eng.voices[m1].legatoProb    = 0.85f * rng.nextFloat();
    eng.voices[m1].variationProb = 0.25f + 0.50f * rng.nextFloat();
    eng.voices[m1].qmixLevel     = rng.nextFloat();
}

static void authorNonDivLor(SequencerEngine& eng) {
    eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 7;
    eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_OFF) = 2;
    eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 3;
    eng.lorRef(dotModular::STRAND_MELODY, SequencerEngine::LOR_LEN) = 7;
    eng.laneDir_[dotModular::STRAND_MELODY] = SequencerEngine::LaneDir::Pendulum;
    eng.laneDirPending_[dotModular::STRAND_MELODY] = SequencerEngine::LaneDir::Pendulum;
    eng.lorRef(dotModular::STRAND_OCTAVE, SequencerEngine::LOR_LEN) = 5;
    eng.laneDir_[dotModular::STRAND_OCTAVE] = SequencerEngine::LaneDir::PingPong;
    eng.laneDirPending_[dotModular::STRAND_OCTAVE] = SequencerEngine::LaneDir::PingPong;
    const auto v3 = dotModular::VoiceResolver::slot(3);
    eng.polyLenERef(v3, dotModular::LaneId{SequencerEngine::PL_MELODY}) = 5;
    eng.polyOffERef(v3, dotModular::LaneId{SequencerEngine::PL_MELODY}) = 1;
    eng.polyRotERef(v3, dotModular::LaneId{SequencerEngine::PL_MELODY}) = 2;
    const auto v7 = dotModular::VoiceResolver::slot(7);
    eng.polyLenERef(v7, dotModular::LaneId{SequencerEngine::PL_REST}) = 6;
}

static int q12(float pitchV) { return (int)std::lrintf((double)pitchV * 12.0); }

static void captureStep(const SequencerEngine& eng, const StepResult& r, Capture& cap) {
    cap.u8((unsigned)r.decision);
    cap.u8((unsigned)r.nvIdx);
    cap.u8(r.accented ? 1u : 0u);
    cap.u8(eng.gs.gateHeld ? 1u : 0u);
    cap.u8(eng.gsStep.gateHeld ? 1u : 0u);
    cap.i16(q12(eng.gs.currentPitchV));
    for (int v = 2; v <= 16; ++v) {
        const auto& pv = eng.voices[dotModular::VoiceResolver::slot(v)];
        cap.u8(pv.gs.gateHeld ? 1u : 0u);
        cap.u8(pv.gsStep.gateHeld ? 1u : 0u);
        cap.u8(pv.accented ? 1u : 0u);
        cap.u8(pv.participating ? 1u : 0u);
        cap.i16(q12(pv.gs.currentPitchV));
    }
}

static const int kMarches = 24;
static const int kSteps   = 64;

struct GateStream {
    bool high = false;
    void step(PhiloxRng& rng, float pRise, float pFall, bool& rose) {
        rose = false;
        if (high) { if (rng.nextFloat() < pFall) high = false; }
        else      { if (rng.nextFloat() < pRise) { high = true; rose = true; } }
    }
};

// Shared march preamble: fresh engine + star graph + seeds + optional config.
struct MarchCtx {
    SequencerEngine eng;
    PatternInput    in;
    float           noteVal = 2.f;
    GateStream      main, ghost;
    bool            prevMainHigh = false;
    bool            latch[17] = {};
    PhiloxRng       rng;
};

static void marchModeA(MarchCtx& c, Capture& cap) {
    redDot::RateManager rm;
    for (int step = 0; step < kSteps; ++step) {
        rm.advance(redDot::Rate::Step, true);
        StepResult r = c.eng.executeModeA(rm, c.noteVal, c.in, +1);
        if (r.stepped && c.eng.numPolyVoices > 0) c.eng.executePolyVoices(c.in);
        captureStep(c.eng, r, cap);
    }
}

static void marchModeB(MarchCtx& c, Capture& cap) {
    for (int step = 0; step < kSteps; ++step) {
        bool rose; c.main.step(c.rng, 0.50f, 0.40f, rose);
        StepResult r = c.eng.executeModeB(/*gate1Rise=*/rose, /*gate1High=*/c.main.high, c.noteVal, c.in);
        if (r.stepped && c.eng.numPolyVoices > 0) c.eng.executePolyVoices(c.in);
        for (int i = 1; i <= c.eng.numPolyVoices; ++i)
            c.latch[i + 1] = c.eng.voices[dotModular::VoiceResolver::slot(i + 1)].gs.gateHeld;
        const bool isRest    = (r.decision == MonoDecision::Rest);
        const bool gapBridge = c.eng.tieAcrossRests ? c.eng.gs.slurForward : c.prevMainHigh;
        const bool gateOpen  = !isRest && (c.main.high || gapBridge);
        c.eng.gs.gateHeld     = gateOpen;
        c.eng.gsStep.gateHeld = !isRest && c.main.high;
        if (!gateOpen) {
            c.eng.gs.holdRemain = 0.f;       c.eng.gs.gatePulseRemain = -1;
            c.eng.gsStep.holdRemain = 0.f;   c.eng.gsStep.gatePulseRemain = -1;
        }
        c.prevMainHigh = c.main.high;
        for (int k = 0; k < c.eng.rdm.topoCount; ++k) {
            const int i = c.eng.rdm.topoOrder[k];
            if (i == 0) {
                if (c.eng.rdm.parentCount[0] == 0) continue;
                bool monoOpen = gateOpen;
                for (int p = 0; p < c.eng.rdm.parentCount[0]; ++p) {
                    const int u = c.eng.rdm.parentSlot[0][p];
                    if (u > c.eng.numPolyVoices) continue;
                    monoOpen = monoOpen && c.eng.voices[dotModular::VoiceResolver::slot(u + 1)].gs.gateHeld;
                }
                c.eng.gs.gateHeld = monoOpen;
                if (!monoOpen) {
                    c.eng.gs.holdRemain = 0.f;       c.eng.gs.gatePulseRemain = -1;
                    c.eng.gsStep.holdRemain = 0.f;   c.eng.gsStep.gatePulseRemain = -1;
                }
                continue;
            }
            if (i > c.eng.numPolyVoices || c.eng.rdm.parentCount[i] == 0) continue;
            bool vOpen = c.latch[i + 1];
            for (int p = 0; p < c.eng.rdm.parentCount[i]; ++p) {
                const int u = c.eng.rdm.parentSlot[i][p];
                vOpen = vOpen && (u == 0 ? gateOpen
                                         : c.eng.voices[dotModular::VoiceResolver::slot(u + 1)].gs.gateHeld);
            }
            const auto vs = dotModular::VoiceResolver::slot(i + 1);
            c.eng.voices[vs].gs.gateHeld = vOpen;
            if (!vOpen) { c.eng.voices[vs].gs.holdRemain = 0.f; c.eng.voices[vs].gs.gatePulseRemain = -1; }
        }
        captureStep(c.eng, r, cap);
    }
}

static void marchModeBS(MarchCtx& c, Capture& cap) {
    for (int step = 0; step < kSteps; ++step) {
        bool mainRose; c.main.step(c.rng, 0.45f, 0.35f, mainRose);
        const bool ratchetRise = c.main.high && (c.rng.nextFloat() < 0.45f);
        const bool inGap = !c.main.high && !c.prevMainHigh;
        bool ghostRose = false;
        if (inGap) c.ghost.step(c.rng, 0.40f, 0.50f, ghostRose);
        StepResult r = c.eng.executeModeBSubdivided(/*mainGateRise=*/mainRose, /*mainGateHigh=*/c.main.high,
                                                    ratchetRise, c.noteVal, c.in,
                                                    /*ghostRise=*/ghostRose, /*ghostHigh=*/c.ghost.high);
        if (r.stepped && c.eng.numPolyVoices > 0) c.eng.executePolyVoices(c.in);
        for (int i = 1; i <= c.eng.numPolyVoices; ++i)
            c.latch[i + 1] = c.eng.voices[dotModular::VoiceResolver::slot(i + 1)].gs.gateHeld;
        const bool isRest        = (r.decision == MonoDecision::Rest);
        const bool ghostSounding = c.eng.ghostActive && c.ghost.high;
        const bool gapBridge     = c.eng.tieAcrossRests ? c.eng.gs.slurForward : c.prevMainHigh;
        const bool gateOpen      = !isRest && (c.main.high || ghostSounding || gapBridge);
        c.eng.gs.gateHeld     = gateOpen;
        c.eng.gsStep.gateHeld = !isRest && (c.main.high || ghostSounding);
        if (!gateOpen) {
            c.eng.gs.holdRemain = 0.f;       c.eng.gs.gatePulseRemain = -1;
            c.eng.gsStep.holdRemain = 0.f;   c.eng.gsStep.gatePulseRemain = -1;
        }
        c.prevMainHigh = c.main.high;
        for (int k = 0; k < c.eng.rdm.topoCount; ++k) {
            const int i = c.eng.rdm.topoOrder[k];
            if (i == 0) {
                if (c.eng.rdm.parentCount[0] == 0) continue;
                bool monoOpen = gateOpen;
                for (int p = 0; p < c.eng.rdm.parentCount[0]; ++p) {
                    const int u = c.eng.rdm.parentSlot[0][p];
                    if (u > c.eng.numPolyVoices) continue;
                    monoOpen = monoOpen && c.eng.voices[dotModular::VoiceResolver::slot(u + 1)].gs.gateHeld;
                }
                c.eng.gs.gateHeld = monoOpen;
                if (!monoOpen) {
                    c.eng.gs.holdRemain = 0.f;       c.eng.gs.gatePulseRemain = -1;
                    c.eng.gsStep.holdRemain = 0.f;   c.eng.gsStep.gatePulseRemain = -1;
                }
                continue;
            }
            if (i > c.eng.numPolyVoices || c.eng.rdm.parentCount[i] == 0) continue;
            bool vOpen = c.latch[i + 1];
            for (int p = 0; p < c.eng.rdm.parentCount[i]; ++p) {
                const int u = c.eng.rdm.parentSlot[i][p];
                vOpen = vOpen && (u == 0 ? gateOpen
                                         : c.eng.voices[dotModular::VoiceResolver::slot(u + 1)].gs.gateHeld);
            }
            const auto vs = dotModular::VoiceResolver::slot(i + 1);
            c.eng.voices[vs].gs.gateHeld = vOpen;
            if (!vOpen) { c.eng.voices[vs].gs.holdRemain = 0.f; c.eng.voices[vs].gs.gatePulseRemain = -1; }
        }
        captureStep(c.eng, r, cap);
    }
}

enum Mode { MODE_A, MODE_B, MODE_BS };

// (THREE-WAY 2026-11-30) map the RETIRED value sentinel onto the modes it used to imply,
// so pre-mode goldens keep their configuration: a row at (cap, 0, 0, Forward) was a
// pass-through and is now Follow; every other row was a mapped cycle and is now Custom.
static void ua_applyLegacyIdentityModes(SequencerEngine& eng) {
    auto legacyIdentity = [](int L, int O, int R, SequencerEngine::LaneDir d) {
        return L == dotModular::kPatternLengthCap && O == 0 && R == 0
            && d == SequencerEngine::LaneDir::Forward;
    };
    {
        int L, O, R; SequencerEngine::LaneDir d;
        eng.effectiveMacroRowLor(L, O, R, d);
        eng.setMacroCycleMode(legacyIdentity(L, O, R, d) ? SequencerEngine::CycleMode::Follow
                                                         : SequencerEngine::CycleMode::Custom);
    }
    for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v) {
        int L, O, R; SequencerEngine::LaneDir d;
        eng.effectiveVoiceLor(v, L, O, R, d);
        eng.setVoiceCycleMode(v, legacyIdentity(L, O, R, d) ? SequencerEngine::CycleMode::Follow
                                                            : SequencerEngine::CycleMode::Custom);
    }
}

static Capture runMarches(Mode mode, bool nonDiv, int lenWin, int offWin) {
    Capture cap;
    for (int s = 0; s < kMarches; ++s) {
        MarchCtx c;
        c.rng.seed64((uint64_t)s * 747796405u + 2891336453u
                     + (mode == MODE_A ? 0u : mode == MODE_B ? 1u : 2u));
        c.eng.reset();
        injectLegacyStarGraph(c.eng);
        c.eng.numPolyVoices = 15;
        seedEngine(c.eng, c.rng);
        // (THREE-WAY 2026-11-30) CONFIG MIGRATION, not a law change. These goldens were
        // taken when pass-through was decided by the row's VALUES: a row at
        // (cap, 0, 0, Forward) passed through, anything else was a mapped cycle. seedEngine
        // authors some rows and leaves others at those values, so the marches covered BOTH
        // regimes - which is why a blanket Follow broke the mode-B digest (it made the
        // authored rows inert). Reproducing the old configuration means mapping each row's
        // values to the mode they used to imply, once, after seeding. The digests then stand
        // unchanged, which is the proof the regimes are the same ones.
        ua_applyLegacyIdentityModes(c.eng);
        if (nonDiv) authorNonDivLor(c.eng);
        if (lenWin != 16 || offWin != 0) c.eng.updateWindow((float)lenWin, 0.f, false, (float)offWin, 0.f, false);
        c.noteVal = (float)legacyNoteValueIndex(2 + (int)(c.rng.nextFloat() * 4.999f));
        const float varAmt = 0.20f + 0.70f * c.rng.nextFloat();
        c.in = makeInput(varAmt);
        if      (mode == MODE_A)  marchModeA(c, cap);
        else if (mode == MODE_B)  marchModeB(c, cap);
        else                      marchModeBS(c, cap);
    }
    return cap;
}

// ── MAPPED-mode rule marches ─────────────────────────────────────────────────────
// A minimal deterministic Mode-A march returning the per-step mono REST-lane read
// (getRhythmStep) + the playhead stepIndex, for the window-walk assertions.
static void marchReadsA(SequencerEngine& eng, int steps, std::vector<int>& reads,
                        std::vector<int>& stepsIdx) {
    PhiloxRng rng; rng.seed64(0xC0FFEEu);
    for (int i = 0; i < 16; ++i) eng.pe.rhythmRandom[i] = rng.nextFloat();
    const auto m1 = dotModular::VoiceResolver::slot(1);
    eng.voices[m1].restProb = 0.5f;
    PatternInput in = makeInput(0.3f);
    redDot::RateManager rm;
    for (int step = 0; step < steps; ++step) {
        rm.advance(redDot::Rate::Step, true);
        StepResult r = eng.executeModeA(rm, 2.f, in, +1);
        (void)r;
        reads.push_back(eng.getRhythmStep());
        stepsIdx.push_back(eng.playedColumn());
    }
}

int main() {
    // ── 1. PASS-THROUGH IDENTITY — the Stage-1 golden pin (six digests) ──────────
    // (Computed first + printed — the differential's re-pin facility: a documented
    // behaviour move re-captures in place. History: the six were captured on the
    // PRE-CHANGE engine at this branch's fork point (5647e7cc); the mode-B rows
    // were re-pinned ONCE after merging fix/subgate-merge-onto-straits-base — the
    // step-advance draw-source fix (74897d64) + the freeze-fix scan (8679c2d3)
    // legitimately moved every mid-range mode-B march, the SAME two moves the
    // differential's GOLDEN_B/BS were re-pinned for (its history comment documents
    // all three of its moves). Mode A never moved — the gate-mode-only guard; the
    // A rows passing un-re-pinned is the evidence the moves are mode-B-scoped.)
    const uint64_t digIdA   = runMarches(MODE_A,  false, 16, 0).digest();
    const uint64_t digIdB   = runMarches(MODE_B,  false, 16, 0).digest();
    const uint64_t digIdBS  = runMarches(MODE_BS, false, 16, 0).digest();
    const uint64_t digNdA   = runMarches(MODE_A,  true,  16, 0).digest();
    const uint64_t digNdB   = runMarches(MODE_B,  true,  16, 0).digest();
    const uint64_t digNdBS  = runMarches(MODE_BS, true,  16, 0).digest();
    const uint64_t digW10A  = runMarches(MODE_A,  false, 10, 0).digest();
    const uint64_t digW10B  = runMarches(MODE_B,  false, 10, 0).digest();
    const uint64_t digW10O4 = runMarches(MODE_A,  false, 10, 4).digest();
    std::printf("  UA_IDENTITY_A  = 0x%016llxULL\n", (unsigned long long)digIdA);
    std::printf("  UA_IDENTITY_B  = 0x%016llxULL\n", (unsigned long long)digIdB);
    std::printf("  UA_IDENTITY_BS = 0x%016llxULL\n", (unsigned long long)digIdBS);
    std::printf("  UA_NONDIV_A    = 0x%016llxULL\n", (unsigned long long)digNdA);
    std::printf("  UA_NONDIV_B    = 0x%016llxULL\n", (unsigned long long)digNdB);
    std::printf("  UA_NONDIV_BS   = 0x%016llxULL\n", (unsigned long long)digNdBS);
    std::printf("  UA_WIN10_A     = 0x%016llxULL\n", (unsigned long long)digW10A);
    std::printf("  UA_WIN10_B     = 0x%016llxULL\n", (unsigned long long)digW10B);
    std::printf("  UA_WIN10O4_A   = 0x%016llxULL\n", (unsigned long long)digW10O4);
    check(digIdA == UA_IDENTITY_A,
          "IDENTITY: default config, mode A march == the pre-change engine (== GOLDEN_A)");
    check(digIdB == UA_IDENTITY_B,
          "IDENTITY: default config, mode B march == the pre-change engine (== GOLDEN_B)");
    check(digIdBS == UA_IDENTITY_BS,
          "IDENTITY: default config, mode B subdivided == the pre-change engine (== GOLDEN_BS)");
    check(digNdA == UA_NONDIV_A,
          "IDENTITY: non-divisive LOR (7/5/6 + pendulum/pingpong), mode A is BIT-IDENTICAL");
    check(digNdB == UA_NONDIV_B,
          "IDENTITY: non-divisive LOR (7/5/6 + pendulum/pingpong), mode B is BIT-IDENTICAL");
    check(digNdBS == UA_NONDIV_BS,
          "IDENTITY: non-divisive LOR (7/5/6 + pendulum/pingpong), mode B subdivided is BIT-IDENTICAL");

    // ── 2. MAPPED digests (the fix's new pins) ───────────────────────────────────
    check(digW10A == UA_WIN10_A,
          "MAPPED: window 10, mode A march == the Stage-1 pin");
    check(digW10B == UA_WIN10_B,
          "MAPPED: window 10, mode B march == the Stage-1 pin");
    check(digW10O4 == UA_WIN10O4_A,
          "MAPPED: window 10 offset 4, mode A march == the Stage-1 pin");

    // ── 3. driverTickAt unit table ───────────────────────────────────────────────
    check(SequencerEngine::driverTickAt(12345, 16, 0) == 12345,
          "driver: pass-through at the default window (raw tick, unbounded)");
    check(SequencerEngine::driverTickAt(-1, 16, 0) == -1,
          "driver: pass-through keeps negative ticks raw (today's prv expression)");

    // ── 3b. KILL_DNA_LCM: the unbounded/NEGATIVE counter, wrapped LOCALLY ────────
    // The old global DNA_LCM wrap's divisibility argument is replaced by LOCAL
    // periodicity: every position function is periodic in t with its OWN period,
    // negative t included (a backward walk from a fresh start goes -1, -2, ...).
    {
        const int64_t big = (int64_t)1 << 40;   // far beyond the old DNA_LCM = 1441440
        bool okDrive = true, okShift = true, okBounce = true;
        for (int len = 1; len <= 16; ++len) {
            for (int off = 0; off < 16; ++off) {
                if (len == 16 && off == 0) continue;   // pass-through: see the shift check below
                okDrive &= SequencerEngine::driverTickAt(big - 17, len, off)
                        == SequencerEngine::driverTickAt(big - 17 + len, len, off);
                okDrive &= SequencerEngine::driverTickAt(-12345, len, off)
                        == SequencerEngine::driverTickAt(-12345 + len, len, off);
            }
            const int64_t t = -98765;   // a negative counter
            // Forward/Reverse move by exactly len under t -> t - len: congruent through
            // getStrandIdx/calcPlayhead, which mod by the same length.
            okShift &= SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Forward, t, len)
                     - SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Forward, t - len, len) == len;
            okShift &= SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Reverse, t, len)
                     - SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Reverse, t - len, len) == -len;
            // Pendulum/PingPong return their wrapped triangle: exactly periodic.
            const int64_t Pp = 2 * (len > 1 ? len - 1 : 1);
            const int64_t Pg = 2 * len;
            okBounce &= SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Pendulum, t, len)
                     == SequencerEngine::laneTickFor(SequencerEngine::LaneDir::Pendulum, t - Pp, len);
            okBounce &= SequencerEngine::laneTickFor(SequencerEngine::LaneDir::PingPong, t, len)
                     == SequencerEngine::laneTickFor(SequencerEngine::LaneDir::PingPong, t - Pg, len);
        }
        check(okDrive, "KILL_DNA_LCM: the window walk is periodic in t (negative t included)");
        check(okShift, "KILL_DNA_LCM: Forward/Reverse shift by exactly len under t -> t-len (congruent through the local mods)");
        check(okBounce, "KILL_DNA_LCM: Pendulum/PingPong are exactly periodic with their own periods (negative t included)");
    }
    check(SequencerEngine::driverTickAt(1, 10, 0) == 1
          && SequencerEngine::driverTickAt(10, 10, 0) == 10
          && SequencerEngine::driverTickAt(11, 10, 0) == 1
          && SequencerEngine::driverTickAt(20, 10, 0) == 10
          && SequencerEngine::driverTickAt(21, 10, 0) == 1,
          "driver: mapped window walk wraps at length (1..10, 1..10, ...)");
    check(SequencerEngine::driverTickAt(1, 10, 4) == 5
          && SequencerEngine::driverTickAt(10, 10, 4) == 14
          && SequencerEngine::driverTickAt(11, 10, 4) == 5,
          "driver: mapped window walk carries the offset (5..14)");
    check(SequencerEngine::driverTickAt(0, 10, 0) == 10
          && SequencerEngine::driverTickAt(-9, 10, 0) == 1,
          "driver: negative raw ticks normalize into the walk (DNA wrap / reverse seed)");

    // ── 4. THE FIX: the window bounds a default lane's reads ─────────────────────
    {
        SequencerEngine eng; eng.reset();
        eng.updateWindow(10.f, 0.f, false, 0.f, false, false);
        std::vector<int> reads, stepsIdx;
        marchReadsA(eng, 40, reads, stepsIdx);
        bool inWin = true, isWalk = true;
        for (size_t k = 0; k < reads.size(); ++k) {
            const long T = (long)k + 1;                      // the 1-based DNA tick
            const int  walk = (int)(((T - 1) % 10 + 10) % 10);
            inWin = inWin && reads[k] >= 0 && reads[k] < 10;
            isWalk = isWalk && reads[k] == walk;             // default lane: read == the walk
        }
        check(inWin, "FIX: window 10 — a default lane never reads outside [0,10)");
        check(isWalk, "FIX: window 10 — a default lane's read IS the window walk");
        // The playhead wraps the same window (the playhead and the read agree).
        bool phInWin = true;
        for (int s : stepsIdx) phInWin = phInWin && s >= 0 && s < 10;
        check(phInWin, "FIX: window 10 — the playhead walks the same window");
    }
    {
        SequencerEngine eng; eng.reset();
        // (THREE-WAY 2026-11-30) the pass-through regime is the FOLLOW mode now.
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
            eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
        eng.updateWindow(10.f, 0.f, false, 4.f, false, false);
        std::vector<int> reads, stepsIdx;
        marchReadsA(eng, 40, reads, stepsIdx);
        bool inWin = true, isWalk = true;
        for (size_t k = 0; k < reads.size(); ++k) {
            const long T = (long)k + 1;
            const int  walk = (int)(((T - 1) % 10 + 10) % 10) + 4;
            inWin = inWin && reads[k] >= 4 && reads[k] < 14;
            isWalk = isWalk && reads[k] == (walk & 0x0F);
        }
        check(inWin, "FIX: window 10 offset 4 — a default lane reads inside [4,14)");
        check(isWalk, "FIX: window 10 offset 4 — the read is the offset walk (mod 16)");
        bool phInWin = true;
        for (int s : stepsIdx) phInWin = phInWin && s >= 4 && s <= 13;
        check(phInWin, "FIX: window 10 offset 4 — the playhead walks [4..13]");
    }

    // ── 5. THE COMPOSITION RULE at an authored window: a lane with its own window ─
    // read == ((walk + rot) mod L + off) mod 16, walk = the window walk — the lane's
    // own LOR applies ON TOP of the global map (the nested-map composition).
    {
        SequencerEngine eng; eng.reset();
        // (THREE-WAY 2026-11-30) the pass-through regime is the FOLLOW mode now.
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
            eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
        eng.updateWindow(10.f, 0.f, false, 0.f, false, false);
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 6;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_OFF) = 3;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 2;
        std::vector<int> reads, stepsIdx;
        marchReadsA(eng, 60, reads, stepsIdx);
        bool isComposed = true;
        for (size_t k = 0; k < reads.size(); ++k) {
            const long T = (long)k + 1;
            const int  walk = (int)(((T - 1) % 10 + 10) % 10);
            (void)walk; const int  expect = (int)((((T - 1) + 2) % 6) + 3) & 0x0F;   // RULED 2026-11-21: a lane shorter than G free-runs (t mod L), no restart at the global edge
            isComposed = isComposed && reads[k] == expect;
        }
        check(isComposed,
              "RULE: len-6 lane at window 10 — read == ((walk+rot) mod 6 + off), the beat vs the container");
    }

    // ── 6. REVERSIBILITY: the walk is a pure function of the clock ───────────────
    {
        SequencerEngine eng; eng.reset();
        eng.updateWindow(10.f, 0.f, false, 2.f, false, false);
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 6;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 2;
        std::vector<int> fwd, back;
        for (int k = 0; k < 24; ++k) { eng.advancePlayhead(+1); fwd.push_back(eng.getRhythmStep()); }
        for (int k = 0; k < 24; ++k) { eng.advancePlayhead(-1); back.push_back(eng.getRhythmStep()); }
        // After the forward march T=24; the j-th backward step lands at T=23-j, whose read
        // must equal the forward read at the same T (= fwd[23-j-1] = fwd[22-j]).
        bool retraces = true;
        for (int j = 0; j < 23; ++j) retraces = retraces && back[j] == fwd[22 - j];
        check(retraces, "REVERSIBILITY: mapped window + authored lane — backward retraces forward bit-exactly");
    }

    // ── 7. RE-AUTHORING the window re-bounds the reads from the next step ────────
    {
        SequencerEngine eng; eng.reset();
        std::vector<int> reads, stepsIdx;
        marchReadsA(eng, 8, reads, stepsIdx);              // default window: full 16
        bool full16 = true;
        for (int r : reads) full16 = full16 && r >= 0 && r < 16;
        check(full16, "default window: reads span the full 16 (pass-through)");
        eng.updateWindow(5.f, 0.f, false, 0.f, false, false);
        std::vector<int> reads2, stepsIdx2;
        marchReadsA(eng, 12, reads2, stepsIdx2);
        bool bounded = true;
        for (int r : reads2) bounded = bounded && r >= 0 && r < 5;
        check(bounded, "RE-AUTHOR: after updateWindow(5), the reads bound to [0,5) from the next step");
    }

    // ── 8. STAGE 2 — the VOICE map (the global->voice level) ─────────────────────
    {
        // THE WORKED TABLE, re-pinned by CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION (the
        // doc's declared behaviour change: rotation is now WINDOW-RELATIVE, rho = R —
        // the phase into the window at global step 1 — not the old (R-O) absolute
        // fold; voices with R != 0 or O != 0 read differently by design). Voice: L=8
        // O=5 R=7 (window 5..12): at global 1 the voice reads WINDOW-STEP 7 = phrase
        // 12, wrapping within 5..12 — reads 12,5,6,...,11,12,5,... Lane A = the mono
        // REST lane: L=4 O=1 R=3. Lane B = the mono MELODY lane: L=6 O=3 R=6. The
        // lanes hit THEIR rotations exactly when the VOICE is on ITS ROTATION CELL
        // (O + R mod L = 5 + 7 = read 12), which under the rotation law is where the
        // lane frame is anchored — not at the window start (read 5), which was the
        // retired entry-extreme law.
        static const int kVoiceReads[16] = {12,5,6,7,8,9,10,11,12,5,6,7,8,9,10,11};
        // (ROTATION LAW 2026-11-30) both lane columns shifted when the lane frame moved
        // from the entry-extreme anchor to the rotation anchor, wrapMod(wnow - R_v, L_v).
        // The VOICE column is untouched - rotation still decides what the voice reads.
        static const int kLaneA[16]      = {3,4,1,2,3,4,1,2,3,4,1,2,3,4,1,2};
        static const int kLaneB[16]      = {6,7,8,3,4,5,6,7,6,7,8,3,4,5,6,7};
        SequencerEngine eng; eng.reset();
        const auto M = dotModular::VoiceResolver::mono();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;   // the Macro row: all voices follow
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        // The LANES' stored rot is MECHANICAL (getStrandIdx applies it directly); the doc's
        // lane R values are ANCHOR-form (the read at voice-step-1): rot = (R_anchor - O) mod L
        // -> lane A: (3-1) mod 4 = 2; lane B: (6-3) mod 6 = 3. The VOICE row's R is stored
        // WINDOW-RELATIVE (rho = R — the CC fix; the engine folds it directly).
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 4;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_OFF) = 1;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 2;
        eng.lorRef(dotModular::STRAND_MELODY, SequencerEngine::LOR_LEN) = 6;
        eng.lorRef(dotModular::STRAND_MELODY, SequencerEngine::LOR_OFF) = 3;
        eng.lorRef(dotModular::STRAND_MELODY, SequencerEngine::LOR_ROT) = 3;
        bool voiceOK = true, laneAOK = true, laneBOK = true;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            voiceOK = voiceOK && eng.voiceReadPosition(M) == kVoiceReads[k];
            laneAOK = laneAOK && eng.getRhythmStep()  == kLaneA[k];
            laneBOK = laneBOK && eng.getMelodyStep()  == kLaneB[k];
        }
        check(voiceOK, "STAGE2: the worked table — the voice reads exactly the doc's column");
        check(laneAOK, "STAGE2: the worked table — lane A (win 1..4, R=3) matches every row");
        check(laneBOK, "STAGE2: the worked table — lane B (win 3..8, R=6) matches every row");
        // THE ANCHOR LAW (rotation form, 2026-11-30): the lanes read their R when the
        // VOICE is on ITS ROTATION CELL — wherever in the phrase that falls. Change the
        // voice R to 6 and the rotation cell moves with it (5 + 6 = 11), and the lanes'
        // rotations move WITH it. That propagation is the point of the gate; only the
        // landmark changed, from the window start to the rotation cell.
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 6;
        const int vRotCell = 5 + (6 % 8);   // O + (R mod L) = 11
        bool anchorOK = true; int atVoiceRot = 0;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            if (eng.voiceReadPosition(M) == vRotCell) {   // the voice on its rotation cell
                ++atVoiceRot;
                anchorOK = anchorOK && eng.getRhythmStep() == 3 && eng.getMelodyStep() == 6;
            }
        }
        check(anchorOK && atVoiceRot == 2,
              "STAGE2: lanes read their R exactly when the voice is on its rotation cell (voice R propagates)");
    }
    {
        // DIRECTION — the sign product falls out of the chain (voice dir is RELATIVE to
        // the parent's motion; the lanes inherit by composition). Voice Reverse x lane
        // Forward reads BACKWARD in real time; voice Reverse x lane Reverse reads
        // FORWARD (the double negative). Voice L=8 O=0 R=0 (rho 0).
        SequencerEngine eng; eng.reset();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Reverse;
        // Lane A: the mono REST lane FORWARD len 4; Lane B: the mono MELODY lane REVERSE len 4.
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 4;
        eng.lorRef(dotModular::STRAND_MELODY, SequencerEngine::LOR_LEN) = 4;
        eng.laneDir_[dotModular::STRAND_MELODY] = SequencerEngine::LaneDir::Reverse;
        eng.laneDirPending_[dotModular::STRAND_MELODY] = SequencerEngine::LaneDir::Reverse;
        int prevA = -1, prevB = -1; bool aBackward = true, bForward = true;
        for (int k = 0; k < 12; ++k) {
            eng.advancePlayhead(+1);
            const int a = eng.getRhythmStep(), b = eng.getMelodyStep();
            if (prevA >= 0) aBackward = aBackward && a == ((prevA + 3) & 0x03);  // -1 mod 4
            if (prevB >= 0) bForward  = bForward  && b == ((prevB + 1) & 0x03);  // +1
            prevA = a; prevB = b;
        }
        check(aBackward, "STAGE2: voice Reverse x lane Forward reads BACKWARD (sign product)");
        check(bForward,  "STAGE2: voice Reverse x lane Reverse reads FORWARD (double negative)");
    }
    {
        // TURNAROUND STYLES: a Pendulum voice reads its window END once per turn
        // (pre-direction); a PingPong voice reads it TWICE (the double-tap). L=8 O=5 R=5.
        // CC_FIX re-pin: rho = R shifts the phase — the walk's SHAPE (and the turnaround
        // timing) is unchanged, the reads start at window-step 5 = phrase 10.
        SequencerEngine pend; pend.reset();
        pend.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        pend.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        pend.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 5;
        pend.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Pendulum;
        SequencerEngine pong; pong.reset();
        pong.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        pong.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        pong.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 5;
        pong.macroVoiceLorDirRef() = SequencerEngine::LaneDir::PingPong;
        bool pendOK = true, pongOK = true;
        for (int k = 0; k < 17; ++k) {
            pend.advancePlayhead(+1); pong.advancePlayhead(+1);
            // Pendulum: walk 0,1,...,7,6,...,1 phase-shifted by R=5: reads 10,11,12,5,...
            const int p = pend.voiceReadPosition(dotModular::VoiceResolver::mono());
            const int tri = (k % 14 < 8) ? (k % 14) : (14 - (k % 14));   // 0..7..1 triangle
            pendOK = pendOK && p == ((tri + 5) % 8) + 5;
            // PingPong: walk 0,...,7,7,6,... (the endpoint repeats), phase-shifted by R=5
            const int g = pong.voiceReadPosition(dotModular::VoiceResolver::mono());
            const int per = k % 16;
            const int walk = (per < 8) ? per : (15 - per);               // 0..7,7..0
            pongOK = pongOK && g == ((walk + 5) % 8) + 5;
        }
        check(pendOK, "STAGE2: Pendulum voice — the window end read ONCE per turn (no double-tap) [rho=R re-pin]");
        check(pongOK, "STAGE2: PingPong voice — the window end read TWICE (the double-tap) [rho=R re-pin]");
    }
    {
        // ROUND-TRIP under a mapped voice: the voice map is a pure function of the clock.
        SequencerEngine eng; eng.reset();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 2;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 6;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 6;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 2;
        std::vector<int> fwd;
        for (int k = 0; k < 24; ++k) { eng.advancePlayhead(+1); fwd.push_back(eng.getRhythmStep()); }
        // (TRUE-RETRACE, Rodney 2026-11-21 — supersedes the SLICE 2 re-aim, which had replaced the retrace
        // model with "reverse re-enters at R"). A mid-phrase reversal now walks the SAME read coordinate
        // backwards (PositionResolver::readCoord is anchored to the traversal's ENTRY direction), so the backward
        // march REPLAYS the forward reads bit-exactly on the composed chain (mapped voice x authored lane): the
        // j-th backward step lands on forward step 22-j. A reverse that starts FRESH at the phrase entry still
        // enters at R (test_reverse_rotation_anchor gate 2).
        bool retraces = true;
        for (int k = 0; k < 23; ++k) {
            eng.advancePlayhead(-1);
            retraces = retraces && (eng.getRhythmStep() == fwd[22 - k]);
        }
        check(retraces, "STAGE2: REVERSIBILITY (true retrace, 2026-11-21) — a mid-phrase reversal replays the forward "
                        "reads of the composed chain (mapped voice x authored lane) bit-exactly");
    }
    {
        // DELEGATION: the Macro row is the default for every voice; a local-East claim
        // overrides for that voice alone.
        SequencerEngine eng; eng.reset();
        eng.numPolyVoices = 2;
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;   // V2 (follow) and V3 (follow)
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        const auto v2 = dotModular::VoiceResolver::slot(2);   // bank.v = 1
        const auto v3 = dotModular::VoiceResolver::slot(3);   // bank.v = 2
        eng.setVoiceLorLocalEast(v2, true);                   // V2 claims its own range
        eng.voiceLorRef(v2, SequencerEngine::LOR_LEN) = 4;    // V2: L=4 O=0 R=0
        bool v2OK = true, v3OK = true;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            const long T = (long)k + 1;
            v2OK = v2OK && eng.voiceReadPosition(v2) == (int)((T - 1) % 4);
            v3OK = v3OK && eng.voiceReadPosition(v3) == (((T + 6) % 8 + 5) & 0x0F);   // rho=R re-pin: (T-1+R) mod 8 + O
        }
        check(v2OK, "STAGE2: a local-East voice reads ITS OWN window (L=4)");
        check(v3OK, "STAGE2: a following voice reads the Macro window (L=8 O=5 R=7) [rho=R re-pin]");
        // V2's lanes are driven by V2's driver: a default REST lane reads (driver-1).
        bool laneOK = true;
        SequencerEngine e2; e2.reset(); e2.numPolyVoices = 2;
        e2.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        e2.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        e2.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        e2.setVoiceLorLocalEast(v2, true);
        e2.voiceLorRef(v2, SequencerEngine::LOR_LEN) = 4;
        for (int k = 0; k < 16; ++k) {
            e2.advancePlayhead(+1);
            laneOK = laneOK && e2.laneTickV_[1][dotModular::STRAND_RHYTHM] == (int)k % 4;
        }
        check(laneOK, "STAGE2: the claimed voice's LANES are driven by its own voice walk");
    }
    {
        // IDENTITY VALUES = PASS-THROUGH (not the mapped form): a voice authored at
        // exactly {cap,0,0,Forward} keeps the raw-tick driver, so a non-divisive lane
        // length free-runs exactly as the pre-unification engine. (bug 23: the identity
        // sentinel is the CAP — the full voice window; {16,0,0} is now a genuine
        // 16-window, the mapped walk.)
        SequencerEngine eng; eng.reset();
        // (THREE-WAY 2026-11-30) the pass-through regime is the FOLLOW mode now.
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
            eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = dotModular::kPatternLengthCap;   // authored, but identity values (the cap)
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 7;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 3;
        bool isPassthrough = true;
        for (int k = 0; k < 40; ++k) {
            eng.advancePlayhead(+1);
            const long T = (long)k + 1;
            const int expect = (int)(((T - 1 + 3) % 7 + 7) % 7);
            isPassthrough = isPassthrough && eng.getRhythmStep() == expect;
        }
        check(isPassthrough,
              "STAGE2: identity values = PASS-THROUGH — a len-7 lane free-runs on the raw tick");
    }

    // ── STAGE 2b: the AUTHORING PUSH (pushVoiceLorEditor — the editor-store path) ──
    // The Monsoon float rows reach the map ONLY through this one copy; these pins
    // prove the lift is faithful (identity floats = reset bytes; authored floats land
    // on the same store values the Stage-2a direct-ref tests pinned; clamps mirror
    // the lane LOR ranges; the delegation flag maps 0=follow / nonzero=local) and
    // byte-neutral at defaults (a pushed-identity engine marches bit-identically to
    // an untouched one — the goldens' precondition on the module path).
    {
        // IDENTITY PUSH = RESET BYTES: every row reads exactly what reset() seeded.
        SequencerEngine eng; eng.reset();
        // (CC_PROMPT_16_TRIAGE option C re-aim) the EDITOR's identity floats are the
        // CAP (Monsoon.hpp's EditorState, the bug-23 round) — the 16.f literals here
        // were the 16-era leftovers, pushing a NON-identity 16-row against the
        // cap-seeded store (the march below then diverged at bar 2).
        float macroLor[3] = {(float)dotModular::kPatternLengthCap, 0.f, 0.f}; float macroDir = 0.f;
        float eastLor[48], eastDir[16], localEast[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = (float)dotModular::kPatternLengthCap; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEast[v] = 0.f;
        }
        eng.pushVoiceLorEditor(macroLor, macroDir, eastLor, eastDir, localEast);
        bool ident = true;
        // slot(v+1): the resolver is VOICE-NUMBER based (V1..V16 -> bank.v 0..15).
        for (int v = 0; v < 16; ++v) {
            const auto vs = dotModular::VoiceResolver::slot(v + 1);
            ident = ident && eng.voiceLor(vs, SequencerEngine::LOR_LEN) == dotModular::kPatternLengthCap;
            ident = ident && eng.voiceLor(vs, SequencerEngine::LOR_OFF) == 0;
            ident = ident && eng.voiceLor(vs, SequencerEngine::LOR_ROT) == 0;
            ident = ident && eng.voiceLorDirRef(vs) == SequencerEngine::LaneDir::Forward;
            ident = ident && eng.voiceLorFollowsMacro(vs);
        }
        ident = ident && eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) == dotModular::kPatternLengthCap;
        ident = ident && eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) == 0;
        ident = ident && eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) == 0;
        ident = ident && eng.macroVoiceLorDirRef() == SequencerEngine::LaneDir::Forward;
        check(ident, "STAGE2b: identity floats push to EXACTLY the reset() bytes");
    }
    {
        // BYTE-NEUTRAL MARCH: a pushed-identity engine and an untouched one march
        // bit-identically (lane ticks + voice reads + the mono row) — the push at
        // defaults cannot move anything the Stage-1/2a goldens pinned.
        SequencerEngine a; a.reset(); a.numPolyVoices = 4;
        SequencerEngine b; b.reset(); b.numPolyVoices = 4;
        float macroLor[3] = {(float)dotModular::kPatternLengthCap, 0.f, 0.f}; float macroDir = 0.f;   // (option C re-aim) the editor's identity floats = the cap
        float eastLor[48], eastDir[16], localEast[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = (float)dotModular::kPatternLengthCap; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEast[v] = 0.f;
        }
        b.pushVoiceLorEditor(macroLor, macroDir, eastLor, eastDir, localEast);
        bool same = true;
        for (int k = 0; k < 64; ++k) {
            a.advancePlayhead(+1); b.advancePlayhead(+1);
            same = same && a.getRhythmStep() == b.getRhythmStep();
            for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
                same = same && a.laneTick_[l] == b.laneTick_[l];
            for (int v = 0; v < 4; ++v) {
                const auto vs = dotModular::VoiceResolver::slot(v + 1);   // V1..V4
                same = same && a.voiceReadPosition(vs) == b.voiceReadPosition(vs);
                for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
                    same = same && a.laneTickV_[v][l] == b.laneTickV_[v][l];
            }
        }
        check(same, "STAGE2b: pushed-identity march == untouched march BIT-EXACTLY");
    }
    {
        // FAITHFUL LIFT: floats through the push == the direct-ref authoring the
        // Stage-2a pins used (the worked-table Macro row + one local-East voice),
        // marched bit-identically against the direct-store engine.
        SequencerEngine direct; direct.reset(); direct.numPolyVoices = 4;
        const auto v2 = dotModular::VoiceResolver::slot(2);   // voice 2 -> bank.v 1 (the Stage-2a convention)
        direct.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        direct.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        direct.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        direct.setVoiceLorLocalEast(v2, true);
        direct.voiceLorRef(v2, SequencerEngine::LOR_LEN) = 4;
        direct.voiceLorRef(v2, SequencerEngine::LOR_OFF) = 1;
        direct.voiceLorRef(v2, SequencerEngine::LOR_ROT) = 2;
        direct.voiceLorDirRef(v2) = SequencerEngine::LaneDir::Reverse;

        SequencerEngine pushed; pushed.reset(); pushed.numPolyVoices = 4;
        float macroLor[3] = {8.f, 5.f, 7.f}; float macroDir = 0.f;
        float eastLor[48], eastDir[16], localEast[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = 16.f; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEast[v] = 0.f;
        }
        eastLor[1*3+0] = 4.f; eastLor[1*3+1] = 1.f; eastLor[1*3+2] = 2.f;
        eastDir[1] = 1.f;          // Reverse (the LaneDir order)
        localEast[1] = 1.f;        // V2 claims its own East row
        pushed.pushVoiceLorEditor(macroLor, macroDir, eastLor, eastDir, localEast);

        bool same = true;
        for (int k = 0; k < 64; ++k) {
            direct.advancePlayhead(+1); pushed.advancePlayhead(+1);
            same = same && direct.getRhythmStep() == pushed.getRhythmStep();
            for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
                same = same && direct.laneTick_[l] == pushed.laneTick_[l];
            for (int v = 0; v < 4; ++v) {
                const auto vs = dotModular::VoiceResolver::slot(v + 1);   // V1..V4
                same = same && direct.voiceReadPosition(vs) == pushed.voiceReadPosition(vs);
                for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
                    same = same && direct.laneTickV_[v][l] == pushed.laneTickV_[v][l];
            }
        }
        check(same, "STAGE2b: pushed floats == direct-ref authoring, marched BIT-EXACTLY (worked table + claimed voice)");

        // And the WORKED TABLE through the push: the follower V3 reads the Macro
        // window L=8 O=5 R=7 — the same rows the Stage-2a delegation pins used.
        bool v3OK = true;
        const auto v3 = dotModular::VoiceResolver::slot(3);   // voice 3 (follows Macro)
        for (int k = 0; k < 32; ++k) {
            pushed.advancePlayhead(+1);
            const long T = (long)k + 1;
            v3OK = v3OK && pushed.voiceReadPosition(v3) == (((T + 6) % 8 + 5) & 0x0F);   // rho=R re-pin
        }
        check(v3OK, "STAGE2b: the follower's read walks the pushed Macro row (the doc's table) [rho=R re-pin]");
    }
    {
        // THE CLAMPS mirror the authoring surfaces' domains: L 1..cap, O 0..ring-1,
        // R 0..L-1 (CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION — the lanes' convention
        // clamp(R, 0, max(0, L-1)); re-pinned from the old 0..ring-1, the doc's declared
        // change: with L=1 the only legal R is 0, so the 99/200 probes land on 0, not 31),
        // dir 0..3, localEast != 0 -> local. Out-of-range floats land on the nearest
        // legal value (std::lround of the clamp), never past the store's frame.
        SequencerEngine eng; eng.reset();
        // STEPS_32 Stage 3 baseline re-capture: the push's clamp domains were re-pinned to
        // mirror the authoring surfaces (LEN 1..kPatternLengthCap — the plan's D-table "LOR_LEN
        // value range ... range -> 1..32"; OFF/ROT 0..kMaskRing-1 — the 32-column grid's drag
        // domain, so a bar-2 window start survives the push instead of silently dropping to 15,
        // the Lantern bar-blind class). The out-of-domain probes now assert the NEW frame.
        float macroLor[3] = {0.f, -3.f, 99.f}; float macroDir = 7.4f;
        float eastLor[48], eastDir[16], localEast[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = 0.4f; eastLor[v*3+1] = -1.f; eastLor[v*3+2] = 200.f;
            eastDir[v] = -2.f; localEast[v] = 0.5f;
        }
        eastLor[15*3+0] = 99.f; eastLor[15*3+1] = 15.49f; eastLor[15*3+2] = -0.2f;
        eastDir[15] = 2.6f; localEast[15] = 0.f;
        eng.pushVoiceLorEditor(macroLor, macroDir, eastLor, eastDir, localEast);
        bool clamps = true;
        clamps = clamps && eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) == 1;
        clamps = clamps && eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) == 0;
        clamps = clamps && eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) == 0;   // R 0..L-1: L=1 -> 0 (was 31 at the old ring clamp)
        clamps = clamps && eng.macroVoiceLorDirRef() == SequencerEngine::LaneDir::PingPong;
        for (int v = 0; v < 15; ++v) {
            const auto vs = dotModular::VoiceResolver::slot(v + 1);
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_LEN) == 1;
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_OFF) == 0;
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_ROT) == 0;   // R follows L (the CC fix)
            clamps = clamps && eng.voiceLorDirRef(vs) == SequencerEngine::LaneDir::Forward;
            clamps = clamps && !eng.voiceLorFollowsMacro(vs);   // 0.5 != 0 -> local
        }
        {
            const auto vs = dotModular::VoiceResolver::slot(16);   // the last voice (bank.v 15)
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_LEN) == 32;
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_OFF) == 15;
            clamps = clamps && eng.voiceLor(vs, SequencerEngine::LOR_ROT) == 0;
            clamps = clamps && eng.voiceLorDirRef(vs) == SequencerEngine::LaneDir::PingPong;   // lround(2.6) = 3
            clamps = clamps && eng.voiceLorFollowsMacro(vs);    // exactly 0 -> follow
        }
        check(clamps, "STAGE2b: the push clamps to the store frame (L 1..cap==32, O 0..ring-1==31, R 0..L-1 — the CC_FIX window-relative clamp, L=1 lands R on 0; dir 0..3, flag)");
    }

    // ── STAGE 3: the voice-range strip's ENGINE data (the UI reads these caches) ──
    // The strip (East: the selected voice; Macro: the Macro frame) displays three
    // engine-backed things: the effective row (Stage 2's effectiveVoiceLor, already
    // pinned), the voice's READ CELL (voiceReadPosition, pinned above), and the
    // frame's instantaneous WALK SIGN (voiceReadSign / macroFrameSign — new). The
    // sign follows the lane-sign discipline: sign of the window-walk delta, a wrap
    // is a BEAT (one step along the current motion — never flips the cue), and a
    // PingPong endpoint repeat (delta 0) keeps the previous sign. UI cue only —
    // nothing downstream reads it, so the goldens above are untouched by definition
    // (and re-pinned by the same run).
    {
        // IDENTITY voices ride the global walk: forward marching signs +1, backward -1;
        // the Macro frame (the same walk, one tier up) agrees step for step.
        SequencerEngine eng; eng.reset();
        bool fwdOK = true, frameOK = true;
        for (int k = 0; k < 24; ++k) {
            eng.advancePlayhead(+1);
            const long T = (long)k + 1;
            fwdOK   = fwdOK && eng.voiceReadSign(dotModular::VoiceResolver::mono()) == +1;
            // (CC_PROMPT_16_TRIAGE option C re-aim) the default transport is the cap, so
            // the identity Macro frame's read cell walks the full ring at the default.
            frameOK = frameOK && eng.macroFrameRead()  == (int)(((T - 1) % dotModular::kPatternLengthCap
                                                                 + dotModular::kPatternLengthCap) % dotModular::kPatternLengthCap)
                    && eng.macroFrameSign() == +1;
        }
        check(fwdOK,   "STAGE3: identity voice — forward march signs +1 every step");
        check(frameOK, "STAGE3: macroFrameRead == ((T-1) mod 16) with sign +1 (the global walk)");
        bool backOK = true;
        for (int k = 0; k < 24; ++k) {
            eng.advancePlayhead(-1);
            backOK = backOK && eng.voiceReadSign(dotModular::VoiceResolver::mono()) == -1
                   && eng.macroFrameSign() == -1;
        }
        check(backOK,  "STAGE3: backward march flips the cue to -1 (voice + Macro frame)");
    }
    {
        // A REVERSE voice: its own frame walks backward while the playhead runs
        // forward — the strip's cue must read -1 (the sign product, one level up).
        // k=0 is the ANCHOR LANDING (the cold walk-in — the closed form's delta into
        // the anchor row is exempt; from the first walked step on, the cue is the
        // frame's own motion), and the wrap 0->7 must NOT flip it (the beat rule with
        // the frame's own direction: dirMotion x vdSign keeps -1 through the wrap).
        SequencerEngine eng; eng.reset();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Reverse;
        bool revOK = true;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            if (k == 0) continue;
            // (CC_FIX_MACRO_LANE_SEED Part 2 re-aim) the MACRO frame is the MACRO ROW's
            // walk (bounded by macroVoiceLor_ — the container the Macro lanes and the
            // Macro strip hang under), not the raw global walk: under an authored
            // Reverse row the frame's own cue reads -1 with its voices. Was +1 — the
            // old law's "the frame above stays forward" pinned the raw transport sign
            // on the tier the strip displays; the row's walk is the law now (the same
            // cue discipline the voice frames follow, one tier up).
            revOK = revOK && eng.voiceReadSign(dotModular::VoiceResolver::mono()) == -1
                  && eng.macroFrameSign() == -1;   // the macro ROW's frame walks backward with its voices
        }
        check(revOK, "STAGE3: Reverse voice signs -1 under a forward playhead, through its own wrap (per-level cue)");
    }
    {
        // THE BEAT RULE at the voice's own window wrap: the worked-table Macro row
        // {L=8, O=5, R=7} reads 7,8,...,12 then WRAPS to 5 — the read jumps down 7,
        // but the walk is still forward: the cue must stay +1 across the wrap.
        SequencerEngine eng; eng.reset();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        const auto M = dotModular::VoiceResolver::mono();
        static const int kVoiceReads[16] = {12,5,6,7,8,9,10,11,12,5,6,7,8,9,10,11};   // rho=R re-pin (the CC fix)
        bool wrapOK = true; bool sawWrap = false;
        int prevSign = 0;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            const int rp = eng.voiceReadPosition(M);
            const int sg = eng.voiceReadSign(M);
            wrapOK = wrapOK && rp == kVoiceReads[k];
            if (k > 0 && kVoiceReads[k - 1] == 12 && kVoiceReads[k] == 5) {
                sawWrap = true;
                wrapOK = wrapOK && sg == +1 && prevSign == +1;   // a beat, not a bounce
            }
            prevSign = sg;
        }
        check(wrapOK && sawWrap,
              "STAGE3: the voice window's wrap keeps the cue +1 (a BEAT — the wrap-normalized rule, voice level)");
    }
    {
        // TURNAROUND STYLES on the cue: Pendulum's endpoint read is ONCE (the read
        // reverses on the next step -> the cue flips +1 -> -1); PingPong's endpoint
        // repeat (delta 0) KEEPS the cue, flipping one step later on the descent.
        SequencerEngine pend; pend.reset();
        pend.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        pend.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        pend.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 5;
        pend.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Pendulum;
        bool pendOK = true;
        for (int k = 0; k < 12; ++k) {
            pend.advancePlayhead(+1);
            const int sg = pend.voiceReadSign(dotModular::VoiceResolver::mono());
            if (k == 0)      pendOK = pendOK;               // the anchor landing — the closed form's phase
            else if (k < 7)  pendOK = pendOK && sg == +1;   // the ascent 6..11 (walk 2..8)
            else if (k == 7) pendOK = pendOK && sg == +1;   // read 12 (the single end read, still +1)
            else             pendOK = pendOK && sg == -1;   // the descent 11.. — the flip landed
        }
        check(pendOK, "STAGE3: Pendulum — the cue flips exactly at the turnaround (the end read ONCE)");
        SequencerEngine pong; pong.reset();
        pong.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        pong.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        pong.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 5;
        pong.macroVoiceLorDirRef() = SequencerEngine::LaneDir::PingPong;
        bool pongOK = true;
        for (int k = 0; k < 12; ++k) {
            pong.advancePlayhead(+1);
            const int rp = pong.voiceReadPosition(dotModular::VoiceResolver::mono());
            const int sg = pong.voiceReadSign(dotModular::VoiceResolver::mono());
            if (k == 0)      pongOK = pongOK;               // the anchor landing — the closed form's phase
            else if (k < 7)  pongOK = pongOK && sg == +1;   // the ascent (phase-shifted by R: reads 11..)
            else if (k == 7) pongOK = pongOK && rp == 9 && sg == +1;   // the FIRST end read (window-step 4 = 4+5)
            else if (k == 8) pongOK = pongOK && rp == 9 && sg == +1;   // the REPEAT (delta 0 keeps the cue)
            else             pongOK = pongOK && rp == 9 - (k - 8) && sg == -1;   // the descent flips
        }
        check(pongOK, "STAGE3: PingPong — the double-tap keeps the cue through the repeat, flips on the descent [rho=R re-pin: the same cue law, reads phase-shifted by R=5]");
    }
    {
        // THE MACRO FRAME under a MAPPED GLOBAL WINDOW: macroFrameRead_ walks the
        // window (the same expression the identity voice branch computes), so the
        // Macro panel's strip animates inside the authored global range.
        SequencerEngine eng; eng.reset();
        // (THREE-WAY 2026-11-30) the pass-through regime is the FOLLOW mode now.
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
            eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
        eng.updateWindow(10.f, 0.f, false, 4.f, false, false);
        bool walkOK = true;
        for (int k = 0; k < 30; ++k) {
            eng.advancePlayhead(+1);
            const long T = (long)k + 1;
            walkOK = walkOK && eng.macroFrameRead() == (int)(((((T - 1) % 10 + 10) % 10) + 4) & 0x0F);
        }
        check(walkOK, "STAGE3: macroFrameRead walks a mapped global window (10 @ off 4)");
        // And reset() re-seeds the cues to 0 (they re-derive on the first step).
        SequencerEngine r; r.reset();
        check(r.voiceReadSign(dotModular::VoiceResolver::mono()) == 0
              && r.macroFrameRead() == 0 && r.macroFrameSign() == 0,
              "STAGE3: reset() seeds the sign/frame cues to 0 (re-derived on the first step)");
    }
    {
        // CC_FIX_MACRO_NO_VOICE1_SPECIAL — the ENGINE CONSEQUENCE (the doc's verify-only
        // step): with the Macro strip's V1 arm gone, every viewed voice V1..V16 reads its
        // OWN voice cell, and V1's cell (the mono slot) must follow the SHARED Macro
        // window the same way V2..V16 do. The ONE resolution authority has no mono branch
        // — effectiveVoiceLor(mono()) resolves macroVoiceLor_ for a follow-Macro voice
        // exactly as for poly voices — and the same derive law walks slot 0 (tickHolders'
        // loop covers slot 0; advanceOffset_[0] ≡ 0 keeps k_0 = the transport motion).
        // Pinned here at engine level: (1) the resolution agreement on V1/V2/V16, at the
        // defaults and on the authored row; (2) the walk agreement — the three slots'
        // read cells AND walk signs equal the worked-table column every step (the
        // bare-advancePlayhead march gives every slot the same motion: voiceMotion is
        // nullptr, so each slot takes signMotion; every advanceOffset_ stays 0); and
        // (3) a mid-walk Macro L move re-pins all three identically — changing Macro
        // L/O/R moves V1 exactly as it moves V2 (the doc's gate, engine side).
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 15;
        const auto v1  = dotModular::VoiceResolver::slot(1);    // V1 — the mono slot
        const auto v2  = dotModular::VoiceResolver::slot(2);    // V2
        const auto v16 = dotModular::VoiceResolver::slot(16);   // V16
        bool resOK = true;
        for (int v : {1, 2, 16}) {
            const auto b = dotModular::VoiceResolver::slot(v);
            int L, O, R; SequencerEngine::LaneDir d;
            eng.effectiveVoiceLor(b.v, L, O, R, d);
            resOK = resOK && eng.voiceLorFollowsMacro(b)
                  && L == dotModular::kPatternLengthCap && O == 0 && R == 0 && d == SequencerEngine::LaneDir::Forward;   // (bug 23) the reset seeds the cap-wide identity row
        }
        check(resOK, "STAGE3: V1/V2/V16 follow the shared Macro row at defaults (no mono branch in the ONE LOR authority)");
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        eng.refreshVoiceLorLatches();   // (C1) the change accepts at the global phrase edge — the config check reads the accepted state
        resOK = true;
        for (int v : {1, 2, 16}) {
            const auto b = dotModular::VoiceResolver::slot(v);
            int L, O, R; SequencerEngine::LaneDir d;
            eng.effectiveVoiceLor(b.v, L, O, R, d);
            resOK = resOK && eng.voiceLorFollowsMacro(b)
                  && L == 8 && O == 5 && R == 7 && d == SequencerEngine::LaneDir::Forward;
        }
        check(resOK, "STAGE3: the authored Macro row resolves identically for V1/V2/V16 (the shared window)");
        // THE WALK: the worked-table column (rho = R — the CC fix re-pin) on all three
        // slots, cells and signs, every step — ONE shared window, ONE playhead rule.
        static const int kSharedReads[16] = {12,5,6,7,8,9,10,11,12,5,6,7,8,9,10,11};
        bool walkOK = true;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            const int r1 = eng.voiceReadPosition(v1);
            walkOK = walkOK
                   && r1 == kSharedReads[k]
                   && r1 == eng.voiceReadPosition(v2)
                   && r1 == eng.voiceReadPosition(v16)
                   && eng.voiceReadSign(v1) == eng.voiceReadSign(v2)
                   && eng.voiceReadSign(v1) == eng.voiceReadSign(v16);
        }
        check(walkOK, "STAGE3: V1/V2/V16 read cells + walk signs agree every step on the worked column (one shared window, one playhead rule)");
        // THE MOVE: Macro LEN 8 -> 12 mid-walk — all three cells re-pin identically (the
        // LAW is the agreement: no separate golden, the mono slot's column is already
        // pinned by the gates above).
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 12;
        bool moveOK = true;
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            const int r1 = eng.voiceReadPosition(v1);
            moveOK = moveOK && r1 == eng.voiceReadPosition(v2)
                   && r1 == eng.voiceReadPosition(v16)
                   && eng.voiceReadSign(v1) == eng.voiceReadSign(v2)
                   && eng.voiceReadSign(v1) == eng.voiceReadSign(v16);
        }
        check(moveOK, "STAGE3: a Macro L/O/R move re-pins V1 exactly as V2/V16 (the doc's gate, engine level)");
        eng.reset();
        check(eng.voiceReadPosition(v1) == 0 && eng.voiceReadPosition(v2) == 0
              && eng.voiceReadPosition(v16) == 0,
              "STAGE3: reset() re-seeds every voice cell (V1 with the poly slots)");
    }

    // ── STAGE 4: the OUTPUT MASK (the one output layer; the doc's containment
    // hierarchy — cycle ⊂ abs1 ⊂ abs2 ⊂ abs3 as CONFIGURATIONS of one per-step
    // play/mute gate). Evaluated on the GLOBAL phrase step; the OutputGenerator
    // multiplies the voice's GATE + CV OUT by it every sample (output-gate-only).
    // At defaults (cycle everywhere) it passes everything — the goldens' output
    // path is bit-identical by construction (the multiply never fires).
    {
        // ALL-CYCLE DEFAULT: the identity push leaves every live voice ungated.
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        uint64_t macroBits[1] = {65535ULL}; float macroKind = 0.f, macroFollowR = 0.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        bool ungated = true;
        for (int s = 0; s < 16; ++s)
            for (int v = 0; v < 4; ++v)
                ungated = ungated && eng.outputMaskPasses(dotModular::VoiceResolver::slot(v + 1), s);
        check(ungated, "STAGE4: all-cycle default — every voice passes every step (the degenerate all-on mask)");
    }
    {
        // THE COMPOSED MODEL (CC_DIRECTIVE_MASK_AND_VOICELOR, the corrected ruling):
        // ONE range — the voice LOR. The BASE mode: CYCLE (default, as-if-no-mask —
        // the voice cycles within its LOR, no base gate) or ABS1 (the output silenced
        // when the GLOBAL step is outside the voice LOR [O, O+L) — sound regions; the
        // region IS effectiveVoiceLor). The PAINTED OVERLAY composes ON TOP — an extra
        // mute ANDed with the base (paint + cycle, or paint + abs1), active whenever
        // the pattern is not all-on. The retired kind 2 behaves as cycle + overlay.
        SequencerEngine eng; eng.reset();
        const auto M = dotModular::VoiceResolver::mono();
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        // The overlay is the RING's all-on (the no-op sentinel — STEPS_32 2b: a 0xFFFF
        // pattern is a PARTIAL paint at ring 32 and would mute cells 16..31, cutting the
        // extended region; the painted-overlay composition is pinned separately below).
        uint64_t macroBits[1] = {dotModular::kMaskLenMask}; float macroKind = 1.f, macroFollowR = 0.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        eng.refreshVoiceLorLatches();   // (C1) accept the authored window at the edge
        bool winOK = true;
        for (int s = 0; s < 16; ++s)
            winOK = winOK && eng.outputMaskPasses(M, s) == (s >= 5 && s < 13);
        check(winOK, "STAGE4: abs1 — the region IS the voice LOR [5,13) (ONE range; the read runs the full phrase — the pin below)");
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 4;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 13;
        eng.refreshVoiceLorLatches();   // (C1) accept at the edge
        // STEPS_32 2b: (4,13) NO LONGER wraps — 13+4=17 ≤ the 32-ring, so the region
        // EXTENDS to [13,17) (D3: "a live window that wraps the 16-ring today EXTENDS
        // instead at frame 32"). The wrap LAW re-authors at the 32-ring below: (4,30).
        bool wrapOK = true;
        for (int s = 0; s < dotModular::kMaskRing; ++s)
            wrapOK = wrapOK && eng.outputMaskPasses(M, s) == (s >= 13 && s < 17);
        check(wrapOK, "STAGE4: the abs1 region at the old 16-wrap config EXTENDS (13..16) — D3's documented shift, the real end no longer cuts");
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 30;   // 30+4 > 32: a TRUE wrap at the 32-ring
        eng.refreshVoiceLorLatches();   // (C1) accept at the edge
        bool wrap32OK = true;
        for (int s = 0; s < dotModular::kMaskRing; ++s)
            wrap32OK = wrap32OK && eng.outputMaskPasses(M, s) == (s >= 30 || s < 2);
        check(wrap32OK, "STAGE4: the abs1 region wraps the 32-ring (30,31,0,1) — the wrap carries, the real end cuts");
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 13;   // restore for the delegation pin below
        eng.refreshVoiceLorLatches();   // (C1) accept the restored row at the edge
        // (A4) THE BASE-MODE READ LAW: abs1's read runs the FULL PHRASE (the frame
        // behaves as identity for the read — the playhead marches all 16; the OUTPUT
        // gate does the windowing); cycle keeps the confined window walk (the Stage-2
        // worked table). Same row, only the kind flips.
        {
            SequencerEngine r; r.reset();
            const auto M = dotModular::VoiceResolver::mono();
            r.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
            r.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
            r.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
            uint64_t rb[1] = {65535ULL}; float rk = 1.f, rf = 0.f;   // abs1
            uint64_t reb[16]; float rek[16], ref[16], rle[16];
            for (int v = 0; v < 16; ++v) { reb[v]=65535ULL; rek[v]=0.f; ref[v]=0.f; rle[v]=0.f; }
            r.pushMaskEditor(rb, rk, rf, reb, rek, ref, rle);
            bool fullOK = true;
            for (int k = 0; k < dotModular::kMaskRing; ++k) {
                r.advancePlayhead(+1);
                // (CYCLE-CONSISTENT ABS1, Rodney 2026-11-21 — UAS RESOLVED block) abs1 = cycle with the
                // cycling off: content is the CYCLE read (own L, R window-relative: cell O + (k+R)%L at
                // global step k) and the range base only MUTES. At every SOUNDING step the read is
                // cycle's; outside the window the voice is silent and the playhead follows the global
                // step. WAS: the full-phrase read (k+R) mod RING, then the enter-at-R-at-window-start read.
                if (r.outputMaskPasses(M, k))
                    fullOK = fullOK && r.voiceReadPosition(M) == 5 + ((k + 7) % 8);
                else
                    fullOK = fullOK && r.voiceReadPosition(M) == k;   // silent: the playhead follows the global step
            }
            check(fullOK, "STAGE4: abs1's read is the CYCLE read at sounding steps (cell O+(k+R)%L) and follows the global step when silent — the range base only mutes");
            rk = 0.f;   // cycle: the SAME row confines the read
            r.pushMaskEditor(rb, rk, rf, reb, rek, ref, rle);
            // rho=R re-pin (the CC fix): the confined walk starts at WINDOW-STEP 7 = phrase 12.
            static const int kCycleReads[16] = {12,5,6,7,8,9,10,11,12,5,6,7,8,9,10,11};
            bool confOK = true;
            for (int k = 0; k < 16; ++k) {
                r.advancePlayhead(+1);
                confOK = confOK && r.voiceReadPosition(M) == kCycleReads[k];
            }
            check(confOK, "STAGE4: cycle's read stays confined to the LOR (the window walk — the Stage-2 worked table)");
            // (A6) DIRECTION composes in abs1 too — the unified branch runs the SAME
            // window walk over the full phrase: Reverse reads (R − t) mod RING, walking
            // BACKWARD from the anchor (Rodney: "absolute mode doesn't support voice
            // lane direction"). STEPS_32 2b: the modulus is the ring (32).
            {
                SequencerEngine q; q.reset();
                q.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
                q.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
                q.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
                q.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Reverse;
                uint64_t qb[1] = {65535ULL}; float qk = 1.f, qf = 0.f;
                uint64_t qeb[16]; float qek[16], qef[16], qle[16];
                for (int v = 0; v < 16; ++v) { qeb[v]=65535ULL; qek[v]=0.f; qef[v]=0.f; qle[v]=0.f; }
                q.pushMaskEditor(qb, qk, qf, qeb, qek, qef, qle);
                bool revOK = true;
                for (int k = 0; k < dotModular::kMaskRing; ++k) {
                    q.advancePlayhead(+1);
                    // (CC_PROMPT_REVERSE_ANCHOR_OFFBYONE) the reverse anchors AT R at
                    // the first step: read = (R − t + 1) mod the ring — was (R − t),
                    // which sat one cell left of rotation.
                    // (CYCLE-CONSISTENT ABS1) a Reverse voice reads the CYCLE reverse law — enters at R at
                    // global step 1 and counts down inside [O,O+L): cell O + (R − k) mod L — on the
                    // SOUNDING steps; silent steps follow the global step. WAS the full-ring (R − t + 1)
                    // mod 32 walk, then enter-at-R-at-window-start.
                    if (q.outputMaskPasses(M, k))
                        revOK = revOK && q.voiceReadPosition(M) == 5 + ((((7 - k) % 8) + 8) % 8);
                    else
                        revOK = revOK && q.voiceReadPosition(M) == k;
                }
                check(revOK, "STAGE4: abs1 + voice Reverse — the read is the CYCLE reverse read at sounding steps (cell O+(R-k)%L) and follows the global step when silent (direction composes in BOTH base modes)");
            }
        }
        // THE OVERLAY COMPOSES: abs1 + a painted pattern = the AND (in-window AND bit).
        macroBits[0] = 0x5F5FULL;   // a non-contiguous pattern over [13,1)
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        const uint64_t winPat = SequencerEngine::windowMaskBits(4, 13);   // the ring-wide play mask (Stage 2a)
        bool andOK = true;
        for (int s = 0; s < 16; ++s)
            andOK = andOK && eng.outputMaskPasses(M, s)
                          == ((((winPat >> s) & 1ULL)) && ((0x5F5Fu >> s) & 1u));
        check(andOK, "STAGE4: the overlay ANDs — abs1 + paint = in-window AND bit (the composed gate)");
        // CYCLE + the overlay: the base passes; the painted pattern alone gates.
        macroKind = 0.f;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        bool cycOK = true;
        for (int s = 0; s < 16; ++s)
            cycOK = cycOK && eng.outputMaskPasses(M, s) == (((0x5F5Fu >> s) & 1u) != 0u);
        check(cycOK, "STAGE4: cycle + the overlay — no base gate; the pattern alone gates (paint composes on cycle)");
        // The delegation: a local voice's abs1 region is its OWN LOR row; a follower's is the macro row.
        // NOTE: the abs1 region = effectiveVoiceLor — its delegation is the LOR's
        // (voiceLorLocalEast_), a SEPARATE switch from the mask's (localEast).
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 4;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 13;
        macroKind = 1.f; macroBits[0] = dotModular::kMaskLenMask;   // the no-op sentinel (see above)
        eng.voiceLorRef(dotModular::VoiceResolver::slot(2), SequencerEngine::LOR_LEN)  = 6;
        eng.voiceLorRef(dotModular::VoiceResolver::slot(2), SequencerEngine::LOR_OFF)  = 9;
        eng.voiceLorLocalEast_[1] = true;   // V2's LOR row is its own (the abs1 region follows)
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        eng.refreshVoiceLorLatches();   // (C1) accept both rows (the Macro row + V2's own) at the edge
        const auto v2 = dotModular::VoiceResolver::slot(2);
        const auto v3 = dotModular::VoiceResolver::slot(3);
        bool delegOK = true;
        for (int s = 0; s < dotModular::kMaskRing; ++s)
            delegOK = delegOK && eng.outputMaskPasses(v2, s) == (s >= 9 && s < 15)   // its own LOR row [9,15)
                              && eng.outputMaskPasses(v3, s) == (s >= 13 && s < 17);  // the macro row EXTENDS [13,17) at the 32-ring (D3)
        check(delegOK, "STAGE4: the abs1 region delegates — a local voice's own LOR [9,15); a follower reads the macro row (13..16 at ring 32)");
    }
    {
        // PAINTED abs2 (STATIC): fixed to absolute phrase steps — an R turn does NOT
        // move it. PAINTED abs3 (FOLLOWS-R): the base knob re-pins the working copy —
        // the play cell moves one step EARLIER per +1 R (the content direction: R+1
        // moves the read +1, so the same window content arrives one phrase step
        // sooner — the rhythm slides WITH the content), reversible, and a repaint
        // re-anchors at the painted R.
        SequencerEngine eng; eng.reset();
        const auto M = dotModular::VoiceResolver::mono();
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        uint64_t macroBits[1] = {1ULL << 2}; float macroKind = 2.f, macroFollowR = 0.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        bool staticOK = true;
        for (int s = 0; s < 16; ++s) staticOK = staticOK && eng.outputMaskPasses(M, s) == (s == 2);
        check(staticOK, "STAGE4: painted abs2 — bit 2 plays at phrase step 3 alone (fixed to absolute steps)");
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 8;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        bool stillStatic = true;
        for (int s = 0; s < 16; ++s) stillStatic = stillStatic && eng.outputMaskPasses(M, s) == (s == 2);
        check(stillStatic, "STAGE4: abs2 is STATIC — an R turn does not move the mask");
        macroFollowR = 1.f;   // switch the row to abs3: the SAME base state re-pins once
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        // (FOLLOW-R RETIRED 2026-11-21 — UAS RESOLVED block) pushing the flag is ignored: the painted
        // mask is STATIC in global-step space whatever R does. (It used to re-pin one step EARLIER —
        // right for a Forward voice, wrong for Reverse, and undefined for Pendulum/PingPong.)
        check(eng.outputMaskPasses(M, 2) && !eng.outputMaskPasses(M, 1),
              "STAGE4: follow-R RETIRED — the flag is ignored and an R turn does not move the painted mask (static)");
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.outputMaskPasses(M, 2) && !eng.outputMaskPasses(M, 1),
              "STAGE4: R back — the painted position is unchanged (it never moved)");
        macroBits[0] = 1ULL << 9;   // a REPAINT: re-anchors at the current base R
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 12;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.outputMaskPasses(M, 9) && !eng.outputMaskPasses(M, 10),
              "STAGE4: a repaint lands where it is painted (static)");
        // (A4) THE FOLLOW-R EVALUATION HOOK (the doc's "the rotation MODULATION offsets
        // relative to the anchor" — implemented): a MODULATED R (the CV fold writes the
        // store past the anchor — NO push, NO re-pin) offsets the pattern LIVE by the
        // SAME rotMask16(+Δ) the re-pin applies on a base change. Back at the anchor,
        // Δ=0 — the anchored copy stands. (The display reads the same function, so the
        // strip's paint surface moves with the CV too.)
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 14;   // +2 past the anchor (12) — the fold
        bool hookOK = true;
        for (int s = 0; s < 16; ++s)
            hookOK = hookOK && eng.outputMaskPasses(M, s) == (s == 9);   // (FOLLOW-R RETIRED) static: bit 9 stays put under a modulated R
        hookOK = hookOK && eng.effectiveOutputMask(M) == (uint64_t)(1ULL << 9);
        check(hookOK, "STAGE4: follow-R RETIRED — a modulated R (+2 past the anchor) does NOT move the painted mask (static; a dedicated MASK shift control is the way to move it)");
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 12;   // Δ=0: the anchored copy stands
        check(eng.outputMaskPasses(M, 9) && !eng.outputMaskPasses(M, 7),
              "STAGE4: the evaluation offset is RELATIVE — back at the anchor, the anchored position plays (no double rotation)");
    }
    {
        // DELEGATION: the MACRO tier is the GLOBAL mask (V1 + every follower read it);
        // a local-mask voice reads its own East row.
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 2;
        uint64_t macroBits[1] = {1ULL << 4}; float macroKind = 2.f, macroFollowR = 0.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=2.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        eastBits[1] = 1ULL << 6;   // V2's own row: bit 6 (phrase step 7)
        localEast[1] = 1.f;               // V2 claims its own mask
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        const auto v2 = dotModular::VoiceResolver::slot(2);
        const auto v3 = dotModular::VoiceResolver::slot(3);
        bool delegOK = true;
        for (int s = 0; s < 16; ++s) {
            delegOK = delegOK
                && eng.outputMaskPasses(v2, s) == (s == 6)    // local: its own bit
                && eng.outputMaskPasses(v3, s) == (s == 4)    // follower: the Macro bit
                && eng.outputMaskPasses(dotModular::VoiceResolver::mono(), s) == (s == 4);   // V1 follows
        }
        check(delegOK, "STAGE4: delegation — a local-mask voice reads its own row; V1 + followers read the Macro mask");
    }
    {
        // THE PUSH CLAMPS (STEPS_32 Stage 2a representation): kind 0..2 and the flag
        // truthiness clamp as before; the BITS are the DECIDED uint64, and the store
        // boundary MASKS on the ring (lenMask) — over-ring bits are outside the mask's
        // domain and drop (the old float clamp 0..65535 is gone with the float wall).
        SequencerEngine eng; eng.reset();
        uint64_t macroBits[1] = {~0ULL}; float macroKind = 7.4f, macroFollowR = 2.f;   // all-64: the over-ring bits drop
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=0x1869FULL; eastKind[v]=-1.f; eastFollowR[v]=0.f; localEast[v]=0.5f; }   // 99999: over-ring
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        const auto v2 = dotModular::VoiceResolver::slot(2);
        // STEPS_32 2b: the ring mask law moved WITH the flip — the ring is 32, so the
        // store's all-on is 0xFFFFFFFF (was 0xFFFF) and 99999's bit 16 is now a LIVE
        // cell (0x1869F, was 0x869F); only the bits ≥ the ring (≥ 32) drop.
        const bool clampsOK = eng.maskMacroKind_ == 2            // lround(7.4) clamped -> 2
                           && eng.maskMacroAnchored_ == dotModular::kMaskLenMask   // ~0ULL & lenMask -> the ring's all-on (32 bits)
                           && eng.maskKind_[v2.v] == 0           // -1 -> 0 (cycle)
                           && eng.maskAnchored_[v2.v] == 0x1869FULL // 99999 & lenMask -> 0x1869F (the ring mask law at 32 — the ANCHORED copy; the write-only maskPainted_ echo is retired)
                           && eng.maskLocalEast_[v2.v] == true;  // 0.5 -> local
        check(clampsOK, "STAGE4: the push clamps to the store frame (kind 0..2, bits ring-masked uint64 — the ring's all-on 0xFFFFFFFF + bit 16 live since 2b, flags)");
        // and windowMaskBits (the "from range" preset's math) == the dynamic eval.
        // STEPS_32 2b: (4,13) extends [13,17); the wrap law re-authors at (4,30).
        const uint64_t w = SequencerEngine::windowMaskBits(4, 13);   // the ring-wide play mask
        bool wOK = true;
        for (int s = 0; s < dotModular::kMaskRing; ++s)
            wOK = wOK && (((w >> s) & 1u) != 0u) == (s >= 13 && s < 17);
        const uint64_t w32 = SequencerEngine::windowMaskBits(4, 30);   // a TRUE 32-ring wrap
        for (int s = 0; s < dotModular::kMaskRing; ++s)
            wOK = wOK && (((w32 >> s) & 1u) != 0u) == (s >= 30 || s < 2);
        check(wOK, "STAGE4: windowMaskBits == the containment (the preset == the eval; (4,13) extends, (4,30) wraps the 32-ring)");
    }
    {
        // THE DISPLAY ACCESSORS (UAS Stage-4 UI completion, CC_PROMPT_UAS_MASK_UI_
        // INCOMPLETE): effectiveOutputMask/effectiveOutputMaskMacro return the
        // voice's EFFECTIVE mask as a 16-bit play set — the same delegation + kind
        // resolution outputMaskPasses applies per step, so the strip's paint surface
        // shows exactly what the output layer gates. CYCLE -> all-on; DYNAMIC -> the
        // window bits; PAINTED -> the ANCHORED working copy (the rotation-resolved
        // pattern — the follow-R re-pin is VISIBLE through it).
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 2;
        const auto M  = dotModular::VoiceResolver::mono();
        const auto v2 = dotModular::VoiceResolver::slot(2);
        const auto v3 = dotModular::VoiceResolver::slot(3);
        uint64_t macroBits[1] = {dotModular::kMaskLenMask}; float macroKind = 0.f, macroFollowR = 0.f;   // the RING's all-on (the sentinel — 0xFFFFFFFF since 2b)
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=dotModular::kMaskLenMask; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.effectiveOutputMask(M) == dotModular::kMaskLenMask && eng.effectiveOutputMaskMacro() == dotModular::kMaskLenMask,
              "STAGE4-DISP: cycle -> the all-on play set (the ring's all-on, 32 bits since 2b)");
        // DYNAMIC (abs1): the accessor == the voice LOR window bits (the composed base;
        // the overlay ANDs when the pattern is not all-on — the painted pins cover that).
        // The overlay here is the RING's all-on (the true sentinel post-2b: a 0xFFFF
        // pattern is a PARTIAL paint at ring 32 — its bits 16..31 would mute cells 16..31).
        macroKind = 1.f;
        macroBits[0] = dotModular::kMaskLenMask;
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 4;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 13;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        eng.refreshVoiceLorLatches();   // (C1) accept at the edge
        check(eng.effectiveOutputMask(M) == SequencerEngine::windowMaskBits(4, 13)
           && eng.effectiveOutputMaskMacro() == SequencerEngine::windowMaskBits(4, 13),
              "STAGE4-DISP: abs1 -> the voice LOR window bits (13..16 at ring 32 — the old 16-wrap config extends, D3), macro tier the same");
        // PAINTED: the anchored copy; abs3's re-pin ROTATES the returned bits (the
        // visible follow-R effect), abs2 stays fixed.
        macroKind = 2.f; macroBits[0] = 1ULL << 2;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 7;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.effectiveOutputMaskMacro() == (1ULL << 2),
              "STAGE4-DISP: painted -> the anchored working copy");
        macroFollowR = 1.f;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 8;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.effectiveOutputMaskMacro() == (1ULL << 2),
              "STAGE4-DISP: follow-R RETIRED — the returned bits stay at the painted cell when R turns (static)");
        // DELEGATION: a local-mask voice's accessor reads its own row; a follower's
        // (and the macro accessor) read the Macro tier.
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=2.f; }
        eastBits[1] = 1ULL << 6; localEast[1] = 1.f;
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        check(eng.effectiveOutputMask(v2) == (1ULL << 6)
           && eng.effectiveOutputMask(v3) == eng.effectiveOutputMaskMacro(),
              "STAGE4-DISP: delegation — the local voice's own row; the follower's == the macro accessor");
    }

    // ── CC_FIX_VOICE_WINDOW_CYCLE_AND_ROTATION — the doc's NEW gates ─────────────
    // (Bug 1 the period = L; the OPEN the global offset routes as PLACEMENT; Bug 2 the
    // rotation clamp 0..L-1 + rho = R; the painted-pattern follow requirements.)
    {
        // PERIOD (the PHRASE ANCHOR): a cycling voice with L=12 under a MAPPED 16-step
        // global (off 5) RESTARTS ITS CYCLE at every global step 1 — the read is the
        // phrase-position fold ((k mod 16) mod 12) + O (here O=0). R is the voice's
        // position when the transport hits step 1 (the UAS nesting reference).
        // RE-AIM (CC_FIX_VOICE_FRAME_READ_OFFSET): the read NO LONGER adds offG — the
        // read cell is the frame value folded into the window (wnow + O), the same
        // offG-free value the lanes use. Rack showed offG in the read slid the rotation
        // by the offset ("the offset gets added to the rotation"); a windowed voice's
        // rotation is window-relative. (Was ((k%16)%12)+offG; offG=5 dropped.)
        SequencerEngine eng; eng.reset();
        eng.updateWindow(16.f, 0.f, false, 5.f, false, false);   // lenG=16 offG=5: MAPPED
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 12;
        bool periodOK = true;
        for (int k = 0; k < 48; ++k) {   // 3 global phrases
            eng.advancePlayhead(+1);
            // The phrase-anchored column: the fold of the phrase position (k mod 16)
            // through the voice's own 12, at window offset O (0 here) — NO offG.
            periodOK = periodOK && eng.voiceReadPosition(dotModular::VoiceResolver::mono()) == ((k % 16) % 12);
        }
        check(periodOK,
              "CCFIX PERIOD: L=12 under a mapped 16@5 global — the read restarts its cycle at every global step 1, window-relative (the phrase anchor: (k%16)%12, NO offG)");
    }
    {
        // OFFSET (the OPEN, RESOLVED by Rack — CC_FIX_VOICE_FRAME_READ_OFFSET): the
        // OPEN asked whether a windowed voice's read carries the global offset ("offset
        // is placement", UAS 64/186-187). Rack answered NO: offG in the read slid the
        // rotation by the offset. The window is window-relative — read = wnow + O (no
        // offG). L=8 O=3 R=0 under the mapped 16@5 global: at global 1 the voice reads
        // window-step 0 at window position 3, the window spans 3..10. (Was (k%8)+5+3
        // "reads 8..15"; offG=5 dropped.)
        SequencerEngine eng; eng.reset();
        eng.updateWindow(16.f, 0.f, false, 5.f, false, false);
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 3;
        bool offOK = true;
        for (int k = 0; k < 24; ++k) {
            eng.advancePlayhead(+1);
            offOK = offOK && eng.voiceReadPosition(dotModular::VoiceResolver::mono()) == ((k % 8) + 3);
        }
        check(offOK,
              "CCFIX OFFSET: the cycling window is window-relative, read = wnow + O (reads 3..10, phase anchored to global step 1, NO offG)");
    }
    {
        // ROTATION (Bug 2): the authoring clamp follows L (0..L-1, the lanes' convention),
        // and rho = R — a voice with L=8, R=7 starts at window position 7; R cannot
        // reach 8..15 (an authored 15 lands on 7, at BOTH tiers).
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 2;
        float macroLor[3] = {8.f, 0.f, 15.f}; float macroDir = 0.f;
        float eastLor[48], eastDir[16], localEast[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = 16.f; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEast[v] = 0.f;
        }
        eastLor[1*3+0] = 8.f; eastLor[1*3+1] = 0.f; eastLor[1*3+2] = 20.f;   // V2 local: authored R=20, L=8
        localEast[1] = 1.f;
        eng.pushVoiceLorEditor(macroLor, macroDir, eastLor, eastDir, localEast);
        bool clampOK = eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) == 7
                    && eng.voiceLor(dotModular::VoiceResolver::slot(2), SequencerEngine::LOR_ROT) == 7;
        eng.advancePlayhead(+1);   // global step 1
        clampOK = clampOK && eng.voiceReadPosition(dotModular::VoiceResolver::mono()) == 7
               && eng.voiceReadPosition(dotModular::VoiceResolver::slot(2)) == 7;   // window position 7, O=0
        check(clampOK,
              "CCFIX ROTATION: R clamps to 0..L-1 (authored 15/20 at L=8 land on 7) and reads as window position 7 at global 1");
    }
    {
        // LANE ANCHOR (rotation form, 2026-11-30): a lane with R=k reads k when the VOICE
        // is on ITS ROTATION CELL. The row L=8 O=5 R=2 under the mapped 16@5 global puts
        // that cell at O + (R mod L) = 7, and the lane reads its R=3 there (global 1 and
        // 9). The retired entry-extreme law looked for the window START instead (read 5,
        // global 7 and 15), where the lane reads 1 — so the window start is the landmark
        // that tells the two laws apart here, and the gate pins the edge reconstruction
        // NOT hitting. The two landmarks coincide only at R_v = 0, which is why a suite
        // run at R == 0 could not discriminate at all.
        //
        // This rig's voice happens to be ON its rotation cell at global step 1 (read
        // 7 = O + R), so "not at global step 1" — what this gate pinned under the edge
        // law — is no longer a statement about anchoring in this rig at all.
        SequencerEngine eng; eng.reset();
        eng.updateWindow(16.f, 0.f, false, 5.f, false, false);
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 5;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 2;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_LEN) = 4;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_OFF) = 1;
        eng.lorRef(dotModular::STRAND_RHYTHM, SequencerEngine::LOR_ROT) = 2;   // anchor-form (3-1) mod 4
        bool anchorOK = true; int atRotCell = 0, atWindowStart = 0;
        const int vRotCell    = 5 + (2 % 8);   // O + (R mod L) = 7, the rotation law's cell
        const int vWindowStart = 5;            // O, where the retired entry-extreme law looked
        for (int k = 0; k < 16; ++k) {
            eng.advancePlayhead(+1);
            const int rp = eng.voiceReadPosition(dotModular::VoiceResolver::mono());
            if (rp == vRotCell) {   // the voice on its rotation cell (read = O + R, no offG)
                ++atRotCell;
                anchorOK = anchorOK && eng.getRhythmStep() == 3;   // the lane's R
            }
            if (rp == vWindowStart) {   // the edge reconstruction must NOT hit here
                ++atWindowStart;
                anchorOK = anchorOK && eng.getRhythmStep() != 3;
            }
        }
        check(anchorOK && atRotCell == 2 && atWindowStart == 2,
              "CCFIX LANE ANCHOR: the lane reads its R when the voice is on its rotation cell "
              "(read 7), not at the window start (read 5) the retired edge law used");
    }
    {
        // PAINTED FOLLOWS ROTATION, gate 1 (the sweep): with L=8 the painted figure
        // moves by R minus its anchor as R sweeps 0..7 — and an authored R past the
        // window clamps to L-1, so the figure can NEVER travel to where R 8..15 would
        // have put it (the follow input is the RESTRICTED R).
        SequencerEngine eng; eng.reset();
        uint64_t macroBits[1] = {1ULL << 2}; float macroKind = 2.f, macroFollowR = 1.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        float eastLor[48], eastDir[16], localEastFlag[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = 16.f; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEastFlag[v] = 0.f;
        }
        const auto M = dotModular::VoiceResolver::mono();
        bool sweepOK = true;
        for (int R = 0; R <= 7; ++R) {
            float lor[3] = {8.f, 0.f, (float)R};
            eng.pushVoiceLorEditor(lor, 0.f, eastLor, eastDir, localEastFlag);
            eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
            // (FOLLOW-R RETIRED 2026-11-21) static: the figure stays on the painted cell for every R
            sweepOK = sweepOK && eng.outputMaskPasses(M, 2) && !eng.outputMaskPasses(M, ((2 - R) % 32 + 32) % 32 == 2 ? 3 : ((2 - R) % 32 + 32) % 32);
        }
        // R=15 authored -> clamped to 7 == the current anchor: NO further movement —
        // the figure can never reach where R 8..15 would have put it (bit 19 unreachable).
        float lor15[3] = {8.f, 0.f, 15.f};
        eng.pushVoiceLorEditor(lor15, 0.f, eastLor, eastDir, localEastFlag);
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        sweepOK = sweepOK && eng.outputMaskPasses(M, 2) && !eng.outputMaskPasses(M, 27) && !eng.outputMaskPasses(M, 19);
        check(sweepOK,
              "CCFIX PAINTED SWEEP: follow-R RETIRED — the painted figure stays on its cell for every R in 0..7 and for the clamped authored R=15 (static)");
    }
    {
        // PAINTED FOLLOWS ROTATION, gate 2 (the shrink re-pin): shrinking L below the
        // current R clamps R at the authoring push, the mask's base R moves, and the
        // anchor RE-PINS by the clamp delta (the declared consequence — declared, not
        // hidden). L=16 R=12 paints bit 2 at phrase 2; shrinking to L=8 clamps R to 7
        // (delta -5) and the figure moves 5 steps LATER (bit 7).
        SequencerEngine eng; eng.reset();
        const auto M = dotModular::VoiceResolver::mono();
        uint64_t macroBits[1] = {1ULL << 2}; float macroKind = 2.f, macroFollowR = 1.f;
        uint64_t eastBits[16]; float eastKind[16], eastFollowR[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v]=65535ULL; eastKind[v]=0.f; eastFollowR[v]=0.f; localEast[v]=0.f; }
        float eastLor[48], eastDir[16], localEastFlag[16];
        for (int v = 0; v < 16; ++v) {
            eastLor[v*3+0] = 16.f; eastLor[v*3+1] = 0.f; eastLor[v*3+2] = 0.f;
            eastDir[v] = 0.f; localEastFlag[v] = 0.f;
        }
        float lor16[3] = {16.f, 0.f, 12.f};
        eng.pushVoiceLorEditor(lor16, 0.f, eastLor, eastDir, localEastFlag);
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        bool shrinkOK = eng.outputMaskPasses(M, 2);   // painted at R=12: bit 2 plays at phrase 2
        float lor8[3] = {8.f, 0.f, 12.f};            // the SAME authored R — L shrinks under it
        eng.pushVoiceLorEditor(lor8, 0.f, eastLor, eastDir, localEastFlag);
        eng.pushMaskEditor(macroBits, macroKind, macroFollowR, eastBits, eastKind, eastFollowR, localEast);
        shrinkOK = shrinkOK && eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) == 7   // the authoring clamp still applies to R
                && eng.outputMaskPasses(M, 2) && !eng.outputMaskPasses(M, 7);        // (FOLLOW-R RETIRED) static: no clamp-delta re-pin
        check(shrinkOK,
              "CCFIX PAINTED SHRINK: L 16->8 below R=12 still clamps R to 7, and the painted figure does NOT move (follow-R retired — static)");
    }


    // ── CC_PROMPT_PPQN_48 — the CLOCK at 24/48 (stages 3 + 4) ──────────────────
    {
        // (1) THE STEP EDGE AT 24 == sixteenthEdge bit-for-bit: both counters wrap at
        //     6 from the same origin (p16 = PULSES_PER_STEP there). One bar of
        //     internal clock at 120 BPM: 96 grid pulses = 16 steps = 16 sixteenths.
        {
            ClockEngine ck; ck.reset();
            const float st = 0.125f / 6.f;   // exactly one pulse per process() at 24
            bool ok = true; int steps = 0, sixteenths = 0, pulses = 0;
            for (int k = 0; k < 96; ++k) {
                ck.process(0.f, false, 120.f, 24, st);
                ok = ok && (ck.stepEdge == ck.sixteenthEdge);   // lockstep at 24
                steps += ck.stepEdge ? 1 : 0; sixteenths += ck.sixteenthEdge ? 1 : 0; pulses += ck.pulseEdge ? 1 : 0;
            }
            ok = ok && pulses == 96 && steps == 16 && sixteenths == 16;
            check(ok, "PPQN48 CLOCK: at 24 the step edge IS the sixteenth edge (96 pulses/bar = 16 steps = 16 sixteenths, lockstep)");
        }
        // (2) THE INTERNAL CLOCK AT 48 (stage 4): exactly 2x the pulses per bar of 24;
        //     the STEP rate doubles (32 steps per bar), the MUSICAL 1/16 count does not
        //     (16 sixteenths per bar); the BPM readout keeps its meaning (the knob).
        {
            ClockEngine ck; ck.reset();
            const float st = 0.125f / 12.f;  // exactly one pulse per process() at 48
            int steps = 0, sixteenths = 0, pulses = 0;
            for (int k = 0; k < 192; ++k) {
                ck.process(0.f, false, 120.f, 48, st);
                steps += ck.stepEdge ? 1 : 0; sixteenths += ck.sixteenthEdge ? 1 : 0; pulses += ck.pulseEdge ? 1 : 0;
            }
            check(pulses == 192 && steps == 32 && sixteenths == 16
                  && ck.bpm == 120.f,
                  "PPQN48 CLOCK: internal at 48 = 192 pulses/bar (2x of 24), 32 steps (2x rate), 16 sixteenths (musical), bpm unchanged in meaning");
        }
        // (3) THE EXTERNAL MULTIPLIER (stage 3): the incoming stream is assumed 24
        //     PPQN; at ppqn 48 each incoming pulse emits 2 grid pulses — the SAME
        //     incoming clock yields DOUBLE the step rate at 48 vs 24 (the doc's
        //     "the step rate at the same BPM is 2x"; the NOT_SAFE double-speed bug
        //     is the inverse and is gone).
        {
            auto drive = [&](int ppqn, int nIncoming) {
                ClockEngine ck; ck.reset();
                int steps = 0, sixteenths = 0;
                int lastCount = 0; long pulses = 0;   // pulses via the grid counter's own advance
                const int p16 = ClockEngine::pulsesPer16th(ppqn);
                for (int k = 0; k < nIncoming; ++k) {
                    ck.process(5.f, true, 120.f, ppqn, 1e-3f);   // the rising sample
                    steps += ck.stepEdge ? 1 : 0; sixteenths += ck.sixteenthEdge ? 1 : 0;
                    pulses += (ck.ppqnCount - lastCount + p16) % p16; lastCount = ck.ppqnCount;
                    ck.process(0.f, true, 120.f, ppqn, 1e-3f);   // the low sample (re-arm)
                }
                return std::make_pair(steps, std::make_pair(sixteenths, pulses));
            };
            auto a = drive(24, 96);
            auto b = drive(48, 96);
            check(a.first == 16 && a.second.first == 16 && a.second.second == 96
                  && b.first == 32 && b.second.first == 16 && b.second.second == 192,
                  "PPQN48 CLOCK: the same 96 incoming pulses -> 96 grid pulses/16 steps at 24, 192 grid pulses/32 steps at 48 (x2 each: the stage-3 multiplier; 16 sixteenths — the same musical bar)");
        }
    }
    std::printf("test_unified_addressing: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
