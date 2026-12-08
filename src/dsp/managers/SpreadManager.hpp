#pragma once
#include <rack.hpp>
#include <array>
#include <algorithm>
#include <cmath>
#include "../SpreadInterp.hpp"
#include "../VoiceResolver.hpp"   // kVoiceSlots (16-wide slot banks)

namespace redDot {

/**
 * SpreadManager
 * 
 * Refactored spread interpolation engine.
 * 
 * Concept:
 *   Spread interpolates between original poly voice random draw and a target:
 *   - Target option 1: Average of active poly voices (creates cohesion)
 *   - Target option 2: Mono voice draw (creates mono-to-poly blending)
 * 
 * Interpolation formula:
 *   interpolated = original + (target - original) * spread
 *   
 * At spread=0.0:    Uses original poly draw (no interpolation)
 * At spread=0.5:    Halfway between original and target
 * At spread=1.0:    Uses target value completely
 * 
 * Active Voice Detection:
 *   For Straits East (7 voices): Uses voices 2-8 (from SequencerEngine)
 *   For Straits West (8 voices): Uses voices 9-16 (from SequencerEngine)
 *   Average is calculated from ONLY active/requested voices
 *   If polyphony=4, average uses only 4 voices
 *   If polyphony=7, average uses all 7 voices
 * 
 * Implementation:
 *   - Macro poly: Same spread applied to all voices (global)
 *   - Per-voice poly: Different spread per voice (independent)
 *   - Mono: No spread (optional feature)
 * 
 * Usage:
 *   SpreadManager mgr(patternEngine);
 *   mgr.setSequencerEngine(sequencerEngine);  // For active voice count
 *   mgr.setSpread(voiceIdx, lane, 0.5);
 *   float interpolated = mgr.getInterpolatedValue(voiceIdx, lane, step);
 */

struct SpreadManager {
  PatternEngine* patternEngine = nullptr;
  SequencerEngine* sequencerEngine = nullptr;  // For active voice count
  int numVoices = 7;  // 7 for East, 8 for West, 1 for Mono
  int startVoiceIdx = 0;  // 0 for East (voices 2-8), 8 for West (voices 9-16)
  // True when this manager represents the MONO MASTER strand (V1) display — its view
  // is always voice 1, so original must be the MONO draw regardless of how many poly
  // voices exist. Without this, a mono manager with
  // numVoices>1 (e.g. Mono widget defaulting to 7) interpolated V1 from a POLY draw,
  // breaking the voice-1 self-target no-op (positive V1 spread wrongly moved V1).
  bool monoContext = false;
  
  // Spread values: [voiceSlot][lane]. Slot-indexed, 16-wide (slot 0 = V1/mono,
  // 1..15 = V2..V16) — was [8], so slot-8..14 writes (East pushes voiceSlot
  // 1..15) ran off the end into the average cache below. Lane order is the
  // unified lane order (MEL/OCT/QMIX/REST/ACC/VAR/LEG).
  std::array<std::array<float, 7>, dotModular::VoiceResolver::kVoiceSlots> spread = {};   // [16 slots][7 lanes]

  // ── Average-poly display cache ───────────────────────────────────────────
  // calculateAveragePolyValue() was called 48x/UI-frame (3 lanes x 16 steps),
  // each independently looping the active voices — heaviest on East (up to 15
  // voices). The averaged grid only changes when the poly arrays or the active
  // voice count change, so cache the 3x16 grid and rebuild it at most once per
  // frame, and only when a cheap checksum of the inputs differs.
  mutable std::array<std::array<float, 16>, 7> avgCache_ = {};
  mutable float avgChecksum_ = -1.f;
  mutable int   avgValid_ = 0;
  
  SpreadManager(PatternEngine* pe = nullptr, int nVoices = 7, int startVoice = 0)
    : patternEngine(pe), numVoices(nVoices), startVoiceIdx(startVoice) {
    // Initialize spreads to 0 (no interpolation)
    for (int v = 0; v < dotModular::VoiceResolver::kVoiceSlots; ++v) {
      for (int l = 0; l < 7; ++l) {
        spread[v][l] = 0.0f;
      }
    }
  }
  
