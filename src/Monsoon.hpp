#pragma once

/**
 * Monsoon.hpp
 * Public interface for Monsoon and its expanders.
 *
 * Include this in:
 *   - plugin.cpp         (for modelMonsoon)
 *   - any expander .cpp  (for ParamIds, InputIds, OutputIds, LightIds,
 *                          NoteVal, NOTEVALS, ExpanderMessage)
 *
 * Monsoon.cpp itself also includes this so the enums are defined once.
 * PatternEngine.hpp and GateState.hpp are separate standalone headers
 * (no Rack dependency) used by the engine unit tests.
 */

#include <rack.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cassert>
#include <cstring>
#include "dsp/engines/ClockEngine.hpp"
#include "dsp/engines/PhaseEngine.hpp"
#include "dsp/engines/PatternEngine.hpp"
#include "dsp/engines/SequencerEngine.hpp"
#include "dsp/LaneDirIndex.hpp"     // editor.laneDir's size and stride, one definition (CA8)
#include "dsp/PhaseDistStore.hpp"   // the §14 parameter-set store (the snapshot members below)
#include "dsp/PhaseDistCellHold.hpp"   // the §14 PPQN-cell hold (the transform's engine-side evaluation state, below)
#include "dsp/managers/MonsoonSandsManager.hpp"
#include "dsp/managers/MonsoonParameterManager.hpp"
#include "dsp/managers/MonsoonPersistenceManager.hpp"
#include "dsp/managers/MonsoonScaleManager.hpp"
#include "dsp/managers/MonsoonExpanderManager.hpp"
#include "dsp/managers/MonsoonModeController.hpp"
#include "dsp/managers/MonsoonLockManager.hpp"
#include "dsp/managers/MonsoonUIManager.hpp"
#include "dsp/managers/MonsoonTimingController.hpp"
#include "dsp/managers/MonsoonCVRouter.hpp"
#include "dsp/managers/MonsoonOutputGenerator.hpp"
#include "dsp/MacroTapBank.hpp"
#include "dsp/SubgateKnobs.hpp"
#include "dsp/QmixOctave.hpp"
#include "dsp/VoiceResolver.hpp"   // the SUBGATE main-threshold mapping (mono()/slot()) — VoiceResolver is minted here, complete
#include "ui/RateManager.hpp"   // THE compute-rate authority (CC_PROMPT_RATE_MANAGER_START) — rack-free core
#include "dsp/ArmingGateScan.hpp"  // THE arming-gate edge detector (one scan, before the advance)
#include "dsp/WarpF.hpp"
#include "dsp/gates/GateState.hpp"
#include "dsp/engines/SequencerEngine.hpp"

#define MAX_UNIT64 18446744073709551615ULL

using namespace rack;

extern Plugin* pluginInstance;
struct MonsoonInterchangeExpander;
struct MonsoonStraitsExpander; // base poly expander (Straits redesign)
struct MonsoonSandsExpander;

