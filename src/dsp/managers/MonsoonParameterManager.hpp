#pragma once
#include "../NoteValues.hpp"   // NUM_NOTE_VALUES (getNoteValueNorm's range — DOTTED BUILD)

#include <cmath>
#include <array>
#include "rack.hpp"

struct MonsoonInterchangeExpander;
struct MonsoonStraitsExpander;

/**
 * ParameterManager
 * 
 * Encapsulates all parameter reading logic from Monsoon, centralizing:
 *   1. Knob value retrieval
 *   2. CV input application and attenuverter scaling
 *   3. Expander value fetching (semitone, octave, poly rest)
 *   4. CV offset tracking (cv2Offsets, cv1LoOffset, cv1HiOffset)
 *   5. Clamping and range validation
 * 
 * By centralizing parameter logic, we reduce Monsoon class complexity and
 * make parameter behavior consistent and easier to understand.
 */
class ParameterManager {
public:
    ParameterManager(rack::engine::Module* mainModule,
                     MonsoonInterchangeExpander** cachedExpander,
                     MonsoonStraitsExpander** cachedPolyVoiceExpander)
        : mainModule(mainModule),
          cachedExpander(cachedExpander),
          cachedPolyVoiceExpander(cachedPolyVoiceExpander) {}
    
    // ──── Core Parameter Getters ────────────────────────────────────────────
    
    /// Note length grid value with CV2 offset applied — the ENGINE index (the table's
    /// strict-duration order); the ONE translation from the param's DIAL SLOT.
    float getNoteValue() const;
    /// The raw dial slot (0..NUM-1, CV applied) — the param's own domain: the knob's
    /// detents, the arc labels, and the mod-arc norm all live in slot space.
    float getNoteValueDial() const;
    
    /// Variation probability (0–1) with CV2 offset
    float getVariation() const;
    /// knob + CV2 + Junction, NO clamp — the bipolar step-advance source
    /// (CC_PROMPT_STEP_ADVANCE_CONSUMPTION Stage 2): the negative half is real
    /// (CV2's normalized range is bipolar), the ADVANCE consumer clamps it [-1,+1].
    float getVariationUnclamped() const;
    /// GATE MODE ONLY (CC_PROMPT_STEP_ADVANCE_FREEZE_AND_BIPOLAR, the BIPOLAR SCOPE):
    /// the mode-conditional reinterpretation — the KNOB remaps to (2*knob - 1) so it
    /// ALONE reaches negative ("positive step forward, negative step back"), CV2 +
    /// Junction added on top; the gate-mode write clamps [-1,+1]. Clock/phase keep
    /// the UNIPOLAR note-length reads (getVariation / variationAmount) — untouched.
    float getVariationGateUnclamped() const;
    
    /// Legato probability (0–1) with CV2 offset
    float getLegato() const;
    
    /// Rest probability (0–1) with CV2 offset
    float getRestUnclamped() const;   ///< knob + CV2 + Junction, NO clamp (Causeway added downstream)
    float getRest() const;
    
    /// Accent probability (0–1) with direct CV input (0–10V = 0–100%)
    float getAccentUnclamped() const; ///< knob + accent CV + Junction + CV2, NO clamp
    float getAccent() const;

    /// Q-mix level (0–1) — threshold the mono voice's q-mix draw compares against (Task 4)
    float getQmixLevel() const;

