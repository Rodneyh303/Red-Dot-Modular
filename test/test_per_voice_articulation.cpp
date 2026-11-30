// Per-voice articulation, clamped to the mono event grid.
// SANDS CONSOLIDATION Step 5: perVoiceArticulation flag removed — draw is always-on.
// Updated for the per-voice VAR draw model (f9c4189): a delegated VAR voice shares mono's
// STEP (reading position) but rolls/reads its OWN per-voice draw (polyRandom(bank, PL_VARIATION)),
// NOT mono's variationRandom. The old test asserted the obsolete mono-mirror (delegated → mono
// nvIdx); this version asserts the new contract:
//   1. identity LOR → mono's step (position inert at identity), own draw, clamped to mono
//   2. same, re-asserted after an explicit identity seed
//   3. dialed LOR → the voice uses its OWN step (per-voice tick) + own draw, diverges,
//      but ALWAYS holds <= mono's (the clamp)
//   4. table contract the clamp relies on: slowest -> fastest
//
// RE-AIMED 2026-11-30: VAR/LEG position delegation is retired — "var and legato should not be
// getting special treatment" (Rodney). There is no delegated state any more: every voice reads
// its OWN VAR position always, as the other five lanes always have. The old 3a pinned the
// opposite ("a delegated voice reads MONO's step, the dialed LOR is ignored") and is DELETED
// with the feature. Cases 1 and 2 are unchanged in substance because at IDENTITY LOR a voice's
// own position IS mono's position, so they never discriminated the two laws.
#include "SequencerEngine.hpp"
#include "VoiceResolver.hpp"   // CC_PROMPT_STRONG_TYPES: VoiceSlot minting
#include "NoteValues.hpp"
#include "star_seam.hpp"      // the D2 test seam (§3.1) — this suite pins the STAR graph
#include <cstdio>
#include <cmath>

static int passed = 0, failed = 0;
static void check(bool ok, const char* what) {
    if (ok) { ++passed; }
    else    { ++failed; std::printf("  FAIL: %s\n", what); }
}