  // ===== CONFIGURATION =====
  
  // Set SequencerEngine reference for active voice detection
  // This allows average calculation to use only currently requested voices
  void setSequencerEngine(SequencerEngine* se) {
    sequencerEngine = se;
  }
  
  
  // Storage bound = the 16-wide slot bank (numVoices stays the ACTIVE-voice
  // count for the average logic — it must not gate storage, or V16 (slot 15)
  // can never hold a spread value).
  void setSpread(int voiceIdx, int lane, float value) {
    if (voiceIdx >= 0 && voiceIdx < dotModular::VoiceResolver::kVoiceSlots && lane >= 0 && lane < 7) {
      spread[voiceIdx][lane] = rack::math::clamp(value, -1.0f, 1.0f);
    }
  }
  
  float getSpread(int voiceIdx, int lane) const {
    if (voiceIdx >= 0 && voiceIdx < dotModular::VoiceResolver::kVoiceSlots && lane >= 0 && lane < 7) {
      return spread[voiceIdx][lane];
    } // Default to 0.0f if out of bounds, meaning no spread
    return 0.0f;
  }
  
  // (setMacroSpread DELETED — dead code: zero callers, a [0,1] clamp on bipolar spread
  // values, and a numVoices-bounded loop over the 16-wide slot bank. The real fan-out
  // is SandsParameterManager::setSpreadAll. Historical docs: SPREADMANAGER_GUIDE.md.)
  
  float getMacroSpread(int lane) const {
    // Return first voice's spread (assuming all are same)
    return (numVoices > 0) ? spread[0][lane] : 0.0f;
  }
  
  // ===== INTERPOLATION TARGET CALCULATION =====
  
  /**
   * Get the interpolation target value for a given voice/lane/step.
   * 
   * This is the value we interpolate toward based on the selected target mode.
   */
  float getInterpolationTarget(int voiceIdx, int lane, int step) const {
    if (!patternEngine) return 0.5f;
    
    return getMonoDrawValue(lane, step);   // spread target is always voice 1
  }
  
  /**
   * Calculate average of active poly voice draws for a given lane/step.
   * 
   * Uses only the voices actually requested by current polyphony setting.
   * For Straits East: voices from startVoiceIdx to startVoiceIdx+polyphony-1
   * For Straits West: voices from startVoiceIdx to startVoiceIdx+polyphony-1
   * 
   * Example:
   *   Straits East with polyphony=4 (voices 2-5)
   *   Calculates average of polyRhythmRandom[0-3] (voices 2-5)
   *   
   *   Straits West with polyphony=6 (voices 9-14)
   *   Calculates average of polyRhythmRandom[0-5] (voices 9-14)
   */
  float calculateAveragePolyValue(int lane, int step) const {
    if (!patternEngine || step < 0 || step >= 16 || lane < 0 || lane > 4) return 0.5f;
    refreshAverageCache_();
    return avgCache_[lane][step];
  }