    /// Big-5 effective values NORMALISED to 0..1 (for modulation visualisation).
    /// These reuse the effective-value getters above; NOTE_VALUE is divided by the
    /// dial's span so all five share a 0..1 range the widgets can compare to knob
    /// position.
    // Normalize over the param's ACTUAL range 0..NUM_NOTE_VALUES-1 (DOTTED BUILD:
    // 12 values, indices 0..11 — was 8) so this matches paramQuantities->
    // getScaledValue() (the mod-arc's setNorm). A hardcoded divisor desynced set
    // vs mod and left a permanent arc.
    float getNoteValueNorm() const { return getNoteValueDial() / (float)(NUM_NOTE_VALUES - 1); }
    float getVariationNorm() const { return getVariation(); }
    float getLegatoNorm()    const { return getLegato(); }
    float getRestNorm()      const { return getRest(); }
    float getAccentNorm()    const { return getAccent(); }
    /// True if any big-5 modulation source is currently contributing an offset.
    bool  anyBig6Modulated() const {
        for (int i = 0; i < 6; ++i) if (junctionOffsets[i] != 0.f) return true;
        for (int i = 0; i < 6; ++i) if (cv2Offsets[i]   != 0.f) return true;
        return false;
    }
    // Per-LANE modulation test (0=note,1=variation,2=legato,3=rest,4=accent,5=qmix).
    // The mod-arcs must gate on THEIR OWN lane — using the global anyBig6Modulated()
    // marked every big-6 arc active whenever ANY lane was modulated, so turning an
    // unmodulated knob (while another lane was modulated) drew a stray arc/trail.
    // BOTH arrays are 6 wide even though CV2 has no q-mix mode: this reads
    // cv2Offsets[lane] unconditionally, so widening junctionOffsets alone would read
    // cv2Offsets[5] out of bounds. Index 5 of cv2Offsets is simply never written.
    bool  big6LaneModulated(int lane) const {
        if (lane < 0 || lane > 5) return false;
        return junctionOffsets[lane] != 0.f || cv2Offsets[lane] != 0.f;
    }
    /// Slew effective values (bipolar -1..+1); mix still 0..1. True if any CV3 offset active.
    float getRhythmSlewNorm() const { return getRhythmSlew(); }
    float getMelodySlewNorm() const { return getMelodySlew(); }
    float getQmixSlewNorm()   const { return getQmixSlew(); }
    // Display-normalised scrub (0..1, 0.5 = live): the raw getter now returns a signed
    // draw OFFSET (Part B offset-direct), so viz consumers get a stable unit interval.
    // Display-normalised scrub (0..1, 0.5 = live): the raw getter now returns a signed
    // draw OFFSET (Part B offset-direct), so viz consumers keep a stable unit interval.
    float getRhythmMixNorm()  const {
        const float range = scrubCvScale_[0] > 0.f ? scrubCvScale_[0] : 1.f;
        return rack::math::clamp(0.5f + getRhythmMix() / (2.f * range), 0.f, 1.f);
    }
    float getMelodyMixNorm()  const { return getMelodyMix(); }
    float getQmixMixNorm()    const { return getQmixMix(); }
    bool  anyCv3Modulated() const {
        for (int i = 0; i < 6; ++i) if (cv3Offsets[i] != 0.f) return true;
        return false;
    }
    // Per-LANE CV3 test (0=rhythmSlew,1=melodySlew,2=rhythmMix,3=melodyMix,
    // 4=qmixSlew,5=qmixMix — Task 4 appended QMIX at the end so R/M lane indices
    // stay stable). Same fix as big6LaneModulated: the slew/mix arcs must gate on
    // THEIR OWN lane, else modulating one (e.g. rhythm slew) marks all active and
    // they trail when turned.
    bool  cv3LaneModulated(int lane) const {
        if (lane < 0 || lane > 5) return false;
        return cv3Offsets[lane] != 0.f;
    }
    /// Pitch sliders, normalised 0..1 (semitones native 0..1; octaves /8).
    float getSemitoneNorm(int i) const { return getSemitone(i); }
    float getOctaveLoNorm() const { return getOctaveLo() / 8.f; }
    float getOctaveHiNorm() const { return getOctaveHi() / 8.f; }
    /// True if any pitch slider's effective value differs from its raw param
    /// (i.e. expander/CV1 is modulating it). Compared with a small epsilon.
    bool  anyPitchModulated() const;
    // Per-LANE pitch modulation test (0..11 = semitones, 12 = octaveLo, 13 = octaveHi).
    // Same per-lane fix as big6/cv3: each light slider's arc must gate on ITS OWN
    // lane, else modulating one pitch element marks the whole group active and the
    // others trail when turned manually. Defined in the .cpp (needs the getters).
    bool  pitchLaneModulated(int lane) const;
    
    /// Transpose in semitones (-12 to +12)
    float getTranspose() const;

    /// Playable dice slew amounts (0–1)
    float getRhythmSlew() const;
    float getMelodySlew() const;
    float getQmixSlew() const;
    float getRhythmMix() const;
    float getMelodyMix() const;
    float getQmixMix() const;

    // Part B: per-stream MA depth K (1..64, snapped int)
    int getRhythmDepth() const;
    int getMelodyDepth() const;
    int getQmixDepth()  const;

    // Part B: the ACTIVE scrub range per stream (R/M/Q) = maxScrubForK(stream depth K).
    // Scales CV so full CV travel == full current range, and normalises the viz. Fixed
    // at +/-32 (COPULA_K) until the per-stream depth control lands, which pokes this
    // each control tick.
    void setScrubRanges(float r, float m, float q) { scrubCvScale_[0]=r; scrubCvScale_[1]=m; scrubCvScale_[2]=q; }
    
    // ──── Octave Range Getters ──────────────────────────────────────────────
    
    /// Lowest playable octave (0–8) with expander CV and transient CV1 offset
    float getOctaveLo() const;
    
    /// Highest playable octave (0–8) with expander CV and transient CV1 offset
    float getOctaveHi() const;
    
    /// Set transient CV1 Lo offset (from CV1 mode 2, not persisted)
    void setCv1LoOffset(float offset) { cv1LoOffset = offset; }
    
    /// Set transient CV1 Hi offset (from CV1 mode 3, not persisted)
    void setCv1HiOffset(float offset) { cv1HiOffset = offset; }
    
    // ──── Semitone Probability Getters ──────────────────────────────────────
    
    /// Get semitone probability (0–1) with expander CV input applied
    /// voiceIdx: 0 = voice 2, ..., 6 = voice 8 (for poly rest)
    float getSemitone(int semIdx) const;
    
    // ──── Poly Voice Rest Probability ───────────────────────────────────────
    
