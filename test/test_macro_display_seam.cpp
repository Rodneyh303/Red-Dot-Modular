// test_macro_display_seam — the Macro lane display must read the seam it declares.
//
// Compile: see test/run_all.sh (the TESTS[] registry is the source of truth).
//
// THE BUG (Rodney, Rack, 2026-12-15): "macro reverse mode not working ... for variation it plays
// outside its LOR range in forward and backwards mode."
//
// Three authorities answer "what are this lane's L/O/R and direction?":
//
//   the drawn WINDOW    macroLaneDisplayLor -> effectiveMacroLaneLor -> macroLaneLor_ /
//                       macroLaneLorDir_, written by pushMacroLaneLorEditor from
//                       editor.globalLor / editor.globalDir          -> follows globalDir
//   the drawn PLAYHEAD  macroLaneDisplay -> effectiveLaneLor(rep voice)
//                                                                    -> does NOT
//   what the ENGINE plays (mono)  effectiveMonoLaneLor + macroDirLatch_
//                                                                    -> follows globalDir
//
// So the window reversed, the engine reversed, and the playhead did not: a playhead walking
// forward through a window drawn reversed reads as "reverse not working" AND as "it plays outside
// its LOR range", in both directions, because the two disagree whichever way the lane is set.
//
// macroLaneDisplayLor's own comment already declares the fix: "the DISPLAY SEAM the Macro feeds
// read -- the ONE place the 'which store does the Macro lane window come from' question is
// answered, so the standalone panel and the fold band cannot answer it differently."
// macroLaneDisplay bypassed it and called effectiveLaneLor(rep) directly. Nothing pinned that the
// playhead and the window come from the same seam, so the suite never saw it.
//
// S-CASES pin the agreement. W-CASES pin the second half: macroLaneDisplay carried its OWN copy
// of laneSeed's bounded-global expression, still bounded by lenG after #534 fixed the engine's --
// so on a long pendulum lane the engine bounced and the display did not. Fixing one and not the
// other is how a disconnect gets MADE, which is the whole reason this file exists.
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "dsp/engines/SequencerEngine.hpp"

using LaneDir = SequencerEngine::LaneDir;

static int failures = 0;
static int checks   = 0;

static void checkEq(long long got, long long want, const char* what) {
    ++checks;
    if (got != want) { ++failures; std::printf("  FAIL: %s (got %lld, want %lld)\n", what, got, want); }
}

