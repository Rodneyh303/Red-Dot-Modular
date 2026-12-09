#pragma once
#include <rack.hpp>
#include "../../ui/SandsVisualEditorV4.hpp"
#include "../engines/PatternEngine.hpp"
#include "../engines/SequencerEngine.hpp"
#include "../VoiceResolver.hpp"   // kVoiceSlots (voiceSlot convention)

namespace redDot {

/**
 * SandsParameterManager — the ONE Sands editor↔engine sync manager.
 *
 * ERADICATION Phase 3d: PolySandsParameterManager (Global/Macro) and
 * PolyVoiceSandsParameterManager (Per-Voice/East) are MERGED here. Post
 * voiceSlot-unification they were the same bridge at two scopes; every live
 * method is voiceSlot-parameterized, so one class serves both call sites.
 *
 * Dropped in the merge (zero callers, verified):
 *   - the global syncEditorToPatternEngine(VoiceState) (Macro's editor is
 *     store-backed; the write path goes through the store, never this)
 *   - getDisplayProbability (both arities)
 *   - monsoonModule (write-only field)
 *
 * Live surface:
 *   - East  (per-voice): ctor + syncEditorToPatternEngine(voiceSlot, state)
 *   - Macro (global):    ctor
 *                        + syncPatternEngineToEditor(state, viewVoiceSlot).
 *
 */

struct SandsParameterManager {
  PatternEngine* patternEngine = nullptr;
  SequencerEngine* sequencerEngine = nullptr;  // For active voice count
  int numVoices = 7;  // voice-slot count this manager guards (East: 15 = V2..V16)

  // spreadMgr (SpreadManager) and setSpreadAll DELETED 2026-12-09, with the struct
  // itself. The 2026-12-08 pass removed SpreadManager's CALCULATING half and left its
  // storage: a spread[16][7] array that src/ only ever WROTE. Nothing read it -- the
  // audio path reads the store (Monsoon::getSpread, MonsoonExpanderManager), the bars
  // read SandsProbView ("Bars and out cannot diverge because there is one producer",
  // SandsEditorFeed), and getInterpolatedValue had become a hollow test-only oracle
  // delegating to SpreadInterp. So the writes were work with no reader.
  //
  // The ctor's startVoice and monoContext parameters went with it: both existed only to
  // configure spreadMgr, so they are gone from the signature rather than left as unused
  // arguments at the two call sites.
  SandsParameterManager(PatternEngine* pe = nullptr, SequencerEngine* se = nullptr,
                        int nVoices = 7)
    : patternEngine(pe), sequencerEngine(se), numVoices(nVoices) {}

  // ── WRITE direction (East): editor grid → engine raw draws for ONE voice ────
  // voiceIdx is voiceSlot (1=V2, ..., 15=V16) — the caller (polyVoice())
  // returns voiceSlot via polyVoiceSlot. Use directly (no +1).
  void syncEditorToPatternEngine(int voiceIdx, const SandsVisualEditorV4::VoiceState& editorState) {
    // voiceIdx is a voiceSlot: 0..15 (V1..V16). Was `>= numVoices` (15), which silently
    // dropped V16 (slot 15) — its tab-exit probability sync never ran (LOR/spread still
    // persisted via saveSlot()). Fixed on Rodney's call after the Phase 3d audit flagged it.
    if (!patternEngine || voiceIdx < 0 || voiceIdx >= dotModular::VoiceResolver::kVoiceSlots) return;

    const int vs = voiceIdx;  // voiceSlot
    for (int i = 0; i < SandsVisualEditorV4::STEP_COUNT; ++i) {
      patternEngine->polyRandom(dotModular::VoiceResolver::slot(vs + 1), dotModular::LaneId{SequencerEngine::PL_REST})[i] = editorState.lanes[SandsVisualEditorV4::REST].probabilities[i];
    }

    for (int i = 0; i < SandsVisualEditorV4::STEP_COUNT; ++i) {
      patternEngine->polyRandom(dotModular::VoiceResolver::slot(vs + 1), dotModular::LaneId{SequencerEngine::PL_MELODY})[i] = editorState.lanes[SandsVisualEditorV4::MELODY].probabilities[i];
    }

    for (int i = 0; i < SandsVisualEditorV4::STEP_COUNT; ++i) {
      patternEngine->polyRandom(dotModular::VoiceResolver::slot(vs + 1), dotModular::LaneId{SequencerEngine::PL_OCTAVE})[i] = editorState.lanes[SandsVisualEditorV4::OCTAVE].probabilities[i];
    }

    // Warp mirror (CC_PROMPT_03 STEP 3 — the "Sands (East) edit" dirty scope): the
    // three loops above rewrote random_[vs] for REST/MELODY/OCTAVE; refresh exactly
    // those lanes' 16 mirror cells each, so the bars/redistribution stay live. No-op
    // without a bank.
    patternEngine->rebuildWarpMirrorVoiceLane(vs, SequencerEngine::PL_REST);
    patternEngine->rebuildWarpMirrorVoiceLane(vs, SequencerEngine::PL_MELODY);
    patternEngine->rebuildWarpMirrorVoiceLane(vs, SequencerEngine::PL_OCTAVE);
  }

  // (syncPatternEngineToEditor DELETED — CC_PROMPT_UI_TO_RESOLVER_SPEC step 2: the
  //  engine→editor probability READ path was the last SpreadInterp-in-UI bar
  //  composition outside the ONE accessor. Its only caller (the Macro widget's
  //  step()) overwrote all 7 lanes from SequencerEngine::effectiveProbability the
  //  same frame, so the writes were dead; the per-voice variant was already deleted
  //  pre-merge for the same reason (cleanup/dead-poly-sync). The WRITE direction
  //  above (syncEditorToPatternEngine) is live and load-bearing. Do not reintroduce
  //  an engine→editor probability fill — the bars read the ONE accessor.)
};

}  // namespace redDot