    /// Get rest probability for poly voice (voiceIdx 0–6 maps to voices 2–8)
    /// Falls back to 0.1 if no poly voice expander
    float getPolyRest(int voiceIdx) const;
    float getPolyAccent(int voiceIdx) const;
    /// Per-voice q-mix LEVEL (Task 4 poly): the level this voice's q-mix draw is thresholded
    /// against, mirroring getPolyRest/getPolyAccent EXACTLY. Reads the Straits expander's
    /// POLY_QMIX_PARAM_* knobs (voices 2..16). Voice-1/mono q-mix level is Monsoon's own
    /// QMIX_LEVEL_PARAM (getQmixLevel) — not part of this per-voice poly accessor.
    /// Falls back to 0 (never generated → always quantised, legacy behaviour) if no expander.
    float getPolyQmixLevel(int voiceIdx) const;
    /// Per-voice VARIATION probability, mirroring getPolyRest. Reads the Straits expander's
    /// POLY_VARIATION_PARAM_* knobs. Falls back to Monsoon's VARIATION_PARAM if no expander.
    float getPolyVariation(int voiceIdx) const;
    /// Per-voice LEGATO probability, mirroring getPolyRest. Reads the Straits expander's
    /// POLY_LEGATO_PARAM_* knobs. Falls back to Monsoon's LEGATO_PARAM if no expander.
    float getPolyLegato(int voiceIdx) const;
    
    // ──── CV2 Offset Management ──────────────────────────────────────────────
    
    /// Set CV2 offset for a parameter (0 = note value, 1 = variation, 2 = legato, 3 = rest, 4 = accent).
    /// There is NO q-mix mode on CV2 — its mode 5 is already the quantiser input
    /// (MODE_COLLAPSE_6_TO_3 "CV2 role clash"), so index 5 of cv2Offsets stays unwritten.
    /// Q-mix reaches the big-6 path through the Junction only.
    void setCv2Offset(int paramIdx, float offset) { // 5 CV2 targets (0-4); see above
        if (paramIdx >= 0 && paramIdx < 5) {
            cv2Offsets[paramIdx] = offset;
        }
    }
    
    /// Get all CV2 offsets (for debugging/persistence) — 6 elements, index 5 unwritten
    const float* getCv2Offsets() const { return cv2Offsets; }
    const float* getCv3Offsets() const { return cv3Offsets; }
    const float* getJunctionOffsets() const { return junctionOffsets; }
    
    /// Clear all CV2 offsets
    void clearCv2Offsets() {
        // (was two loops, i<4 then i<5 — a width migration that added a line instead of
        // editing one. The second superseded the first, so it never misbehaved.)
        for (int i = 0; i < 6; ++i) cv2Offsets[i] = 0.f;
    }

    // ──── CV3 Offset Management ──────────────────────────────────────────────

    /// Set CV3 offset (0=R Slew, 1=M Slew, 2=R Mix, 3=M Mix, 4=Q Slew, 5=Q Mix)
    void setCv3Offset(int paramIdx, float offset) {
        if (paramIdx >= 0 && paramIdx < 6) {
            cv3Offsets[paramIdx] = offset;
        }
    }

    /// Clear all CV3 offsets
    void clearCv3Offsets() {
        for (int i = 0; i < 6; ++i) cv3Offsets[i] = 0.f;
    }

    // ──── Junction Expander Offset Management ───────────────────────────────────
    // Big-6 CV (x attenuverter) offsets from the Junction expander, summed into the
    // matching getters. Index: 0 note value, 1 variation, 2 legato, 3 rest, 4 accent,
    // 5 q-mix (added 2026-12-08 — q-mix is one of Monsoon's big knobs and was the only
    // one with no Junction row).
    void setJunctionOffset(int i, float offset) {
        if (i >= 0 && i < 6) junctionOffsets[i] = offset;
    }
    void clearJunctionOffsets() {
        for (int i = 0; i < 6; ++i) junctionOffsets[i] = 0.f;
    }

    // CV1 BPM Offset
    float cv1BpmOffset = 0.f;
    void clearCv1BpmOffset() { cv1BpmOffset = 0.f; }

private:
    rack::engine::Module* mainModule;
    MonsoonInterchangeExpander** cachedExpander;
    MonsoonStraitsExpander** cachedPolyVoiceExpander;
    
    // CV2-aware offsets for note value, variation, legato, rest, accent
    float cv2Offsets[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f}; // 6 to match junctionOffsets; [5] unwritten (no CV2 q-mix mode)
    // CV3 offsets for rhythm slew, melody slew, rhythm mix, melody mix,
    // qmix slew, qmix mix (Task 4 appended QMIX at 4,5 — R/M indices unchanged)
    float cv3Offsets[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    std::array<float, 3> scrubCvScale_ = {32.f, 32.f, 32.f};   // Part B: active scrub range per stream (R/M/Q)
    // Junction expander offsets: note value, variation, legato, rest, accent
    float junctionOffsets[6] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};   // 5 = q-mix
    
    // Transient CV1 mode offsets (never persisted)
    float cv1LoOffset = 0.f;
    float cv1HiOffset = 0.f;
    
    // Helper: read parameter safely with bounds
    float readParam_(int paramId, float minVal, float maxVal) const;
    
    // Helper: read input voltage safely
    float readInput_(int inputId) const;
};
