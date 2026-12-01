#pragma once

#include "rack.hpp"

/**
 * UIManager
 *
 * Encapsulates all LED/light management and visual state handling.
 *
 * Centralizes:
 *   1. Status light updates (dice, lock, mute, run, reset)
 *   2. Expander indicator lights (green for valid, red for multiple)
 *   3. Mode selector lights (A, B, C, D)
 *   4. Step ring indicator lights
 *   5. Semitone LED brightness (red channel for note playing flash)
 *   6. Button trigger processing (dice, lock, mute, mode)
 *
 * Design: UIManager reads module state and updates lights.
 * It is NOT responsible for what logic triggers state changes (that's in process()).
 * It IS responsible for translating module state into visual feedback.
 *
 * RATE MANAGER (CC_PROMPT_RATE_MANAGER_START): the light-update CADENCE is owned by
 * Monsoon's RateManager (the Frame tier); UIManager no longer holds a divider
 * reference (it never called it — the member was vestigial).
 */
class UIManager {
public:
    explicit UIManager(rack::engine::Module* mainModule)
        : mainModule(mainModule) {}
    
    // ──── Status Light Updates ──────────────────────────────────────────────
    
    /// Update dice lights (rhythm, melody and qmix). qmixSeedPending defaults to false so the
    /// batch updateAllLights() (which has no qmix state) still compiles; the live per-block path
    /// in Monsoon.cpp passes engine.pe.isQmixSeedPending() explicitly.
    // reversePending is PASSED IN, not read off mainModule: this manager holds a
    // type-erased rack::engine::Module* (it touches only lights/params), so it cannot
    // see Monsoon::engine. Same shape as the three seed flags above it.
    void updateDiceLights(bool rhythmSeedPending, bool melodySeedPending, bool qmixSeedPending = false,
                          bool reversePending = false);
    
    /// Update lock indicator light
    void updateLockLight(bool locked);
    
    /// Update mute indicator light
    void updateMuteLight(bool muted);
    
    /// Update run gate light
    void updateRunGateLight(bool runGateActive);
    
    /// Update reset light with smoothing
    void updateResetLight(bool resetArmed, float sampleTime);
    
    // ──── Expander Indicator Lights ─────────────────────────────────────────
    
    /// Update expander indicator lights (green=1 connected, red=multiple)
    void updateExpanderLights(int scaleCount, int dnaCount, int polyCount);
    
    // ──── Mode Selector Lights ──────────────────────────────────────────────
    
    /// Update mode selection lights (only one mode light on at a time)
    void updateModeLights(int currentMode, int& lastMode);
    
    // ──── Step Ring Lights ──────────────────────────────────────────────────
    
    /// Update 16-step ring indicator lights based on step brightness values
    void updateStepLights(const float* stepBrightness, int count);

    /// BAR 1/BAR 2 — the inner-disc bar indicator (D10 (2) as amended by D15): the two
    /// LEDs inside the ring center. Brightness comes from SequencerEngine::
    /// getBarLightBrightness (the playhead's own gate — one gate, two surfaces).
    void updateBarLights(float bar1, float bar2);
    
    // ──── Semitone LED Brightness ───────────────────────────────────────────
    
    /// FADER_SEQ_QUANT_COLOURS: drive the semitone-fader flash channels. Per degree: seq>0&&quant>0
    /// -> blue (both); seq>0 -> red (generated); quant>0 -> green (quantised); else off. ch0 (white
    /// weight) is driven by the slider widget from the param value.
    void updateSemitoneFlashLights(const float* seqBrightness, const float* quantBrightness, int count);
    
    // ──── Button Trigger Processing ─────────────────────────────────────────
    
    /// Process dice button triggers and return if any triggered
    bool processDiceButtons(bool& rhythmTriggered, bool& melodyTriggered, bool& qmixTriggered);
    bool processLastDiceButtons(bool& rhythmTriggered, bool& melodyTriggered, bool& qmixTriggered);
    
    /// Process lock button trigger
    bool processLockButton();
    
    /// Process mute button trigger
    bool processMuteButton();
    
    /// Process mode selector button trigger (cycles A -> B -> C -> D -> A)
    bool processModeButton(int& modeSelect);
    
    // ──── Batch Updates ────────────────────────────────────────────────────
    
    /// Update all lights at once (called once per Frame-tier tick — see Monsoon::process)
    void updateAllLights(bool rhythmSeedPending,
                         bool melodySeedPending,
                         bool locked,
                         bool muted,
                         bool runGateActive,
                         bool resetArmed,
                         int scaleCount,
                         int dnaCount,
                         int polyCount,
                         int currentMode,
                         int& lastMode,
                         const float* stepBrightness, int stepCount,
                         const float* semiLedBrightness, int semiCount,
                         float sampleTime);

private:
    rack::engine::Module* mainModule;
    
    // Button trigger state
    rack::dsp::SchmittTrigger diceRTrigger;
    rack::dsp::SchmittTrigger diceMTrigger;
    rack::dsp::SchmittTrigger diceQTrigger;      // Task 4 (QMIX dice)
    rack::dsp::SchmittTrigger lastDiceRTrigger;
    rack::dsp::SchmittTrigger lastDiceMTrigger;
    rack::dsp::SchmittTrigger lastDiceQTrigger;  // Task 4 (QMIX last-dice)
    rack::dsp::SchmittTrigger lockTrigger;
    rack::dsp::SchmittTrigger muteTrigger;
    rack::dsp::SchmittTrigger modeTrigger;
    
    // Helper: Set expander light with dual-channel (green/red)
    void setExpanderLight_(int lightId, int count);
};
