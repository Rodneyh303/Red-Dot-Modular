#include "MonsoonPersistenceManager.hpp"
#include "../VoiceResolver.hpp"   // CC_PROMPT_STRONG_TYPES: VoiceSlot minting
#include "../NoteValues.hpp"      // DOTTED BUILD: legacyNoteValueIndex (the patch remap)
#include "../ScrubOffsetCore.hpp" // depthFromParam: the MA-depth bounds + detent snap
#include "../../Monsoon.hpp"
#include <cmath>                  // std::round (the note-value remap)
#include <cstdio>
#include <cstdlib>

using namespace rack;


json_t* PersistenceManager::toJson(Monsoon* m) {
    if (!m) return nullptr;

    json_t* root = json_object();

    // ── Settings and Modes ──
    json_object_set_new(root, "cv1Mode", json_integer(m->cv1Mode));
    json_object_set_new(root, "probOutScale", json_integer(m->probOutScale));
    json_object_set_new(root, "probOutSampleHold", json_boolean(m->probOutSampleHold));
    json_object_set_new(root, "cv2Mode", json_integer(m->cv2Mode));
    json_object_set_new(root, "gate1Assign", json_integer(m->gate1Assign));
    json_object_set_new(root, "gate2Assign", json_integer(m->gate2Assign));
    json_object_set_new(root, "cv3Target", json_integer(m->cv3Target));
    json_object_set_new(root, "gate3Target", json_integer(m->gate3Target));
    json_object_set_new(root, "invertMuteLogic", json_boolean(m->invertMuteLogic));
    json_object_set_new(root, "modVizMonsoonMelody", json_boolean(m->modVizMonsoonMelody));
    // Patch-compat is broken freely (dev, not released). Keys match the C++ symbols.
    json_object_set_new(root, "generatedRestBeatsLegato", json_boolean(m->engine.generatedRestBeatsLegato));
    json_object_set_new(root, "tieAcrossRests",            json_boolean(m->engine.tieAcrossRests));
    json_object_set_new(root, "advanceOnTieIntoRest",      json_boolean(m->engine.advanceOnTieIntoRest));
    json_object_set_new(root, "boundaryInterrupt", json_boolean(m->engine.boundaryInterrupt));
    // SANDS CONSOLIDATION Step 5: perVoiceArticulation no longer saved (flag removed).
    // Per-lane direction: the 4-state LaneDir enum per strand (Forward/Reverse/Pendulum/PingPong).
    // Also saves the legacy sign + pendulum fields for backward compat with older patches.
    // Step 3: laneDirV is NOT persisted here any more — East's direction bank is poly
    // direction's home and Rack persists it as module params. Two persisted homes for one
    // datum is the bug this arc kept hitting.
    json_object_set_new(root, "modVizMonsoonOther",  json_boolean(m->modVizMonsoonOther));
    json_object_set_new(root, "modVizEast",  json_boolean(m->modVizEast));
    json_object_set_new(root, "modVizWest",  json_boolean(m->modVizWest));
    json_object_set_new(root, "modVizMacro", json_boolean(m->modVizMacro));
    json_object_set_new(root, "modVizMono",  json_boolean(m->modVizMono));
    json_object_set_new(root, "restartOnUnmute", json_boolean(m->restartOnUnmute));
    json_object_set_new(root, "phaseRelativeOrigin", json_boolean(m->phase.relativeOrigin));
    json_object_set_new(root, "reseedOnRestart", json_boolean(m->reseedOnRestart));
    // CC_PROMPT_UAS_CYCLE_PHRASE_MODE: the per-row cycle mode (true = Phrase). Absent in old patches
    // -> stays at the module default (Phrase); Rodney does not care about old patches, loading just
    // must not crash.
    json_object_set_new(root, "cycleMacroPhrase", json_boolean(m->engine.macroCyclePhrase()));
    // (THREE-WAY 2026-11-29d) the MODE as an int (0 Phrase, 1 Custom, 2 Follow). The legacy
    // bools above are still written so an older build reads this patch as Phrase/Custom.
    json_object_set_new(root, "cycleMacroMode", json_integer((int)m->engine.macroCycleMode()));
    {
        json_t* arr = json_array();
        for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v)
            json_array_append_new(arr, json_boolean(m->engine.voiceCyclePhraseRaw(v)));
        json_object_set_new(root, "cycleVoicePhrase", arr);
    }
    {
        json_t* arr = json_array();
        for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v)
            json_array_append_new(arr, json_integer((int)m->engine.voiceCycleModeRaw(v)));
        json_object_set_new(root, "cycleVoiceMode", arr);
    }
    json_object_set_new(root, "noteVariationMask", json_integer(m->noteVariationMask));
    // DOTTED BUILD: the schema marker — its ABSENCE on load means a pre-dotted save,
    // which triggers the NOTE_VALUE_PARAM legacy remap below.
    json_object_set_new(root, "noteValueSchema", json_integer(2));
    json_object_set_new(root, "ppqnSetting", json_integer(m->ppqnSetting));
    json_object_set_new(root, "modeSelect", json_integer(m->modeSelect));
    json_object_set_new(root, "lightTheme", json_boolean(m->lightTheme));
    
    if (m->scaleManager) {
        json_object_set_new(root, "scaleRoot", json_integer(m->scaleManager->scaleRoot));
        json_object_set_new(root, "lastSelectedScale", json_integer(m->scaleManager->lastSelectedScale));
        json_object_set_new(root, "lockScaleNotes", json_boolean(m->scaleManager->lockScaleNotes));
        // MONSOON_SCALE_AUTHORING: persist the hand-authored scale mask ONLY when authored, so an
        // untouched Monsoon writes nothing new → old patches load byte-identical. overrideMask is NOT
        // persisted (it's a live Shophouse push, re-derived each block from the active slot).
        if (m->scaleManager->authoredValid) {
            json_object_set_new(root, "authoredScaleMask", json_integer(m->scaleManager->authoredMask));
            // TONIC_TRANSPOSE: whether that mask is tonic-relative (transposed by the live root).
            json_object_set_new(root, "authoredRelative", json_boolean(m->scaleManager->authoredRelative));
            if (!m->scaleManager->authoredName.empty())
                json_object_set_new(root, "authoredName", json_string(m->scaleManager->authoredName.c_str()));
        }
    }

    json_object_set_new(root, "locked", json_boolean(m->locked));
    json_object_set_new(root, "lockScope", json_integer((int)m->lockManager.scope));
    json_object_set_new(root, "lockScopeLiveMask", json_integer((json_int_t)m->engine.scopeLiveMask)); // LOCK_SCOPE_MENU
    json_object_set_new(root, "slewBipolar", json_boolean(true));   // Phase 4: slew knob is now -1..+1 (was 0..1)
    json_object_set_new(root, "followCA", json_integer(m->followCA));   // shared Change Alley (CA_SHARED_EXPANDER)
    json_object_set_new(root, "pairId", json_integer(m->pairId));       // host identity (CONNECTION_MODEL_SPEC §2)
    json_object_set_new(root, "muted", json_boolean(m->muted));

    // ── Engine State ──
    json_object_set_new(root, "rhythmMode", json_integer(m->rhythmMode));
    json_object_set_new(root, "melodyMode", json_integer(m->melodyMode));
    json_object_set_new(root, "startStep", json_integer(m->startStep));
    json_object_set_new(root, "endStep", json_integer(m->endStep));
    json_object_set_new(root, "dnaLength", json_integer(m->engine.dnaLength));
    json_object_set_new(root, "dnaOffset", json_integer(m->engine.dnaOffset));
    json_object_set_new(root, "numPolyVoices", json_integer(m->engine.numPolyVoices));

    // ── Seeds ──
    json_object_set_new(root, "rhythmSeedFloat", json_real(m->rhythmSeedFloat));
    json_object_set_new(root, "melodySeedFloat", json_real(m->melodySeedFloat));
    json_object_set_new(root, "rhythmSeedPending", json_boolean(m->rhythmSeedPending));
    json_object_set_new(root, "rhythmSeedPendingFloat", json_real(m->rhythmSeedPendingFloat));
    json_object_set_new(root, "melodySeedPending", json_boolean(m->melodySeedPending));
    json_object_set_new(root, "melodySeedPendingFloat", json_real(m->melodySeedPendingFloat));
    // q-mix seed twins (Task 4d). NOTE: unlike rhythm/melody (whose seed lives on the Monsoon
    // module), the q-mix seed lives on the ENGINE (pe.qmixSeedFloat/qmixSeedPending*), mirroring
    // where the q-mix stream was added.
    json_object_set_new(root, "qmixSeedFloat", json_real(m->engine.pe.qmixSeedFloat));
    json_object_set_new(root, "qmixSeedPending", json_boolean(m->engine.pe.qmixSeedPending));
    json_object_set_new(root, "qmixSeedPendingFloat", json_real(m->engine.pe.qmixSeedPendingFloat));

    // ── DNA Random Buffers (Pattern Stability) ──
    json_t* rrarr = json_array();
    json_t* vrarr = json_array();
    json_t* lrarr = json_array();
    json_t* mrarr = json_array();
    json_t* orarr = json_array();
    json_t* ararr = json_array();
    json_t* qrarr = json_array();   // q-mix (Task 4d)
    for (int i = 0; i < 16; ++i) {
        json_array_append_new(rrarr, json_real(m->engine.pe.rhythmRandom[i]));
        json_array_append_new(vrarr, json_real(m->engine.pe.variationRandom[i]));
        json_array_append_new(lrarr, json_real(m->engine.pe.legatoRandom[i]));
        json_array_append_new(mrarr, json_real(m->engine.pe.melodyRandom[i]));
        json_array_append_new(orarr, json_real(m->engine.pe.octaveRandom[i]));
        json_array_append_new(ararr, json_real(m->engine.pe.accentRandom[i]));
        json_array_append_new(qrarr, json_real(m->engine.pe.qmixRandom[i]));
    }
    json_object_set_new(root, "rhythmRandom", rrarr);
    json_object_set_new(root, "variationRandom", vrarr);
    json_object_set_new(root, "legatoRandom", lrarr);
    json_object_set_new(root, "melodyRandom", mrarr);
    json_object_set_new(root, "octaveRandom", orarr);
    json_object_set_new(root, "accentRandom", ararr);
    json_object_set_new(root, "qmixRandom", qrarr);

    // ── Poly DNA Random Buffers — NOT SAVED (2026-12-02, Rodney: "why do we need to persist
    // random draw? Instead of seed and key for philox?") ──────────────────────────────────
    // polyRhythmRandom / polyMelodyRandom / polyOctaveRandom used to write 3 x 240 floats here.
    // They held polyRandom, the POST-everything final (after spread, warp, LOR and Change
    // Alley) — a cache of the whole chain's output, not of Philox. The file already carries
    // what regenerates it: the seed keys, drawCtrR/M/Q, the latched slew, the depths, the
    // mixes and firstDraw. The save comment below still calls that "the MINIMUM complete set",
    // and it was right.
    //
    // They were not merely redundant in principle: the load path seeds Philox, re-applies the
    // counter and calls regenerate{Rhythm,Melody}B() -> recomputeEffective{Rhythm,Melody},
    // which rewrite the poly finals FULL-FIELD. Those functions carry no lock gate (the gates
    // are in redrawRhythm/redrawMelody, the dice path), so the rebuild runs unconditionally and
    // overwrote every cell the arrays had just restored. Proven by poisoning all 720 persisted
    // cells before the rebuild and comparing to a clean engine: zero differences, zero poison
    // surviving. Pinned by test_poly_dna_rebuild, which is what makes removing them safe — if a
    // lock gate is ever added to recomputeEffective*, that test fails and this decision is back.
    //
    // Deleting them also retires a defect rather than fixing it: the save appended slot-major
    // (block = slot - 1, 240 entries) while the load read slot * 16 + step (offsets 16..255), so
    // every voice restored the NEXT voice's draws and V16's reads ran past the end of the array.
    // Harmless, because the rebuild overwrote it all.

    // ── Playable slew: locked (A) + candidate (B) endpoints + latched slew ──
    {
        json_object_set_new(root, "slLatchedR", json_real(m->engine.pe.rhythmWin_.pendingSlew()));
        json_object_set_new(root, "slLatchedM", json_real(m->engine.pe.melodyWin_.pendingSlew()));
        json_object_set_new(root, "slLatchedQ", json_real(m->engine.pe.qmixWin_.pendingSlew()));   // Task 4d
        json_object_set_new(root, "depthR", json_integer(m->engine.pe.rhythmWin_.pendingDepth()));   // Part B: MA depth
        json_object_set_new(root, "depthM", json_integer(m->engine.pe.melodyWin_.pendingDepth()));
        json_object_set_new(root, "depthQ", json_integer(m->engine.pe.qmixWin_.pendingDepth()));
        json_object_set_new(root, "slFirstR", json_boolean(m->engine.pe.rhythmFirstDraw));
        json_object_set_new(root, "slFirstM", json_boolean(m->engine.pe.melodyFirstDraw));
        json_object_set_new(root, "slFirstQ", json_boolean(m->engine.pe.qmixFirstDraw));    // Task 4d
        // Philox regeneration state: draw counter (stream position) + A<->B mix. With the
        // seed key (rhythm/melodySeedFloat), the committed A arrays above, and the latched
        // slew, this is the MINIMUM complete set to regenerate candidate B exactly on load
        // (see PatternEngine::regenerate*B). drawCtr is the addressable Philox index; saved
        // as string to preserve the full signed 64-bit range (can go negative under reverse).
        {
            char buf[32];
            snprintf(buf, sizeof(buf), "%lld", (long long)m->engine.pe.rhythmDrawCtr);
            json_object_set_new(root, "drawCtrR", json_string(buf));
            snprintf(buf, sizeof(buf), "%lld", (long long)m->engine.pe.melodyDrawCtr);
            json_object_set_new(root, "drawCtrM", json_string(buf));
            snprintf(buf, sizeof(buf), "%lld", (long long)m->engine.pe.qmixDrawCtr);   // Task 4d
            json_object_set_new(root, "drawCtrQ", json_string(buf));
        }
        json_object_set_new(root, "mixLatchedR", json_real(m->engine.pe.rhythmMixLatched));
        json_object_set_new(root, "mixLatchedM", json_real(m->engine.pe.melodyMixLatched));
        json_object_set_new(root, "mixLatchedQ", json_real(m->engine.pe.qmixMixLatched));   // Task 4d
    }

    // ── Pitch Array ── (the rhythmPattern LED-cache save RETIRED —
    // CC_PROMPT_RHYTHMPATTERN_DELETE_AND_POLARITY ITEM 1; old patches' key is simply
    // absent going forward, and a stale key in an old patch is ignored on load)
    json_t* marr = json_array();
    for (int i = 0; i < 16; ++i) {
        json_array_append_new(marr, json_real(m->melodyPitchV[i]));
    }
    json_object_set_new(root, "melodyPitchV", marr);

    // EditorState.laneDir (migrated out of params[]; params were auto-saved, fields are not).
    // See NUM_PARAMS_MIGRATION.md. 112 floats = 16 voiceSlots x 7 lanes (was 96 = 16 x 6; the
    // load path below re-indexes an old 96-entry array). Size from the array, not a literal, so
    // the two cannot disagree the way the stride and NUM_STRANDS did.
    json_t* ld = json_array();
    for (float d : m->editor.laneDir) json_array_append_new(ld, json_real(d));
    json_object_set_new(root, "editorLaneDir", ld);

    // editorVarlegDeleg RETIRED 2026-11-30: the VAR/LEG position-delegation store is gone
    // (VAR/LEG read their own position always). No longer written; still tolerated on load.
    // editorVarlegAtten RETIRED: VAR/LEG CV-depth now lives in editorMacroAtten (lanes 5/6).
    // Not written, and no longer migrated on load either (the fold was deleted 2026-12-02).

    // MACRO owner (112) + send (448) + atten (448), migrated out of params[]. SANDS
    // Per-voice Macro banks — ALL 7 lanes, every lane uniform (the old 5-lane counts here
    // were vestigial from the pre-consolidation Mono-owns-VAR/LEG era and silently dropped
    // lanes 5/6 from every save).
    // BOOLEAN MODEL (Rodney, 2026-10-22): ownership saves as JSON BOOLEANS under the
    // polarity-explicit key "editorEastOwns" (true = East owns). NOT patch-compatible
    // with the old "editorMacroOwn" 0.0/1.0 float array — compatibility is explicitly
    // not kept (Rodney); a stale patch fails the new key lookup and keeps the defaulted
    // store. No version shim, no numeric fallback.
    json_t* mo = json_array();
    for (int i = 0; i < 112; ++i) json_array_append_new(mo, json_boolean(m->editor.eastOwns[i]));   // 16 × 7
    json_object_set_new(root, "editorEastOwns", mo);
    json_t* ms = json_array();
    for (int i = 0; i < 448; ++i) json_array_append_new(ms, json_real(m->editor.macroSend[i]));  // 16 × 7 × 4
    json_object_set_new(root, "editorMacroSend", ms);
    // SEND VOICE (CC_FIX_SEND_VOICE_FROM_MACRO): the MACRO strip's voice-tab selection
    // (voice number 1..16) — the sends' addressing reopens on it after a reload. Missing
    // key on load ⟹ V1 (old patches byte-identical on load; nothing else reads it).
    json_object_set_new(root, "macroViewVoice", json_integer(m->macroViewVoice));
    json_object_set_new(root, "eastViewVoice", json_integer(m->eastViewVoice));
    // P9b: the per-voice send-tap bank (missing key on load ⟹ all voices 1.0 = POST,
    // so pre-fix patches sound identical).
    dotModular::MacroTapBank::serialize(m->editor.macroTap, root, "editorMacroTap");
    json_t* ma = json_array();
    for (int i = 0; i < 448; ++i) json_array_append_new(ma, json_real(m->editor.macroAtten[i]));
    json_object_set_new(root, "editorMacroAtten", ma);

    // V1 (East-alone) LOR/spread backup + its written-once guard.
    // 336 = 16 slots × 7 banks × 3 (MONO_LANES=7 incl QMIX/VAR/LEG); spread 112 = 16 × 7 lanes
    // (the 80 = 16 × 5 this line used to claim is what Step 3 below replaced).
    json_t* lb = json_array();
    for (int i = 0; i < 336; ++i) json_array_append_new(lb, json_real(m->editor.lorBase[i]));
    json_object_set_new(root, "editorLorBase", lb);
    json_t* sp = json_array();
    // SANDS CONSOLIDATION Step 3: 16 slots × 7 poly lanes (incl VAR/LEG) = 112. Was 80 (16×5),
    // so VAR/LEG spread never persisted. Now it does.
    for (int i = 0; i < 112; ++i) json_array_append_new(sp, json_real(m->editor.spread[i]));
    json_object_set_new(root, "editorSpread", sp);

    // Warp-F bank (CC_PROMPT_02 step 4): per-voice warp curves + depths, the drawn-curve
    // pool (keyed by index), and Macro's global default — the bank owns the codec
    // (WarpBank::serialize/parse; the unit test drives these same functions). Missing
    // keys on load ⟹ all-IdentityWarp + w=0 (old patches unchanged).
    dotModular::WarpBank::serialize(m->editor.warp, root, "editor");

    // Subgate-tier bank (CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC): authored cells
    // only (globals/followMain/own/ownActive — deltas stay session-lived). The
    // bank owns the codec; absent keys ⟹ follow-main defaults (old patches
    // byte-identical).
    dotModular::SubgateKnobs::SubgateBank::serialize(m->editor.subgate, root, "editorSubgate");

    // QMIX-OCTAVE tier bank (CC_PROMPT_QMIX_OCTAVE Stages 2-3): authored cells only
    // (global/followDegree/own/ownActive — no delta planes exist for this bank). The
    // bank owns the codec; absent keys ⟹ follow-degree defaults (old patches
    // byte-identical — the octave threshold keeps following the degree qmix level).
    dotModular::QmixOctave::Bank::serialize(m->editor.qmixOctave, root, "editorQmixOct");

    // GLOBAL slice (MVC step 1). Macro's globals used to be params, which gave save/restore
    // for free; now they are store fields and must be persisted explicitly.
    auto saveArr = [&](const char* key, const float* a, int n) {
        json_t* j = json_array();
        for (int i = 0; i < n; ++i) json_array_append_new(j, json_real(a[i]));
        json_object_set_new(root, key, j);
    };
    // All 7 lanes everywhere (the 5-lane counts were the same vestige).
    saveArr("editorGlobalLor",    m->editor.globalLor,     21);   // 7 lanes × 3
    saveArr("editorGlobalSpread", m->editor.globalSpread,   7);   // 7 lanes
    saveArr("editorGlobalAtten",  m->editor.globalAtten,   28);   // 7 lanes × 4 cols
    saveArr("editorGlobalTap",    m->editor.globalTap,     14);   // 7 lanes × 2
    saveArr("editorGlobalDir",    m->editor.globalDir,      7);   // 7 lanes
    saveArr("editorMonoAtten",    m->editor.monoAtten,     28);   // 7 mono lanes × 4 cols
    saveArr("editorMonoOwner",    m->editor.monoOwner,      7);   // 7 lanes
    // UNIFIED ADDRESSING voice-range rows (Stage 2b): the Macro (global) voice range
    // + the per-voice East rows + the delegation flags. Absent keys ⟹ the ctor
    // defaults (identity cap/0/0 (the bug-23 cap), dir 0, follow-Macro) — pre-2b patches byte-identical.
    saveArr("editorVoiceLorMacro",     m->editor.voiceLorMacro,      3);   // the Macro (global) voice range L/O/R
    saveArr("editorVoiceLorMacroDir", &m->editor.voiceLorMacroDir,  1);   // Macro tier direction (LaneDir order)
    saveArr("editorVoiceLorEast",      m->editor.voiceLorEast,      48);   // 16 voices × {L,O,R}
    saveArr("editorVoiceLorEastDir",   m->editor.voiceLorEastDir,   16);   // 16 voices (LaneDir order)
    saveArr("editorVoiceLorLocalEast", m->editor.voiceLorLocalEast, 16);   // 0 = follow Macro, !=0 = own East row
    // (B) VOICE-LOR PARITY: the L/O/R CV-depth rows (absent keys ⟹ all-zero depths —
    // the fold's byte-neutral default, pre-parity patches unchanged).
    saveArr("editorVoiceLorAttenMacro", m->editor.voiceLorAttenMacro,  3); // the Macro jacks' depths
    saveArr("editorVoiceLorAttenEast",  m->editor.voiceLorAttenEast, 48); // 16 voices × {L,O,R} depths
    // UNIFIED ADDRESSING output-mask rows (Stage 4): the one output layer (cycle /
    // dynamic range-as-mask / painted fixed-rotatable + follow-R). Absent keys ⟹ the
    // ctor defaults (CYCLE everywhere, all-on patterns) — no gating, pre-4 patches
    // byte-identical.
    saveArr("editorMaskMacroKind",        &m->editor.maskMacroKind,        1);
    saveArr("editorMaskMacroFollowR",     &m->editor.maskMacroFollowR,     1);
    saveArr("editorMaskEastKind",         m->editor.maskEastKind,         16);
    saveArr("editorMaskEastFollowR",      m->editor.maskEastFollowR,      16);
    saveArr("editorMaskLocalEastMask",    m->editor.maskLocalEastMask,    16);
    // STEPS_32 Stage 2a (the DECIDED persistence law): the mask PATTERNS save under
    // FRESH integer keys — the uint64 bit pattern cast to json_integer (Jansson's
    // integer is int64-wide; the two's-complement cast round-trips every uint64
    // exactly, values above 2^63 merely read negative in JSON tooling). The OLD float
    // keys ("editorMask{Macro,East}PatternBits") are NOT written and NOT read: a mask
    // wider than 16 bits does not round-trip a float's 24-bit mantissa (the
    // float-precision wall), and per the DECIDED block old float-keyed saves are
    // simply not read — a pre-2a patch loads the all-on default. Values are clamped
    // on the RING at load (the store boundary — same law the setters/push apply).
    auto saveMaskU64 = [&](const char* key, const uint64_t* a, int n) {
        json_t* j = json_array();
        for (int i = 0; i < n; ++i) json_array_append_new(j, json_integer((long long)a[i]));
        json_object_set_new(root, key, j);
    };
    saveMaskU64("editorMaskMacroPatternBitsI64", &m->editor.maskMacroPatternBits, 1);
    saveMaskU64("editorMaskEastPatternBitsI64",  m->editor.maskEastPatternBits,  16);

    // Spread target modes (SPREAD_TARGET_MODES.md): per-lane target mode, per-mode defaults
    // (-1/0/+1), and the apply-on-mode-change toggle. All per-lane, 7 lanes.
    {
        json_t* stm = json_array();
        for (int i = 0; i < 7; ++i) json_array_append_new(stm, json_integer(m->editor.spreadTargetMode[i]));
        json_object_set_new(root, "editorSpreadTargetMode", stm);
        json_t* sdef = json_array();
        for (int i = 0; i < 14; ++i) json_array_append_new(sdef, json_real(m->editor.spreadDefault[i]));
        json_object_set_new(root, "editorSpreadDefault", sdef);
        json_t* saom = json_array();
        for (int i = 0; i < 7; ++i) json_array_append_new(saom, json_boolean(m->editor.spreadApplyOnModeChange[i]));
        json_object_set_new(root, "editorSpreadApplyOnModeChange", saom);
    }

    return root;
}

