// test_sands_lane_display_roundtrip.cpp — CC_PROMPT_SANDS_STEP2_FIXUP §2, the DISPLAY-READ half.
//
// THE REPORTED BUG (2026-12-05): the Sands probability lanes display 16 columns and cannot be
// extended, on both the Macro standalone and the Macro fold band. "16" is the pre-STEPS_32 cap.
//
// THE §2 CHAIN HAS THREE SEGMENTS: the gesture (a length drag), the commit (the drag → the
// store), and the display READ (the store → the editor's visible window). "Cannot be extended"
// is a gesture/commit claim, so the DRAG boundary is pinned where the drag reducer lives:
// test_LorDrag GATE 16 (an END-edge length drag reaches the full ring, 32, and commits 32) and
// GATE 17 (the commit's engine clamp is kLaneLengthMax, not a literal 16 — the §F change, pinned
// at the source so it fails against the pre-§F literal).
//
// THIS FILE pins the THIRD segment, the display read, which neither of those nor
// test_pattern_length_cap covers. test_pattern_length_cap reads the raw lorRef store; the feed
// (SandsEditorFeed.hpp) does NOT — it reads the effective* accessors (effectiveMonoLaneLor for
// V1, effectiveLaneLor at the macro rep-voice for the Macro poly display), and those set the
// visible window via setLaneDisplayLOR. A re-cap to 16 hiding in the read accessors, or in the
// macro-delegated poly read, would leave both the authoring test and the drag gates green while
// the panel still showed 16. So this writes a length-32 lane into the store the feed reads and
// asserts the effective* accessors read it back as 32.
//
// WHAT THIS ESTABLISHED (reported in the PR): the read accessors round-trip 32. With the gesture
// (test_LorDrag 16) and the commit clamp (test_LorDrag 17) pinned too, every Rack-free segment of
// the §2 chain delivers 32. The one literal 16 left in any window path is VL_HI in the VOICE-LOR
// CV fold (Monsoon.cpp:~2117) — a DELIBERATE calibration that engages ONLY when a CV jack is
// patched into the voice-range input (macroVoiceLorCvConnected), a DIFFERENT store from the
// per-lane LOR the length drag writes, so an unpatched module's lane drag never rides it. If Rack
// still shows 16, the cause is in the widget draw/redraw, not any headless segment.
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