  // Rebuild the cached 3x16 average grid in ONE pass over the active voices,
  // but only when a cheap checksum of the inputs (active count + a sampling of
  // the poly arrays) changes. Replaces 48 independent per-cell voice-loops per
  // frame with a single guarded batch.
  void refreshAverageCache_() const {
    if (!patternEngine) return;
    int activeVoiceCount = std::min(getActiveVoiceCount(), numVoices);
    if (activeVoiceCount <= 0) {
      if (avgValid_ && avgChecksum_ == 0.f) return;
      // avgCache_ is 7 lanes wide; this reset ran to 5, so on the no-active-voices path
      // VARIATION and LEGATO kept whatever stale averages were left behind.
      for (int l = 0; l < 7; ++l) for (int s = 0; s < 16; ++s) avgCache_[l][s] = 0.5f;
      avgChecksum_ = 0.f; avgValid_ = 1; return;
    }
    // Cheap checksum: active count + a few sampled cells. Catches re-rolls and
    // voice-count changes without summing the whole grid every frame.
    float cs = activeVoiceCount * 1000.f;
    // STRONG types (CC_PROMPT_STRONG_TYPES): minted slots (1 = V2's slot; the count = the
    // last active slot — same cells the int calls addressed).
    cs += patternEngine->polyRandom(dotModular::VoiceResolver::slot(2), dotModular::LaneId{SequencerEngine::PL_REST})[0]
        + patternEngine->polyRandom(dotModular::VoiceResolver::slot(activeVoiceCount + 1), dotModular::LaneId{SequencerEngine::PL_MELODY})[7]
        + patternEngine->polyRandom(dotModular::VoiceResolver::slot(2), dotModular::LaneId{SequencerEngine::PL_OCTAVE})[15]
        + patternEngine->polyRandom(dotModular::VoiceResolver::slot(activeVoiceCount + 1), dotModular::LaneId{SequencerEngine::PL_ACCENT})[3];
    if (avgValid_ && cs == avgChecksum_) return;   // unchanged → keep cache

    const float inv = 1.f / activeVoiceCount;
    for (int s = 0; s < 16; ++s) {
      float r = 0.f, m = 0.f, o = 0.f, a = 0.f, q = 0.f;
      // voiceSlot loop: slots 1..activeVoiceCount = V2..V(last active). Was
      // v = 0..count-1 — pre-Phase-A polyRandom(bank) semantics that averaged
      // V1's row and dropped the top active voice.
      for (int v = 1; v <= activeVoiceCount; ++v) {
        // v = voiceSlot; slot(V) takes the VOICE number (= v+1)  [CC_PROMPT_STRONG_TYPES]
        const auto vs = dotModular::VoiceResolver::slot(v + 1);
        r += patternEngine->polyRandom(vs, dotModular::LaneId{SequencerEngine::PL_REST})[s];
        m += patternEngine->polyRandom(vs, dotModular::LaneId{SequencerEngine::PL_MELODY})[s];
        o += patternEngine->polyRandom(vs, dotModular::LaneId{SequencerEngine::PL_OCTAVE})[s];
        a += patternEngine->polyRandom(vs, dotModular::LaneId{SequencerEngine::PL_ACCENT})[s];
        q += patternEngine->polyRandom(vs, dotModular::LaneId{SequencerEngine::PL_QMIX})[s];
      }
      avgCache_[0][s] = r * inv;
      avgCache_[1][s] = m * inv;
      avgCache_[2][s] = o * inv;
      avgCache_[3][s] = a * inv;
      avgCache_[4][s] = q * inv;
    }
    avgChecksum_ = cs; avgValid_ = 1;
  }

  
  /**
   * Get the number of active voices from SequencerEngine.
   * 
   * This reflects the actual polyphony setting currently in use.
   * (Retained for voice-count bookkeeping.)
   */
  int getActiveVoiceCount() const {
    if (!sequencerEngine) return numVoices;
    
    // Access polyphony from SequencerEngine
    // The SequencerEngine.polyphony field tracks how many voices are active
    return std::min(sequencerEngine->numPolyVoices, numVoices);
  }
  
  /**
   * Get mono voice draw value for reference interpolation.
   * 
   * This lets poly voices pull toward mono voice behavior.
   */
  float getMonoDrawValue(int lane, int step) const {
    if (!patternEngine || step < 0 || step >= 16) return 0.5f;
    
    switch (lane) {
      case 0:  // REST
        return patternEngine->rhythmRandom[step];
      case 1:  // MELODY
        return patternEngine->melodyRandom[step];
      case 2:  // OCTAVE
        return patternEngine->octaveRandom[step];
      case 3:  // ACCENT
        return patternEngine->accentRandom[step];
      case 4:  // QMIX
        return patternEngine->qmixRandom[step];
      default:
        return 0.5f;
    }
  }
  
  // ===== INTERPOLATION CALCULATION =====
  