void PersistenceManager::fromJson(Monsoon* m, json_t* root) {
    if (!m || !root) return;

    // ── Settings and Modes ──
    if (auto j = json_object_get(root, "cv1Mode")) m->cv1Mode = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "probOutScale")) m->probOutScale = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "probOutSampleHold")) m->probOutSampleHold = json_boolean_value(j);
    if (auto j = json_object_get(root, "generatedRestBeatsLegato")) m->engine.generatedRestBeatsLegato = json_boolean_value(j);
    if (auto j = json_object_get(root, "tieAcrossRests"))           m->engine.tieAcrossRests           = json_boolean_value(j);
    if (auto j = json_object_get(root, "advanceOnTieIntoRest"))     m->engine.advanceOnTieIntoRest     = json_boolean_value(j);
    if (auto j = json_object_get(root, "boundaryInterrupt"))  m->engine.boundaryInterrupt  = json_boolean_value(j);
    // SANDS CONSOLIDATION Step 5: perVoiceArticulation no longer loaded (flag removed).
    // Old patches that saved it are silently ignored (no field to restore into).
    // Step 4: laneDir and laneDirV are NOT restored here any more. Direction is now
    // expander-homed (Mono's dirDispId for mono, East's dirId/monoDirId bank for poly).
    // Rack restores the expander params, then MonsoonExpanderManager::sync() pushes them
    // to the engine. No legacy fallback needed (pre-release, no patches to preserve).
    // Step 3: laneDirV is NOT restored here any more — East's direction bank is poly
    // direction's home and Rack restores it as module params, after which
    // MonsoonExpanderManager::sync() pushes it into the engine (which is a derived cache).
    // With no East in the rack, sync() resets poly direction to Forward, so it no longer
    // outlives its editor.
    if (auto j = json_object_get(root, "laneFlipQuant"))
        m->engine.laneFlipQuant = (json_integer_value(j) == 1) ? SequencerEngine::LaneFlipQuant::Phrase
                                                               : SequencerEngine::LaneFlipQuant::StepEdge;
    if (auto j = json_object_get(root, "cv2Mode")) m->cv2Mode = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "gate1Assign")) m->gate1Assign = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "gate2Assign")) m->gate2Assign = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "cv3Target")) m->cv3Target = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "gate3Target")) m->gate3Target = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "invertMuteLogic")) m->invertMuteLogic = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizMonsoonMelody")) m->modVizMonsoonMelody = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizMonsoonOther"))  m->modVizMonsoonOther  = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizEast"))  m->modVizEast  = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizWest"))  m->modVizWest  = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizMacro")) m->modVizMacro = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "modVizMono"))  m->modVizMono  = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "restartOnUnmute")) m->restartOnUnmute = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "phaseRelativeOrigin")) m->phase.relativeOrigin = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "reseedOnRestart")) m->reseedOnRestart = (bool)json_boolean_value(j);
    // CC_PROMPT_UAS_CYCLE_PHRASE_MODE: restore the per-row cycle mode (absent -> keep the Phrase default).
    if (auto j = json_object_get(root, "cycleMacroPhrase")) m->engine.setMacroCyclePhrase((bool)json_boolean_value(j));
    if (auto arr = json_object_get(root, "cycleVoicePhrase")) {
        for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v)
            if (auto e = json_array_get(arr, (size_t)v)) m->engine.setVoiceCyclePhrase(v, (bool)json_boolean_value(e));
    }
    // (THREE-WAY 2026-11-29d) the int keys are read AFTER the legacy bools so they win when
    // present. A patch with neither keeps the module default (Phrase, set at construction).
    // An out-of-range value falls back to Phrase rather than crashing.
    auto modeOf = [](int raw) {
        switch (raw) {
            case 1:  return SequencerEngine::CycleMode::Custom;
            case 2:  return SequencerEngine::CycleMode::Follow;
            default: return SequencerEngine::CycleMode::Phrase;
        }
    };
    if (auto j = json_object_get(root, "cycleMacroMode"))
        m->engine.setMacroCycleMode(modeOf((int)json_integer_value(j)));
    if (auto arr = json_object_get(root, "cycleVoiceMode")) {
        for (int v = 0; v < SequencerEngine::kVoiceSlots; ++v)
            if (auto e = json_array_get(arr, (size_t)v))
                m->engine.setVoiceCycleMode(v, modeOf((int)json_integer_value(e)));
    }
    if (auto j = json_object_get(root, "noteVariationMask")) m->noteVariationMask = (int)json_integer_value(j);
    // DOTTED BUILD — the note-value table grew 8 → 12 (dotted values interleaved at
    // their duration positions), shifting dial indices 2..7. New saves carry
    // noteValueSchema=2 (written in toJson); its ABSENCE means a pre-dotted save, so
    // translate the stored NOTE_VALUE_PARAM through the legacy map — released
    // patches' dials keep their exact musical values. (Rack loads params BEFORE this
    // dataFromJson hook runs, so the raw stored value is already in m->params here.
    // Idempotent: the remapped value is what a subsequent save persists, WITH the
    // marker.)
    if (!json_object_get(root, "noteValueSchema")) {
        // Old saves store the legacy ENGINE index; the param now stores the DIAL
        // SLOT — map legacy engine → current engine → slot (the same musical value,
        // at the dial position that reads identically).
        const float legacyV = m->params[MonsoonIds::NOTE_VALUE_PARAM].getValue();
        const int engineIdx = legacyNoteValueIndex((int)std::round(legacyV));
        m->params[MonsoonIds::NOTE_VALUE_PARAM].setValue((float)DIAL_SLOT_OF[engineIdx]);
    }
    if (auto j = json_object_get(root, "ppqnSetting")) {
        // VALIDATION, not migration (reframed 2026-12-02). The legacy input-divider mapping this
        // used to describe is gone with the rest of the compatibility paths. What stays is the
        // check itself: the grid is 24/48/96 and anything else — a hand-edited or corrupt file as
        // much as an old one — lands on 24, the minimum that still resolves every note value.
        // Keeping the LOAD is not compatibility: without it ppqn would stop persisting at all.
        int v = (int)json_integer_value(j);
        if (v != 24 && v != 48 && v != 96) v = 24;
        m->ppqnSetting = v;
    }
    if (auto j = json_object_get(root, "modeSelect")) m->modeSelect = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "lightTheme")) m->lightTheme = (bool)json_boolean_value(j);
    // SEND VOICE (CC_FIX_SEND_VOICE_FROM_MACRO): absent key ⟹ V1 (the construction
    // default stands). Out-of-range values clamp to the nearest valid voice rather than
    // trusting the file — the Macro visual's tab re-selection guards again anyway.
    if (auto j = json_object_get(root, "macroViewVoice")) {
        const int v = (int)json_integer_value(j);
        m->macroViewVoice = (v >= 1 && v <= 16) ? v : 1;
    }
    if (auto j = json_object_get(root, "eastViewVoice")) {
        const int v = (int)json_integer_value(j);
        m->eastViewVoice = (v >= 1 && v <= 16) ? v : 1;
    }
    if (m->scaleManager) {
        if (auto j = json_object_get(root, "scaleRoot")) m->scaleManager->scaleRoot = (int)json_integer_value(j);
        if (auto j = json_object_get(root, "lastSelectedScale")) m->scaleManager->lastSelectedScale = (int)json_integer_value(j);
        if (auto j = json_object_get(root, "lockScaleNotes")) m->scaleManager->lockScaleNotes = (bool)json_boolean_value(j);
        // MONSOON_SCALE_AUTHORING: absent key → authoredValid stays false (byte-identical old patch).
        if (auto j = json_object_get(root, "authoredScaleMask")) {
            m->scaleManager->authoredMask  = (uint16_t)(json_integer_value(j) & 0x0FFF);
            m->scaleManager->authoredValid = true;
            if (auto jr = json_object_get(root, "authoredRelative"))
                m->scaleManager->authoredRelative = json_boolean_value(jr);
            if (auto jnm = json_object_get(root, "authoredName"); jnm && json_is_string(jnm))
                m->scaleManager->authoredName = json_string_value(jnm);
        }
        m->scaleManager->updateScaleMask();
    }
    if (auto j = json_object_get(root, "locked")) m->locked = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "lockScope")) m->lockManager.scope = (dotModular::LockManager::LockScope)json_integer_value(j);
    if (auto j = json_object_get(root, "lockScopeLiveMask")) m->engine.scopeLiveMask = (uint32_t)json_integer_value(j); // LOCK_SCOPE_MENU; missing key => 0 = whole-module lock
    if (auto j = json_object_get(root, "followCA")) m->followCA = (int)json_integer_value(j);   // shared CA; missing => 0 = Auto adjacency
    if (auto j = json_object_get(root, "pairId")) {   // host identity; missing => 0 => reassigned lowest-free in updateExpanderPointers()
        m->pairId = (int)json_integer_value(j);
        m->pairChecked = false;   // re-validate against the loaded rack (clash/cap) on the next control-rate scan
    }
    if (auto j = json_object_get(root, "muted")) m->muted = (bool)json_boolean_value(j);

    // ── Engine State ──
    if (auto j = json_object_get(root, "rhythmMode")) m->rhythmMode = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "melodyMode")) m->melodyMode = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "startStep")) m->startStep = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "endStep")) m->endStep = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "dnaLength")) m->engine.dnaLength = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "dnaOffset")) m->engine.dnaOffset = (int)json_integer_value(j);
    if (auto j = json_object_get(root, "numPolyVoices")) m->engine.numPolyVoices = pe_clamp((int)json_integer_value(j), 0, 15);

    // ── Seeds ──
    if (auto j = json_object_get(root, "rhythmSeedFloat")) m->rhythmSeedFloat = (float)json_real_value(j);
    if (auto j = json_object_get(root, "melodySeedFloat")) m->melodySeedFloat = (float)json_real_value(j);
    if (auto j = json_object_get(root, "rhythmSeedPending")) m->rhythmSeedPending = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "rhythmSeedPendingFloat")) m->rhythmSeedPendingFloat = (float)json_real_value(j);
    if (auto j = json_object_get(root, "melodySeedPending")) m->melodySeedPending = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "melodySeedPendingFloat")) m->melodySeedPendingFloat = (float)json_real_value(j);
    // q-mix seed twins (Task 4d) — on the ENGINE (pe.*), not the module.
    if (auto j = json_object_get(root, "qmixSeedFloat")) m->engine.pe.qmixSeedFloat = (float)json_real_value(j);
    if (auto j = json_object_get(root, "qmixSeedPending")) m->engine.pe.qmixSeedPending = (bool)json_boolean_value(j);
    if (auto j = json_object_get(root, "qmixSeedPendingFloat")) m->engine.pe.qmixSeedPendingFloat = (float)json_real_value(j);

    // ── DNA Random Buffers ──
    // STEPS_32 Stage 2a: the references ride the engine's STORAGE width (kStepStorage);
    // the persisted format stays 16-long (patches load identically — cells beyond the
    // ring keep their ctor values, the ring-bounded reads never see them).
    auto loadArr = [&](const char* name, std::array<float, dotModular::kStepStorage>& target) {
        if (auto j = json_object_get(root, name)) {
            if (json_is_array(j)) {
                for (size_t i = 0; i < 16 && i < json_array_size(j); ++i)
                    target[i] = (float)json_real_value(json_array_get(j, i));
            }
        }
    };
    loadArr("rhythmRandom", m->engine.pe.rhythmRandom);
    loadArr("variationRandom", m->engine.pe.variationRandom);
    loadArr("legatoRandom", m->engine.pe.legatoRandom);
    loadArr("melodyRandom", m->engine.pe.melodyRandom);
    loadArr("octaveRandom", m->engine.pe.octaveRandom);
    loadArr("accentRandom", m->engine.pe.accentRandom);
    loadArr("qmixRandom", m->engine.pe.qmixRandom);   // Task 4d

    // (Poly DNA Random Buffers NOT LOADED — see the save side for why they are not written
    // either. An old patch's three arrays are ignored; the rebuild in the load finalize
    // reconstructs the field from the seed and the counter.)
    // Warp mirror (CC_PROMPT_05): the loaders above rewrote random_ (the w=0 basis)
    // — rebuild ALL lanes' mirror cells so a bank already wired (preset drag onto a
    // running module) never observes the pre-load mixture. No-op without a bank
    // (fresh-load path: the first wire's rebuild covers it). Every random_ writer
    // rebuilds the cells it wrote — the 03 rule, now for ALL lanes.
    m->engine.pe.rebuildWarpMirrorAll();

    //  Scrub model: restore the scrub state (counter, slew, mix, firstDraw) and recompute the
    //  effective pattern from it. No A/B endpoints to restore -- the pattern is re-derived from
    //  the counter (Step 4c). drawCtr is re-applied in the finalize after seeding (seeding zeroes
    //  the counter), then regenerate*B (now just recomputeEffective*) rebuilds the pattern.
    {
        if (auto j=json_object_get(root,"slLatchedR")) m->engine.pe.rhythmWin_.stageSlew((float)json_real_value(j));
        if (auto j=json_object_get(root,"slLatchedM")) m->engine.pe.melodyWin_.stageSlew((float)json_real_value(j));
        if (auto j=json_object_get(root,"slLatchedQ")) m->engine.pe.qmixWin_.stageSlew((float)json_real_value(j));   // Task 4d
        // Part B: depth is SEEDED (pending AND committed) on load — load is one of the
        // legitimate window-param assignment points (like reset/seed), so the restored
        // patch recomputes at its own K immediately rather than at full depth until the
        // first boundary. Missing key (old patch) = keep the COPULA_K seed from init.
        // Bounds from redDot::scrub, not literals. CA12 claimed COPULA_K was the one source for
        // the depth ceiling and MISSED these three: they still clamped to 64 after the ceiling
        // went to 96, so a patch saved at the deepest detent came back at 64.
        if (auto j=json_object_get(root,"depthR")) m->engine.pe.rhythmWin_.seedDepth(redDot::scrub::depthFromParam((float)json_integer_value(j)));
        if (auto j=json_object_get(root,"depthM")) m->engine.pe.melodyWin_.seedDepth(redDot::scrub::depthFromParam((float)json_integer_value(j)));
        if (auto j=json_object_get(root,"depthQ")) m->engine.pe.qmixWin_.seedDepth(redDot::scrub::depthFromParam((float)json_integer_value(j)));
        if (auto j=json_object_get(root,"mixLatchedR")) m->engine.pe.rhythmMixLatched=(float)json_real_value(j);
        if (auto j=json_object_get(root,"mixLatchedM")) m->engine.pe.melodyMixLatched=(float)json_real_value(j);
        if (auto j=json_object_get(root,"mixLatchedQ")) m->engine.pe.qmixMixLatched=(float)json_real_value(j);   // Task 4d
        m->engine.pe.rhythmFirstDraw = false; m->engine.pe.melodyFirstDraw = false; m->engine.pe.qmixFirstDraw = false;
        if (auto j=json_object_get(root,"slFirstR")) m->engine.pe.rhythmFirstDraw=(bool)json_boolean_value(j);
        if (auto j=json_object_get(root,"slFirstM")) m->engine.pe.melodyFirstDraw=(bool)json_boolean_value(j);
        if (auto j=json_object_get(root,"slFirstQ")) m->engine.pe.qmixFirstDraw=(bool)json_boolean_value(j);   // Task 4d
        if (auto j=json_object_get(root,"drawCtrR")) m->engine.pe.rhythmDrawCtr=(int64_t)strtoll(json_string_value(j),nullptr,10);
        if (auto j=json_object_get(root,"drawCtrM")) m->engine.pe.melodyDrawCtr=(int64_t)strtoll(json_string_value(j),nullptr,10);
        if (auto j=json_object_get(root,"drawCtrQ")) m->engine.pe.qmixDrawCtr=(int64_t)strtoll(json_string_value(j),nullptr,10);   // Task 4d
        m->engine.pe.rhythmSlewApplied = -1.f; m->engine.pe.melodySlewApplied = -1.f; m->engine.pe.qmixSlewApplied = -1.f;
        // Phase 4 migration: slew knob changed from 0..1 (1=raw) to -1..+1 (0=independent).
        // Old latched values [0,1] map to new [0,1] via new = 1 - old (old 1=raw→new 0=independent,
        // old 0=smooth→new 1=correlated). Only for patches saved before the bipolar change.
        if (!json_object_get(root, "slewBipolar")) {
            m->engine.pe.rhythmWin_.stageSlew(1.f - m->engine.pe.rhythmWin_.pendingSlew());
            m->engine.pe.melodyWin_.stageSlew(1.f - m->engine.pe.melodyWin_.pendingSlew());
            m->engine.pe.qmixWin_.stageSlew(1.f - m->engine.pe.qmixWin_.pendingSlew());
        }
        // Part A: a loaded patch starts with the phrase == the restored latched value (consume
        // pending -> committed), so the post-seed recompute (pendingRegenB) reads the loaded slew.
        m->engine.pe.rhythmWin_.consume();
        m->engine.pe.melodyWin_.consume();
        m->engine.pe.qmixWin_.consume();
        m->pendingRegenB = true;   // finalize: re-apply counter post-seed, then recomputeEffective*
    }

    // ── Pitch Array ── (the rhythmPattern read RETIRED — ITEM 1; an old patch's
    // "rhythmPattern" key is simply never read — json ignores unknown keys, no error)
    if (auto j = json_object_get(root, "melodyPitchV")) {
        if (json_is_array(j)) {
            for (size_t i = 0; i < 16 && i < json_array_size(j); ++i)
                m->melodyPitchV[i] = (float)json_real_value(json_array_get(j, i));
        }
    }

    // EditorState.laneDir (NUM_PARAMS_MIGRATION.md). Missing key = pre-migration patch ->
    // fields keep their Forward (0) defaults, which matches the old default param value.
    // Read as many entries as the array holds. A patch written before the 16 x 7 widening has a
    // 96-entry array and simply loads short, leaving the rest Forward — per CLAUDE.md, saved
    // patches get no backward compatibility and no migration path is written for them.
    if (auto j = json_object_get(root, "editorLaneDir")) {
        if (json_is_array(j)) {
            const size_t n = json_array_size(j);
            for (size_t i = 0; i < std::size(m->editor.laneDir) && i < n; ++i) {
                float v = (float)json_real_value(json_array_get(j, i));
                m->editor.laneDir[i] = math::clamp(v, 0.f, 3.f);
            }
        }
    }
    // editorVarlegDeleg: READ AND IGNORED (retired 2026-11-30). An old patch that stored
    // VAR/LEG position delegation loads without error; the setting no longer exists, so those
    // voices' VAR/LEG lanes read their own position like every other lane. Deliberately not
    // migrated onto anything — there is no equivalent switch to migrate it to.
    // editorVarlegAtten: RETIRED, and its migration DELETED 2026-12-02. VAR/LEG CV-depth lives
    // in editorMacroAtten at lanes 5/6. There used to be a fold here re-indexing the old
    // v*6 + lane*3 + col onto v*28 + engLane*4 + col; it goes under the CLAUDE.md rule that
    // saved patches get no backward compatibility and no migration paths. An old patch's key is
    // ignored and those attenuverters come up at their defaults.
    // BOOLEAN MODEL: "editorEastOwns" entries are JSON true/false. A legacy
    // "editorMacroOwn" float patch fails the key lookup → the store stays defaulted
    // (compatibility not kept, per Rodney). There is NO numeric fallback and NO >0.5f
    // here — the threshold class is fully retired from the ownership pipeline, undo
    // included: the undo envelope is typed (StoreEditAction carries bool natively),
    // so no float boundary remains anywhere in the pipeline.
    if (auto j = json_object_get(root, "editorEastOwns")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 112 && i < json_array_size(j); ++i) {   // 16 × 7
                json_t* cell = json_array_get(j, i);
                if (json_is_boolean(cell)) m->editor.eastOwns[i] = json_boolean_value(cell) != 0;
            }
    }
    if (auto j = json_object_get(root, "editorMacroSend")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 448 && i < json_array_size(j); ++i)   // 16 × 7 × 4
                m->editor.macroSend[i] = (float)json_real_value(json_array_get(j, i));
    }
    // P9b: per-voice send-tap bank. Absent key (pre-fix patch) → every voice POST (1.0).
    dotModular::MacroTapBank::parse(root, "editorMacroTap", m->editor.macroTap);
    if (auto j = json_object_get(root, "editorMacroAtten")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 448 && i < json_array_size(j); ++i)   // 16 × 7 × 4 cols
                m->editor.macroAtten[i] = (float)json_real_value(json_array_get(j, i));
    }
    if (auto j = json_object_get(root, "editorLorBase")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 336 && i < json_array_size(j); ++i)   // 16 × 7 banks × 3
                m->editor.lorBase[i] = (float)json_real_value(json_array_get(j, i));
    }
    if (auto j = json_object_get(root, "editorSpread")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 112 && i < json_array_size(j); ++i)   // 16 × 7 poly lanes
                m->editor.spread[i] = (float)json_real_value(json_array_get(j, i));
    }
    // Warp-F bank: absent keys keep the constructed defaults (all-identity, w=0 — the
    // CC_PROMPT_02 no-warp guarantee for pre-warp patches).
    dotModular::WarpBank::parse(root, "editor", m->editor.warp);
    dotModular::SubgateKnobs::SubgateBank::parse(root, "editorSubgate", m->editor.subgate);
    // QMIX-OCTAVE tier bank: absent keys keep the constructed defaults (follow-degree —
    // the CC_PROMPT_QMIX_OCTAVE no-new-surface guarantee for pre-qmix-octave patches).
    dotModular::QmixOctave::Bank::parse(root, "editorQmixOct", m->editor.qmixOctave);
    auto loadArrN = [&](const char* key, float* a, int n) {
        if (auto j = json_object_get(root, key)) {
            if (json_is_array(j))
                for (size_t i = 0; i < (size_t)n && i < json_array_size(j); ++i)
                    a[i] = (float)json_real_value(json_array_get(j, i));
        }
    };
    // All 7 lanes everywhere.
    loadArrN("editorGlobalLor",    m->editor.globalLor,     21);   // 7 lanes × 3
    loadArrN("editorGlobalSpread", m->editor.globalSpread,   7);   // 7 lanes
    loadArrN("editorGlobalAtten",  m->editor.globalAtten,   28);   // 7 lanes × 4 cols
    loadArrN("editorGlobalTap",    m->editor.globalTap,     14);   // 7 lanes × 2
    loadArrN("editorGlobalDir",    m->editor.globalDir,      7);   // 7 lanes
    loadArrN("editorMonoAtten",    m->editor.monoAtten,     28);   // 7 mono lanes × 4 cols
    loadArrN("editorMonoOwner",    m->editor.monoOwner,      7);   // 7 lanes
    // UNIFIED ADDRESSING voice-range rows (Stage 2b): absent keys ⟹ ctor defaults
    // (identity cap/0/0 (the bug-23 cap), dir 0, follow-Macro) — pre-2b patches byte-identical.
    loadArrN("editorVoiceLorMacro",     m->editor.voiceLorMacro,      3);
    loadArrN("editorVoiceLorMacroDir", &m->editor.voiceLorMacroDir,  1);
    loadArrN("editorVoiceLorEast",      m->editor.voiceLorEast,      48);
    loadArrN("editorVoiceLorEastDir",   m->editor.voiceLorEastDir,   16);
    loadArrN("editorVoiceLorLocalEast", m->editor.voiceLorLocalEast, 16);
    // (B) VOICE-LOR PARITY: the L/O/R CV-depth rows — absent keys ⟹ the all-zero
    // defaults stand (the fold is a no-op; the pushed base plays).
    loadArrN("editorVoiceLorAttenMacro", m->editor.voiceLorAttenMacro,  3);
    loadArrN("editorVoiceLorAttenEast",  m->editor.voiceLorAttenEast, 48);
    // UNIFIED ADDRESSING output-mask rows (Stage 4): absent keys ⟹ ctor defaults
    // (CYCLE everywhere, all-on patterns) — pre-4 patches byte-identical.
    loadArrN("editorMaskMacroKind",        &m->editor.maskMacroKind,        1);
    loadArrN("editorMaskMacroFollowR",     &m->editor.maskMacroFollowR,     1);
    loadArrN("editorMaskEastKind",         m->editor.maskEastKind,         16);
    loadArrN("editorMaskEastFollowR",      m->editor.maskEastFollowR,      16);
    loadArrN("editorMaskLocalEastMask",    m->editor.maskLocalEastMask,    16);
    // STEPS_32 Stage 2a: the mask PATTERNS load from the FRESH integer keys (the
    // DECIDED persistence law — the old float keys "editorMask{Macro,East}PatternBits"
    // are NOT read; a pre-2a patch leaves the keys absent ⟹ the ctor all-on default
    // stands). The two's-complement int64 ⟷ uint64 cast round-trips exactly; the
    // ring clamp on load is the store boundary (the same law the setters/push apply).
    auto loadMaskU64 = [&](const char* key, uint64_t* a, int n) {
        if (auto j = json_object_get(root, key)) {
            if (json_is_array(j))
                for (size_t i = 0; i < (size_t)n && i < json_array_size(j); ++i)
                    a[i] = (uint64_t)json_integer_value(json_array_get(j, i)) & dotModular::kMaskLenMask;
        }
    };
    loadMaskU64("editorMaskMacroPatternBitsI64", &m->editor.maskMacroPatternBits, 1);
    loadMaskU64("editorMaskEastPatternBitsI64",  m->editor.maskEastPatternBits,  16);
    // Spread target modes (SPREAD_TARGET_MODES.md): per-lane target mode + defaults +
    // apply-on-mode-change toggle. Missing keys → keep defaults (anchor V1, 0/+1, true).
    if (auto j = json_object_get(root, "editorSpreadTargetMode")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 7 && i < json_array_size(j); ++i)
                m->editor.spreadTargetMode[i] = (uint8_t)json_integer_value(json_array_get(j, i));
    }
    if (auto j = json_object_get(root, "editorSpreadDefault")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 14 && i < json_array_size(j); ++i)
                m->editor.spreadDefault[i] = (float)json_real_value(json_array_get(j, i));
    }
    if (auto j = json_object_get(root, "editorSpreadApplyOnModeChange")) {
        if (json_is_array(j))
            for (size_t i = 0; i < 7 && i < json_array_size(j); ++i)
                m->editor.spreadApplyOnModeChange[i] = json_boolean_value(json_array_get(j, i));
    }
}