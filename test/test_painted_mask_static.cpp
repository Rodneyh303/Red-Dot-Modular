// test_painted_mask_static — a painted mask is fixed to absolute global steps: neither R nor
// the voice direction moves it.
//
// (UAS "[RESOLVED] CYCLE-CONSISTENT ABSOLUTE MODE", Rodney 2026-11-21.) Follow-R (abs3) is
// retired: the painted pattern sits on global-step positions whatever R and the voice direction
// do. Measured before retiring it: the old re-pin shifted the figure EARLIER for every voice
// direction, which is right for Forward only — a Reverse voice's rhythm slid AGAINST its
// content, and Pendulum/PingPong reflect the content so no single shift tracks it.
//
// This file was test_follow_r_retired, which pinned the accept-and-ignore behaviour of the
// stored flag. That flag, pushMaskEditor's parameters for it and its save/load keys are DELETED
// (2026-12-08 — no backward compatibility for saved patches). What remains worth pinning is the
// static law itself, swept across all four voice directions and every R — coverage no other
// test has (test_unified_addressing sweeps R at Forward only). lint_no_follow_r.py keeps the
// deleted flag from coming back.
//
// Reproduce-first: FAILS on the pre-retirement push (R moved the figure).
#include <cstdio>
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
using dotModular::VoiceResolver; using LD = SequencerEngine::LaneDir;
static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

int main() {
    std::printf("test_painted_mask_static: a painted mask holds its global steps for every R and every voice direction\n");
    char msg[160];
    const auto V3 = VoiceResolver::slot(3);
    for (LD d : { LD::Forward, LD::Reverse, LD::Pendulum, LD::PingPong }) {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        eng.updateWindow(8.f, 0.f, false, 0.f, 0.f, false);
        eng.setVoiceLorLocalEast(V3, true);
        eng.voiceLorRef(V3, SequencerEngine::LOR_LEN) = 8;
        eng.voiceLorDir_[V3.v] = d;
        uint64_t macroBits[1] = { ~0ULL }; float macroKind = 0.f;
        uint64_t eastBits[16]; float eastKind[16], localEast[16];
        for (int v = 0; v < 16; ++v) { eastBits[v] = dotModular::kMaskLenMask; eastKind[v] = 0.f; localEast[v] = 0.f; }
        eastBits[V3.v] = (1ULL << 1) | (1ULL << 4) | (1ULL << 6);   // painted: steps 2,5,7
        eastKind[V3.v] = 2.f; localEast[V3.v] = 1.f;                // PAINTED, this voice's own row
        bool staticOK = true;
        for (int R = 0; R < 8; ++R) {
            eng.voiceLorRef(V3, SequencerEngine::LOR_ROT) = R;
            eng.pushMaskEditor(macroBits, macroKind, eastBits, eastKind, localEast);
            for (int s = 0; s < 8; ++s)
                staticOK = staticOK && (eng.outputMaskPasses(V3, s) == (s == 1 || s == 4 || s == 6));
        }
        std::snprintf(msg, sizeof msg, "voice dir %d: the painted mask stays on steps 2,5,7 for every R", (int)d);
        CHECK(staticOK, msg);
    }
    std::printf(g_fail ? "\nFAILED (%d)\n" : "\nOK\n", g_fail);
    return g_fail ? 1 : 0;
}