  /**
   * Get the original (uninterpolated) value for a voice/lane/step.
   */
  float getOriginalValue(int voiceIdx, int lane, int step) const {
    if (!patternEngine || voiceIdx < 0 || voiceIdx >= dotModular::VoiceResolver::kVoiceSlots) return 0.5f;
    if (lane < 0 || lane > 4 || step < 0 || step >= 16) return 0.5f;
    // Lane is the UNIFIED PL_* order (MEL=0, OCT=1, QMIX=2, REST=3, ACC=4 — the lane
    // unification made this an identity into polyRandom: editor lane == engine lane).
    // (This switch used to translate the OLD spread order 0=REST/1=MEL/2=OCT/3=ACC/4=QMIX.)
    return patternEngine->polyRandom(dotModular::VoiceResolver::slot(voiceIdx + 1), dotModular::LaneId{lane})[step];
  }
  
  /**
   * Apply interpolation formula between original and target.
   * 
   * Formula:
   *   interpolated = original + (target - original) * spread
   * 
   * At spread=0.0:  interpolated = original
   * At spread=1.0:  interpolated = target
   * At spread=-1.0: interpolated = (1 - target)
   */
  float interpolate(float original, float targetValue, float spreadAmount) const {
    float result;
    if (spreadAmount == 0.0f) result = original;
    if (spreadAmount > 0.0f) {
      result = original + (targetValue - original) * spreadAmount;
    } else { // spreadAmount < 0.0f
      // Interpolate towards (1 - targetValue)
      result = original + ((1.0f - targetValue) - original) * std::abs(spreadAmount);
    }
    return rack::math::clamp(result, 0.0f, 1.0f);
  }
  
  /**
   * Get the final interpolated value (display/DSP shape).
   *
   * CC_PROMPT_UI_TO_RESOLVER_SPEC step 2: TEST-ONLY ORACLE now — the uniformity
   * harness (test_lane_voice_uniformity) and test_voice_conventions drive it to
   * pin the per-(voice,lane) addressing + the spread arithmetic. The PRODUCTION
   * bars read SequencerEngine::effectiveProbability (the ONE accessor) since the
   * last SpreadInterp-in-UI path (SandsParameterManager::syncPatternEngineToEditor)
   * was deleted. Do not wire this back into a widget.
   *
   * ANCHOR-ONLY BY CONTRACT (east-spread follow-CA C2 audit): the body composes
   * SpreadInterp::applyAnchorV1Only — the anchor-V1 twin, spreadTargetMode-
   * agnostic. Under FOLLOW-CA this is NOT the display truth (that is
   * effectiveProbability -> resolveFollowCaSpread, mode-aware); the oracle's
   * tests run anchor mode, and T10 (test_ui_to_resolver) pins the mode-aware
   * display==audio convergence separately.
   */
  float getInterpolatedValue(int voiceIdx, int lane, int step) const {
    if (!patternEngine) return 0.5f;
    // Delegate to the single source of truth so the DISPLAY matches the
    // sequencer exactly: same pre-spread slewed draws, same mono-draw target, same bipolar interpolate. (Previously this
    // averaged the post-spread *Random output and excluded mono — a different
    // computation from the sequencer.)
    // The voice's own pre-spread draw. For a per-voice manager voiceIdx maps to
    // the poly strand; mono-draw mode uses the mono strand as original only when
    // this IS the mono context (numVoices==1). Match the sequencer: poly voices
    // interpolate from their own slewed poly draw.
    // The voice's own pre-spread draw. The MONO MASTER view (monoContext) always uses
    // the mono draw, so voice-1 target
    // is a true self-target (positive no-op, negative invert). Poly per-voice managers
    // interpolate from their own slewed poly draw.
    float original = (monoContext || numVoices <= 1)
        ? redDot::SpreadInterp::polySlewedPub(*patternEngine, lane, 0, step)   // CA7: was monoSlewedPub — the same array at row 0
        : redDot::SpreadInterp::polySlewedPub(*patternEngine, lane, startVoiceIdx + voiceIdx, step);
    const float interp = redDot::SpreadInterp::applyAnchorV1Only(*patternEngine, lane, step,
                                                   original, getSpread(voiceIdx, lane));
    // Warp display composition (CC_PROMPT_04 bug 1 → CC_PROMPT_05 uniform): EVERY
    // lane's consumer reads the warp mirror (warpRow), so the display composes the
    // same effective w-mixture ON TOP of the spread-interpolated value for ALL
    // lanes — the SAME per-(voice,lane) (F,w) the mirror resolves (delegated lane →
    // Macro's global curve). A bar can never show a value the audio doesn't consume;
    // boolean/qmix lanes are inert warp slots at their identity defaults.
    const int vSlot = (monoContext || numVoices <= 1) ? 0 : (startVoiceIdx + voiceIdx);
    return patternEngine->warpDisplayMix(vSlot, lane, interp);
  }
  
