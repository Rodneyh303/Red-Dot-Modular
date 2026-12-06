// test_sands_fold_macro_surface — CC_PROMPT_SANDS_STEP2_FIXUP step 3, GATE (a).
//
// SandsFold now DERIVES redDot::MacroTierSurface and answers macroCvPort/macroVoiceLorCvPort by
// indexing its OWN container inputs at
//
//     kMacroHostInBase + StraitsMacroVisualIds::macroCvId(lane, param)      // the CV jacks
//     kMacroHostInBase + StraitsMacroVisualIds::vlCvId(item)                // the voice-LOR jacks
//
// The standalone indexes ITS inputs at the same id with no base. So the fold resolves a given
// (lane, param) — or voice-LOR item — to the SAME port index the standalone does IFF
// kMacroHostInBase is 0, i.e. the Macro host band is first in the container's port union.
//
// This pins that identity Rack-free. macroCvId / vlCvId live in a header that pulls in rack.hpp,
// so this does NOT reimplement them (a second copy of a port numbering is the bug this whole arc
// began with). Instead it proves the band->container map is the IDENTITY across the Macro host's
// WHOLE input run: sm::globalInput(kMacroHost, L) == L for every local id L in [0, kMacroHostIn).
// globalInput returns inputBase(kMacroHost) + L == kMacroHostInBase + L — exactly the arithmetic
// macroCvPort/macroVoiceLorCvPort apply — so this is a direct tripwire on the base. Every id the
// two accessors ever produce is a local id in that run (the 7x4 CV jacks at 0..27, the voice-LOR
// jacks at 35..37), so the whole-run identity covers each of them without naming their formula.
//
// It FAILS the moment kMacroHostInBase is perturbed off 0 (the band is reordered behind another
// one, or a jacked band is inserted ahead of it): globalInput(kMacroHost, L) becomes base + L != L.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth). Rack-free: this
// includes only SandsMacroIds.hpp, which is Rack-free on purpose.

#include "../src/SandsMacroIds.hpp"

#include <cstdio>

namespace sm = redDot::sandsMacro;

static int checks = 0, failures = 0;
static void CHECK(bool cond, const char* msg) {
    ++checks;
    if (!cond) { ++failures; std::printf("  FAIL: %s\n", msg); }
}

int main() {
    std::printf("== sands fold macro surface: band->container port identity ==\n");
    char msg[256];

    // ── 1. the base is 0 — the Macro host band is first in the union ──
    // This is what makes the fold's macroCvPort index coincide with the standalone's.
    std::snprintf(msg, sizeof msg,
                  "kMacroHostInBase == 0 (the Macro host is band 0, first in the port union); got %d",
                  sm::kMacroHostInBase);
    CHECK(sm::kMacroHostInBase == 0, msg);
    CHECK(sm::inputBase(sm::kMacroHost) == sm::kMacroHostInBase,
          "inputBase(kMacroHost) agrees with kMacroHostInBase");

    // ── 2. the band->container map is the IDENTITY across the Macro host's whole input run ──
    // globalInput(kMacroHost, L) == kMacroHostInBase + L is the exact index macroCvPort and
    // macroVoiceLorCvPort compute. Asserting it equals L for every L in the run proves the fold
    // resolves every macro-host jack to the same container index the standalone uses — the CV
    // jacks (local ids 0..27) and the voice-LOR jacks (35..37) are all inside this run.
    bool identity = true;
    int  firstBad = -1;
    for (int L = 0; L < sm::kMacroHostIn; ++L) {
        const int g = sm::globalInput(sm::kMacroHost, L);   // = inBase + L when in range
        if (g != L) { identity = false; if (firstBad < 0) firstBad = L; }
    }
    std::snprintf(msg, sizeof msg,
                  "globalInput(kMacroHost, L) == L for every L in [0, %d) "
                  "(band->container is the identity; first mismatch at L=%d)",
                  sm::kMacroHostIn, firstBad);
    CHECK(identity, msg);

    // ── 3. one past the end is rejected, so the run is EXACTLY [0, kMacroHostIn) ──
    // A macroCvPort bounds check guards inputs.size(); this guards the id arithmetic itself, so
    // the run can't silently grow and alias another band's jacks.
    CHECK(sm::globalInput(sm::kMacroHost, sm::kMacroHostIn) == -1,
          "local id kMacroHostIn (one past the run) maps to nothing");
    CHECK(sm::globalInput(sm::kMacroHost, -1) == -1,
          "a negative local id maps to nothing");

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