int main() {
    SequencerEngine e;
    e.reset();
    injectLegacyStarGraph(e);   // D2 seam (§3.1): the C3 clamp rows pin the legacy star — the
                                // clamp reads the AUTHORED graph now (empty graph = free voices,
                                // no clamp — a different contract, spec'd in test_forest_rhythm)
    PatternInput in{};
    in.variationAmount   = 0.85f;   // window widens toward shorter notes
    in.noteVariationMask = 0b111;   // all triplet/1-32 values legal

    // A shared mono VARIATION shape (read by mono's getNoteLenIdx).
    for (int i = 0; i < 16; ++i) e.pe.variationRandom[i] = (float)((i * 7 + 3) % 16) / 16.f;

    // PER-VOICE VAR draws (the f9c4189 model): each voice has its own 16-step draw in
    // polyRandom(bank, PL_VARIATION). Seed a distinct, voice-dependent shape so a delegated
    // voice (mono step + own draw) is provably different from mono and from other voices.
    for (int v = 1; v < 16; ++v)
        for (int i = 0; i < 16; ++i)
            e.pe.polyRandom(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{SequencerEngine::PL_VARIATION})[i] =
                (float)(((i * 7 + 3) + v * 13) % 16) / 16.f;

    e.lastNoteVal_ = 4.f;   // NOTE_VALUE = 1/8

    // Expected nvIdx for a DELEGATED voice at a given mono step: read the voice's OWN per-voice
    // draw at mono's step, then clamp to the mono event grid (a voice may release early, never
    // hold past mono's next note — NOTE_VALUES is slowest->fastest, so max() picks the shorter).
    auto expectedDelegated = [&](int v, int monoIdx)->int {
        float rVoice = e.pe.polyRandom(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{SequencerEngine::PL_VARIATION})[monoIdx];
        int nv = e.getNoteLenIdx(e.lastNoteVal_, in, rVoice);
        return (nv > e.lastStepResult.nvIdx) ? nv : e.lastStepResult.nvIdx;
    };

    // RIG NOTE (2026-11-30): every voice now reads its OWN per-voice tick (laneTickV_), so the
    // rig has to advance those too. Before the retirement these two cases advanced only mono's
    // laneTick_, because delegation meant mono's tick was what a voice read. Leaving the
    // per-voice ticks at 0 is exactly how this suite first failed after the change — a rig
    // artefact, not a law. At IDENTITY LOR an advanced own-tick gives the same position as
    // mono's, which is why these two cases never discriminated the two laws.
    auto advanceAllVarTicks = [&](int step) {
        e.laneTick_[dotModular::STRAND_VARIATION] = step;
        for (int sv = 0; sv < SequencerEngine::kVoiceSlots; ++sv)
            e.laneTickV_[sv][dotModular::STRAND_VARIATION] = step;
    };

    // ── 1. identity LOR → voice's own draw at its own (== mono's) step, clamped ──
    for (int step = 0; step < 64; ++step) {
        advanceAllVarTicks(step);
        int monoIdx = e.getStrandIdx(step, 16, 0, 0) & 0x0F;
        e.lastStepResult.nvIdx = e.getNoteLenIdx(e.lastNoteVal_, in, e.pe.variationRandom[monoIdx]);
        for (int v = 1; v < 16; ++v)
            check(e.nvIdxForVoice(dotModular::VoiceResolver::slot(v + 1), in) == expectedDelegated(v, monoIdx),
                  "identity LOR -> voice's own draw at its own step, clamped");
    }

    // ── 2. identity LOR (len 16, off 0, rot 0 — as reset() seeds) → position inert, so the
    //    voice's own step equals mono's. Own draw, clamped. Same expectation as case 1. ──
    for (int step = 0; step < 64; ++step) {
        advanceAllVarTicks(step);
        int monoIdx = e.getStrandIdx(step, 16, 0, 0) & 0x0F;
        e.lastStepResult.nvIdx = e.getNoteLenIdx(e.lastNoteVal_, in, e.pe.variationRandom[monoIdx]);
        for (int v = 1; v < 16; ++v)
            check(e.nvIdxForVoice(dotModular::VoiceResolver::slot(v + 1), in) == expectedDelegated(v, monoIdx),
                  "identity LOR -> own step == mono step at identity, own draw, clamped");
    }

    // ── 3. per-voice LOR windows: a dialed LOR diverges, and the clamp still holds ──
    e.polyLORRef(dotModular::VoiceResolver::slot(2 + 1), dotModular::LaneId{SequencerEngine::EDITOR_LANE_VARIATION}, SequencerEngine::LOR_LEN) = 6;   // V3 (voiceSlot 2)
    e.polyLORRef(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{SequencerEngine::EDITOR_LANE_VARIATION}, SequencerEngine::LOR_LEN) = 12;  // V4 (voiceSlot 3)
    e.polyLORRef(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{SequencerEngine::EDITOR_LANE_VARIATION}, SequencerEngine::LOR_OFF) = 3;
    e.polyLORRef(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{SequencerEngine::EDITOR_LANE_VARIATION}, SequencerEngine::LOR_ROT) = 2;

    // (The old 3a — "a delegated voice reads MONO's step, the dialed LOR is ignored" — is
    //  deleted with the feature it pinned. So are the two setVarlegLocalEast flips that used
    //  to turn the behaviour below ON: it is now the only behaviour.)

    int diverged = 0, checked = 0;
    for (int step = 0; step < 96; ++step) {
        e.laneTick_[dotModular::STRAND_VARIATION] = step;
        // Local-East voices use their own per-voice tick (laneTickV_); advance it too.
        e.laneTickV_[2][dotModular::STRAND_VARIATION] = step;  // V3
        e.laneTickV_[3][dotModular::STRAND_VARIATION] = step;  // V4
        int monoIdx = e.getStrandIdx(step, 16, 0, 0) & 0x0F;
        e.lastStepResult.nvIdx = e.getNoteLenIdx(e.lastNoteVal_, in, e.pe.variationRandom[monoIdx]);
        float monoDur = noteValueSteps(e.lastStepResult.nvIdx);
        for (int v : {2, 3}) {
            int nv = e.nvIdxForVoice(dotModular::VoiceResolver::slot(v + 1), in);
            float dur = noteValueSteps(nv);
            // THE CLAMP: a voice may release early, never hold past mono's next event.
            check(dur <= monoDur + 1e-6f, "clamp: voice hold <= mono hold");
            // and the clamp is implemented as max() on the index — verify that too
            check(nv >= e.lastStepResult.nvIdx, "clamp: nv index >= mono index");
            ++checked;
            if (nv != e.lastStepResult.nvIdx) ++diverged;
        }
    }
    check(diverged > 0, "non-identity LOR actually diverges (no flip needed - it is the default now)");
    std::printf("  divergence: %d/%d voice-steps differ from mono\n", diverged, checked);

    // ── 4. table contract the clamp relies on: TRUE duration order (longest→shortest) ──
    // (DOTTED BUILD final order: the table IS index-monotone again — each dotted value
    // sits at its duration position, BEFORE its shorter straight base. noteShorterOf
    // remains the fraction authority; pin both.)
    for (int i = 0; i + 1 < NUM_NOTE_VALUES; ++i)
        check(noteValueSteps(i) > noteValueSteps(i + 1), "NOTE_VALUES strictly decreasing");
    check(noteShorterOf(1, 2) == 2, "noteShorterOf: 1/2 (8 steps) is shorter than 1/2. (12)");
    check(noteShorterOf(2, 1) == 2, "noteShorterOf: order-independent");
    check(noteShorterOf(3, 4) == 4, "noteShorterOf: 1/4 (4 steps) is shorter than 1/4. (6)");
    check(noteShorterOf(9, 10) == 10, "noteShorterOf: 1/16 (1 step) is shorter than 1/8T (1.333)");
    check(noteShorterOf(10, 9) == 10, "noteShorterOf: the 1/16 wins from either side");

    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
