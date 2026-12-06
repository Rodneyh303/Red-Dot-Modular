// test_sands_lane_display_roundtrip.cpp — CC_PROMPT_SANDS_STEP2_FIXUP §2.
//
// THE REPORTED BUG (2026-12-05): the Sands probability lanes display 16 columns and cannot be
// extended, on both the Macro standalone and the Macro fold band. "16" is the pre-STEPS_32 cap.
//
// §2 asks for a test that a lane length of 32 survives the write/read round trip, because a
// state bug without a test is the one that comes back. test_pattern_length_cap already pins the
// AUTHORING clamp (setStrand → the raw lorRef store reports 32, not 16). What it does NOT pin is
// the DISPLAY-READ side: the feed (SandsEditorFeed.hpp) does not read lorRef — it reads the
// effective* accessors (effectiveMonoLaneLor for V1, effectiveLaneLor for V2+), and those are
// what set the editor's visible window via setLaneDisplayLOR. A re-cap to 16 hiding in the read
// path, or in the macro-delegated poly read the Macro display uses, would leave the authoring
// test green while the panel still showed 16. This pins the read side.
//
// WHAT THIS ESTABLISHED (reported in the PR): every engine path round-trips 32. The authoring
// clamps use kLaneLengthMax (publishGlobal, the macro populate, pushVoiceLorEditor, setStrand),
// the stores are kStepStorage(32)-wide, the generation loops run to kPatternLengthCap(32), and
// the effective* read accessors apply only lorRowClamp_ (min 1, no upper cap). The one literal
// 16 left in the window path is VL_HI in the voice-LOR CV fold (Monsoon.cpp) — a DELIBERATE
// calibration that applies ONLY when a CV jack is patched into the voice-range input, so the
// drag/authoring path the bug report describes ("cannot be extended") does not ride it. So this
// test PASSES: the engine is not the 16-column cap. If Rack still shows 16 after the §1 editor
// unification, the cause is in the widget path (the editor's own drag/draw, needing a Rack
// feel-test), not the engine — which halves the search, per the prompt's own §3 guidance.
//
// Build (run_all.sh): test_sands_lane_display_roundtrip|$SE $GS $PE $CE
#include <cstdio>

#include "SequencerEngine.hpp"
#include "VoiceResolver.hpp"

using E = SequencerEngine;
namespace dm = dotModular;

static int passed = 0, failed = 0;
static void check(bool ok, const char* what) {
    if (ok) ++passed; else { ++failed; std::printf("  FAIL: %s\n", what); }
}

int main() {
    // ── 0. the bound this is about ──
    check(dm::kLaneLengthMax == 32, "kLaneLengthMax == 32 (the largest lane window)");

    // ── 1. MONO (V1): author a lane to 32, read it back through the DISPLAY accessor ──
    // effectiveMonoLaneLor is exactly what SandsEditorFeed feeds to setLaneDisplayLOR on V1.
    for (int L : {32, 20, 17, 16, 8, 1}) {
        E e; e.reset();
        e.beginStrandWriteBlock();
        e.setStrand(StrandWriter::MONO, dm::STRAND_RHYTHM, L, 0, 0);
        int dL = -1, dO = -1, dR = -1; E::LaneDir dd;
        e.effectiveMonoLaneLor(dm::STRAND_RHYTHM, dL, dO, dR, dd);
        char msg[112];
        std::snprintf(msg, sizeof(msg),
                      "MONO lane authored %d reads back %d through effectiveMonoLaneLor (no snap to 16)", L, L);
        check(dL == L, msg);
    }

    // ── 2. POLY (V2+): the Macro-delegated read the Macro display actually uses ──
    // feedMacroEditor reads effectiveLaneLor at macroLaneRepVoice (the first macro-following
    // voice). The macro populate writes that voice's lane base via polyLenERef, clamped to
    // kLaneLengthMax; here we write it straight and confirm the read returns it, not 16.
    for (int L : {32, 21, 17, 16, 5, 1}) {
        E e; e.reset();
        const int  repVoice = e.macroLaneRepVoice();          // the voice the Macro display reads
        const auto repSlot  = dm::VoiceResolver::slot(repVoice + 1);  // the feed's own mint
        const auto lane     = e.strandLaneId(dm::STRAND_RHYTHM);
        e.polyLenERef(repSlot, lane) = L;                     // the macro populate's own target cell
        int dL = -1, dO = -1, dR = -1; E::LaneDir dd;
        e.effectiveLaneLor(repSlot, lane, dL, dO, dR, dd);    // exactly what feedMacroEditor reads
        char msg[128];
        std::snprintf(msg, sizeof(msg),
                      "POLY rep-voice lane authored %d reads back %d through effectiveLaneLor (no snap to 16)", L, L);
        check(dL == L, msg);
    }

    // ── 3. the probability field is addressable to step 31 (the bars read 32 steps) ──
    // effectiveProbability masks step & (kMaskRing-1); kMaskRing is 32, and the pub arrays are
    // kStepStorage(32)-wide, so step 31 is in bounds. A re-cap of kMaskRing to 16 would alias
    // steps 16..31 onto 0..15 and the bars would read as 16 distinct columns.
    check(dm::kMaskRing == 32,     "kMaskRing == 32 (the step ring — effectiveProbability masks step & 31)");
    check(dm::kStepStorage == 32,  "kStepStorage == 32 (the pub arrays hold 32 steps, so step 31 is addressable)");

    std::printf("test_sands_lane_display_roundtrip: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