  // ===== BATCH OPERATIONS =====
  
  /**
   * Get all interpolated values for a voice/lane (all 16 steps).
   */
  std::array<float, 16> getInterpolatedLane(int voiceIdx, int lane) const {
    std::array<float, 16> result = {};
    for (int step = 0; step < 16; ++step) {
      result[step] = getInterpolatedValue(voiceIdx, lane, step);
    }
    return result;
  }
  
  /**
   * Get all interpolated values for a voice (all 3 lanes, all 16 steps).
   * NOTE: currently UNUSED (no callers) and still 3-lane (no accent). If ever
   * revived, widen to 4 lanes like the rest of the spread path (accent = lane 3).
   */
  struct InterpolatedVoice {
    std::array<std::array<float, 16>, 3> lanes;  // [lane][step] — 3-lane, dead code
  };
  
  InterpolatedVoice getInterpolatedVoice(int voiceIdx) const {
    InterpolatedVoice result = {};
    for (int lane = 0; lane < 3; ++lane) {
      for (int step = 0; step < 16; ++step) {
        result.lanes[lane][step] = getInterpolatedValue(voiceIdx, lane, step);
      }
    }
    return result;
  }
  
  // ===== STATISTICS =====
  
  /**
   * Calculate interpolation statistics for a lane.
   * Useful for debugging and UI display.
   */
  struct InterpolationStats {
    float minOriginal = 1.0f;
    float maxOriginal = 0.0f;
    float avgOriginal = 0.5f;
    
    float minTarget = 1.0f;
    float maxTarget = 0.0f;
    float avgTarget = 0.5f;
    
    float minInterpolated = 1.0f;
    float maxInterpolated = 0.0f;
    float avgInterpolated = 0.5f;
  };
  
  InterpolationStats getInterpolationStats(int voiceIdx, int lane) const {
    InterpolationStats stats;
    
    float originalSum = 0.0f;
    float targetSum = 0.0f;
    float interpolatedSum = 0.0f;
    
    for (int step = 0; step < 16; ++step) {
      float original = getOriginalValue(voiceIdx, lane, step);
      float targetVal = getInterpolationTarget(voiceIdx, lane, step);
      float interpolated = getInterpolatedValue(voiceIdx, lane, step);
      
      // Original stats
      stats.minOriginal = std::min(stats.minOriginal, original);
      stats.maxOriginal = std::max(stats.maxOriginal, original);
      originalSum += original;
      
      // Target stats
      stats.minTarget = std::min(stats.minTarget, targetVal);
      stats.maxTarget = std::max(stats.maxTarget, targetVal);
      targetSum += targetVal;
      
      // Interpolated stats
      stats.minInterpolated = std::min(stats.minInterpolated, interpolated);
      stats.maxInterpolated = std::max(stats.maxInterpolated, interpolated);
      interpolatedSum += interpolated;
    }
    
    stats.avgOriginal = originalSum / 16.0f;
    stats.avgTarget = targetSum / 16.0f;
    stats.avgInterpolated = interpolatedSum / 16.0f;
    
    return stats;
  }
};

// ERADICATION Phase 3d: MacroSpreadManager DELETED. Its only consumer
// (PolySandsParameterManager) was merged into SandsParameterManager, which
// carries the same fan-out as setSpreadAll() — identical [-1,1] clamp + loop.
// (SpreadManager::setMacroSpread() was DELETED — dead code with a [0,1] clamp on
// bipolar values. Historical docs: SPREADMANAGER_GUIDE.md.)

}  // namespace redDot
