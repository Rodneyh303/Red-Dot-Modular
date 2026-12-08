// test_macro_lane_mod_arcs.cpp — the Macro tier's modulation wireframe.
//
// THE BUG: macroLaneDisplayPreview was written as a one-line delegation to
// effectiveMacroLaneLor. The editor draws the modulation arc from the GAP between the
// preview read and the effective read, so making them the same function makes the gap
// identically zero and the arcs disappear. Reported from Rack as "modulation working on
// macro but lost the mod arcs", with East's arcs still present — East draws from the
// per-voice pair (effectiveLaneLor / effectiveLanePreview), which was untouched.
//
// THE SHAPE IT SHOULD HAVE: every CV push in this engine fills a PENDING array, and
// refreshVoiceLorLatches copies pending into the committed one at the boundary
// (pushVoiceLorCv -> voiceLorCvPendMacro_ -> voiceLorCvMacro_; pushLaneLorCvPoly ->
// laneLorCvPend_ -> laneLorCv_). The effective read uses the committed sample, the preview
// uses the pending one. pushMacroLaneLorEditor was writing the COMMITTED array directly,
// so there was no pending sample to differ from and no latch step at all.
//
// THIS TEST drives the gap: push a CV delta, and before the latch the preview must show it
// while the effective must not. It FAILS against the delegating preview (both reads return
// the same number, so the gap is zero), and PASSES once the preview composes base + pending.
// The second half pins the other side of the law: after the latch the two converge.
//
// Rack-free: a bare SequencerEngine, the push, the latch, and the two seams.
// Build: test/run_all.sh entry "test_macro_lane_mod_arcs|$SE $GS $PE $CE".
#include <cstdio>

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

static int checks = 0, failures = 0;
static void CHECK(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

int main() {
    std::printf("== macro lane mod arcs: the preview leads the effective read by the un-latched CV ==\n");

    SequencerEngine eng;
    eng.reset();
    eng.numPolyVoices = 0;   // no Straits attached — the Macro tier's own path, nothing per-voice

    const int LANE = SequencerEngine::PL_MELODY;
    const int BASE_LEN = dotModular::kDefaultPatternLen;
    const int CV_LEN   = 8;   // the modulation the arc should show

    float globalLor[dotModular::NUM_STRANDS * 3];
    float globalDir[dotModular::NUM_STRANDS];
    for (int lane = 0; lane < dotModular::NUM_STRANDS; ++lane) {
        globalLor[lane * 3 + 0] = (float)BASE_LEN;
        globalLor[lane * 3 + 1] = 0.f;
        globalLor[lane * 3 + 2] = 0.f;
        globalDir[lane] = 0.f;
    }

    // The resolved macro CV, as Monsoon::process() hands it over: an integer {L,O,R}
    // delta per lane. Only MELODY's length is modulated.
    int cvDelta[dotModular::NUM_STRANDS * 3] = {0};
    cvDelta[LANE * 3 + 0] = CV_LEN;

    eng.pushMacroLaneLorEditor(globalLor, globalDir, cvDelta);

    int eL = 0, eO = 0, eR = 0; SequencerEngine::LaneDir eD;
    int pL = 0, pO = 0, pR = 0; SequencerEngine::LaneDir pD;
    eng.macroLaneDisplayLor(LANE, eL, eO, eR, eD);
    eng.macroLaneDisplayPreview(LANE, pL, pO, pR, pD);

    char msg[224];

    // THE ARC. Before the boundary the committed sample has not moved, so the solid window
    // sits at the base while the wireframe leads it by the CV. If these are equal there is
    // nothing to draw.
    std::snprintf(msg, sizeof msg,
                  "before the latch the preview leads the effective read (effective L=%d, preview L=%d)",
                  eL, pL);
    CHECK(pL != eL, msg);

    std::snprintf(msg, sizeof msg,
                  "the effective read holds the authored base %d before the latch (got L=%d)",
                  BASE_LEN, eL);
    CHECK(eL == BASE_LEN, msg);

    std::snprintf(msg, sizeof msg,
                  "the preview shows base + CV = %d before the latch (got L=%d)",
                  BASE_LEN + CV_LEN, pL);
    CHECK(pL == BASE_LEN + CV_LEN, msg);

    // THE OTHER SIDE OF THE LAW: the boundary commits the pending sample, and the two reads
    // converge. Without this the "fix" could be a preview that simply never agrees.
    eng.refreshVoiceLorLatches();
    eng.macroLaneDisplayLor(LANE, eL, eO, eR, eD);
    eng.macroLaneDisplayPreview(LANE, pL, pO, pR, pD);

    std::snprintf(msg, sizeof msg,
                  "after the latch the effective read has taken the CV (expected %d, got L=%d)",
                  BASE_LEN + CV_LEN, eL);
    CHECK(eL == BASE_LEN + CV_LEN, msg);

    std::snprintf(msg, sizeof msg,
                  "after the latch the two reads agree (effective L=%d, preview L=%d)", eL, pL);
    CHECK(eL == pL, msg);

    // An unmodulated lane must show no gap at any point — the arc is per lane, not global.
    int uL = 0, uO = 0, uR = 0; SequencerEngine::LaneDir uD;
    int qL = 0, qO = 0, qR = 0; SequencerEngine::LaneDir qD;
    eng.macroLaneDisplayLor(SequencerEngine::PL_REST, uL, uO, uR, uD);
    eng.macroLaneDisplayPreview(SequencerEngine::PL_REST, qL, qO, qR, qD);
    std::snprintf(msg, sizeof msg,
                  "an unmodulated lane draws no arc (effective L=%d, preview L=%d)", uL, qL);
    CHECK(uL == qL && uL == BASE_LEN, msg);

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
