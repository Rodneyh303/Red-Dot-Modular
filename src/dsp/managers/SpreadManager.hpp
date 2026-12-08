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
 *
 * DELETED 2026-12-08 — the average-poly and interpolation-stats region. None of it
 * was reachable: calculateAveragePolyValue, getInterpolatedLane, getInterpolatedVoice
 * and getInterpolationStats had no callers, and refreshAverageCache_, avgCache_,
 * getActiveVoiceCount, getMonoDrawValue, getInterpolationTarget, getOriginalValue and
 * interpolate() were reached only from those. It carried THREE five-lane maps over
 * seven-lane data, all in the old spread order (0=REST, 1=MEL, 2=OCT, 3=ACC, 4=QMIX)
 * that the lane unification retired: refreshAverageCache_ filled avgCache_ in that
 * order while its reader indexed with a PL_* lane, getMonoDrawValue switched on it with
 * default: swallowing VAR/LEG, and getOriginalValue guarded `lane > 4` over a
 * lane-generic polyRandom. Same family as the STRND permutation and the TAPLANE tables
 * (2026-12-07), so it was removed rather than widened: a corrected guard over a
 * wrong-order fill would read as fixed and not be. If an averaged display is ever
 * wanted, build it on polyRandom in PL_* order — do not revive this.
 * The ONE live accessor is getInterpolatedValue (a test-only oracle; see its comment).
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
  // 1..15) ran off the end into the average-poly cache that used to follow it
  // (that cache and its readers were DELETED 2026-12-08, see the note above the
  // class). Lane order is the unified lane order (MEL/OCT/QMIX/REST/ACC/VAR/LEG).
  std::array<std::array<float, 7>, dotModular::VoiceResolver::kVoiceSlots> spread = {};   // [16 slots][7 lanes]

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
  
  // ===== INTERPOLATION CALCULATION =====
  
  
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
  
};

// ERADICATION Phase 3d: MacroSpreadManager DELETED. Its only consumer
// (PolySandsParameterManager) was merged into SandsParameterManager, which
// carries the same fan-out as setSpreadAll() — identical [-1,1] clamp + loop.
// (SpreadManager::setMacroSpread() was DELETED — dead code with a [0,1] clamp on
// bipolar values. Historical docs: SPREADMANAGER_GUIDE.md.)

}  // namespace redDot
