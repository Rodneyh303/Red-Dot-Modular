#include "MonsoonConfigurator.hpp"
#include "../../Monsoon.hpp"
#include "../ScrubOffsetCore.hpp"   // the scrub + MA-depth bounds, one source

using namespace rack;
using namespace MonsoonIds;

void MonsoonConfigurator::setup(Monsoon* m) {
    // MONSOON_OWN_PARAMS, not NUM_PARAMS. config() sizes params[] AND paramQuantities[]
    // together, and Rack Pro exports one host automation slot per SLOT, not per quantity --
    // so every id Monsoon reserves but never configParam's still reaches the DAW, nameless.
    // Sized to NUM_PARAMS this exported 90 blank slots (a gap in the middle of the parameter
    // list, 90 of the host's 1024), because ids 50..139 are SHARED ID SPACE that
    // MonsoonStraitsExpander configures on its own module. Measured in Bitwig 2026-12-03.
    // The expanders are unaffected: StraitsIds::ParamIds starts at MonsoonIds::NUM_PARAMS,
    // so they still reserve the whole namespace and the shared ids stay addressable.
    m->config(MONSOON_OWN_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);

    // Main controls — labels come from the single source of truth in NoteValues.hpp
    // The NOTE_VALUE PARAM stores the DIAL SLOT: the switch's labels (and the knob's
    // detents) walk the DIAL_ORDER grouped reading; the engine index is derived at
    // ParameterManager::getNoteValue (the ONE seam).
    std::vector<std::string> noteValueLabels;
    for (int i = 0; i < NUM_NOTE_VALUES; ++i)
        noteValueLabels.push_back(NOTE_VALUES[DIAL_ORDER[i]].label);
    m->configSwitch(NOTE_VALUE_PARAM, 0.f, (float)(NUM_NOTE_VALUES - 1), 7.f,
        "Note value", noteValueLabels);
    // (default slot 7 = 1/8 — the SAME value the pre-dotted default index 4 named)
    m->configParam(VARIATION_PARAM,   0.f, 1.f, 0.5f, "Variation (longer–shorter)");
    m->configParam(LEGATO_PARAM,      0.f, 1.f, 0.00f, "Legato probability");
    m->configParam(REST_PARAM,        0.f, 1.f, 0.00f, "Rest probability");
    m->configParam(ACCENT_KNOB,       0.f, 1.f, 0.00f, "Accent gate probability");
    // Q-mix LEVEL ("6th big knob"): the level the mono voice's q-mix probability
    // compares against. Same 0..1 probability domain as the other big-5 knobs.
    m->configParam(QMIX_LEVEL_PARAM,  0.f, 1.f, 0.00f, "Q-mix level");
    m->configParam(TRANSPOSE_PARAM,  -12.f, 12.f, 0.f, "Transpose (semitones)");
    
    // Main window controls (Always present)
    // STEPS_32 Stage 1 close-out (Rodney's PR #310 review): the length control's range derives
    // from kPatternLengthCap — the USABLE bound — not the ceiling, so the knob never offers an
    // undeliverable length and Stage 2's cap flip moves the range with it (one constant).
    // Defaults stay 16 (the MODE LAW). STEPS_32 Stage 2b: the offset param rides the cap too
    // (0..cap-1, derived not literal — the class-B item the revised Stage 2 plan resolves here:
    // "The offset param: 0..15 becomes 0..(cap-1), derived not literal"); the default 0 and the
    // wrap semantics are unchanged.
    m->configParam(PATTERN_LENGTH_PARAM, 1.f, (float)dotModular::kPatternLengthCap, 16.f, "Pattern length");
    m->configParam(PATTERN_OFFSET_PARAM, 0.f, (float)(dotModular::kPatternLengthCap - 1), 0.f, "Pattern offset");

    // DNA Action Buttons (Main module only configures these if no expander)

    // 12 semitone sliders – default to major scale C (C,D,E,F,G,A,B)
    for (int i = 0; i < 12; ++i) {
        float def = 0.f;
        if (i == 0 || i == 2 || i == 4 || i == 5 || i == 7 || i == 9 || i == 11) def = 1.f;
        m->configParam(SEMI0_PARAM + i, 0.f, 1.f, def, "Semitone weight");
    }

    m->configParam(OCT_LO_PARAM, 0.f, 8.f, 2.f, "Lowest octave");
    m->configParam(OCT_HI_PARAM, 0.f, 8.f, 5.f, "Highest octave");
    m->configParam(BPM_PARAM, 20.f, 300.f, 120.f, "BPM (internal clock)");

    // Buttons (momentary) and dice slew/mix params
    m->configButton(DICE_R_PARAM, "Dice rhythm");
    // Slew is bipolar (-1..+1): 0 = independent (raw draw, bit-identity), +1 = max positive
    // correlation (smooth/sustained), -1 = max negative correlation (hocket/interlock).
    // Default 0 = independent (matches meloDicer which has no slew). Phase 4 UI truth.
    m->configParam(DICE_SLEW_R_PARAM, -1.f, 1.f, 0.f, "Rhythm dice slew", " \xcf\x81", 0.f, 1.f);
    m->configButton(DICE_M_PARAM, "Dice melody");
    m->configParam(DICE_SLEW_M_PARAM, -1.f, 1.f, 0.f, "Melody dice slew", " \xcf\x81", 0.f, 1.f);
    // Task 4 (Trial→QMIX repurpose): the QMIX stream gets its own dice/slew/mix,
    // mirroring rhythm/melody. Slew defaults to 100% B like R/M.
    m->configButton(DICE_Q_PARAM, "Dice q-mix");
    m->configParam(DICE_SLEW_Q_PARAM, -1.f, 1.f, 0.f, "Q-mix dice slew", " \xcf\x81", 0.f, 1.f);
    m->configButton(LAST_DICE_R_PARAM,  "Last dice rhythm (previous draw)");
    m->configButton(LAST_DICE_M_PARAM,  "Last dice melody (previous draw)");
    m->configButton(LAST_DICE_Q_PARAM,  "Last dice q-mix (previous draw)");
    //mix defaults to 100% B, so that dice defaults to auditioning a new pattern rather than blending with the existing one.
    //mix of 100% mirrors MeloDicer which does not have mix.
    m->configParam(RHYTHM_MIX_PARAM, -(float)redDot::scrub::kMaxScrubEver, (float)redDot::scrub::kMaxScrubEver, 0.f, "Rhythm scrub", " draws");  // Part B offset-direct: value = signed draw offset; 0 = live; widget maps rotation to the ACTIVE range (maxScrubForK)
    m->configParam(MELODY_MIX_PARAM, -(float)redDot::scrub::kMaxScrubEver, (float)redDot::scrub::kMaxScrubEver, 0.f, "Melody scrub", " draws");  // Part B offset-direct: value = signed draw offset; 0 = live; widget maps rotation to the ACTIVE range (maxScrubForK)
    m->configParam(QMIX_MIX_PARAM, -(float)redDot::scrub::kMaxScrubEver, (float)redDot::scrub::kMaxScrubEver, 0.f, "Q-mix scrub", " draws");  // Part B offset-direct: value = signed draw offset; 0 = live; widget maps rotation to the ACTIVE range (maxScrubForK)
    // Part B: per-stream MA depth K — integer taps. The detents {1,16,32,64,96} are applied in
    // ParameterManager::get*Depth (snapKToDetent), not here and not in the widget: that is the
    // one read the engine, the probability display and the scrub budget all share, so none of
    // them can disagree about which K is live. configParam just gives the continuous range.
    // K is a copula-WINDOW parameter like slew: latched every
    // cycle, consumed at the draw boundary. Shorter K = less smoothing, LONGER jog reach
    // (the cache-budget trade: K=96 -> +/-32, 64 -> +/-64, 32 -> +/-96, 16 -> +/-112).
    // Range from the constants; the DEFAULT stays 64, NOT the new 96 ceiling, so loading an
    // existing patch keeps the averaging it was voiced with — and at the wider pool that
    // default now affords +/-64 of jog where it used to afford +/-32.
    m->configParam(DEPTH_R_PARAM, (float)redDot::scrub::kMinCopulaK, (float)redDot::scrub::COPULA_K, 64.f, "Rhythm MA depth", " draws");
    m->configParam(DEPTH_M_PARAM, (float)redDot::scrub::kMinCopulaK, (float)redDot::scrub::COPULA_K, 64.f, "Melody MA depth", " draws");
    m->configParam(DEPTH_Q_PARAM, (float)redDot::scrub::kMinCopulaK, (float)redDot::scrub::COPULA_K, 64.f, "Q-mix MA depth", " draws");
    m->paramQuantities[DEPTH_R_PARAM]->snapEnabled = true;
    m->paramQuantities[DEPTH_M_PARAM]->snapEnabled = true;
    m->paramQuantities[DEPTH_Q_PARAM]->snapEnabled = true;

    // ── REVERSE MODE (CC_PROMPT_CLOCK_GATE_REVERSE) ──────────────────────────────────
    // Two arming sources, one pending flip, one light. The button and the G4 edge both
    // call engine.armReverse(); the commit is the engine's phrase-wrap latch, so neither
    // source can flip direction mid-phrase. The light shows pending, not active.
    m->configButton(REVERSE_PARAM, "Reverse (arms at the next phrase boundary)");
    m->configInput(GATE4_INPUT, "Gate 4 / assignable (reverse toggle)");

    // Mode E manual phase (full range = one upward ramp = one bar). Fallback when CV1
    // is unpatched; automatable by a host to drive Mode E from a DAW phase modulator.
    m->configParam(PHASE_PARAM, 0.f, 1.f, 0.f, "Mode E phase (when CV1 unpatched)", "%", 0.f, 100.f);
    // PHASE TIER Stage 2: the SUBPHASE CALIBRATION — the regionSize the transport phase is
    // quantised to when CV3 (the subphase input) is patched. Quarter .. bar, CONTINUOUS
    // (the design doc: "anything between (quarter-note → bar)"). Knob 0..1 →
    // regionSixteenths = 4 + 12·v; default 1.0 = one bar. Unpatched CV3 ignores it (Stage 1).
    m->configParam(SUBPHASE_CAL_PARAM, 0.f, 1.f, 1.f, "Subphase calibration (region: quarter .. bar)", "%", 0.f, 100.f);
    // ── THE PHASE-DISTORTION EXPANDER MODEL (PHASE_DISTRIBUTION_SPEC §14, Task 3) —
    // the TWO INDICES: which of the distribution expander's EIGHT parameter sets this
    // Monsoon's phase tier reads, which its subphase tier reads. 1..8, the DEFAULTS
    // (2N−1 / 2N for Monsoon N = the pairId) are applied DYNAMICALLY on a fresh
    // module at the pairId latch (updateExpanderPointers) — the static config default
    // below is the N=1 case (sets 1 and 2, "a single Monsoon uses channels 1 and 2
    // with no setup"). Integer picks: the read site rounds+clamps. NO PANEL KNOBS
    // (Rodney: "No new knobs on monsoon. Context menu choice for index only.") —
    // the params are INVISIBLE (no widget binds): the pick lives in MonsoonWidget's
    // context menu, which sets the param directly; Rack auto-persists params, so
    // the picks save with the patch. snapEnabled keeps menu-written values integer
    // too (harmless, and any future quantity-driven writer stays on the 1..8 grid).
    m->configParam(PHASE_SET_PARAM,    1.f, 8.f, 1.f, "Phase set (which distribution set distorts the phase tier)")   ->snapEnabled = true;
    m->configParam(SUBPHASE_SET_PARAM, 1.f, 8.f, 2.f, "Subphase set (which distribution set distorts the subphase tier)")->snapEnabled = true;
    m->configButton(LOCK_PARAM,   "Lock");
    m->configButton(MUTE_PARAM,   "Mute");
    m->configButton(MODE_PARAM,   "Mode (Cycle Clock-Gate-Phase)");
    m->configButton(RESET_BUTTON_PARAM,  "Reset");
    m->configButton(RUN_GATE_PARAM,      "Run/Stop");

    // I/O
    m->configInput(CLK_INPUT,   "Clock");
    m->configInput(GATE1_INPUT, "Gate In 1");
    m->configInput(GATE2_INPUT, "Gate In 2");
    m->configInput(CV1_INPUT,   "CV In 1");
    m->configInput(CV2_INPUT,   "CV In 2");
    m->configInput(CV3_MOD_INPUT,   "CV3 assignable mod (slew/mix)");
    m->configInput(GATE3_MOD_INPUT, "Gate3 assignable mod (trial die / reseed toggles)");
    m->configInput(ACCENT_CV_INPUT, "Accent Probability CV");

    m->configInput(RESET_TRIGGER_INPUT, "Reset (phrase restart)");
    m->configInput(SEED_INPUT,   "Seed CV (0..10V)");
    m->configInput(LENGTH_INPUT, "Pattern Length CV (0..10V)");
    m->configInput(OFFSET_INPUT, "Pattern Offset CV (0..10V)");
    m->configInput(RUN_GATE_INPUT, "Run/Stop Gate");

    // DNA Gate Inputs

    m->configOutput(GATE_OUTPUT,           "Gate");
    m->configOutput(CV_OUTPUT,             "1V/Oct");
    m->configOutput(SEED_OUTPUT,           "Seed Voltage Out (0..10V)");
    m->configOutput(RESET_TRIGGER_OUTPUT,  "Reset Trigger Out");
    m->configOutput(RUN_GATE_OUTPUT,       "Run Gate Out");
    m->configOutput(STEP_GATE_OUTPUT,        "Step Gate (legato/tie removed -- every sub-note articulated)");
    m->configOutput(STEP_LEGATO_GATE_OUTPUT, "Step Legato Gate (sub-note articulations INSIDE slurs; silent on isolated notes)");
    m->configOutput(ACCENT_OUTPUT,         "Accent Gate (high when accented)");
}