// Minimal clamp helper for C++11 (no std::clamp)
template <typename T>
static inline T clampv(T v, T lo, T hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

#include "MonsoonWidget.hpp"

/**
 * InputState captures all audio-rate input signals in a single struct.
 */
struct InputState {
    float clk, gate1, gate2, gate3;
    float run, reset, cv1, cv2;
    // PHASE TIER Stage 2: CV3 read at audio rate in the phase origin (modeSelect == 2),
    // where it is the SUBPHASE input (Rodney: "Lets use cv3 in for subphase"). Outside
    // Mode E CV3 keeps its assignable-modulation role and stays on its throttled read.
    float cv3;
    bool  gate1Rise, gate2Rise;
    // subGate (ratchet) = Gate 2 (GATE mode B) / Gate 3 (Mode D).  The fine-grid clock INSIDE main
    // gates (ratchet/tie/rest/legato within gates).  Accepts a trigger OR gate (onset-only).
    // subGateRise fires on the ratchet's rising edge.
    bool  subGateRise = false, subGateConnected = false;
    // subGate (ghost) = Gate 3 (GATE mode B only).  The fine-grid clock OUTSIDE main gates (in the
    // gaps).  Needs a gate (rise = onset, width = ghost length; a trigger renders as a short blip).
    // ghostHigh is the ghost gate's level (drives the ghost note's width, symmetric with the main
    // gate).  TWO EXPLICIT INPUTS, NO NORMALLING (GATE_SUBDIVISION_STEP_GATE.md §271): Gate 3
    // unpatched = no ghosts (no fallback to Gate 2).  Each input does one job, explicitly.
    bool  ghostRise = false, ghostConnected = false, ghostHigh = false;
};

// ── Parameter IDs ─────────────────────────────────────────────────────────────
// Stable integer values expanders can use to address params[] / inputs[] etc.
// Keep in sync with the enums inside struct Monsoon.
namespace MonsoonIds {

    enum ParamIds {
        NOTE_VALUE_PARAM = 0,
        VARIATION_PARAM,
        LEGATO_PARAM,
        REST_PARAM,
        ACCENT_KNOB,         // New: accent gate probability (0..1)
        TRANSPOSE_PARAM,
        PATTERN_LENGTH_PARAM,
        PATTERN_OFFSET_PARAM,

        // (DNA strand-window LEN/OFF/ROT param ids removed: never configured, never read.
        //  LOR lives in the engine store and is edited by the visual expanders — see
        //  PARAM_CLASSIFICATION.md, "visual/editor expanders expose nothing".)

        SEMI0_PARAM,  SEMI1_PARAM,  SEMI2_PARAM,  SEMI3_PARAM,
        SEMI4_PARAM,  SEMI5_PARAM,  SEMI6_PARAM,  SEMI7_PARAM,
        SEMI8_PARAM,  SEMI9_PARAM,  SEMI10_PARAM, SEMI11_PARAM,

        OCT_LO_PARAM,
        OCT_HI_PARAM,
        BPM_PARAM,

        DICE_R_PARAM,
        DICE_M_PARAM,
        LOCK_PARAM,
        MUTE_PARAM,

        MODE_PARAM,

        RESET_BUTTON_PARAM,
        RUN_GATE_PARAM,


        // Playable dice slew (0..1): live morph between locked (A) and candidate
        // (B) draws, latched at the bar boundary. Appended at END (IDs stable).
        DICE_SLEW_R_PARAM,
        DICE_SLEW_M_PARAM,

        // Live A<->B blend ("MIX", Model 1): continuously interpolates committed
        // pattern A with candidate B, like spread but global. SLEW (above) is
        // consumed at roll (Model 2, limits the step); MIX is the live morph.
        // Rhythm/melody independent so one can morph while the other holds.
        RHYTHM_MIX_PARAM,
        MELODY_MIX_PARAM,

        // ── Task 4 repurpose (Trial → QMIX) ──────────────────────────────────
        // The former Trial params (DICE_TRIAL_R/M_PARAM, LAST_TRIAL_R/M_PARAM)
        // are no longer used. Their 4 enum slots are repurposed IN PLACE (enum
        // positions/order unchanged so no later param IDs shift) to give the
        // QMIX stream its own playable dice/mix/slew, mirroring the R/M pattern
        // (DICE_R/M_PARAM, LAST_DICE_R/M_PARAM, RHYTHM/MELODY_MIX_PARAM,
        // DICE_SLEW_R/M_PARAM). QMIX draws from its OWN Philox stream.
        DICE_Q_PARAM,        // was DICE_TRIAL_R_PARAM
        LAST_DICE_Q_PARAM,   // was DICE_TRIAL_M_PARAM
        // QMIX A<->B blend (mirror RHYTHM_MIX_PARAM/MELODY_MIX_PARAM).
        QMIX_MIX_PARAM,      // was LAST_TRIAL_R_PARAM
        // QMIX dice slew (mirror DICE_SLEW_R/M_PARAM).
        DICE_SLEW_Q_PARAM,   // was LAST_TRIAL_M_PARAM
        // LastDice: step the draw index opposite to dice (Philox addressability).
        // Normal-mode only — blocked on reversible streams. Grouped with dice.
        LAST_DICE_R_PARAM,
        LAST_DICE_M_PARAM,

        // Q-mix LEVEL (the "6th big knob"): the level the q-mix probability compares
        // against on the mono voice. Appended (stable id). No room in the top big-5 row
        // yet — panel places it bottom-right (under ACCENT out, on the RESET jack row) as
        // a small Straits-style knob; proper placement comes with the wider Monsoon redo.
        QMIX_LEVEL_PARAM,

        // ── MACRO ranges (OWN 64, SEND 256, ATTEN 256, TAP 8 = 584) MIGRATED OUT of params[]
        //    to Monsoon::editor.macroOwn/macroSend/macroAtten (accessors getMacroOwn/…); tap re-homed to a Macro param;
        //    the DISP proxies (OWN_DISP 4 -> StraitsEastVisualIds, SEND_DISP 16 ->
        //    StraitsMacroVisualIds) re-homed to expander namespaces since they drive visible
        //    cells. NUM_PARAMS_MIGRATION.md. No shared-pool slots consumed here now. ──

        // Mode E manual phase knob. Full range = one upward ramp cycle (phase 0->1 = one bar).
        // Only used when CV1 (the phase input) is UNPATCHED -- the DAW-automatable fallback.
        PHASE_PARAM,

        // PHASE TIER Stage 2: the SUBPHASE CALIBRATION knob — regionSize, quarter .. bar,
        // CONTINUOUS (the design doc: "anything between (quarter-note → bar)"). Knob 0..1
        // maps to regionSixteenths = 4 + 12·v (4 = one quarter, 16 = one bar). Default 1.0
        // = one bar (the showcase value: 2 regions at a 32-step pattern; "no jumps between
        // bars" preserved by construction). Only read in the phase origin while CV3 (the
        // subphase input) is PATCHED — unpatched CV3 is Stage 1 exactly.
        // (PHASE-DISTORTION NOTE — the decided snap fix RODES HERE: the knob is now a
        // DETENT picker over the straight 24-PPQN pulse list {bar, half, quarter, eighth,
        // 16th} = {96,48,24,12,6} pulses = {16,8,4,2,1} sixteenths — see the
        // Monsoon.cpp read site. Rodney: "The calibration snap-to-pulses fix above is
        // small and can ride with it".)
        SUBPHASE_CAL_PARAM,

        // ── THE PHASE-DISTORTION EXPANDER MODEL (PHASE_DISTRIBUTION_SPEC §14,
        // CC_PROMPT_PHASE_DISTORTION_EXPANDER Task 3) — the TWO INDICES ────────────
        // Each Monsoon holds TWO INDICES into the distribution expander's EIGHT
        // PARAMETER SETS: which set distorts its phase tier, which its subphase tier.
        // These are the only routing choices (no matrix, no software channel routing
        // beyond the two indices). 1..8; DEFAULT 2N−1 / 2N for Monsoon N (the pairId —
        // the lowest-free 1..8 identity the host-identity block self-assigns), applied
        // ONCE on a fresh module at the pairId latch; a loaded patch keeps its authored
        // values (the picks "persist with that Monsoon", §14). A single Monsoon (N=1)
        // defaults to sets 1 and 2 with no setup — the static config defaults below.
        // The index values are read at the CONTROL block (the snapshot's cadence), so
        // an index change lands at a block boundary like every set change.
        PHASE_SET_PARAM,
        SUBPHASE_SET_PARAM,

        // ── Part B (CC_PROMPT_SCRUB32): per-stream MA DEPTH K (R/M/Q). IDs are FROZEN
        //    here deliberately (saved patches carry param ids; geometry is provisional,
        //    ids are not — the prompt's ruling). Integer K in [kMinCopulaK, COPULA_K],
        //    default 64; ParameterManager::get*Depth snaps the read to the detent set
        //    {1, 16, 32, 64, 96} (snapKToDetent) — the knob itself is a plain continuous
        //    trimpot, and the snap lives at the one read everything shares. Latched every
        //    control cycle, consumed at the DRAW boundary with slew (one window-param
        //    consume), and the scrub budget re-clamps when a K commit shrinks the range
        //    (the accepted jump — the readout shows it). ──
        DEPTH_R_PARAM,
        DEPTH_M_PARAM,
        DEPTH_Q_PARAM,

        // ── REVERSE MODE (CC_PROMPT_CLOCK_GATE_REVERSE) ──────────────────────────────
        // The momentary that ARMS a direction flip. The flip itself lands at the next
        // phrase boundary (Rodney's cadence ruling), so this param only stages — the
        // engine's reverseLatch_ owns the commit. Idempotent while pending, like Change
        // Alley's TRUE-REV arm. Id appended and FROZEN: saved patches carry param ids.
        REVERSE_PARAM,


        // ── MONSOON'S OWN PARAMS END HERE ───────────────────────────────────────────
        // Monsoon calls config(MONSOON_OWN_PARAMS, ...), NOT config(NUM_PARAMS, ...).
        // Everything below is SHARED ID SPACE: ids that live here so an expander can
        // address them over the bus, configured by that expander on ITS OWN module
        // (MonsoonStraitsExpander.hpp). Monsoon never gives them a ParamQuantity.
        //
        // Why the split: config() sizes params[] AND paramQuantities[] together, and
        // Rack Pro exports a host automation slot per SLOT, not per quantity. Sized to
        // NUM_PARAMS, Monsoon exported 90 nameless slots -- a blank block in the middle
        // of the DAW's parameter list, burning 90 of the host's 1024. Measured in Bitwig
        // 2026-12-03. StraitsIds::ParamIds starts at MonsoonIds::NUM_PARAMS, so the
        // expanders still reserve the whole namespace and these ids stay addressable.
        MONSOON_OWN_PARAMS,

        // Poly Voice Expander Params (7 Knobs)
        POLY_REST_PARAM_1,
        POLY_REST_PARAM_2,
        POLY_REST_PARAM_3,
        POLY_REST_PARAM_4,
        POLY_REST_PARAM_5,
        POLY_REST_PARAM_6,
        POLY_REST_PARAM_7,
        POLY_REST_PARAM_8,   // NEW (Phase 4): voices 9-16
        POLY_REST_PARAM_9,
        POLY_REST_PARAM_10,
        POLY_REST_PARAM_11,
        POLY_REST_PARAM_12,
        POLY_REST_PARAM_13,
        POLY_REST_PARAM_14,
        POLY_REST_PARAM_15,

        // Accent Probability (15 voices) — accent as a poly lane, parallel to rest - NEW
        POLY_ACCENT_PARAM_1,
        POLY_ACCENT_PARAM_2,
        POLY_ACCENT_PARAM_3,
        POLY_ACCENT_PARAM_4,
        POLY_ACCENT_PARAM_5,
        POLY_ACCENT_PARAM_6,
        POLY_ACCENT_PARAM_7,
        POLY_ACCENT_PARAM_8,
        POLY_ACCENT_PARAM_9,
        POLY_ACCENT_PARAM_10,
        POLY_ACCENT_PARAM_11,
        POLY_ACCENT_PARAM_12,
        POLY_ACCENT_PARAM_13,
        POLY_ACCENT_PARAM_14,
        POLY_ACCENT_PARAM_15,

        // Poly Q-mix LEVEL (15 voices) — q-mix as a per-voice lane, parallel to rest/accent.
        // Voices 2..16 = 15 knobs; voice 1 (mono) q-mix level lives on Monsoon's QMIX_LEVEL_PARAM
        // (no new voice-1 param, mirroring how REST_PARAM/ACCENT_KNOB serve voice 1 for rest/accent).
        // Appended after ACCENT (stable ids — never renumber). Straits owns these knobs (see
        // MonsoonStraitsExpander); the engine reads them per voice via getQmixLevelForVoice.
        POLY_QMIX_PARAM_1,
        POLY_QMIX_PARAM_2,
        POLY_QMIX_PARAM_3,
        POLY_QMIX_PARAM_4,
        POLY_QMIX_PARAM_5,
        POLY_QMIX_PARAM_6,
        POLY_QMIX_PARAM_7,
        POLY_QMIX_PARAM_8,
        POLY_QMIX_PARAM_9,
        POLY_QMIX_PARAM_10,
        POLY_QMIX_PARAM_11,
        POLY_QMIX_PARAM_12,
        POLY_QMIX_PARAM_13,
        POLY_QMIX_PARAM_14,
        POLY_QMIX_PARAM_15,

        // Poly VARIATION Probability (15 voices) — variation as a per-voice lane, parallel to
        // rest/accent/q-mix. Voices 2..16 = 15 knobs; voice 1 (mono) variation lives on Monsoon's
        // VARIATION_PARAM (mirrored below, same as REST_PARAM/ACCENT_KNOB/QMIX_LEVEL_PARAM).
        POLY_VARIATION_PARAM_1,
        POLY_VARIATION_PARAM_2,
        POLY_VARIATION_PARAM_3,
        POLY_VARIATION_PARAM_4,
        POLY_VARIATION_PARAM_5,
        POLY_VARIATION_PARAM_6,
        POLY_VARIATION_PARAM_7,
        POLY_VARIATION_PARAM_8,
        POLY_VARIATION_PARAM_9,
        POLY_VARIATION_PARAM_10,
        POLY_VARIATION_PARAM_11,
        POLY_VARIATION_PARAM_12,
        POLY_VARIATION_PARAM_13,
        POLY_VARIATION_PARAM_14,
        POLY_VARIATION_PARAM_15,

        // Poly LEGATO Probability (15 voices) — legato as a per-voice lane, parallel to variation.
        POLY_LEGATO_PARAM_1,
        POLY_LEGATO_PARAM_2,
        POLY_LEGATO_PARAM_3,
        POLY_LEGATO_PARAM_4,
        POLY_LEGATO_PARAM_5,
        POLY_LEGATO_PARAM_6,
        POLY_LEGATO_PARAM_7,
        POLY_LEGATO_PARAM_8,
        POLY_LEGATO_PARAM_9,
        POLY_LEGATO_PARAM_10,
        POLY_LEGATO_PARAM_11,
        POLY_LEGATO_PARAM_12,
        POLY_LEGATO_PARAM_13,
        POLY_LEGATO_PARAM_14,
        POLY_LEGATO_PARAM_15,

        // Rest Probability Modulation Attenuverters (15 voices) - NEW

        // Accent Probability Modulation Attenuverters (15 voices) - NEW

        // Causeway GLOBAL poly-mod attenuators — summed with the per-voice ones above.
        // Effective scale for voice v = perVoiceAtt[v] + globalAtt.

        // Causeway MONO (voice-1) mod attenuators — voice-1's counterpart to the poly per-voice
        // attenuators above. Applies to CV channel 0 (the mono channel) of the Causeway CV inputs,
        // added onto the mono base rest/accent. Panel marker param_restatt_0 / param_accatt_0.

        
        // Global Macro DNA Controls (for simple Straits Sands) - NEW
        // Single set of controls for all poly voices
        GLOBAL_REST_DNA_LEN,
        GLOBAL_REST_DNA_OFF,
        GLOBAL_REST_DNA_ROT,
        GLOBAL_REST_INTERP,
        
        GLOBAL_MELODY_DNA_LEN,
        GLOBAL_MELODY_DNA_OFF,
        GLOBAL_MELODY_DNA_ROT,
        GLOBAL_MELODY_INTERP,
        
        GLOBAL_OCTAVE_DNA_LEN,
        GLOBAL_OCTAVE_DNA_OFF,
        GLOBAL_OCTAVE_DNA_ROT,
        // Macro global accent L/O/R (Stage 6 — panel relayout complete)
        GLOBAL_ACCENT_DNA_LEN,
        GLOBAL_ACCENT_DNA_OFF,
        GLOBAL_ACCENT_DNA_ROT,
        GLOBAL_OCTAVE_INTERP,
        NUM_PARAMS
    };

    enum InputIds {
        CLK_INPUT = 0,
        GATE1_INPUT,
        GATE2_INPUT,
        GATE3_MOD_INPUT,      // assignable gate mod (trial die / reseed toggles)
        CV1_INPUT,
        CV2_INPUT,
        CV3_MOD_INPUT,        // assignable CV mod (rhythm/melody slew or mix)
        ACCENT_CV_INPUT,      // New: accent probability CV modulation

        RUN_GATE_INPUT,
        RESET_TRIGGER_INPUT,
        SEED_INPUT,
        LENGTH_INPUT,
        OFFSET_INPUT,

        SEMI_CV_INPUT_0,  SEMI_CV_INPUT_1,  SEMI_CV_INPUT_2,  SEMI_CV_INPUT_3,
        SEMI_CV_INPUT_4,  SEMI_CV_INPUT_5,  SEMI_CV_INPUT_6,  SEMI_CV_INPUT_7,
        SEMI_CV_INPUT_8,  SEMI_CV_INPUT_9,  SEMI_CV_INPUT_10, SEMI_CV_INPUT_11,

        // DNA CV Modulation (10 Inputs)
        DNA_R_LEN_INPUT, DNA_R_OFF_INPUT,
        DNA_V_LEN_INPUT, DNA_V_OFF_INPUT,
        DNA_L_LEN_INPUT, DNA_L_OFF_INPUT,
        DNA_A_LEN_INPUT, DNA_A_OFF_INPUT,  // New: accent strand CV
        DNA_M_LEN_INPUT, DNA_M_OFF_INPUT,
        DNA_O_LEN_INPUT, DNA_O_OFF_INPUT,

        // DNA Gate Triggers (6 Inputs)
        // Corrected to include all scramble/reset inputs

        // Poly Voice Expander Inputs
        POLY_REST_CV_INPUT,
        
        // Poly Rest Probability Modulation (15 voices × 2 = 30 inputs) - NEW
        POLY_REST_MOD_CV_INPUT_1,
        POLY_REST_MOD_CV_INPUT_2,
        POLY_REST_MOD_CV_INPUT_3,
        POLY_REST_MOD_CV_INPUT_4,
        POLY_REST_MOD_CV_INPUT_5,
        POLY_REST_MOD_CV_INPUT_6,
        POLY_REST_MOD_CV_INPUT_7,
        POLY_REST_MOD_CV_INPUT_8,
        POLY_REST_MOD_CV_INPUT_9,
        POLY_REST_MOD_CV_INPUT_10,
        POLY_REST_MOD_CV_INPUT_11,
        POLY_REST_MOD_CV_INPUT_12,
        POLY_REST_MOD_CV_INPUT_13,
        POLY_REST_MOD_CV_INPUT_14,
        POLY_REST_MOD_CV_INPUT_15,

        // Accent Probability CV (shared + 15 per-voice mod) - NEW
        POLY_ACCENT_CV_INPUT,
        POLY_ACCENT_MOD_CV_INPUT_1,
        POLY_ACCENT_MOD_CV_INPUT_2,
        POLY_ACCENT_MOD_CV_INPUT_3,
        POLY_ACCENT_MOD_CV_INPUT_4,
        POLY_ACCENT_MOD_CV_INPUT_5,
        POLY_ACCENT_MOD_CV_INPUT_6,
        POLY_ACCENT_MOD_CV_INPUT_7,
        POLY_ACCENT_MOD_CV_INPUT_8,
        POLY_ACCENT_MOD_CV_INPUT_9,
        POLY_ACCENT_MOD_CV_INPUT_10,
        POLY_ACCENT_MOD_CV_INPUT_11,
        POLY_ACCENT_MOD_CV_INPUT_12,
        POLY_ACCENT_MOD_CV_INPUT_13,
        POLY_ACCENT_MOD_CV_INPUT_14,
        POLY_ACCENT_MOD_CV_INPUT_15,
        
        // Poly DNA CV Modulation (8 voices × 2 = 16 inputs) - MOVED TO SANDS
        POLY_DNA_VOICE_8_LEN_INPUT,
        POLY_DNA_VOICE_8_OFF_INPUT,
        POLY_DNA_VOICE_9_LEN_INPUT,
        POLY_DNA_VOICE_9_OFF_INPUT,
        POLY_DNA_VOICE_10_LEN_INPUT,
        POLY_DNA_VOICE_10_OFF_INPUT,
        POLY_DNA_VOICE_11_LEN_INPUT,
        POLY_DNA_VOICE_11_OFF_INPUT,
        POLY_DNA_VOICE_12_LEN_INPUT,
        POLY_DNA_VOICE_12_OFF_INPUT,
        POLY_DNA_VOICE_13_LEN_INPUT,
        POLY_DNA_VOICE_13_OFF_INPUT,
        POLY_DNA_VOICE_14_LEN_INPUT,
        POLY_DNA_VOICE_14_OFF_INPUT,
        POLY_DNA_VOICE_15_LEN_INPUT,
        POLY_DNA_VOICE_15_OFF_INPUT,

        // ── REVERSE MODE: the G4 jack, the second arming source ──────────────────────
        // A rising edge arms the same pending flip the button does. Assignable like G3
        // (the Gate3Target pattern), with REVERSE TOGGLE its only target today. Id
        // appended and FROZEN.
        GATE4_INPUT,

        NUM_INPUTS
    };

    enum ExpanderInputIds {
        // These are for the expander's own config() calls, not for MeloDicer's.
        // They must be distinct from MeloDicer's InputIds.
        EXPANDER_SEMI_CV_INPUT_0 = 100,
        EXPANDER_SEMI_CV_INPUT_1,
        EXPANDER_SEMI_CV_INPUT_2,
        EXPANDER_SEMI_CV_INPUT_3,
        EXPANDER_SEMI_CV_INPUT_4,
        EXPANDER_SEMI_CV_INPUT_5,
        EXPANDER_SEMI_CV_INPUT_6,
        EXPANDER_SEMI_CV_INPUT_7,
        EXPANDER_SEMI_CV_INPUT_8,
        EXPANDER_SEMI_CV_INPUT_9,
        EXPANDER_SEMI_CV_INPUT_10,
        EXPANDER_SEMI_CV_INPUT_11,

        EXPANDER_OCT_LO_CV_INPUT,
        EXPANDER_OCT_HI_CV_INPUT,

        NUM_EXPANDER_INPUTS
    };

    enum ExpanderParamIds {
        EXPANDER_SEMI_ATTENUVERTER_0 = 0,
        EXPANDER_OCT_LO_ATTENUVERTER = 12,
        EXPANDER_OCT_HI_ATTENUVERTER = 13,
        NUM_EXPANDER_PARAMS
    };

    // ── Raffles expander (dice/draw-generation modulation) ──────────────────
    // Its own param/input enums (distinct from Interchange's EXPANDER_*). 6 CV
    // attenuverters (slew R/M/Q, mix R/M/Q — full R/M/Q parity) + 11 die-action gates.
    // Trial/LiveSrc gates removed (Trial mechanism gone); Q gates added so every R/M pair is
    // an R/M/Q triple. The two RESEED gates stay global (no per-stream Q).
    enum RafflesParamIds {
        RAFFLES_SLEW_R_ATT = 0,
        RAFFLES_SLEW_M_ATT,
        RAFFLES_SLEW_Q_ATT,    // q-mix twin (R/M/Q triple)
        RAFFLES_MIX_R_ATT,
        RAFFLES_MIX_M_ATT,
        RAFFLES_MIX_Q_ATT,     // q-mix twin
        NUM_RAFFLES_PARAMS
    };
    enum RafflesInputIds {
        RAFFLES_SLEW_R_CV = 0,
        RAFFLES_SLEW_M_CV,
        RAFFLES_SLEW_Q_CV,     // q-mix twin
        RAFFLES_MIX_R_CV,
        RAFFLES_MIX_M_CV,
        RAFFLES_MIX_Q_CV,      // q-mix twin
        // 11 die-action gates (order = display order on the panel): R/M/Q triples + 2 global reseed.
        RAFFLES_GATE_REDICE_R,
        RAFFLES_GATE_REDICE_M,
        RAFFLES_GATE_REDICE_Q,
        RAFFLES_GATE_LIVESTATIC_R,
        RAFFLES_GATE_LIVESTATIC_M,
        RAFFLES_GATE_LIVESTATIC_Q,
        RAFFLES_GATE_RESEED_ROLL,      // global (no Q)
        RAFFLES_GATE_RESEED_RESTART,   // global (no Q)
        // LastDice gates (step draw index opposite to dice). R/M/Q triple.
        RAFFLES_GATE_LASTDICE_R,
        RAFFLES_GATE_LASTDICE_M,
        RAFFLES_GATE_LASTDICE_Q,
        NUM_RAFFLES_INPUTS
    };

    // ── Junction expander (the big-6 pattern-knob modulation) ───────────────────
    // 6 CV + attenuverters summing into NOTE VALUE / VARIATION / LEGATO / REST /
    // ACCENT / QMIX. Own port enums (0-based). QMIX added 2026-12-08: it is one of
    // Monsoon's big knobs and was the only one Junction could not reach.
    enum JunctionParamIds {
        JUNCTION_NOTEVAL_ATT = 0,
        JUNCTION_VARIATION_ATT,
        JUNCTION_LEGATO_ATT,
        JUNCTION_REST_ATT,
        JUNCTION_ACCENT_ATT,
        JUNCTION_QMIX_ATT,
        NUM_JUNCTION_PARAMS
    };
    enum JunctionInputIds {
        JUNCTION_NOTEVAL_CV = 0,
        JUNCTION_VARIATION_CV,
        JUNCTION_LEGATO_CV,
        JUNCTION_REST_CV,
        JUNCTION_ACCENT_CV,
        JUNCTION_QMIX_CV,
        NUM_JUNCTION_INPUTS
    };

    enum OutputIds {
        GATE_OUTPUT = 0,
        CV_OUTPUT,
        SEED_OUTPUT,
        RESET_TRIGGER_OUTPUT,
        RUN_GATE_OUTPUT,
        STEP_GATE_OUTPUT,         // The UN-FUSED gate: legato/tie REMOVED, every sub-note
                                  // articulated (see LEGATO_TIE_MODEL_NOTE.md). Replaces the
                                  // three old TIE/LEGATO/TIE_OR_LEGATO outputs -- those emitted
                                  // a join-CLASSIFICATION (a distinction the leading-edge model
                                  // can't make at onset); STEP GATE emits the pre-legato-drop
                                  // gate, which is the only truthful second gate. ENGINE
                                  // EMISSION PENDING: OutputGenerator must track the gate BEFORE
                                  // legato drops edges (a second gate-state / pre-drop flag),
                                  // not lastStepResult.decision.
        STEP_LEGATO_GATE_OUTPUT,  // STEP GATE masked to SLURRED notes only (silent on isolated
                                  // notes): the articulations that occur INSIDE a legato/tie.
                                  // = gsStep gated by (slurForward OR prevSlur). The generative
                                  // primitive: GATE + this derive STEP with one OR + a slur
                                  // latch; deriving this from GATE+STEP needs a 3-module latch
                                  // (the lead vs isolated instant is the onset-knowledge wall).
                                  // See STEP_GATE_IMPLEMENTATION.md. ENGINE EMISSION PENDING.
        ACCENT_OUTPUT,            // High when accented
        
        NUM_OUTPUTS
    };

    enum LightIds {
        STEP_LIGHTS_START = 0,
        STEP_LIGHTS_END   = STEP_LIGHTS_START + 16,

        // BAR 1/BAR 2 — the inner-disc bar indicator (D10 (2) as amended by D15): two
        // LEDs INSIDE the ring's unused center (upper = bar 1, lower = bar 2 — the
        // disc's hemisphere cut). Ride P5's offset-enum re-seat (append right after
        // STEP_LIGHTS_END; downstream ids shift automatically — every consumer uses the
        // symbolic ids and nothing persists a light index: brightnesses are recomputed
        // every UI frame).
        BAR1_LIGHT,
        BAR2_LIGHT,

        // STEP_LIGHTS_END consumes slots 16..18; RHYTHM_DICE_LIGHT auto-follows at 19
        RHYTHM_DICE_LIGHT,
        MELODY_DICE_LIGHT,
        LOCK_LIGHT,
        MUTE_LIGHT,

        MODE_A_LIGHT,
        MODE_B_LIGHT,
        MODE_C_LIGHT,
        MODE_D_LIGHT,
        MODE_E_LIGHT,   // Mode E (phase-driven) was reachable but had no light: the cycle is
                        // (modeSelect+1)%5 and Monsoon.cpp handles modeSelect==4 throughout,
                        // so selecting it simply turned every mode light off.
        MODE_F_LIGHT,   // Mode F (Q3b): phase-triggered QUANTISER. modeSelect==5; the cycle is now
                        // (modeSelect+1)%6. Placed AFTER MODE_E_LIGHT (append-only) so no existing
                        // light slot shifts — SEMI_LED_START and everything below simply advance by 1.

        SEMI_LED_START,
        // FADER_SEQ_QUANT_COLOURS: 4 channels × 12 semitones (white weight + red seq + green quant + blue both)
        SEMI_LED_END = SEMI_LED_START + 48,

        // SEMI_LED_END consumes its slot; OCT_LO_LED auto-follows
        OCT_LO_LED,
        OCT_HI_LED,

        SCALE_EXPANDER_LIGHT,
        DNA_EXPANDER_LIGHT = SCALE_EXPANDER_LIGHT + 2,
        POLY_EXPANDER_LIGHT = DNA_EXPANDER_LIGHT + 2,
        RESET_LIGHT = POLY_EXPANDER_LIGHT + 2,
        RUN_GATE_LIGHT,

        // QMIX dice pending light — twin of RHYTHM/MELODY_DICE_LIGHT. Appended at the END
        // (stable ids) so no existing light slot shifts. Lit while a Dice Q seed is armed
        // (between press and the phrase boundary), like R/M.
        QMIX_DICE_LIGHT,

        // ── REVERSE MODE: lit while a flip is ARMED but the phrase has not wrapped ───
        // Driven straight from engine.reversePending() (staged != committed), so it goes
        // dark when the boundary consumes the flip without a separate clear that could
        // drift out of step with the latch — the Change Alley dice-light shape.
        REVERSE_PENDING_LIGHT,

        NUM_LIGHTS
    };

} // namespace MonsoonIds

// ── NO EXPANDER MESSAGE PASSING IN THIS PLUGIN ───────────────────────────────
// Rack's Module::leftExpander/rightExpander producerMessage/consumerMessage pair is the
// documented way to talk to an expander, and this plugin DOES NOT USE IT. Not once: the
// only two mentions of that API in src/ were the comment this block replaces.
//
// It is double-buffered and flipped between process() calls, so every hop costs ONE
// SAMPLE of delay. This instrument chains deep -- Monsoon to a Sands host to a
// Distribution expander to a subpanel -- and a per-hop delay would smear anything
// phase-locked across the chain.
//
// What it does instead, everywhere: find the module and read its members directly inside
// process(), same sample, zero delay. leftExpander.module / rightExpander.module are the
// POINTERS, which carry no delay; it is only the message buffers that do. The expander
// walk (MonsoonExpanderManager) resolves the chain, the lookup memos cache the pointers
// behind a topology epoch, and readers take members straight off the resolved module --
// Monsoon.cpp:1885 reading the phase subpanel's store is the pattern.
//
// Two consequences worth knowing before you write an expander:
//   * A cached pointer can outlive the module it names. That is why onRemove bumps the
//     topology epoch, and why asModuleOrNull exists (MacroTierSurface.hpp) -- a null
//     surface reached through a stale or absent cache is the normal case, not an error.
//   * A fold band is more direct still: it has no expander relationship at all. It is a
//     widget inside the container, so it reads the container's module with no walk.
//
// There were two message structs here, MonsoonRightMessage and MonsoonLeftMessage, with
// a comment inviting you to "place data here that Monsoon needs to send to / receive
// from expanders". Both were defined and never referenced, by anything, ever. Deleted
// 2026-12-06: dead scaffolding is bad, but dead scaffolding that signposts the one
// mechanism the design rejects is worse.

// ------------------------------- Module --------------------------------------
struct SandsPhaseDistSubpanel;      // the §14 store's owner (CC_FIX_PHASE_STORE_ON_SUBPANEL:
                                    // the phase AUTHORING subpanel, self-contained) — a
                                    // pointer member below; Monsoon.cpp includes the full
                                    // header (that header includes THIS one — no cycle)
struct Monsoon : Module {
    ClockEngine clock;
    redDot::PhaseEngine phase;   // Mode E: CV1 phase ramp → pulse grid (forward+reverse)

    // ── THE PHASE-DISTORTION SOURCE (PHASE_DISTRIBUTION_SPEC §14, amended by
    // CC_FIX_PHASE_STORE_ON_SUBPANEL) ─────────────────────────────────────────────
    // The PhaseDistStore's owner is now the SandsPhaseDistSubpanel (the phase
    // AUTHORING surface — requiring IT is not a surprise; requiring the unrelated
    // Distribution expander was). Resolved at the Control tier by a rack-wide
    // first-found (lowest module id — deterministic under any module order) scan,
    // epoch-memoized (the lookup authority's law: event-driven re-resolution, never
    // polled). The model serves the WHOLE Monsoon network from ONE subpanel's store
    // ("several Monsoons may read the same parameter set"), so the segment walk is
    // the wrong tool here — a Monsoon in another segment must still find it.
    SandsPhaseDistSubpanel* phaseDistPanel_ = nullptr;
    // THE READER'S PER-BLOCK SNAPSHOT (the Task-1 mechanism's reader half): copied
    // ONCE per Control-tier tick from the store under its mutex, then read PER SAMPLE
    // by the Mode E path — engine-thread-private state, no lock on the hot path.
    // [0] = the phase tier's set, [1] = the subphase tier's. Defaults = identity.
    // (std::array — the array-guard's P-B form.)
    std::array<redDot::PhaseDistSet, 2> phaseDistSnap_ = {};
    // The identity flags, computed AT the snapshot (the Stage-1 gate's bypass: an
    // identity set — or no expander — takes the RAW path verbatim, bit-identical).
    std::array<bool, 2> phaseDistIdentity_ = {true, true};
    // THE PPQN-CELL HOLD (CC_FIX_PHASE_DISTORT_AT_PPQN, docs tip 9b900695): the
    // transform is evaluated ONCE PER PPQN CELL of the tier's input and held until
    // the next cell — [0] = the transport tier (the plain probe's llround on the
    // span grid), [1] = the subphase tier (the fine term's floor on the
    // region-relative grid). Between cells the engine reads the held value; the
    // display keeps its own video-rate evaluation and the two never cross. Reset on
    // the raw path (identity / CV3 unpatched) so a re-entry re-seeds.
    std::array<dotModular::PhaseDistCellHold, 2> phaseDistHold_ = {};
    // The dynamic-default latch (2N−1 / 2N applied ONCE on a fresh module): true in
    // the ctor, cleared by dataFromJson so a loaded patch keeps its authored picks.
    bool phaseSetsFresh_ = true;

    int cv1Mode = 0;
    // Global probability-CV-out config (read by the Sands visual expanders; they have
    // no menus of their own). Scale 0=0..1V,1=0..5V,2=0..10V; S&H vs continuous.
    int  probOutScale = 2;
    bool probOutSampleHold = true;
    // cv2Mode: CV2's role (mono) — a SINGLE radio (mutually exclusive; MODE_COLLAPSE_6_TO_3 §"CV2
    // role clash"). 0..4 = Big-5 modulation target (Note value / Variation / Legato / Rest / Accent);
    // 5 = "Quantiser in" (CV2 is the mono quantise-pitch input; q-mix quantises it, and CV2 does NOT
    // modulate). Default 5 — quantising is the headline; modulation users pick a 0..4 target.
    int cv2Mode = 5;

    // Assignable mod routing for the main-panel CV3 / GATE3 jacks (persisted).
    // CV3 adds to the selected continuous target; GATE3 rising edge fires the
    // selected action. Same target sets are offered (in full, attenuverted) on
    // the Raffles expander, and the contributions SUM.
    enum Cv3Target  { CV3_RHYTHM_SLEW=0, CV3_MELODY_SLEW, CV3_RHYTHM_MIX, CV3_MELODY_MIX, CV3_NUM_TARGETS };
    enum Gate3Target{ G3_REDICE_R=0, G3_REDICE_M, G3_REDICE_Q,
                      G3_LIVESTATIC_R, G3_LIVESTATIC_M, G3_LIVESTATIC_Q,
                      G3_RESEED_RESTART, G3_NUM_TARGETS };
    int  cv3Target   = CV3_RHYTHM_SLEW;
    int  gate3Target = G3_REDICE_R;
    dsp::SchmittTrigger gate3Trig;   // rising-edge detect for GATE3 actions
    // REVERSE MODE (CC_PROMPT_CLOCK_GATE_REVERSE): two arming sources, one pending flip.
    // Both call engine.armReverse(!engine.reverseActive()), which is naturally idempotent —
    // pressing twice before the phrase wrap stages the same value twice, so it is one flip
    // (the Change Alley TRUE-REV rule). Whether a second press should CANCEL instead is an
    // open ruling, flagged in the prompt; cancelling would be armReverse(reverseActive()).
    // ── ARMING GATES: one scan, one place, before the advance ────────────────────────────
    // gate4Trig and rafflesGateTrig are GONE, replaced by ArmingJack state fed by
    // scanArmingGates(). They used to be detected in two places at two rates on two sides of
    // mc.executeMode, so a gate arriving on the sample a phrase wrapped landed on THAT wrap
    // from G4 and waited a whole phrase from Raffles. See dsp/ArmingGateScan.hpp.
    //
    // THE RATE IS ONE LINE. Control (~1500 Hz, SR-independent) is the trial setting: it costs
    // ~1/32 of a per-sample scan and cannot see a gate narrower than ~0.67 ms. Change this to
    // Rate::Sample to buy that back -- nothing else needs touching, and the counters mean the
    // consumers do not care which it is. (Rodney 2026-12-15: try Control, revert if it bites.)
    static constexpr redDot::Rate kArmingScanRate = redDot::Rate::Control;

    redDot::ArmingJack armG4_;                           // the G4 reverse arm
    uint8_t            armG4Seen_ = 0;
    std::array<redDot::ArmingJack, 11> armRaffles_{};    // Raffles's 11 die-action gates
    std::array<uint8_t, 11>           armRafflesSeen_{};

    // The MACRO TIER's direction gate-mod jacks: 7 lanes + the voice row. Reached through
    // MacroTierSurface, so the same scan covers the standalone panel and a fold container
    // hosting the same tier -- only the host knows whether lane 3's jack is its own input 31 or
    // a slice of a port union. The state lives HERE rather than on the panel because there is
    // one Macro tier per Monsoon whichever placement hosts it, and a fold band is a widget with
    // no module of its own to hang state on.
    std::array<redDot::ArmingJack, dotModular::SandsGrid::POLY_LANES> armMacroDir_{};
    std::array<uint8_t, dotModular::SandsGrid::POLY_LANES>            armMacroDirSeen_{};
    redDot::ArmingJack armMacroVlorDir_;
    uint8_t            armMacroVlorDirSeen_ = 0;
    dsp::BooleanTrigger reverseBtn;  // the panel REV button (a button, not a gate — not scanned)

    // Scan every arming jack into its counters. Called ONCE per process(), at function scope
    // before the transport block, so a gate arms while stopped too (it simply stages until a
    // phrase wraps). Consumption is immediate for these two, whose consumers sit beside the
    // scan; East's is at frame rate, which is why the counters exist.
    void scanArmingGates();
    // Per-voice "sounding this gate cycle" latch (Mode B poly gate-width follow).  Latched from
    // voices[i].gs.gateHeld right after executePolyVoices runs (onset/landing/rest decision — in
    // Mode B holdRemain is nullified so there is no MidNote, every shouldExecute carries a real
    // decision).  Held between onsets and ANDed with the mono gate envelope (IMPL 2b) so a poly
    // voice's gate WIDTH follows Gate 1 / ghost like the mono gate, not a 1-step internal hold.
    bool polyVoiceActive[16] = {};
    // Per-sample memory of Gate 1's Schmitt level (TRUE-mode legato: holds the gate for 1 sample
    // after the fall so an overlap / <=1-sample gap ties; a >=2-sample gap drops it -> fresh).
    // Edge-timed (reset while HIGH) => direction-agnostic / reverse-safe. No ms timer.
    bool prevGate1SchmittHigh = false;
    // Which dice the LIVE mode drives, per lane: false=main (promote, A walks),
    // true=trial (anchored A, endless variations on a theme). Persisted.

    // ── Shared die-action vocabulary ─────────────────────────────────────────
    // One definition of "what each die-action does", fired by G3 (menu-routed)
    // AND by Raffles's dedicated gates (and any future source). DRY: add an
    // action here and every gate source can use it.
    enum DieAction {
        DA_NONE = -1,                        // sentinel: an inert gate (fires no action)
        DA_REDICE_R = 0, DA_REDICE_M, DA_REDICE_Q,
        DA_LIVESTATIC_R, DA_LIVESTATIC_M, DA_LIVESTATIC_Q,    // toggle live<->static (rhythm/melody/qmix mode)
        DA_RESEED_RESTART,
        DA_LASTDICE_R, DA_LASTDICE_M, DA_LASTDICE_Q,        // step index opposite to dice
        DA_NUM
    };
    void fireDieAction(int a);   // defined in Monsoon.cpp

    // ── Raffles gate → DieAction map (SoT, LaneMapping-style) ────────────────────────────────
    // Indexed by gate slot i = (RAFFLES_GATE_REDICE_R+i). Trial/LiveSrc removed; Q added (R/M/Q
    // triples). RESEED_ROLL inert (reseed-on-roll removed; reseed lives on RESET).
    static constexpr int kRafflesGateAction[11] = {
        /* 0  REDICE_R       */ DA_REDICE_R,
        /* 1  REDICE_M       */ DA_REDICE_M,
        /* 2  REDICE_Q       */ DA_REDICE_Q,
        /* 3  LIVESTATIC_R   */ DA_LIVESTATIC_R,
        /* 4  LIVESTATIC_M   */ DA_LIVESTATIC_M,
        /* 5  LIVESTATIC_Q   */ DA_LIVESTATIC_Q,
        /* 6  RESEED_ROLL    */ DA_NONE,
        /* 7  RESEED_RESTART */ DA_RESEED_RESTART,
        /* 8  LASTDICE_R     */ DA_LASTDICE_R,
        /* 9  LASTDICE_M     */ DA_LASTDICE_M,
        /* 10 LASTDICE_Q     */ DA_LASTDICE_Q,
    };
    static_assert((int)MonsoonIds::NUM_RAFFLES_INPUTS - (int)MonsoonIds::RAFFLES_GATE_REDICE_R == 11,
                  "kRafflesGateAction length must equal the Raffles gate count");
    static_assert(kRafflesGateAction[0] == DA_REDICE_R && kRafflesGateAction[1] == DA_REDICE_M,
                  "Raffles REDICE gates must map to DA_REDICE_R/M");
    static_assert(kRafflesGateAction[7] == DA_RESEED_RESTART,
                  "Raffles RESEED_RESTART gate must map to DA_RESEED_RESTART");
    int gate1Assign = 0;
    int gate2Assign = 1;
    bool invertMuteLogic = false;
    bool restartOnUnmute = false;
    // Reseed policy (entropy housekeeping; context-menu, not panel — reseeding is
    // (fresh entropy / SEED CV) while keeping the A/B morph. TRIAL rolls never
    // reseed (auditioning stays controlled). reseedOnRestart: a restart reseeds
    // for a fresh pattern instead of replaying the held one.
    bool pendingRegenB   = false;   // set by load: regenerate candidate B post-seed (Option 3)
    bool reseedOnRestart = false;

    // Shared Change Alley (CA_SHARED_EXPANDER_BUILD.md): which CA V2 this Monsoon binds to.
    //   0 = Auto (nearest CA either-side, the historical adjacency behaviour);
    //   >0 = the CA whose pairId matches, ANYWHERE in the rack (cross-row sharing).
    // The ExpanderManager applies this as a discovery override after the adjacency walk. Persisted.
    int followCA = 0;

    // ── Host identity (CONNECTION_MODEL_SPEC.md §2, node-anchored) ────────────────────────────────
    // Each Monsoon owns a small pairId (1..8), lowest-unused, persisted, stable across reload — the
    // SAME scheme as Intertropical/CA (assignPairIdT on Monsoon). Bound expanders DISPLAY this via
    // pairColour(pairId); the Monsoon owns identity, they inherit it. The colour+number badge only
    // renders when 2+ Monsoons exist (§4/Q6); single-Monsoon rigs show a plain connect dot.
    //   pairId == 0 → NOT participating: either not yet assigned, OR the 8-cap was hit (a 9th Monsoon
    //   may be placed but gets no colour/slot and NEVER reuses colour 1 — §14 8-cap ↔ 8-palette lock).
    // Assigned lazily in updateExpanderPointers() (control rate; NOT ctor — getModuleIds re-lock).
    int  pairId = 0;
    bool pairChecked = false;   // one-shot clash-scan latch (mirrors Intertropical::pairChecked); runtime only
    // The lookup-authority epoch cache (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START):
    // updateExpanderPointers() re-runs only when the topology generation moved (an
    // onExpanderChange fired somewhere — the multi-hop fan-out; see
    // ui/ModuleLookupCore.hpp). Runtime only.
    uint64_t lookupEpoch_ = 0;
    // Hard cap: 8 connection-participating Monsoons = the 8-hue pairColour palette, so colour is a
    // COMPLETE unique identifier (never wraps). Locked to the palette width in IntertropicalPairing.hpp.
    static constexpr int kMaxParticipatingMonsoons = 8;

    // ── Tuning delegation (Sikit Phase 1, MICRO_TUNING_INTEGRATION_PLAN §F) ──────────────────────
    // The shared TuningTable lives on the engine (engine.pe.tuning). A tuning-authoring expander
    // (Sikit now; a Micro later) may CLAIM the role of tuning source and publish cents[] into it.
    // One claimant per Monsoon (first found wins); losers grey their ConnectMark and don't write.
    // Discovery lives in the control-rate expander scan (updateExpanderPointers); this pointer is the
    // resolved claimant (nullptr = none, table holds the equal-division 12-TET default). Runtime only.
    rack::Module* tuningSourceExpander_ = nullptr;

    // The engine's shared tuning table — read by all pitch generation, written (cents only) by the
    // claimed source. weight[] stays with Monsoon's scale system in Phase 1 (Sikit never writes it).
    dotModular::TuningTable& getTuningTable() { return engine.pe.tuning; }

    // Which expander is the current tuning source (for ConnectMark grey/bright + single-writer).
    rack::Module* getTuningSourceExpander() const { return tuningSourceExpander_; }

    // A source asks "am I the claimant?" — true iff it is THE resolved tuning source. The resolution
    // (first-found) happens in updateExpanderPointers; this is a pure query, so it is process-order
    // safe (no race on who calls first). Returns false when m is null or not the claimant.
    bool claimAsTuningSource(const rack::Module* m) const {
        return m && tuningSourceExpander_ == m;
    }

    // Revert the tuning table to the built-in equal-division 12-TET default (called when the source
    // detaches / no claimant present). Restores the byte-identical fast path (isDefault12TET=true).
    void revertTuningToDefault() { engine.pe.tuning.resetToEqual12TET(); }

    int lastModeSelect = -1;
    int lightTheme = 0; // 0 = Dark, 1 = Light. Using int to match PeranakanLatticePanel expectations.
    // SEND VOICE persistence (CC_FIX_SEND_VOICE_FROM_MACRO): the MACRO strip's voice-tab
    // selection, stored as a VOICE NUMBER 1..16 (1 = V1 mono). The Macro visual WRITES it
    // on tab change and READS it on init (re-selects the tab + publishes
    // PatternEngine::setSendVoice so the send subpanel reopens on the same voice).
    // Saved/loaded under the key "macroViewVoice"; absent key ⟹ V1 (the default here).
    int macroViewVoice = 1;
    // THE ONE WRITER of that field (lint_send_voice_one_home.py pins it). macroViewVoice and
    // PatternEngine::sendVoice_ are two homes for ONE selection: the field persists it, and
    // every sends knob resolves its slot LIVE from sendVoice_ (the send subpanel's
    // slotLiveFrom -> getMacroSend/getDistSend). Write the field alone and the knobs stay on
    // whatever voice sendVoice_ already held.
    //
    // That is what a fold did. The publish lived in two places inside
    // StraitsSandsMacroVisualWidget::step(), and a fold never builds that widget -- a band is a
    // widget in the container, so there is no standalone step() to run. sendVoice_ stayed on
    // the mono slot for the life of the patch, so every LOR/spread send AND every distribution
    // send knob read and wrote VOICE 1's row whatever voice tab was up: the knobs did not
    // follow the tab, and voice 1's row absorbed every knob move while V2..V16 kept the 1.0
    // identity default. A fold is a container around these panels, not a reimplementation of
    // them, so the publish belongs in shared code rather than in one panel's step().
    //
    // v is a VOICE NUMBER 1..16 and is clamped here, so callers may pass a raw tab+1.
    void setMacroViewVoice(int v) {
        const int voice = std::max(1, std::min(v, 16));
        macroViewVoice = voice;
        engine.pe.setSendVoice(dotModular::VoiceResolver::slot(voice));
    }
    // EAST'S voice-tab selection, the same thing one panel over, stored as a VOICE NUMBER
    // 1..16 (1 = V1 mono). Saved under "eastViewVoice"; absent key => V1.
    //
    // WHY IT HAS TO BE HERE AND NOT ON THE WIDGET, which is where East's own `selectedVoice`
    // still lives: East's knobs are PER-VOICE (getMacroAtten(slot, ...), ownerIsEast(slot, ...)),
    // unlike Macro's, whose globals need no slot at all. A band's store-backed setter resolves
    // its value at call time and may be replayed by Rack's history, so it cannot capture a
    // widget pointer -- it has to read the selection from somewhere that outlives the call.
    // The standalone gets away with a widget member because its setters are the widget's own.
    int eastViewVoice = 1;
    // Single source of truth for the spread interpolation target mode (context
    // menu lives on Monsoon). false = Average Poly (mono + active poly average);
    // true = Mono Draw (target the raw mono draw; mono strand becomes a fixed
    // anchor). Replaces the old per-visual interpUseMono flags on East/Macro.

    // Modulation-visualisation (mod arc) enables, grouped by surface. All default
    // on; toggled via the Monsoon "Modulation arcs" context submenu. Each arc's
    // isActive is gated by the relevant flag (read directly here, or via
    // findMonsoonEitherSide from the expander widgets).
    bool modVizMonsoonMelody = true;  // the 12 semitone + 2 octave pitch sliders (Interchange)
    bool modVizMonsoonOther  = true;  // big-6 knobs + slew/mix (Junction/CV2/CV3/Raffles)
    bool modVizEast          = true;  // Straits East per-voice rest + spread arcs
    bool modVizWest          = true;  // Straits West per-voice rest arcs
    bool modVizMacro         = true;  // Macro spread arcs
    bool modVizMono          = true;  // Mono Sands spread arcs
    bool modVizChangeAlley   = true;  // Change Alley V2 grain/step poly arcs
    MonsoonExpanderManager expanderManager;

    // Modulation-visualisation snapshot. Published once per process() from the
    // ParameterManager effective-value getters; read by the knob/slider widgets
    // on the UI thread to draw a live "set → modulated" indicator (only when the
    // control is actually being modulated). Values are NORMALISED 0..1 so a widget
    // can compare directly to its knob's normalised position. Stale-by-one-frame
    // is harmless for a visual. Extend this struct as more controls are covered
    // (slew/mix/bpm/global len-off/pitch/per-voice rest).
    struct ModViz {
        // Big-6 effective values, normalised 0..1 (NOTE_VALUE is /8).
        float noteValue = 0.f, variation = 0.f, legato = 0.f, rest = 0.f, accent = 0.f;
        float qmixLevel = 0.f;  // the q-mix THRESHOLD knob, native 0..1 (Junction row 5)
        bool  active = false;   // any big-6 modulation source present this frame
        // Slew + mix effective values, normalised 0..1 (all native 0..1).
        // Modulated via CV3 (cv3Offsets). activeCv3 gates their arcs.
        float rhythmSlew = 0.f, melodySlew = 0.f, rhythmMix = 0.f, melodyMix = 0.f;
        float qmixSlew = 0.f, qmixMix = 0.f;   // Task 4 (QMIX slew/mix)
        bool  activeCv3 = false;
        // Pitch sliders: 12 semitone (0..1) + octave lo/hi (normalised /8).
        // Modulated via the Interchange expander CV (+ CV1 for octaves).
        float semitone[12] = {0.f};
        float octaveLo = 0.f, octaveHi = 0.f;
        bool  activePitch = false;
        // Per-lane modulation flags (0=note,1=variation,2=legato,3=rest,4=accent);
        // and per-lane CV3 flags (0=rhythmSlew,1=melodySlew,2=rhythmMix,3=melodyMix).
        // Each arc gates on ITS OWN lane so an unmodulated knob never draws even when
        // a sibling lane is modulated. Kept at struct END to avoid shifting the
        // offsets of the fields above (ABI hygiene for incremental builds).
        // The Junction expander's CV targets: NOTEVAL, VARIATION, LEGATO, REST, ACCENT.
        // Five because Junction_panel_dark.svg carries five CV jacks and no QMIX one.
        // NOT the Sands poly lanes, which are seven on both Macro and East.
        bool  big6Lane[6] = {false,false,false,false,false,false};   // 5 = q-mix level
        // The CV3 AXES, not lanes: R slew(0), M slew(1), R mix(2), M mix(3), Q slew(4),
        // Q mix(5) -- the same order as ParameterManager::cv3Offsets, which is [6] and
        // whose cv3LaneModulated() bounds at 5. This was [5] with the comment "5 poly
        // lanes: REST/MEL/OCT/ACC/QMIX", wrong in both the space and the count: Q mix had
        // an offset the arc could never show, because the copy loop in Monsoon.cpp stopped
        // at 5 and there was no sixth flag to copy into.
        bool  cv3Lane[6]  = {false,false,false,false,false,false};
        // Per-lane pitch flags: 0..11 = semitones, 12 = octaveLo, 13 = octaveHi.
        bool  pitchLane[14] = {false};
    } modViz;
    // (lightDivider + controlDivider DELETED — CC_PROMPT_RATE_MANAGER_START, S7: their
    //  SR-aware divisions live INSIDE the RateManager (setSampleRate/tickClocks — the
    //  controlDivider pattern generalized); the raw members cannot be .process()'d.
    //  Deletion IS the compile-time enforcement.)
    // RATE MANAGER (CC_PROMPT_RATE_MANAGER_START): the compute-rate authority — producers
    // DECLARE (rate, fingerprint, work) and the manager owns dispatch. Stage 0: the Control
    // tier is fed by the controlDivider edge (pure wrapper, behaviour-identical); the Macro
    // sync-population is its first producer. The raw dividers are DELETED at the end of the
    // migration — deletion is the enforcement.
    redDot::RateManager rateManager;

    SequencerEngine engine;

    // ── EditorState: per-voice-per-lane editor storage formerly held in MonsoonIds param
    //    ranges (see NUM_PARAMS_MIGRATION.md). Moved OUT of params[] because every configParam
    //    is exported to the DAW host, and ~828 of them overflowed the host pool so NO Monsoon-
    //    family param appeared in Bitwig. These are bus-addressable: expanders reach them via
    //    the Monsoon* they already hold, through the accessors below. Persisted in
    //    dataToJson/dataFromJson (params[] auto-saved; plain fields do not).
    //    PILOT: LANE_DIR only (96). Remaining ranges (MACRO*, VARLEG*) migrate next.
    struct EditorState {
        // laneDir: per voiceSlot x lane, index = v*7 + lane — the SAME axis as spread[112],
        // and the same 16 x 7 shape. v = voiceSlot (row 0 = V1, rows 1..15 = V2..V16, see
        // kMonoLaneDirRow); lane = 0..6 over dotModular::NUM_STRANDS.
        //
        // WAS float[96] WITH STRIDE v*6 (fixed 2026-12-01, CA8). NUM_STRANDS went 6 -> 7 and
        // this store never followed, so getLaneDir(v, 6) — LEGATO — resolved to [(v+1)*6], the
        // NEXT voice's lane-0 cell, and at v=15 to [96]: one past the end of the array. The call
        // sites guard the voice index and not the lane, so that was a reachable overrun.
        // It was the last of sixteen per-lane editor stores still off the 7-lane axis.
        // Old patches are re-indexed on load (MonsoonPersistenceManager): lanes 0..5 carry over,
        // lane 6 resets to Forward, because the old lane-6 cell held another voice's data and was
        // never validly its own.
        float laneDir[redDot::laneDir::kSize] = {0};   // 112 — 16 slots x 7 lanes
        // (varlegDeleg DELETED 2026-11-30.) It was the VAR/LEG position-delegation toggle:
        // 30 floats, v*2 + lane, the only array with no mono slice. Its UI handler had been
        // unreachable for some time (POLY_LANES == 7, so the `lane >= POLY_LANES` arm that
        // wrote it never ran), and the engine flag it fed is gone — VAR/LEG read their own
        // position always, like the other five lanes. Old patches carrying editorVarlegDeleg
        // still load; the key is read and ignored.
        // varlegAtten RETIRED: VAR/LEG CV-depth now lives in the UNIFIED macroAtten store
        // (lanes 5/6, index v*28 + lane*4 + col) — see getMacroAtten/setMacroAtten. The
        // separate VAR/LEG atten path was a relic of the "VAR/LEG are mono-only, no spread"
        // era; the sands consolidation (POLY_LANES=7) ends it.
        // eastOwns: owner per lane, 7 lanes (MEL/OCT/QMIX/REST/ACC/VAR/LEG), 16 voiceSlot
        //   rows. index = v*7 + lane — the SAME VoiceResolver::voiceSlot convention as
        //   lorBase/spread/macroSend/macroAtten. Row 0 = V1/mono via kMonoMacroOwnRow
        //   (getMonoMacroOwn/setMonoMacroOwn are DELETED; the old poly-bank v*5+lane
        //   indexing is gone with them).
        // BOOLEAN MODEL (Rodney, 2026-10-22): the store IS the boolean — true = EAST owns
        //   the (voice,lane), false = Macro owns (delegated to the shared base). Written by
        //   the East owner menu / OwnerCell via setOwnerEast, read via ownerIsEast. NO
        //   threshold exists anywhere in the derivation chain: the old `float macroOwn[112]`
        //   + `> 0.5f` reads are GONE (the field was NAMED after the wrong side — 1.0 meant
        //   EAST owns — the "weird boolean" polarity trap this model kills). Patch JSON is
        //   boolean too (key "editorEastOwns"); patch compatibility with the old float
        //   array is explicitly NOT kept (Rodney).
        bool eastOwns[112] = {};   // 16 × 7; default false = Macro-owned while Macro attached
        // macroSend: Macro-CV blend send per (v=0..15)×lane×item(0..3). index=(v*7+lane)*4+item.
        // CONVENTION: VoiceResolver::voiceSlot (mono = slot 0). Verified against call sites.
        float macroSend[448] = {0};  // 16 × 7 lanes × 4 items (SANDS CONSOLIDATION Step 1)
        // macroTap: PER-VOICE PRE/POST send-tap per (v=0..15)×lane×kind. index=(v*7+lane)*2+kind
        // (kind 0 = LOR items 0-2, 1 = spread item 3) — MacroTapBank's stride, mirroring
        // macroSend's shape/conventions. The per-voice fix for the P9b global-tap regression:
        // the send is per-voice, so the tap must be too (a global tap forces every receiving
        // voice onto one PRE/POST choice). Default 1.0 = POST (set in the Monsoon ctor);
        // globalTap[14] below is the Macro-panel delegation default. See
        // CC_PROMPT_per_voice_send_tap.md.
        float macroTap[224] = {0};  // 16 × 7 lanes × 2 kinds (MacroTapBank::N)
        // macroAtten: atten depth per (v=0..15)×(lane*4+col, 28 wide). index = v*28 + lane*4+col.
        // CONVENTION: VoiceResolver::voiceSlot (mono = slot 0). Verified against call sites.
        // SANDS CONSOLIDATION Step 2: now 7 poly lanes (REST/MEL/OCT/ACC/QMIX/VAR/LEG) × 4 cols
        // = 28 wide × 16 voice-slots = 448. Was 320 (5 lanes) — getMacroAtten already read with
        // a v*28 stride (7 lanes) into the 320-element array, so it was OOB for voice-slot ≥ 12
        // and the get/set strides disagreed (get v*28 vs set v*20). Both fixed here: array 448,
        // BOTH strides v*28. VAR/LEG (lanes 5/6) now share this store with the 5 core lanes.
        float macroAtten[448] = {0}; // 16 × 7 lanes × 4 cols
        // Unified per-voice LOR base store (Stage 1 of the MVC unification). Indexed by
        // voiceSlot (0 = V1/mono, 1..15 = V2..V16) × bank (0=REST/DNA 1=MEL 2=OCT 3=ACC
        // 4=VAR 5=LEG) × (0=len 1=off 2=rot). This is the SINGLE home for every voice's
        // editable LOR base, replacing the per-voice East params (POLY_*_VOICE_1_LEN) and the
        // old V1-only eastV1Lor. Identity-initialised (len=16) in the Monsoon constructor.
        float lorBase[336] = {0};     // 16 slots × 7 banks × 3 (MONO_LANES=7: MEL/OCT/REST/ACC/QMIX/VAR/LEG)
        // Unified per-voice SPREAD store (Stage 1b). Same slot convention as lorBase
        // (0 = V1/mono, 1..15 = V2..V16) × lane 0..6 (7 poly lanes incl VAR/LEG — SANDS CONSOLIDATION Step 1).
        // Zero-init = no spread, matching the old configParam default.
        // Replaces the per-voice interp params AND the old V1-only eastV1Spread. V1 is slot 0.
        float spread[112] = {0};      // 16 slots × 7 poly lanes (SANDS CONSOLIDATION Step 1)
        // Spread target mode per poly lane. 0=Anchor V1 (default), 1=Follow CA.
        // Single source of truth on the Monsoon, mirrored to the engine — never per-visual
        // flags (that diverged last time). Persisted in JSON. See SPREAD_TARGET_MODES.md.
        uint8_t spreadTargetMode[7] = {0,0,0,0,0,0,0};
        // Per-mode defaults (rho landmark: -1/0/+1) per lane. When a mode is switched and
        // applyDefaultOnModeChange is ON, the lane's spread amounts (all 16 voices) are set to this.
        // Two per lane: [lane*2 + mode]. mode 0=Anchor V1 (default 0), 1=Follow CA (default +1=1.f).
        float spreadDefault[14] = {0, 1.f, 0, 1.f, 0, 1.f, 0, 1.f, 0, 1.f, 0, 1.f, 0, 1.f};
        // Apply default on mode change toggle, per lane. Default ON (so enabling follow-CA inits
        // spread to +1, preserving "pins take effect" feel).
        bool spreadApplyOnModeChange[7] = {true, true, true, true, true, true, true};

        // ── GLOBAL slice (MVC_UNIFICATION step 1) ────────────────────────────────────
        // Macro's scope. Previously these lived in Macro's params[] and the engine read
        // them off the module directly — i.e. for global scope the VIEW was the MODEL,
        // the one real MVC break. They now live here, so Macro is a view like East/Mono.
        // SANDS CONSOLIDATION Step 1: 7 poly lanes (REST/MEL/OCT/ACC/QMIX/VAR/LEG, engine order).
        // (CC_PROMPT_MACRO_LANE_LOR_AUTHORITY §3) the length item (c=0) of every lane seeds
        // to kDefaultPatternLen (16), NOT 0 — the ONE fresh-state default, matching the
        // engine's per-voice rows and SandsLaneWindowCore. A 0 seed read back as a length of
        // 1 through the new effectiveMacroLaneLor (lorRowClamp_ floors L at 1); 16 is the
        // classic fresh pattern. off/rot stay 0. (lane*3 + c, c: 0=len 1=off 2=rot.)
        float globalLor[21]    = {16,0,0, 16,0,0, 16,0,0, 16,0,0, 16,0,0, 16,0,0, 16,0,0};   // 7 poly lanes × 3
        float globalSpread[7]  = {0};   // 7 poly lanes
        float globalAtten[28]  = {0};   // 7 poly lanes × 4 cols (lane*4 + col, col 0..2 = LOR items, 3 = spread)
        float globalTap[14]    = {0};   // 7 poly lanes × 2 (lane*2 + (0 = LOR tap, 1 = spread tap))
        float globalDir[7]     = {0};   // 7 poly lanes

        //  MONO slice (MVC step 1: Mono Sands de-param)
        // Mono Sands' per-module CV attenuverters, in ONE array like Macro's globalAtten:
        // 7 lanes x 4 cols where cols 0..2 are the LOR attens (len/off/rot) and col 3 is the
        // spread atten (meaningful only on the 5 spread lanes REST/MEL/QMIX/OCT/ACC; unused on
        // VAR/LEG). Lane order is EDITOR (MEL/OCT/REST/ACC/QMIX/VAR/LEG), matching attenId. Unlike
        // LOR and spread (which reuse the unified lorBase[0]/spread[0] mono slot), the attens
        // had NO store -- the engine read them straight from params. This is their home.
        float monoAtten[28]    = {0};   // 7 mono lanes × 4 cols (lane*4 + col, col 0..2 = LOR items, 3 = spread)
        // Mono V1 ownership per poly lane (MEL/OCT/REST/ACC): 0 = Macro owns V1's base for
        // this lane, 1 = Mono owns it. Was a param (ownerDispId), cross-read by Macro.
        float monoOwner[7]     = {1,1,1,1,1,1,1};  // 7 poly lanes (SANDS CONSOLIDATION Step 1; default: Mono owns)

        // Warp-F bank (CC_PROMPT_02): per-voice-per-lane warp curve + depth — flat like
        // spread[112], same stride — plus Macro's global default (the delegation source)
        // and the set-time drawn-curve pool. Default-constructed = all IdentityWarp with
        // w=0 (no warp; old patches unchanged). NO mirror/engine wiring yet (CC_PROMPT_03).
        // Kept at struct END (ABI hygiene — see the modViz note above).
        dotModular::WarpBank warp;
        // The SUBGATE TIER bank (SubgateKnobs — CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC
        // on its STRAITS home per Rodney: the knobs' PANEL surface is the NEW Straits
        // expander base + its new subpanels — never the distribution expander): the
        // authored three-way sources per (voice, subgate level, decision) + the
        // audio-thread mod-delta planes. NO MONSOON PANEL CHANGE — the globals live
        // on the Straits subgate BASE's store-backed knobs (cross-voice role), the
        // per-voice knobs on its SUBPANELS (touch = claim); Monsoon only HOLDS the
        // store the Straits surfaces address and the engine consumes (the
        // EditorState law: bus-addressable via the accessors below). Defaults =
        // follow main = byte-identical (the bank ctor). Kept at struct END (the
        // same ABI-hygiene note as warp).
        dotModular::SubgateKnobs::SubgateBank subgate;
        // The QMIX-OCTAVE tier bank (QmixOctave — CC_PROMPT_QMIX_OCTAVE +
        // QMIX_OCTAVE_PLAN.md Stages 2-3, the SubgateKnobs pattern minus the axes the
        // octave decision lacks): the authored octave-threshold sources per voice —
        // the GLOBAL knob (the Straits base's store-backed Qmix-octave knob), the
        // FOLLOW-DEGREE switch (default: the octave threshold IS the voice's degree
        // qmix level — "follow main qmix poly voice subpanel for both pitch and
        // octave", today's behaviour), the OWN per-voice cells (the qmix-octave
        // SUBPANEL's knobs, touch = claim — the most-flexible end state: per voice
        // separate qmix probability for pitch-within-octave AND octave). NO MONSOON
        // PANEL CHANGE — Monsoon only HOLDS the store the Straits surfaces address
        // and the ModeController consumes into voices[].qmixOctLevel (the same
        // EditorState law as subgate). NO delta planes (the spec asks a knob; the
        // subgate panels carry none post-merge — modulation is Causeway, not in
        // scope), hence no watchdog/heartbeat machinery. Defaults = follow-degree =
        // byte-identical (the bank ctor). Kept at struct END (the same ABI-hygiene
        // note as warp/subgate).
        dotModular::QmixOctave::Bank qmixOctave;
        // The UNIFIED ADDRESSING voice-range authoring rows (Stage 2b —
        // CC_PROMPT_UNIFIED_ADDRESSING_SPEC on feat/unified-addressing): the Macro
        // (GLOBAL) voice range + the per-voice East rows, the SAME float-store
        // discipline as globalLor above — bounds-guarded accessors, persisted by
        // MonsoonPersistenceManager, pushed to the engine's voiceLorStore_ once per
        // control block (pushVoiceLorEditor). Row item order {L,O,R} = the engine's
        // LOR_LEN/LOR_OFF/LOR_ROT. Dir 0..3 = the LaneDir order (Fwd/Rev/Pend/PingPong).
        // Identity defaults (16/0/0, dir 0, follow-Macro) are byte-neutral: the push
        // lands on the store reset() seeded and the pass-through branch holds — old
        // patches (no persisted keys) play exactly as before. Kept at struct END
        // (the same ABI-hygiene note as warp/subgate).
        float voiceLorMacro[3]        = {(float)dotModular::kPatternLengthCap, 0.f, 0.f};  // the GLOBAL voice range L/O/R (Macro tier) — (bug 23) identity = the FULL voice window (the cap)
        float voiceLorMacroDir        = 0.f;                // Macro tier direction (LaneDir order)
        float voiceLorEast[48]        = {(float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f,
                                         (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f,
                                         (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f,
                                         (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f, (float)dotModular::kPatternLengthCap,0.f,0.f}; // 16 voices x {L,O,R} — (bug 23) identity rows seed the FULL window (the cap)
        float voiceLorEastDir[16]     = {};                 // per-voice direction (LaneDir order)
        float voiceLorLocalEast[16]   = {};                 // 0 = follow Macro (default), !=0 = own East row
        // (B) VOICE-LOR PARITY: the L/O/R CV-depth rows (the lanes' macroAtten law, one
        // axis over — NO spread/warp cols: the voice LOR has neither). Macro[3] is the
        // GLOBAL depth (the Macro panel's 3 mono jacks); East[48] is per voice (the East
        // panel's 3 poly jacks, channel == voiceSlot). Depth 0 = the pushed base stands
        // (byte-neutral default). Item order {L,O,R}, the same as the LOR rows.
        float voiceLorAttenMacro[3]   = {};                 // the Macro jacks' L/O/R depths
        float voiceLorAttenEast[48]   = {};                 // 16 voices x {L,O,R} depths

        // ── UNIFIED ADDRESSING Stage 4: the OUTPUT-MASK rows (the ONE output layer) ──
        // The same Macro/East delegation split as the voice-LOR rows: the MACRO tier
        // is the GLOBAL mask (all voices), the EAST rows are per-voice;
        // maskLocalEastMask[v] picks (0 = follow Macro, the default). Kind: 0 = CYCLE
        // (the all-on degenerate mask — today's behaviour, the DEFAULT), 1 = DYNAMIC
        // (the range-as-mask, derived from the row's O/L = absolute-1), 2 = PAINTED
        // (the fixed-rotatable pattern, STATIC: fixed to absolute global steps —
        // follow-R retired 2026-11-21 and removed entirely 2026-12-08).
        // Patterns are the DECIDED uint64 play masks, LENGTH-MASKED on the frame RING
        // (dotModular::kMaskLenMask — the STEPS_32 Stage 2a integer representation; bit c
        // = phrase step c+1 plays; the ring's all-on = the default). The old float
        // storage (a 16-bit integer in a float) is GONE — a mask above 16 bits does not
        // round-trip a float's 24-bit mantissa (the float-precision wall the DECIDED
        // block names); persistence moved to fresh integer keys (MonsoonPersistenceManager).
        // CYCLE (0) is the base default (the corrected model: "Cycle (default = as if
        // no mask)" — the read cycles within the LOR, no output gate); ABS1 (1) is a
        // CHOICE (the read runs the full phrase; the output plays the LOR window
        // only); the OVERLAY engages by PAINTING (kind 2 = cycle + overlay). The old
        // RANGE-driven default (decision 1) is superseded by the corrected model.
        // Saved patches load their own kinds verbatim. Kept at struct END (ABI hygiene).
        float maskMacroKind        = 0.f;     // CYCLE (the corrected model's default base)
        uint64_t maskMacroPatternBits = dotModular::kMaskLenMask;
        float maskEastKind[16]         = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0};   // per-voice kind (CYCLE default)
        uint64_t maskEastPatternBits[16] = {dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,
                                            dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,
                                            dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,
                                            dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask,dotModular::kMaskLenMask};
        float maskLocalEastMask[16]    = {};   // 0 = follow the MACRO mask (default)
    } editor;

    // Unified LOR base accessors. slot = voiceSlot (0 = V1/mono), bank 0..6, c 0..2.
    float getLorBase(int slot, int bank, int c) const { return editor.lorBase[slot*21 + bank*3 + c]; }
    void  setLorBase(int slot, int bank, int c, float x) { editor.lorBase[slot*21 + bank*3 + c] = x; }
    // Unified spread accessors. slot = voiceSlot (0 = V1/mono), lane 0..3.
    // ── GLOBAL slice accessors (Macro's scope) ──────────────────────────────────────
    // lane 0..3 = REST/MELODY/OCTAVE/ACCENT. Bounds-guarded: a bad lane returns 0 rather
    // than reading past the array (these are read on the audio thread every cycle).
    static bool gLaneOk(int lane) { return lane >= 0 && lane < 7; }  // 7 poly lanes (SANDS CONSOLIDATION Step 1)
    float getGlobalLor(int lane, int c) const {
        return (gLaneOk(lane) && c >= 0 && c < 3) ? editor.globalLor[lane*3 + c] : 0.f; }
    void  setGlobalLor(int lane, int c, float x) {
        if (gLaneOk(lane) && c >= 0 && c < 3) editor.globalLor[lane*3 + c] = x; }
    float getGlobalSpread(int lane) const { return gLaneOk(lane) ? editor.globalSpread[lane] : 0.f; }
    void  setGlobalSpread(int lane, float x) { if (gLaneOk(lane)) editor.globalSpread[lane] = x; }
    float getGlobalAtten(int lane, int col) const {
        return (gLaneOk(lane) && col >= 0 && col < 4) ? editor.globalAtten[lane*4 + col] : 0.f; }
    void  setGlobalAtten(int lane, int col, float x) {
        if (gLaneOk(lane) && col >= 0 && col < 4) editor.globalAtten[lane*4 + col] = x; }
    float getGlobalTap(int lane, int which) const {
        return (gLaneOk(lane) && which >= 0 && which < 2) ? editor.globalTap[lane*2 + which] : 0.f; }
    void  setGlobalTap(int lane, int which, float x) {
        if (gLaneOk(lane) && which >= 0 && which < 2) editor.globalTap[lane*2 + which] = x; }
    float getGlobalDir(int lane) const { return gLaneOk(lane) ? editor.globalDir[lane] : 0.f; }
    void  setGlobalDir(int lane, float x) { if (gLaneOk(lane)) editor.globalDir[lane] = x; }

    // ── UNIFIED ADDRESSING voice-range rows (Stage 2b) ─────────────────────────
    // The same bounds-guarded float-accessor discipline as the globalLor slice:
    // a bad index returns 0 rather than reading past the array (these are read on
    // the audio/control path every block). v = voiceSlot 0..15 (V1 mono + V2..V16).
    // The Macro/East surfaces author these; MonsoonPersistenceManager persists them;
    // the ONE engine reach is the per-block pushVoiceLorEditor call in process().
    static bool vLorOk(int v) { return v >= 0 && v < 16; }
    float getVoiceLorMacro(int c) const {
        return (c >= 0 && c < 3) ? editor.voiceLorMacro[c] : 0.f; }
    void  setVoiceLorMacro(int c, float x) {
        if (c >= 0 && c < 3) editor.voiceLorMacro[c] = x; }
    float getVoiceLorMacroDir() const { return editor.voiceLorMacroDir; }
    void  setVoiceLorMacroDir(float x) { editor.voiceLorMacroDir = x; }
    float getVoiceLorEast(int v, int c) const {
        return (vLorOk(v) && c >= 0 && c < 3) ? editor.voiceLorEast[v*3 + c] : 0.f; }
    void  setVoiceLorEast(int v, int c, float x) {
        if (vLorOk(v) && c >= 0 && c < 3) editor.voiceLorEast[v*3 + c] = x; }
    float getVoiceLorEastDir(int v) const {
        return vLorOk(v) ? editor.voiceLorEastDir[v] : 0.f; }
    void  setVoiceLorEastDir(int v, float x) {
        if (vLorOk(v)) editor.voiceLorEastDir[v] = x; }
    float getVoiceLorLocalEast(int v) const {
        return vLorOk(v) ? editor.voiceLorLocalEast[v] : 0.f; }
    void  setVoiceLorLocalEast(int v, float x) {
        if (vLorOk(v)) editor.voiceLorLocalEast[v] = x; }
    // Reset a row to the identity window (16/0/0/Forward) — the context menus' reset
    // action and the identity law's escape hatch (identity = pass-through by value).
    void resetVoiceLorMacro() {
        editor.voiceLorMacro[0] = (float)dotModular::kPatternLengthCap; editor.voiceLorMacro[1] = 0.f; editor.voiceLorMacro[2] = 0.f;
        editor.voiceLorMacroDir = 0.f; }
    void resetVoiceLorEast(int v) {
        if (!vLorOk(v)) return;
        editor.voiceLorEast[v*3 + 0] = (float)dotModular::kPatternLengthCap; editor.voiceLorEast[v*3 + 1] = 0.f;
        editor.voiceLorEast[v*3 + 2] = 0.f;  editor.voiceLorEastDir[v] = 0.f; }
    // (B) VOICE-LOR PARITY: the L/O/R CV-depth accessors (the macroAtten law, one axis
    // over). Depths are bipolar -1..1 (the lanes' attenuverter convention); 0 = the
    // pushed base stands. The fold (Monsoon::process, after both pushes) is the only reader.
    float getVoiceLorAttenMacro(int c) const {
        return (c >= 0 && c < 3) ? editor.voiceLorAttenMacro[c] : 0.f; }
    void  setVoiceLorAttenMacro(int c, float x) {
        if (c >= 0 && c < 3) editor.voiceLorAttenMacro[c] = x; }
    float getVoiceLorAttenEast(int v, int c) const {
        return (vLorOk(v) && c >= 0 && c < 3) ? editor.voiceLorAttenEast[v*3 + c] : 0.f; }
    void  setVoiceLorAttenEast(int v, int c, float x) {
        if (vLorOk(v) && c >= 0 && c < 3) editor.voiceLorAttenEast[v*3 + c] = x; }

    // ── UNIFIED ADDRESSING Stage 4: the output-mask row accessors (the vLorOk idiom:
    // bounds-guarded, a bad index reads 0 / writes nothing — audio-path reads).
    // STEPS_32 Stage 2a: the patterns ARE the DECIDED uint64 integer representation —
    // the setters clamp on the RING (the store boundary, same law the engine push
    // applies); the cell guards ride kMaskRing. The float getters/setters are gone
    // (the float wall they bridged no longer exists).
    float getMaskMacroKind() const        { return editor.maskMacroKind; }
    void  setMaskMacroKind(float x)       { editor.maskMacroKind = x; }
    uint64_t getMaskMacroPatternBits() const { return editor.maskMacroPatternBits; }
    void  setMaskMacroPatternBits(uint64_t x){ editor.maskMacroPatternBits = x & dotModular::kMaskLenMask; }
    // per-cell view over the bit pattern (the paint surface reads/writes cells)
    bool  getMaskMacroCell(int c) const {
        return (c >= 0 && c < dotModular::kMaskRing) && (((editor.maskMacroPatternBits >> c) & 1ULL) != 0); }
    void  setMaskMacroCell(int c, bool play) {
        if (c < 0 || c >= dotModular::kMaskRing) return;
        if (play) editor.maskMacroPatternBits |= (uint64_t(1) << c);
        else      editor.maskMacroPatternBits &= ~(uint64_t(1) << c); }
    float getMaskEastKind(int v) const        { return vLorOk(v) ? editor.maskEastKind[v] : 0.f; }
    void  setMaskEastKind(int v, float x)     { if (vLorOk(v)) editor.maskEastKind[v] = x; }
    uint64_t getMaskEastPatternBits(int v) const { return vLorOk(v) ? editor.maskEastPatternBits[v] : 0ULL; }
    void  setMaskEastPatternBits(int v, uint64_t x) {
        if (vLorOk(v)) editor.maskEastPatternBits[v] = x & dotModular::kMaskLenMask; }
    bool  getMaskEastCell(int v, int c) const {
        return (vLorOk(v) && c >= 0 && c < dotModular::kMaskRing) && (((editor.maskEastPatternBits[v] >> c) & 1ULL) != 0); }
    void  setMaskEastCell(int v, int c, bool play) {
        if (!vLorOk(v) || c < 0 || c >= dotModular::kMaskRing) return;
        if (play) editor.maskEastPatternBits[v] |= (uint64_t(1) << c);
        else      editor.maskEastPatternBits[v] &= ~(uint64_t(1) << c); }
    float getMaskLocalEastMask(int v) const   { return vLorOk(v) ? editor.maskLocalEastMask[v] : 0.f; }
    void  setMaskLocalEastMask(int v, float x){ if (vLorOk(v)) editor.maskLocalEastMask[v] = x; }
    // Reset a mask row to the CYCLE base + all-on (the as-if-no-mask escape hatch;
    // the abs1 region is the voice LOR — no separate mask range exists).
    void resetMaskMacro() {
        editor.maskMacroKind = 0.f; editor.maskMacroPatternBits = dotModular::kMaskLenMask; }
    void resetMaskEast(int v) {
        if (!vLorOk(v)) return;
        editor.maskEastKind[v] = 0.f; editor.maskEastPatternBits[v] = dotModular::kMaskLenMask; }

    //  MONO slice accessors (Mono Sands de-param) 
    // monoAtten: lane 0..5 (editor order), col 0..3 (0..2 = LOR len/off/rot, 3 = spread).
    // Mirrors Macro's getGlobalAtten(lane, col) exactly -- one array, col 3 is the spread
    // atten. Spread atten is meaningful only on the 4 spread lanes; VAR/LEG col 3 is unused.
    float getMonoAtten(int lane, int col) const {
        return (lane >= 0 && lane < 7 && col >= 0 && col < 4) ? editor.monoAtten[lane*4 + col] : 0.f; }  // 7 mono lanes
    void  setMonoAtten(int lane, int col, float x) {
        if (lane >= 0 && lane < 7 && col >= 0 && col < 4) editor.monoAtten[lane*4 + col] = x; }  // 7 mono lanes
    bool  getMonoOwner(int lane) const {
        return (lane >= 0 && lane < 7) ? (editor.monoOwner[lane] > 0.5f) : true; }  // 7 poly lanes
    void  setMonoOwner(int lane, bool mono) {
        if (lane >= 0 && lane < 7) editor.monoOwner[lane] = mono ? 1.f : 0.f; }  // 7 poly lanes

    float getSpread(int slot, int lane) const { return editor.spread[slot*7 + lane]; }  // 7 poly lanes
    void  setSpread(int slot, int lane, float x) { editor.spread[slot*7 + lane] = x; }  // 7 poly lanes

    // ── Warp-F bank accessors (CC_PROMPT_02). Per-voice: slot = voiceSlot (0 = V1/mono),
    //    lane 0..6 — the spread[112] convention (unguarded, like getSpread/setSpread).
    //    Global: Macro's delegation default — a ceded lane (owner()==MACRO) tracks it
    //    instead of its own slot; same shape as getGlobalSpread vs getSpread.
    const dotModular::WarpF& getWarpF(int slot, int lane) const { return editor.warp.warpF[slot*7 + lane]; }
    void  setWarpF(int slot, int lane, const dotModular::WarpF& f) { editor.warp.warpF[slot*7 + lane] = f; }
    float getWarpW(int slot, int lane) const { return editor.warp.warpW[slot*7 + lane]; }
    void  setWarpW(int slot, int lane, float x) { editor.warp.warpW[slot*7 + lane] = x; }
    const dotModular::WarpF& getGlobalWarpF(int lane) const {
        static const dotModular::WarpF kIdentity = dotModular::IdentityWarp{};
        return gLaneOk(lane) ? editor.warp.globalWarpF[lane] : kIdentity;
    }
    void  setGlobalWarpF(int lane, const dotModular::WarpF& f) { if (gLaneOk(lane)) editor.warp.globalWarpF[lane] = f; }
    float getGlobalWarpW(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpW[lane] : 0.f; }
    void  setGlobalWarpW(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpW[lane] = x; }

    // ── FEEL-TEST STAGES (CC_PROMPT_TILT_AND_RAIL_FEELTEST_START): the rail-tilt /
    //    injected-atom stores beside the (curve, depth) pair — per-voice (the spread[112]
    //    convention, unguarded like getWarpF) + Macro's global delegation default (same
    //    shape as getGlobalWarpW). Neutral: tilt 0 / mass 0 (level's interior default is
    //    inert at mass 0). Eval-side clamps live in WarpStages.hpp, NOT here.
    float getWarpTilt(int slot, int lane) const { return editor.warp.warpTilt[slot*7 + lane]; }
    void  setWarpTilt(int slot, int lane, float x) { editor.warp.warpTilt[slot*7 + lane] = x; }
    float getWarpAtomLevel(int slot, int lane) const { return editor.warp.warpAtomLevel[slot*7 + lane]; }
    void  setWarpAtomLevel(int slot, int lane, float x) { editor.warp.warpAtomLevel[slot*7 + lane] = x; }
    float getWarpAtomMass(int slot, int lane) const { return editor.warp.warpAtomMass[slot*7 + lane]; }
    void  setWarpAtomMass(int slot, int lane, float x) { editor.warp.warpAtomMass[slot*7 + lane] = x; }
    float getGlobalWarpTilt(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpTilt[lane] : 0.f; }
    void  setGlobalWarpTilt(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpTilt[lane] = x; }
    float getGlobalWarpAtomLevel(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpAtomLevel[lane] : 0.5f; }
    void  setGlobalWarpAtomLevel(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpAtomLevel[lane] = x; }
    float getGlobalWarpAtomMass(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpAtomMass[lane] : 0.f; }
    void  setGlobalWarpAtomMass(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpAtomMass[lane] = x; }

    // ── THE GAP STAGE (PHASE_DISTRIBUTION_SPEC §4/§9): the atom twins — the authored
    //    (location, size) per voice/lane + Macro's global defaults. Neutral: size 0
    //    (width zero IS the neutral body; the location's interior default is inert at
    //    size 0, exactly like the atom level at mass 0). Eval-side clamps live in
    //    WarpStages.hpp, NOT here.
    float getWarpGapLoc(int slot, int lane) const { return editor.warp.warpGapLoc[slot*7 + lane]; }
    void  setWarpGapLoc(int slot, int lane, float x) { editor.warp.warpGapLoc[slot*7 + lane] = x; }
    float getWarpGapSize(int slot, int lane) const { return editor.warp.warpGapSize[slot*7 + lane]; }
    void  setWarpGapSize(int slot, int lane, float x) { editor.warp.warpGapSize[slot*7 + lane] = x; }
    float getGlobalWarpGapLoc(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpGapLoc[lane] : 0.5f; }
    void  setGlobalWarpGapLoc(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpGapLoc[lane] = x; }
    float getGlobalWarpGapSize(int lane) const { return gLaneOk(lane) ? editor.warp.globalWarpGapSize[lane] : 0.f; }
    void  setGlobalWarpGapSize(int lane, float x) { if (gLaneOk(lane)) editor.warp.globalWarpGapSize[lane] = x; }

    // ── CC_PROMPT_04 (warp UI): UI-thread warp edits → scoped mirror rebuild ─────
    // The panel StoreKnob setters / the curve popup write the warp stores above on the
    // UI thread, then bump a pending SCOPE here; Monsoon::process consumes it right
    // after the bank wire and performs the matching rebuildWarpMirror* on the AUDIO
    // thread — warped_ keeps a single writer (the gate-mod edge-counter pattern,
    // inverted: UI bumps, audio consumes; plain fields, like params[]). Latency is
    // ≤1 block (~3ms) — "display rebuilds immediately" at screen cadence (03 §2).
    // Scopes follow 03's dirty-mask ruling: a Sands (East) edit is per-(voice,lane)
    // (16 cells); a Macro edit is the lane across DELEGATING voices. Mixed scopes
    // accumulating before the next block widen to ALL (a full rebuild is 0.064ms —
    // 03's cost ruling — so the accumulation errs simple, never stale).
    enum class WarpUiScope : uint8_t { NONE = 0, ALL, VOICE_LANE, LANE_DELEGATING };
    WarpUiScope warpUiScope_ = WarpUiScope::NONE;
    int  warpUiV_ = -1, warpUiLane_ = -1;
    void requestWarpRebuildVoiceLane(int v, int lane) {
        if (v < 0 || v >= 16 || lane < 0 || lane >= 7) return;
        if (warpUiScope_ == WarpUiScope::NONE) {
            warpUiScope_ = WarpUiScope::VOICE_LANE; warpUiV_ = v; warpUiLane_ = lane;
        } else if (warpUiScope_ != WarpUiScope::VOICE_LANE || warpUiV_ != v || warpUiLane_ != lane) {
            warpUiScope_ = WarpUiScope::ALL;   // a second, different scope in flight
        }
    }
    void requestWarpRebuildLaneDelegating(int lane) {
        if (lane < 0 || lane >= 7) return;
        if (warpUiScope_ == WarpUiScope::NONE) {
            warpUiScope_ = WarpUiScope::LANE_DELEGATING; warpUiLane_ = lane;
        } else if (warpUiScope_ != WarpUiScope::LANE_DELEGATING || warpUiLane_ != lane) {
            warpUiScope_ = WarpUiScope::ALL;
        }
    }

    // ── the distribution send-bus planes (WarpBank::distGlobalDelta/distOwnDelta):
    // AUDIO-THREAD-ONLY writers (the SandsDistributionExpander's process(); the UI
    // thread never touches these — the single-writer law that lets the rebuild
    // happen inline). Setters also raise the fold gate; the clears re-scan and
    // lower it when BOTH planes land empty (rare events — role flips, the
    // watchdog, a voice-switch leaving nothing behind). The clears rebuild the
    // mirror inline (audio thread — the same thread Monsoon::process rebuilds on).
    void setDistGlobalDelta(int lane, int p, float x) {
        if (lane < 0 || lane >= 7 || p < 0 || p >= dotModular::WarpBank::DPARS) return;
        editor.warp.distGlobalDelta[lane][p] = x;
        if (x != 0.f) editor.warp.distDeltasActive = true;
    }
    void setDistOwnDelta(int v, int lane, int p, float x) {
        if (v < 0 || v >= 16 || lane < 0 || lane >= 7 || p < 0 || p >= dotModular::WarpBank::DPARS) return;
        editor.warp.distOwnDelta[v][lane][p] = x;
        if (x != 0.f) editor.warp.distDeltasActive = true;
    }
    void recomputeDistDeltasActive() {
        bool any = false;
        for (int l = 0; l < 7 && !any; ++l)
            for (int p = 0; p < dotModular::WarpBank::DPARS && !any; ++p)
                any = editor.warp.distGlobalDelta[l][p] != 0.f;
        for (int v = 0; v < 16 && !any; ++v)
            for (int l = 0; l < 7 && !any; ++l)
                for (int p = 0; p < dotModular::WarpBank::DPARS && !any; ++p)
                    any = editor.warp.distOwnDelta[v][l][p] != 0.f;
        editor.warp.distDeltasActive = any;
    }
    void clearDistGlobalDeltas() {
        for (int l = 0; l < 7; ++l)
            for (int p = 0; p < dotModular::WarpBank::DPARS; ++p)
                editor.warp.distGlobalDelta[l][p] = 0.f;
        engine.pe.rebuildWarpMirrorAll();   // rare event (death / role flip) — the wide scope
        recomputeDistDeltasActive();
    }
    void clearDistOwnDeltas() {
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l)
                for (int p = 0; p < dotModular::WarpBank::DPARS; ++p)
                    editor.warp.distOwnDelta[v][l][p] = 0.f;
        engine.pe.rebuildWarpMirrorAll();
        recomputeDistDeltasActive();
    }
    // The watchdog state (consumed in Monsoon::process): per-publisher heartbeat
    // shadows + idle accumulators. The expander bumps editor.warp.distPublishSeq[role]
    // every block; a 0.5 s freeze with deltas live ⟹ the publisher is gone (deleted /
    // bypassed) ⟹ drop its plane — a vanished expander must not leave deltas latched
    // (the publish-overwrites law, extended to cover death).
    uint32_t distWatchSeq_[2]  = {0, 0};
    float    distWatchIdle_[2] = {0.f, 0.f};
    // The SUBGATE watchdog: identical law for the Straits subgate base's global
    // delta plane (slot 0) and the subpanels' per-voice planes (slot 1 — shared
    // by both subpanels; either living keeps it fresh, both gone drops them).
    uint32_t subgateWatchSeq_[2]  = {0, 0};
    float    subgateWatchIdle_[2] = {0.f, 0.f};

    // ── the Macro send subpanel's per-voice send amounts (WarpBank::distSend):
    // UI-THREAD writer (the subpanel's store-backed knobs — the store-trusts-its-writer
    // split, same as every authored param); the fold reads it on the audio thread at
    // rebuild time. A write only matters when deltas are live, and the changed output
    // is the mirrored warp cell — so the KNOB SETTER pairs this with
    // requestWarpRebuildVoiceLane(slot, lane) (the pending-scope mechanism, consumed
    // by Monsoon::process on the audio thread). Default 1.0 = identity (the bank ctor).
    float getDistSend(int v, int lane, int p) const {
        return (v >= 0 && v < 16 && lane >= 0 && lane < 7 && p >= 0 && p < dotModular::WarpBank::DPARS)
            ? editor.warp.distSend[v][lane][p] : dotModular::WarpBank::kDistSendDefault;
    }
    void  setDistSend(int v, int lane, int p, float x) {
        if (v < 0 || v >= 16 || lane < 0 || lane >= 7 || p < 0 || p >= dotModular::WarpBank::DPARS) return;
        editor.warp.distSend[v][lane][p] = x;
    }

    // ── the SUBGATE TIER bank (SubgateKnobs): authored-cell accessors (UI-thread
    // writer — the Straits subgate base's + subpanels' store-backed knobs) + the
    // mod-delta planes (AUDIO-THREAD-ONLY writer — the base's/subpanels'
    // process(), the dist-delta single-writer law verbatim; the watchdog drops
    // them on publisher death). A per-voice knob write CLAIMS the cell
    // (ownActive = the touch-is-claim law — the tier-1 opt-in); "clear per-voice
    // overrides" de-claims (the menu's un-claim path).
    // NO mirror rebuilds here: the subgate thresholds have no warped_ mirror —
    // ModeController copies the bank into the engine per block (voices[].subRes),
    // so the next block sees any change (the controller is the engine's sole
    // subgate writer).
    float getSubgateGlobal(int level, int dec) const {
        namespace SK = dotModular::SubgateKnobs;
        return (level >= 0 && level < SK::LEVELS && dec >= 0 && dec < SK::DECS)
            ? editor.subgate.globalTh[level][dec] : SK::kDefaultThreshold;
    }
    void setSubgateGlobal(int level, int dec, float x) {
        namespace SK = dotModular::SubgateKnobs;
        if (level >= 0 && level < SK::LEVELS && dec >= 0 && dec < SK::DECS)
            editor.subgate.globalTh[level][dec] = x;
    }
    bool isSubgateFollowMain(int level, int dec) const {
        namespace SK = dotModular::SubgateKnobs;
        return (level >= 0 && level < SK::LEVELS && dec >= 0 && dec < SK::DECS)
            ? editor.subgate.followMain[level][dec] : true;
    }
    void setSubgateFollowMain(int level, int dec, bool follow) {
        namespace SK = dotModular::SubgateKnobs;
        if (level >= 0 && level < SK::LEVELS && dec >= 0 && dec < SK::DECS)
            editor.subgate.followMain[level][dec] = follow;
    }
    bool isSubgateOwnActive(int v, int level, int dec) const {
        namespace SK = dotModular::SubgateKnobs;
        return (v >= 0 && v < SK::VOICES && level >= 0 && level < SK::LEVELS && dec >= 0 && dec < SK::DECS)
            && editor.subgate.ownActive[v][level][dec];
    }
    void setSubgateOwn(int v, int level, int dec, float x) {
        namespace SK = dotModular::SubgateKnobs;
        if (v < 0 || v >= SK::VOICES || level < 0 || level >= SK::LEVELS || dec < 0 || dec >= SK::DECS) return;
        editor.subgate.ownTh[v][level][dec] = x;
        editor.subgate.ownActive[v][level][dec] = true;   // touch = claim (tier 1)
    }
    void clearSubgateOwnAll() {
        namespace SK = dotModular::SubgateKnobs;
        for (int v = 0; v < SK::VOICES; ++v)
            for (int l = 0; l < SK::LEVELS; ++l)
                for (int d = 0; d < SK::DECS; ++d)
                    editor.subgate.ownActive[v][l][d] = false;
    }
    void setSubgateGlobalDelta(int level, int dec, float x) {
        namespace SK = dotModular::SubgateKnobs;
        if (level < 0 || level >= SK::LEVELS || dec < 0 || dec >= SK::DECS) return;
        editor.subgate.globalDelta[level][dec] = x;
        if (x != 0.f) editor.subgate.deltasActive = true;
    }
    void setSubgateOwnDelta(int v, int level, int dec, float x) {
        namespace SK = dotModular::SubgateKnobs;
        if (v < 0 || v >= SK::VOICES || level < 0 || level >= SK::LEVELS || dec < 0 || dec >= SK::DECS) return;
        editor.subgate.ownDelta[v][level][dec] = x;
        if (x != 0.f) editor.subgate.deltasActive = true;
    }
    void recomputeSubgateDeltasActive() {
        namespace SK = dotModular::SubgateKnobs;
        bool any = false;
        for (int l = 0; l < SK::LEVELS && !any; ++l)
            for (int d = 0; d < SK::DECS && !any; ++d)
                any = editor.subgate.globalDelta[l][d] != 0.f;
        for (int v = 0; v < SK::VOICES && !any; ++v)
            for (int l = 0; l < SK::LEVELS && !any; ++l)
                for (int d = 0; d < SK::DECS && !any; ++d)
                    any = editor.subgate.ownDelta[v][l][d] != 0.f;
        editor.subgate.deltasActive = any;
    }
    void clearSubgateGlobalDeltas() {
        namespace SK = dotModular::SubgateKnobs;
        for (int l = 0; l < SK::LEVELS; ++l)
            for (int d = 0; d < SK::DECS; ++d)
                editor.subgate.globalDelta[l][d] = 0.f;
        recomputeSubgateDeltasActive();   // no mirror rebuild — no mirror exists
    }
    void clearSubgateOwnDeltas() {
        namespace SK = dotModular::SubgateKnobs;
        for (int v = 0; v < SK::VOICES; ++v)
            for (int l = 0; l < SK::LEVELS; ++l)
                for (int d = 0; d < SK::DECS; ++d)
                    editor.subgate.ownDelta[v][l][d] = 0.f;
        recomputeSubgateDeltasActive();
    }
    // The voice's MAIN threshold for a subgate decision (the follow-main tier's
    // source + the expander knob's resolved DISPLAY): the same dec→lane mapping the
    // engine's consumer sites use — REST→restProb, LEGATO→legatoProb, ADVANCE→
    // variationProb (Variation IS the step-advance lane in gate mode), ACCENT→
    // accentProb. storageSlot is the 0..15 storage convention (0 = V1/mono).
    float subgateMainThreshold(int storageSlot, int dec) const {
        namespace SK = dotModular::SubgateKnobs;
        const dotModular::VoiceSlot vs = (storageSlot <= 0)
            ? dotModular::VoiceResolver::mono()
            : dotModular::VoiceResolver::slot(storageSlot + 1);
        switch (dec) {
            case SK::REST:    return engine.voices[vs].restProb;
            case SK::LEGATO:  return engine.voices[vs].legatoProb;
            case SK::ADVANCE: return engine.voices[vs].variationProb;
            default:          return engine.voices[vs].accentProb;
        }
    }
    // The knob-display resolution: the SAME pure resolver the engine runs at the
    // edge (one authority), fed the bank + the live mod deltas + the voice's main
    // threshold. Per-voice role shows what the selected voice actually plays.
    float subgateDisplayThreshold(int storageSlot, int level, int dec) const {
        namespace SK = dotModular::SubgateKnobs;
        if (level < 0 || level >= SK::LEVELS || dec < 0 || dec >= SK::DECS
            || storageSlot < 0 || storageSlot >= SK::VOICES) return SK::kDefaultThreshold;
        const float d = editor.subgate.globalDelta[level][dec]
                      + editor.subgate.ownDelta[storageSlot][level][dec];
        return SK::resolve(editor.subgate.ownActive[storageSlot][level][dec],
                           editor.subgate.ownTh[storageSlot][level][dec],
                           editor.subgate.followMain[level][dec],
                           editor.subgate.globalTh[level][dec],
                           subgateMainThreshold(storageSlot, dec), d, dec);
    }

    // ── the QMIX-OCTAVE tier bank (QmixOctave): authored-cell accessors (UI-thread
    // writer — the Straits base's global store knob + source switch, the subpanel's
    // per-voice knobs) — the subgate accessor block's shape minus the delta planes
    // (this bank has none: no mod jack in scope, nothing publishes audio-side, no
    // watchdog). A per-voice knob write CLAIMS the cell (ownActive = the touch-is-claim
    // law — the tier-1 opt-in); "clear per-voice overrides" de-claims (the menu's
    // un-claim path, BOTH banks — the item's semantic is all per-voice claims on this
    // base's family). NO mirror rebuilds: ModeController copies the bank into the
    // engine per block (voices[].qmixOctLevel + the qmixOctLive gate), so the next
    // block sees any change (the controller is the engine's sole qmix-octave writer).
    float getQmixOctGlobal() const { return editor.qmixOctave.globalTh; }
    void  setQmixOctGlobal(float x) { editor.qmixOctave.globalTh = x; }
    bool  isQmixOctFollowDegree() const { return editor.qmixOctave.followDegree; }
    void  setQmixOctFollowDegree(bool follow) { editor.qmixOctave.followDegree = follow; }
    bool  isQmixOctOwnActive(int v) const {
        namespace QO = dotModular::QmixOctave;
        return (v >= 0 && v < QO::VOICES) && editor.qmixOctave.ownActive[v];
    }
    void  setQmixOctOwn(int v, float x) {
        namespace QO = dotModular::QmixOctave;
        if (v < 0 || v >= QO::VOICES) return;
        editor.qmixOctave.ownTh[v] = x;
        editor.qmixOctave.ownActive[v] = true;   // touch = claim (tier 1)
    }
    void  clearQmixOctOwnAll() {
        namespace QO = dotModular::QmixOctave;
        for (int v = 0; v < QO::VOICES; ++v) editor.qmixOctave.ownActive[v] = false;
    }
    // The voice's DEGREE threshold for the octave decision (the follow-degree tier's
    // source — the resolver reads the voice's qmixLevel, which ModeController writes
    // JUST BEFORE the qmix-octave resolution in the same pass: the subgate resolver's
    // order-dependency note applies verbatim). storageSlot is the 0..15 storage
    // convention (0 = V1/mono).
    float qmixOctDegreeValue(int storageSlot) const {
        const dotModular::VoiceSlot vs = (storageSlot <= 0)
            ? dotModular::VoiceResolver::mono()
            : dotModular::VoiceResolver::slot(storageSlot + 1);
        return engine.voices[vs].qmixLevel;
    }
    // The per-voice RESOLUTION the ModeController pushes (the one authority the engine
    // consumes): own claim > { follow-degree (default) | global } by the switch, clamped
    // [0,1]. BYTE-IDENTITY DEFAULT: with nothing authored this returns the voice's
    // qmixLevel EXACTLY — the octave decision IS the degree decision (the Stage 1 split's
    // default, today's behaviour).
    float qmixOctaveThreshold(int storageSlot) const {
        namespace QO = dotModular::QmixOctave;
        if (storageSlot < 0 || storageSlot >= QO::VOICES)
            return QO::resolve(false, 0.f, true, 0.f, 0.f);
        return QO::resolve(editor.qmixOctave.ownActive[storageSlot],
                           editor.qmixOctave.ownTh[storageSlot],
                           editor.qmixOctave.followDegree,
                           editor.qmixOctave.globalTh,
                           qmixOctDegreeValue(storageSlot));
    }
    // The knob-display resolution: the SAME pure resolver the ModeController runs at the
    // edge (one authority). Per-voice role shows what the selected voice actually plays.
    float qmixOctaveDisplayThreshold(int storageSlot) const {
        return qmixOctaveThreshold(storageSlot);
    }

    // Spread target mode (0=Anchor V1, 1=Follow CA) per poly lane, UNIFIED PL_* order
    // (0=MEL,1=OCT,2=QMIX,3=REST,4=ACC,5=VAR,6=LEG — the menu indexes SandsLaneNames::
    // EDITOR_LONG, which is this order; pe.spreadTargetMode mirrors it 1:1).
    uint8_t getSpreadTargetMode(int lane) const { return (lane>=0&&lane<7) ? editor.spreadTargetMode[lane] : 0; }
    void    setSpreadTargetMode(int lane, uint8_t mode) { if(lane>=0&&lane<7) editor.spreadTargetMode[lane] = mode; }
    float   getSpreadDefault(int lane, int mode) const { return (lane>=0&&lane<7&&mode>=0&&mode<2) ? editor.spreadDefault[lane*2+mode] : 0; }
    void    setSpreadDefault(int lane, int mode, float v) { if(lane>=0&&lane<7&&mode>=0&&mode<2) editor.spreadDefault[lane*2+mode] = v; }
    bool    getSpreadApplyOnModeChange(int lane) const { return (lane>=0&&lane<7) ? editor.spreadApplyOnModeChange[lane] : true; }
    void    setSpreadApplyOnModeChange(int lane, bool v) { if(lane>=0&&lane<7) editor.spreadApplyOnModeChange[lane] = v; }
    void applySpreadDefault(int lane) {
        if (lane<0||lane>=7) return;
        float def = getSpreadDefault(lane, getSpreadTargetMode(lane));
        for (int slot=0; slot<16; ++slot) setSpread(slot, lane, def);
    }
    void setSpreadTargetModeAndApply(int lane, uint8_t mode) {
        if (lane<0||lane>=7) return;
        editor.spreadTargetMode[lane] = mode;
        if (getSpreadApplyOnModeChange(lane)) applySpreadDefault(lane);
    }

    // MACRO accessors — stride POLY_LANES (seven). getMacroTap is (v*7 + lane)*2 + which;
    // the comment here read "stride 5 poly lanes" while the code one line down strided 7.
    // laneCol spans lane*4+col over SEVEN lanes → row stride 28 for macroAtten.
    // lane 0..6, item/col 0..3, v 0..15; the store is macroAtten[448] = 16 x 7 x 4 and the
    // accessors below index v*28 + laneCol.
    // (This read "5 lanes → row stride 20 ... lane 0..4" until 2026-12-08, contradicting the
    //  "stride POLY_LANES (seven)" line directly above it -- a correction had been added
    //  without the old text being removed.)
    // V1→voice-0 unification: eastOwns has 16 rows (0..15). Row 0 = V1 (was 15);
    // rows 1..15 = V2..V16 (poly bank index + 1). Phase A: V1 = index 0, consistent
    // with kMonoSlot=0 (V1 data slice). Old patches discarded — no backward-compat.
    // (getMonoMacroOwn/setMonoMacroOwn DELETED — all call sites use
    //  getOwnerEast(kMonoMacroOwnRow, ...) / setOwnerEast(kMonoMacroOwnRow, ...) directly.)
    static constexpr int kMonoMacroOwnRow = 0;
    // BOOLEAN MODEL (Rodney, 2026-10-22): the accessors are boolean — true = EAST owns
    // the (voice,lane), false = Macro owns. The float get/setMacroOwn pair and its
    // "> 0.5f" threshold are DELETED; no threshold remains between the store and the
    // topology (fillOwnersFromStore takes const bool*). The undo envelope is typed too:
    // StoreEditAction carries V natively, so the OwnerCell undo pushes a BOOL action
    // straight into setOwnerEast — the float encode/decode edge is gone (Rodney:
    // "why float instead of bool for undo?" — no reason; deleted 2026-10-22).
    bool getOwnerEast(int v, int lane) const { return editor.eastOwns[v*7 + lane]; }
    void  setOwnerEast(int v, int lane, bool east) { editor.eastOwns[v*7 + lane] = east; }
    // THE polarity predicate: true = EAST owns the lane (East UI owner menu / OwnerCell),
    // false = Macro owns. Same name as SandsTopology::Inputs's fillOwners parameter
    // (SandsTopology.hpp) — one vocabulary, store to topology. Now a plain boolean read:
    // there is no threshold left to misdocument.
    bool ownerIsEast(int v, int lane) const { return getOwnerEast(v, lane); }
    float getMacroSend(int v, int lane, int item) const { return editor.macroSend[(v*7 + lane)*4 + item]; }
    void  setMacroSend(int v, int lane, int item, float x) { editor.macroSend[(v*7 + lane)*4 + item] = x; }
    // Per-voice send-tap (P9b fix): which = 0 for LOR items 0-2, 1 for spread item 3.
    // Same stride convention as macroSend (MacroTapBank::index).
    float getMacroTap(int v, int lane, int which) const { return editor.macroTap[(v*7 + lane)*2 + which]; }
    void  setMacroTap(int v, int lane, int which, float x) { editor.macroTap[(v*7 + lane)*2 + which] = x; }
    float getMacroAtten(int v, int laneCol) const { return editor.macroAtten[v*28 + laneCol]; }
    void  setMacroAtten(int v, int laneCol, float x) { editor.macroAtten[v*28 + laneCol] = x; }

    // LANE_DIR accessors — the ONE place the index math lives (mirrors old dirId/monoDirId).
    // V1→voice-0: laneDir has 16 rows (0..15). Row 0 = V1 (was 15); rows 1..15 = V2..V16.
    // Phase A: V1 = index 0. (getMonoLaneDir/setMonoLaneDir DELETED — dead code, all call
    //  sites use getLaneDir(kMonoLaneDirRow, ...) / setLaneDir(kMonoLaneDirRow, ...) directly.)
    static constexpr int kMonoLaneDirRow = 0;   // Phase A: V1 = index 0 (was 15)
    // Stride 7, matching getSpread/setSpread and every other per-lane store. Unguarded on lane,
    // like its siblings — see the laneDir comment in EditorState for what stride 6 cost.
    float getLaneDir(int v, int lane) const { return editor.laneDir[redDot::laneDir::index(v, lane)]; }
    void  setLaneDir(int v, int lane, float x) { editor.laneDir[redDot::laneDir::index(v, lane)] = x; }

    // varlegAtten RETIRED: VAR/LEG CV-depth now uses the unified macroAtten store via
    // getMacroAtten(v, lane*4+col) with lane 5=VAR, 6=LEG (see macroAtten comment above).

    MonsoonSandsManager dnaManager{engine}; // Always valid
    std::unique_ptr<ParameterManager> paramManager;
    std::unique_ptr<ScaleManager> scaleManager;
    std::unique_ptr<ModeController> modeController; // Corrected name
    std::unique_ptr<UIManager> uiManager;
    std::unique_ptr<TimingController> timingController;
    std::unique_ptr<CVRouter> cvRouter;
    std::unique_ptr<OutputGenerator> outputGenerator;

    // Convenience accessors
    float& holdRemain = engine.gs.holdRemain;
    bool& gateHeld = engine.gs.gateHeld;
    float& currentPitchV = engine.gs.currentPitchV;
    int& lastSemitone = engine.gs.lastSemitone;
    float (&semiPlayRemain)[dotModular::TuningTable::MAXN] = engine.gs.semiPlayRemain;

    float& rhythmSeedFloat = engine.pe.rhythmSeedFloat;
    float& melodySeedFloat = engine.pe.melodySeedFloat;
    bool& rhythmSeedPending = engine.pe.rhythmSeedPending;
    float& rhythmSeedPendingFloat = engine.pe.rhythmSeedPendingFloat;
    bool& melodySeedPending = engine.pe.melodySeedPending;
    float& melodySeedPendingFloat = engine.pe.melodySeedPendingFloat;
    //float& stochasticSeedFloat = engine.pe.stochasticSeedFloat;
    inline float unitRandomRhythm() { return engine.pe.unitRhythm(); }
    inline float unitRandomMelody() { return engine.pe.unitMelody(); }

    bool& locked = engine.locked;
    // Lock category model (LOCK_SEMANTICS.md §9). Reads engine.locked; owns control->category.
    dotModular::LockManager lockManager{engine.locked};
    bool& muted = engine.muted;
    bool& runGateActive = engine.runGateActive;
    bool& resetArmed = engine.resetArmed;

    int& rhythmMode = engine.pe.rhythmMode;
    int& melodyMode = engine.pe.melodyMode;
    int& qmixMode   = engine.pe.qmixMode;   // Task 4 (QMIX)
    int& startStep = engine.startStep;
    int& endStep = engine.endStep;
    // (STEP 4-final) the stepIndex/lastStepIndex reference aliases are DELETED with
    // the engine fields — the position reads go through playedColumn()/started().
    int& modeSelect = engine.modeSelect;
    int& ppqnSetting = engine.ppqnSetting;
    int& noteVariationMask = engine.noteVariationMask;
    int& cachedLength = engine.cachedLength;
    int& cachedOffset = engine.cachedOffset;
    float bpm = 120.f;

    // (the rhythmPattern reference alias RETIRED — ITEM 1, with the member)
    // STEPS_32 Stage 2a: the mirrors and mono row views ride the engine's STORAGE width.
    float (&melodyPitchV)[dotModular::kStepStorage] = engine.pe.melodyPitchV;
    int (&melodySemitone)[dotModular::kStepStorage] = engine.pe.melodySemitone;
    std::array<float, dotModular::kStepStorage>& rhythmRandom = engine.pe.rhythmRandom;
    std::array<float, dotModular::kStepStorage>& variationRandom = engine.pe.variationRandom;
    std::array<float, dotModular::kStepStorage>& legatoRandom = engine.pe.legatoRandom;
    std::array<float, dotModular::kStepStorage>& melodyRandom = engine.pe.melodyRandom;
    std::array<float, dotModular::kStepStorage>& octaveRandom = engine.pe.octaveRandom;

    dsp::PulseGenerator& gatePulse = engine.gs.gatePulse;
    bool& prevExtGate = engine.prevGate1High;

    dsp::BooleanTrigger diceRTrig, diceMTrig, resetBtn, runGateBtn;
    // though we use them as continuous offsets now.
    
    dsp::SchmittTrigger modeTrig;  // For mode cycling (now in UIManager, but kept for compatibility)
    dsp::PulseGenerator clockPulse;  // For clock output

    float& cachedMelodySeedFloat = engine.pe.cachedMelodySeedFloat;
    float& cachedRhythmSeedFloat = engine.pe.cachedRhythmSeedFloat;
    bool& melodySeedCached = engine.pe.melodySeedCached;
    bool& rhythmSeedCached = engine.pe.rhythmSeedCached;
    float (&cachedMelodyPitchV)[dotModular::kStepStorage] = engine.pe.cachedMelodyPitchV;
    // (STEP 4-final) the cached*StepIndex/LastStepIndex aliases are DELETED with the
    // vestigial position cache (the pattern buffer above STAYS — the real feature).
    // (the cachedRhythmPattern reference alias RETIRED — ITEM 1, with the member)

    int& activeSemiCount = engine.activeSemiCount;
    float (&faderCache)[dotModular::TuningTable::MAXN] = engine.faderCache;
    // Membership signature behind the quantiser-cache rebuild trigger (fallback-ladder ruling): the
    // no-preference fallback set follows the governing scale membership, which can change with no
    // fader movement. 0xFFFFFFFF = "never computed" so the first block always rebuilds.
    uint32_t lastMembershipSig_ = 0xFFFFFFFFu;

    // --- Audio-rate parameter caches (updated in controlDivider) ---
    float cachedBpmParam = 120.f;
    bool  cachedClkConnected = false;
    bool  cachedCv1Connected = false;
    bool  cachedCv2Connected = false;
    bool  cachedCv3Connected = false;
    bool  cachedGate1Connected = false;
    bool  cachedGate2Connected = false;
    bool  cachedGate3Connected = false;
    bool  cachedRunConnected = false;
    bool  cachedResetConnected = false;
    float cachedRunBtn = 0.f;
    float cachedResetBtn = 0.f;
    // (Per-voice effective rest/accent is resolved on demand via getEffectivePolyRest/Accent —
    //  no cached-effective arrays. The old cachedPolyRest[Effective]/cachedPolyAccent[Effective]
    //  push-copies were removed when the single-resolver pattern replaced them.)

    Monsoon();

    void updateExpanderPointers();
    void initialize();

    json_t* dataToJson() override;
    void dataFromJson(json_t* root) override;

    // Parameter getters
    float getSemitoneParam(int sem);
    float getNoteValueParam();
    float getVariationParam();
    float getLegatoParam();
    float getMonoRestBase();
    float getMonoAccentBase();
    float getMonoQmixBase();
    float getMonoVariationBase();
    float getMonoLegatoBase();
    float getRestParam();
    float getAccentParam();
    float getQmixParam();
    float getOctaveLoParam();
    float getOctaveHiParam();
    float getPolyRestParam(int voiceIdx);
    // Effective per-voice poly rest/accent — the SINGLE source of truth every consumer pulls from
    // (engine decision, Straits mod arcs). base = knob; effective = base + Causeway CV × att, clamped.
    float getBasePolyRest(int voiceIdx);
    float getBasePolyAccent(int voiceIdx);
    float getEffectivePolyRest(int voiceIdx);
    float getEffectivePolyAccent(int voiceIdx);
    // Per-voice q-mix LEVEL (Task 4 poly), mirroring rest/accent. The Causeway q-mix CV path is now
    // wired (QMIX_CV_INPUT attenuated by the per-voice/global q-mix attenuators), so effective =
    // base + Causeway CV × att, clamped. Voice-1/mono q-mix level is QMIX_LEVEL_PARAM (getEffectiveMonoQmix).
    float getBasePolyQmix(int voiceIdx);
    float getEffectivePolyQmix(int voiceIdx);
    // QUANTISER_WEIGHTED_PARTITION §"unpatched = pure generated": is THIS voice's quantiser
    // pitch source actually patched (PORT presence, per channel — never the value)? The octave
    // axis uses this to generate when unpatched, closing the leak where an octave-subpanel
    // own/global claim (which bypasses the degree's patched-detection) pins a generated degree
    // to octave 0 on an unplugged input. storageSlot 0 = mono (ch0); i>=1 = poly channel i.
    bool qmixSourcePatched(int storageSlot);
    // Per-voice VARIATION/LEGATO, mirroring rest/accent. No Causeway VAR/LEG CV inputs yet.
    // VAR is BIPOLAR (CC_FIX_PER_VOICE_ADVANCE_WANDER — the same formula shape as the
    // mono gate-mode write: (2*knob - 1) under ONE clamp [-1,+1]; centre = stutter,
    // down = backward — no mono/poly knob-behaviour split); LEGATO stays a unipolar
    // probability. Mono base = VARIATION_PARAM / LEGATO_PARAM raw knob.
    float getBasePolyVariation(int voiceIdx);
    float getBasePolyLegato(int voiceIdx);
    float getEffectivePolyVariation(int voiceIdx);
    float getEffectivePolyLegato(int voiceIdx);
    float getEffectiveMonoQmix(float base);
    float getEffectiveMonoRest(float base);
    float getEffectiveMonoAccent(float base);

    // All other parameter getters now delegated to paramManager:

    void switchMelodyMode();
    void switchRhythmMode();
    void switchQmixMode();
    int pickSemitoneWeighted();
    //inline float unitRandomStochastic() { return engine.pe.unitStochastic(); }
    float genPitchV(int& outSemitone);
    int varyNoteIndex(int baseIdx);
    float semitoneToVolts(int semitone);
    void redrawRhythmPattern();
    void redrawMelodyPattern();

    void rotatePattern(bool isMelody, int steps);
    void rotatePattern(int steps);

    void rebuildSemiCache_();
    float quantizeToScale(float vIn);
    void handleRestart(bool manual = true, bool resetImmediate = false);
    float sampleSeedFromSource();
    // Dice gesture (shared by the panel buttons and gate-assigned re-dice): ROLL
    // (advance RNG, A/B morph) unless the SEED input is patched, in which case
    // sample-and-hold a reproducible seed. Keeps all dice triggers consistent.
    void diceRhythm();
    void diceMelody();
    void diceQmix();   // Task 4 (QMIX dice)
    void onPhraseBoundary_();
    // Shophouse scale modulation is boundary-quantised (like slew): a scale/root edit stages here
    // and commits to the mask on the next phrase boundary (wrapped), never mid-phrase.
    int  shopPendingScale_ = -1;
    int  shopPendingRoot_  = -1;
    bool shopScaleChangePending_ = false;
    // MONSOON_SCALE_AUTHORING (Option B): the Shophouse pushes the active entry as a non-destructive
    // boundary-quantised OVERRIDE mask (factory OR a loaded custom .dmtune). Staged here, committed to
    // ScaleManager::setOverrideMask on the phrase boundary. The arbiter is the revert cache.
    uint16_t shopPendingMask_ = 0x0FFF;
    int      shopPendingTonic_ = -1;   // TONIC_TRANSPOSE: staged override tonic (front root), -1 = none
    void onReset() override;
    void onSampleRateChange(const SampleRateChangeEvent& e) override;
    int getNoteLenIdx_();
    void onRemove(const RemoveEvent& e) override;   // epoch bump — deletion fires no slot event (L6)
    void onExpanderChange(const ExpanderChangeEvent& e) override;
    int computeNoteLengthIdx(int requestedIdx, int ppqnMask);
    void updateStepLEDs_(float sampleTime);
    float quantizePitch(int semitoneIndex, int octaveOffset);

    // ── Dice-undo ring (item 4) ────────────────────────────────────────────────
    // A user ROLL advances the draw counter in PatternEngine::applyPendingSeedsAndRedraw
    // (audio thread), which fills pe.diceUndoPending. onPhraseBoundary_ (audio thread) drains
    // that into this single-producer/single-consumer ring; MonsoonWidget::step() (UI thread)
    // drains the ring and pushes one Rack history action per roll. APP->history->push is
    // UI-thread-only, hence the handoff -- identical pattern to Change Alley's TransformUndo ring.
    struct DiceUndoSnapshot {
        bool    movedR, movedM, movedQ;
        float   rSeedBefore, mSeedBefore, qSeedBefore, rSeedAfter, mSeedAfter, qSeedAfter;
        int64_t rCtrBefore,  mCtrBefore,  qCtrBefore,  rCtrAfter,  mCtrAfter,  qCtrAfter;
    };
    static constexpr int DICE_UNDO_RING = 16;
    DiceUndoSnapshot diceUndoRing[DICE_UNDO_RING];
    std::atomic<uint32_t> diceUndoHead{0};   // producer (audio) writes then advances
    std::atomic<uint32_t> diceUndoTail{0};   // consumer (UI) reads then advances

    // Publish a completed roll snapshot to the ring (audio thread). Called from onPhraseBoundary_.
    void publishDiceUndo(const DiceUndoSnapshot& s) {
        const uint32_t h = diceUndoHead.load(std::memory_order_relaxed);
        const uint32_t t = diceUndoTail.load(std::memory_order_acquire);
        if (h - t < (uint32_t)DICE_UNDO_RING) {          // drop if UI hasn't drained (never in practice)
            diceUndoRing[h % DICE_UNDO_RING] = s;
            diceUndoHead.store(h + 1, std::memory_order_release);
        }
    }

    // Restore a stream to a recorded (seedFloat, counter). Re-derives the exact Philox key from
    // the seed float (Philox exposes no key getter) then restores the counter. ORDER MATTERS:
    // seed*Philox zeros the counter as a side effect, so set the counter AFTER. The next control-
    // rate refreshVisualCache regenerates the pattern via its ctr!=ctrApplied gate (no explicit
    // regenerate call needed). Used by DiceUndoAction on the UI thread.
    void restoreRhythmDice(float seedFloat, int64_t ctr) {
        engine.pe.rhythmSeedFloat = seedFloat;
        engine.pe.seedRhythmPhilox(seedFloat);   // re-derive key (zeros counter)
        engine.pe.rhythmDrawCtr = ctr;           // then restore position
    }
    void restoreMelodyDice(float seedFloat, int64_t ctr) {
        engine.pe.melodySeedFloat = seedFloat;
        engine.pe.seedMelodyPhilox(seedFloat);
        engine.pe.melodyDrawCtr = ctr;
    }
    // q-mix twin of restoreMelodyDice — re-derive the q-mix Philox key from the seed float, then
    // restore the counter (seed*Philox zeros it, so set ctr AFTER). Used by DiceUndoAction.
    void restoreQmixDice(float seedFloat, int64_t ctr) {
        engine.pe.qmixSeedFloat = seedFloat;
        engine.pe.seedQmixPhilox(seedFloat);
        engine.pe.qmixDrawCtr = ctr;
    }

    void process(const ProcessArgs& args) override;

    // Mode handlers now delegated to ModeController:
    // - executeModeA()  → modeController->executeModeA()
    // - executeModeB()  → modeController->executeModeB()
    // - executeModeC()  → modeController->executeModeC()
    // - executeModeD()  → modeController->executeModeD()
};

extern Model* modelMonsoon;
extern Model* modelMonsoonInterchangeExpander;
extern Model* modelMonsoonRafflesExpander;
extern Model* modelMonsoonJunctionExpander;
extern Model* modelMonsoonChangeAlleyExpander;
extern Model* modelMonsoonChangeAlleyV2;
extern Model* modelCantonment;            // articulation-envelope routing (containment DAG; CA sibling)
extern Model* modelMonsoonTemasekExpander;
//extern Model* modelMonsoonSandsExpander;
extern Model* modelMonsoonStraitsExpander; // base poly expander
extern Model* modelStraitsBase;            // lane-extension base (frame + IO + docking)
extern Model* modelStraitsLaneQMIX;        // QMIX lane expander
extern Model* modelStraitsLaneREST;        // REST lane expander
extern Model* modelStraitsLaneACCENT;      // ACCENT lane expander
extern Model* modelStraitsLaneVARIATION;   // VARIATION lane expander
extern Model* modelStraitsLaneLEGATO;      // LEGATO lane expander
extern Model* modelStraitsSubgatePanelRatchetRest;    // subgate per-voice panels — ONE per (level x decision)
                                                       //   (StraitsBase-spawned, hidden; the global tier is on StraitsBase)
extern Model* modelStraitsSubgatePanelRatchetLegato;  //   (CC_PROMPT_FIX_SUBGATE_PANELS option (a): the lane law —
extern Model* modelStraitsSubgatePanelRatchetAccent;  //    one panel = one decision's 16 voices, 6/6/4 165-wide)
extern Model* modelStraitsSubgatePanelRatchetAdvance;
extern Model* modelStraitsSubgatePanelGhostRest;
extern Model* modelStraitsSubgatePanelGhostLegato;
extern Model* modelStraitsSubgatePanelGhostAccent;
extern Model* modelStraitsSubgatePanelGhostAdvance;
extern Model* modelStraitsQmixOctPanel;   // qmix-octave per-voice panel — ONE panel, 16 voices x ONE octave
                                          //   threshold (CC_PROMPT_QMIX_OCTAVE Stage 3; StraitsBase-spawned, hidden;
                                          //   docked AFTER the subgate panels — the run's last tier)
extern Model* modelMonsoonCausewayPolyExpander; // poly CV modulation expander
extern Model* modelMonsoonChangiExpander; // per-voice output expander
extern Model* modelMonsoonShophouseExpander; // scale expander (12th module)
extern Model* modelSikit;                      // tuning expander (cents-only, microtonal Phase 1)
extern Model* modelColonnades;                 // tuning+scale authoring expander (microtonal Phase 2)
extern Model* modelColonnadesDuo;              // tuning+scale authoring expander, 24-tone (microtonal Phase 3)
extern Model* modelMonsoonShophouseMicro;      // tuning+scale scene modulator for Colonnades/Duo (.dmtune fronts)
extern Model* modelKeppel;                     // poly microtonal CV → MPE MIDI out (standalone utility)
extern Model* modelWoodlands;                  // MPE MIDI in → poly CV (the mirror of Keppel) [working name]
extern Model* modelLantern;                    // Lantern note-output visualiser
// West retired (Straits redesign)
//extern Model* modelMonsoonStraitsSands;        // NEW (Macro): global DNA controls (compact)
//extern Model* modelMonsoonDeepStraitsSandsEast; // NEW (Deep): per-voice DNA voices 2-8
//extern Model* modelMonsoonDeepStraitsSandsWest; // NEW (Deep): per-voice DNA voices 9-16
// Visual editor expanders
extern Model* modelStraitsEastSandsVisual;      // East visual DNA editor (voices 2-8)
extern Model* modelStraitsSandsMacroVisual;     // Macro visual DNA editor (global)
extern Model* modelSandsDistributionExpander;   // the distribution sub-expander (dual role by host)
extern Model* modelSandsMacroSendSubpanel;      // the Macro send subpanel (every Macro→East send, one snapped panel)
extern Model* modelSandsFold;                   // the Sands fold container (hosts the Distribution band in the Macro role; CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b)
extern Model* modelIntertropical;               // Intertropical scene sequencer
extern Model* modelPhaseDistortion;             // the standalone phase-distortion module (PHASE_DISTRIBUTION_SPEC §13 — the B comparison build; 8 phase in/out, per-channel sets, the ONE shared primitive; the expander model A stays)
extern Model* modelSandsPhaseDistSubpanel;      // the phase-distortion sets authoring subpanel (CC_PROMPT_PHASE_DISTORTION_PANEL TASK 1 — the §14 store's UI; edits the rack-wide-lowest-id expander's store, the SAME instance the Monsoons read)

// ─── Change Alley pin matrix expander ────────────────────────────────────────
namespace ChangeAlleyIds {
    // Restructure transforms (CHANGE_ALLEY_DESIGN.md §10/§11): Collapse/Rotate/Scatter/Reflect
    // × (Rhythm, Melody). Row order: C-R, C-M, Ro-R, Ro-M, Sc-R, Sc-M, Rf-R, Rf-M.
    enum ParamIds {
        BLOCK_KNOB_START = 0,          // 8 stepped block-size knobs (grain 1/2/4/8/16)
        TRIG_BTN_START   = 8,          // 8 manual trigger buttons (momentary)
        NUM_PARAMS       = 16
    };
    enum InputIds  { TRIG_IN_START = 0, NUM_INPUTS = 8 };   // 8 gate jacks
    enum OutputIds { NUM_OUTPUTS = 0 };
    enum LightIds  { PENDING_LIGHT_START = 0, NUM_LIGHTS = 8 };
    static constexpr int N_VOICES = 16;
    static constexpr int N_POOLS  = 2;   // 0=rhythm 1=melody
    enum Transform { T_COLLAPSE = 0, T_ROTATE = 1, T_SCATTER = 2, T_REFLECT = 3, N_TRANSFORMS = 4 };
    // Row index for (transform, isRhythm): t*2 + (isRhythm?0:1)
    inline int ctrlRow(int t, bool isRhythm) { return t * 2 + (isRhythm ? 0 : 1); }
}

// ── Temasek expander: transform controls for Change Alley (§13) ──────────────────────────
// Intra (within-block) verbs LEFT, inter (across-block) RIGHT, mirrored with jacks outside.
// Top-to-bottom: Collapse, Rotate, Reflect, Scatter. Per verb × side × pin type:
//   domain button+jack, codomain button+jack; grain knob; leader (Collapse) or step (Rotate).
// Scatter: fwd+back jacks instead of a step knob. Attenuverters for grain CV: not DAW-exposed.
namespace TemasekIds {
    static constexpr int N_VERBS = 4, SIDES = 2, TYPES = 2, N_ROWS = N_VERBS * SIDES * TYPES;
    // row = verb*4 + side*2 + type  (side 0=intra/left, side 1=inter/right; type 0=R 1=M)
    static constexpr int rowId(int verb, int side, int type) { return verb*4 + side*2 + type; }

    enum Verb { V_COLLAPSE = 0, V_ROTATE = 1, V_REFLECT = 2, V_SCATTER = 3 };

    // PARAMS (DAW-exposed GENERATION; latch under lock)
    enum ParamIds {
        GRAIN_START  = 0,                            // N_ROWS = 16 grain knobs
        LEADER_START = GRAIN_START  + N_ROWS,        // N_ROWS/2 = 8 leader knobs (Collapse)
        STEP_START   = LEADER_START + N_ROWS / 2,    // N_ROWS/2 = 8 step knobs   (Rotate)
        NUM_PARAMS   = STEP_START   + N_ROWS / 2,    // = 32
        // Momentary trigger buttons (NOT DAW-exposed per §14b -- manual only).
        // Two per row: 0=domain, 1=codomain. Not in the DAW param list because they
        // are gesture controls; the trigger jacks provide the CV/DAW path.
        BTN_START    = NUM_PARAMS,                   // 32 buttons total (16 rows x 2)
        NUM_PARAMS_TOTAL = BTN_START + N_ROWS * 2   // = 64
    };

    // INPUTS (jacks = DAW-reachable via VST CV ins; buttons are not params)
    enum InputIds {
        DOMAIN_TRIG_START    = 0,                             // 16 domain trigger jacks
        CODOMAIN_TRIG_START  = DOMAIN_TRIG_START   + N_ROWS, // 16 codomain trigger jacks
        GRAIN_CV_START       = CODOMAIN_TRIG_START + N_ROWS, // 8  grain CV (per verb per type)
        GRAIN_ATTEN_START    = GRAIN_CV_START       + N_VERBS * TYPES, // 8 attenuverters (NOT DAW)
        // Scatter needs FOUR gates per row: fwd+back for BOTH axes. The domain and
        // codomain TRIGGER jacks serve as the two 'forward' gates, so only the two
        // 'back' gates need their own inputs.
        SCATTER_BACK_DOM_START = GRAIN_ATTEN_START + N_VERBS * TYPES, // 4
        SCATTER_BACK_COD_START = SCATTER_BACK_DOM_START + SIDES * TYPES, // 4
        NUM_INPUTS             = SCATTER_BACK_COD_START + SIDES * TYPES  // = 56
    };

    enum LightIds { PENDING_LIGHT_START = 0, NUM_LIGHTS = N_ROWS };   // 16

    // Pending action: latched at trigger time (§14a discipline)
    struct PendingAction {
        bool  armed        = false;
        int   grain        = 4;
        int   leaderOrStep = 0;     // leader offset for Collapse, signed step for Rotate
        int   scatterDelta = 1;     // +1 fwd, -1 back
        bool  isDomain     = true;
        bool  isInter      = false;
    };
}

// ── Change Alley V2: pin matrix + transforms in ONE module (§15) ─────────────────────────
// Merges the grid essentials of ChangeAlleyIds with the full transform control set of
// TemasekIds. The old 8-row transform column (BLOCK_KNOB/TRIG_BTN/TRIG_IN) is GONE --
// Temasek's verbs strictly superset it. Row layout mirrors TemasekIds exactly so the
// application code is shared.
namespace ChangeAlleyV2Ids {
    static constexpr int N_VOICES = 16, N_POOLS = 2;
    // PLAN A (CA_PANEL_THREE_STREAM_LAYOUT): the panel now carries 3 streams/row-group
    // (rhythm=0, melody=1, q-mix=2), so TYPES=3 and N_ROWS = 4*2*3 = 24. TYPES is the PANEL
    // row/param dimension; it now COINCIDES with SCATTER_TYPES (the data-model type dimension),
    // so the two are kept equal — the q-mix panel row and the q-mix scatter stream are the same
    // type index 2. Ordering rhythm=0/melody=1/qmix=2 MUST stay consistent across key derivation,
    // counter indexing, the transform ci computation, and the panel row layout.
    static constexpr int N_VERBS = 4, SIDES = 2, TYPES = 3, N_ROWS = N_VERBS * SIDES * TYPES;
    // SCATTER_TYPES == TYPES now (both 3). Kept as a named constant where the *data-model* type
    // dimension is meant (scatter counters/corrKeys/qmixSrc), so the two usages read distinctly.
    static constexpr int SCATTER_TYPES = 3;
    static constexpr int N_SCATTER = SIDES * SCATTER_TYPES * 2;   // 12 scatter streams
    // Row index generalized to the (verb,side,type) dims — NOT hardcoded 4/2 (old TYPES=2).
    static constexpr int rowId(int verb, int side, int type) { return verb*SIDES*TYPES + side*TYPES + type; }
    enum Verb { V_COLLAPSE = 0, V_ROTATE = 1, V_REFLECT = 2, V_SCATTER = 3 };

    // DAW-exposed GENERATION params (latch under lock), then non-exposed momentary buttons.
    // NOTE: LEADER/STEP are indexed by (side*TYPES+type) — i.e. one per SIDE×TYPE, NOT per row.
    // COLLAPSE uses LEADER, ROTATE uses STEP; both span the SIDES*TYPES = 6 (side,type) slots.
    // (Previously written as N_ROWS/2 which, at TYPES=2, happened to equal the used count but
    //  actually over-allocated; now expressed as the true SIDES*TYPES dimension.)
    enum ParamIds {
        GRAIN_START  = 0,                             // 24  (one grain knob per row)
        LEADER_START = GRAIN_START  + N_ROWS,         // 6   (Collapse leader; per side×type)
        STEP_START   = LEADER_START + SIDES*TYPES,    // 6   (Rotate step;   per side×type)
        NUM_PARAMS   = STEP_START   + SIDES*TYPES,    // = 36 (DAW boundary)
        BTN_START    = NUM_PARAMS,                    // 48 momentary buttons (24 rows x 2)
        // Scatter REVERSE buttons (button twins of the SCATTER_BACK_DOM/COD jacks):
        // domain + codomain across Intra/Inter x rhythm/melody/q-mix. Fire scatterDelta = -1.
        SCATTER_REV_BTN_START = BTN_START + N_ROWS * 2,   // = SIDES*TYPES*2 = 12
        // TRUE-REVERSE buttons (CA_DICE_COUNTER_MODEL "PROPOSAL: add a TRUE REVERSE"): VERB-AGNOSTIC
        // and per-STREAM, NOT scatter-only and NOT split by side/dom-cod. The committed pin STATE is
        // ONE array per stream (rhythmSrc/melodySrc/qmixSrc, whole 16-voice matrix — Intra/Inter and
        // domain/codomain are already baked into the recorded state), so ONE control per stream (=
        // TYPES = 3) restores both axes and all four verbs. Splitting would synthesise states that
        // never existed. Trajectory-replay of committed states backward (phrase-granular); distinct
        // from Philox dice-reverse (axis-specific, scatterDelta=-1) and from edit-undo. Clocked =
        // MODULATION-class: commits WITHOUT pushing undo history.
        TRUE_REV_BTN_START    = SCATTER_REV_BTN_START + SIDES*TYPES*2,   // 3 (one per stream)
        NUM_PARAMS_TOTAL = TRUE_REV_BTN_START + TYPES    // = 111
    };
    enum InputIds {
        DOMAIN_TRIG_START      = 0,                             // 24
        CODOMAIN_TRIG_START    = DOMAIN_TRIG_START   + N_ROWS,  // 24
        SCATTER_BACK_DOM_START = CODOMAIN_TRIG_START + N_ROWS,  // 6 (SIDES*TYPES)
        SCATTER_BACK_COD_START = SCATTER_BACK_DOM_START + SIDES*TYPES, // 6
        // TRUE-REVERSE trigger jacks: CV twin of the true-reverse buttons, one per STREAM = TYPES = 3
        // (verb-agnostic, per-stream — see TRUE_REV_BTN_START note; not scatter/side/dom-cod split).
        TRUE_REV_IN_START      = SCATTER_BACK_COD_START + SIDES*TYPES, // 3
        // GRAIN_POLY_IN / STEP_POLY_IN removed (CA_PANEL_THREE_STREAM_LAYOUT): the two poly-CV
        // mod inputs were designed for the 2-stream world and don't scale to the 3rd (q-mix)
        // stream; cut to reclaim the bottom-right edge. The per-row grain/leader/step KNOBS stay.
        // Correlation EXPRESSION pair INPUTS (CA_EXPRESSION_CV_CORRELATION.md): 8 poly-CV ins, one per
        // pair, allocated 3 rhythm / 3 melody / 2 q-mix by index (k=0..7). Each is 16-ch poly in.
        EXPR_IN_START          = TRUE_REV_IN_START + TYPES, // 3 (=63)
        NUM_INPUTS             = EXPR_IN_START + 8          // = 71
    };
    enum OutputIds {
        // Correlation EXPRESSION pair OUTPUTS: 8 poly-CV outs, row-aligned with EXPR_IN_START. OUT k =
        // IN k with its 16 voice channels permuted by that pair's stream table (rhythm/melody/q-mix).
        // This is CA's FIRST output side (config was (…, NUM_INPUTS, 0, …) before).
        EXPR_OUT_START         = 0,
        NUM_OUTPUTS            = EXPR_OUT_START + 8         // = 8
    };
    enum LightIds {
        PENDING_LIGHT_START = 0,                              // 24 (one per row, verb pending)
        TRUE_REV_LIGHT_START = PENDING_LIGHT_START + N_ROWS,  // 3 (one per stream true-reverse pending)
        NUM_LIGHTS = TRUE_REV_LIGHT_START + TYPES             // = 27
    };

    struct PendingAction {
        bool  armed = false; int grain = 4; int leaderOrStep = 0;
        int   scatterDelta = 1; bool isDomain = true; bool isInter = false;
        // Chronological ordering (CA_DICE_COUNTER_MODEL.md "Pending transform ORDER"): set on
        // the unarmed→armed transition only (re-arm keeps the original stamp). The boundary
        // applies armed rows in ascending-stamp order, ties by row index (verb-major). 0 = unset.
        uint32_t stamp = 0;
    };
}