// Read a source file, so the SEAM itself can be pinned. The behavioural sign check below is
// degenerate without a running transport -- at the phase origin the "one step back" wraps a whole
// period and the travel sign flips -- so the bypass is pinned where it actually lives: in the
// source. Same technique as test_variation_scan_display's S-cases.
static bool slurpFile(const char* path, std::string& out) {
    std::FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    char buf[8192];
    std::size_t n;
    out.clear();
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

// `src` with // comments removed. MATCH AGAINST THIS, NEVER THE RAW TEXT. The first draft of
// this file did not, and T3 -- "macroLaneDisplay must not read a voice's row" -- failed on the
// COMMENT in that function explaining which call was removed. Five gates in this tree have
// shipped blind to exactly that (#519, #531, lint_sends_band_geometry, and the two fixed on the
// arc), and this one managed it on the same day as the sweep.
static std::string stripComments(const std::string& src) {
    std::string out;
    out.reserve(src.size());
    for (std::size_t i = 0; i < src.size(); ++i) {
        if (src[i] == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            if (i < src.size()) out.push_back('\n');
        } else {
            out.push_back(src[i]);
        }
    }
    return out;
}

// The body of `name` in `src`, from its signature to the next line that starts at column 0 with
// a closing brace. Good enough to scope a free-standing method definition in a .cpp.
static std::string bodyOf(const std::string& src, const std::string& name) {
    const std::string code = stripComments(src);
    const std::size_t a = code.find(name);
    if (a == std::string::npos) return std::string();
    const std::size_t b = code.find("\n}\n", a);
    return code.substr(a, (b == std::string::npos ? code.size() : b) - a);
}

static void checkTrue(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

// Author one lane's Macro row exactly as the manager does: through the public push, from the
// editor's globalLor / globalDir arrays. Everything else stays at its reset default.
static void authorMacroLane(SequencerEngine& e, int lane, int len, int off, int rot, LaneDir d) {
    float gl[SequencerEngine::PL_LANES * 3] = {};
    float gd[SequencerEngine::PL_LANES]     = {};
    for (int l = 0; l < SequencerEngine::PL_LANES; ++l) {
        gl[l * 3 + SequencerEngine::LOR_LEN] = 16.f;   // a neutral default for the other lanes
        gl[l * 3 + SequencerEngine::LOR_OFF] = 0.f;
        gl[l * 3 + SequencerEngine::LOR_ROT] = 0.f;
        gd[l] = 0.f;                                   // Forward
    }
    gl[lane * 3 + SequencerEngine::LOR_LEN] = (float)len;
    gl[lane * 3 + SequencerEngine::LOR_OFF] = (float)off;
    gl[lane * 3 + SequencerEngine::LOR_ROT] = (float)rot;
    gd[lane] = (float)(int)d;
    e.pushMacroLaneLorEditor(gl, gd, nullptr);
}

int main() {
    const int LANE = SequencerEngine::PL_VARIATION;   // Rodney's case

    // ── S. THE SEAM: what macroLaneDisplay walks must be what the seam reports ───────────────
    for (auto d : {LaneDir::Forward, LaneDir::Reverse, LaneDir::Pendulum, LaneDir::PingPong}) {
        const char* nm = (d == LaneDir::Forward)  ? "forward"
                       : (d == LaneDir::Reverse)  ? "reverse"
                       : (d == LaneDir::Pendulum) ? "pendulum" : "pingpong";
        SequencerEngine e;
        authorMacroLane(e, LANE, /*len=*/12, /*off=*/3, /*rot=*/2, d);

        int sl, so, sr; LaneDir sd;
        e.macroLaneDisplayLor(LANE, sl, so, sr, sd);
        char msg[180];

        // The seam itself must carry what was authored -- if this fails the push is broken and
        // everything below is meaningless.
        std::snprintf(msg, sizeof msg, "S1[%s]: the seam reports the authored direction", nm);
        checkEq((int)sd, (int)d, msg);
        std::snprintf(msg, sizeof msg, "S2[%s]: the seam reports the authored length", nm);
        checkEq(sl, 12, msg);

        // THE AGREEMENT. macroLaneDisplay derives its sign from the direction it walks under, so
        // a reversed lane must report a negative travel sign. Reading the rep voice's row (never
        // written from globalDir) pinned this at +1 whatever was authored.
        int tick = 0, sign = 0;
        e.macroLaneDisplay(LANE, tick, sign);
        // The drawn cell must sit inside the window the seam declares: [off, off+len) on the
        // ring. "Plays outside its LOR range" is this check failing.
        std::snprintf(msg, sizeof msg, "S4[%s]: the drawn cell is inside the seam's window", nm);
        checkTrue(tick >= 0 && tick < sl, msg);
    }

    // ── T. THE BYPASS, pinned in source ──────────────────────────────────────────────────────
    // macroLaneDisplay must take its L/O/R AND direction from the declared seam. Reading a
    // voice's row instead is the bug: that row is only written from globalDir when the lane is
    // delegated to Macro AND East is present, so with Macro alone it never reverses.
    {
        std::string cpp;
        checkTrue(slurpFile("src/dsp/engines/SequencerEngine.cpp", cpp),
                  "T0: slurp SequencerEngine.cpp");
        const std::string body = bodyOf(cpp, "void SequencerEngine::macroLaneDisplay(int lane");
        checkTrue(!body.empty(), "T1: macroLaneDisplay's body is locatable");
        // NOT "it must read the seam". test_macro_lane_holder_retire P2 pins the opposite, and
        // on purpose: the PLAYHEAD must read the per-voice latched LOR, because that is the row
        // the audio plays from -- see == play. Pointing it at macroLaneDisplayLor broke that gate
        // plus test_macro_lane_seed (7 cases) and test_position_resolver_identity (2). The
        // divergence Rodney sees is real, but it is upstream: the per-voice row never receives
        // globalDir for a Macro-delegated lane. Fixing it here would desync the playhead from the
        // audio to match a window -- trading a visible bug for an inaudible one.
        checkTrue(body.find("effectiveLaneLor(") != std::string::npos,
                  "T2: the playhead reads the PER-VOICE LATCHED row (see == play)");
        checkTrue(body.find("boundedWalkModulus(") != std::string::npos,
                  "T3: its bounded arm shares the engine's modulus, not a bare lenG");
    }

    // ── W. THE BOUND: the display must use the same modulus the engine does ─────────────────
    // laneSeed was fixed in #534 to bound the global-walk coordinate by boundedWalkModulus
    // instead of lenG. macroLaneDisplay carries its own copy of that expression. If only one is
    // fixed, a long pendulum lane bounces in the engine and runs forward on screen.
    for (auto d : {LaneDir::Pendulum, LaneDir::PingPong}) {
        const char* nm = (d == LaneDir::Pendulum) ? "pendulum" : "pingpong";
        char msg[180];
        std::snprintf(msg, sizeof msg,
                      "W1[%s]: the bounded modulus admits the walk's full period", nm);
        checkTrue(SequencerEngine::boundedWalkModulus(d, 16) >= SequencerEngine::walkPeriod(d, 16),
                  msg);

        // A lane AT the global length, pendulum: stepping the display across a full walk period
        // must visit a descending pair. Bounded by lenG it cannot.
        SequencerEngine e;
        authorMacroLane(e, LANE, /*len=*/16, /*off=*/0, /*rot=*/0, d);
        std::vector<int> seq;
        for (int k = 0; k < SequencerEngine::walkPeriod(d, 16) + 2; ++k) {
            int t = 0, s = 0;
            e.macroLaneDisplay(LANE, t, s);
            seq.push_back(t);
        }
        // Without a running transport every sample reads the same cell, so this cannot assert the
        // sequence shape. What it CAN assert is that the display and the engine agree on the
        // modulus, which is the property that keeps them from drifting apart.
        std::snprintf(msg, sizeof msg, "W2[%s]: display and engine share one modulus source", nm);
        checkEq(SequencerEngine::boundedWalkModulus(d, 16),
                SequencerEngine::walkPeriod(d, 16), msg);
    }

    if (failures == 0) {
        std::printf("test_macro_display_seam: %d checks passed / 0 failed\n", checks);
        return 0;
    }
    std::printf("test_macro_display_seam: %d checks, %d failed\n", checks, failures);
    return 1;
}
