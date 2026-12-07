// test_macro_lane_authority.cpp — CC_PROMPT_MACRO_LANE_LOR_AUTHORITY §4, the gate the
// four earlier fixes missed: it crosses the boundary where the Macro editor's WRITE and
// READ stop being the same cell (MACRO_EAST_DIVERGENCE_REVIEW "A note on method").
//
// THE BUG (Finding 1): with no poly expander the Macro lane window is stuck at its
// kDefaultPatternLen seed (16). feedMacroEditor (and the standalone panel's feed) read the
// lane window through effectiveLaneLor(slot(macroLaneRepVoice()+1), ...) — a PER-VOICE row.
// macroLaneRepVoice() starts at v=1 and falls back to 1, so the resolved slot is never the
// mono row; the only writer of those rows under Macro is the populate loop, bounded by
// effPolyVoices, which is 0 with no Straits. So the editor READS a row nothing WRITES, and
// the authored value (written to the GLOBAL store) never reaches the display.
//
// THE FIX (option C): the Macro tier's per-lane LOR gets its own engine authority
// (macroLaneLor_ base + laneLorCvMacro_ CV) — the lane twin of macroVoiceLor_/
// effectiveMacroRowLor that already works one row up. The display reads it through the
// SEAM SequencerEngine::macroLaneDisplayLor, shared by both feeds.
//
// THIS TEST drives exactly the broken path: numPolyVoices == 0 (no poly expander), author a
// lane LENGTH of 32 (and a non-default offset/rotation) through the store and the push, then
// assert the seam reads it back. It FAILS against the pre-flip seam (which delegates to the
// per-voice row → reads the 16 seed) and PASSES once the seam reads effectiveMacroLaneLor.
// The test is NOT edited between the two runs — only the seam's body changes.
//
// Rack-free: constructs a bare SequencerEngine and calls the push + the seam directly.
// Build: test/run_all.sh entry "test_macro_lane_authority|$SE $GS $PE $CE".
#include <cstdio>

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

static int checks = 0, failures = 0;
static void CHECK(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

int main() {
    std::printf("== macro lane authority: a lane window authored at 32 reads back 32 with no poly expander ==\n");

    SequencerEngine eng;
    eng.reset();
    eng.numPolyVoices = 0;   // mono only — no Straits / poly expander attached (the bug's precondition)

    // Author the GLOBAL lane LOR store the way the Macro commit does: every lane at the
    // default length, then MELODY (editor/PL lane 0) widened to 32 with offset 3, rotation 5.
    const int LANE = SequencerEngine::PL_MELODY;   // 0
    float globalLor[dotModular::NUM_STRANDS * 3];
    float globalDir[dotModular::NUM_STRANDS];
    for (int lane = 0; lane < dotModular::NUM_STRANDS; ++lane) {
        globalLor[lane * 3 + 0] = (float)dotModular::kDefaultPatternLen;   // len
        globalLor[lane * 3 + 1] = 0.f;                                    // off
        globalLor[lane * 3 + 2] = 0.f;                                    // rot
        globalDir[lane] = 0.f;
    }
    globalLor[LANE * 3 + 0] = 32.f;   // the authored length — the value that used to vanish
    globalLor[LANE * 3 + 1] = 3.f;    // offset
    globalLor[LANE * 3 + 2] = 5.f;    // rotation (inside [0, L-1] after the clamp)

    // The per-block push — no Macro CV, so the committed CV delta is zero (the base stands).
    eng.pushMacroLaneLorEditor(globalLor, globalDir, nullptr);

    // Read the DISPLAY SEAM the feeds use. This is the whole assertion: what the Macro editor
    // would show for MELODY's lane window.
    int L = 0, O = 0, R = 0;
    SequencerEngine::LaneDir d;
    eng.macroLaneDisplayLor(LANE, L, O, R, d);

    char msg[192];
    std::snprintf(msg, sizeof msg,
                  "macroLaneDisplayLor(MELODY) length is the authored 32, not the %d seed (got L=%d)",
                  dotModular::kDefaultPatternLen, L);
    CHECK(L == 32, msg);
    std::snprintf(msg, sizeof msg, "macroLaneDisplayLor(MELODY) offset is the authored 3 (got O=%d)", O);
    CHECK(O == 3, msg);
    std::snprintf(msg, sizeof msg, "macroLaneDisplayLor(MELODY) rotation is the authored 5 (got R=%d)", R);
    CHECK(R == 5, msg);

    // A lane left at the default must still read the default (the fix does not disturb the
    // other lanes), and it must be the SAME fresh-state default the per-voice rows use.
    int L2 = 0, O2 = 0, R2 = 0; SequencerEngine::LaneDir d2;
    eng.macroLaneDisplayLor(SequencerEngine::PL_REST, L2, O2, R2, d2);
    std::snprintf(msg, sizeof msg, "an un-widened lane reads the fresh-state default %d (got L=%d)",
                  dotModular::kDefaultPatternLen, L2);
    CHECK(L2 == dotModular::kDefaultPatternLen, msg);

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
