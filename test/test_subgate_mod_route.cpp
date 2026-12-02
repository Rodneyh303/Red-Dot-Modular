// test_subgate_mod_route.cpp — the subgate mod-jack routing rule
// (dsp/SubgateModRouteCore.hpp). Rodney 2026-12-02: one poly jack per (level, dec),
// mono broadcasts to the global row, poly targets channel == voice.
//
// INDEPENDENT ORACLES ONLY: each property is cross-checked against a from-scratch
// recomputation of the SPEC, never the function under test. Compile: see run_all.sh.
//
// The point of the rule is that ONE set of 8 jacks that already exist on StraitsBase
// can feed BOTH the global row (as today) and the per-voice plane that had no writer.
// So the two cases must be exclusive — subgateDisplayThreshold ADDS globalDelta and
// ownDelta, and the engine reads that same sum, so a jack writing both would double
// its own modulation.
#include <cstdio>
#include <cmath>
#include <vector>
#include "dsp/SubgateModRouteCore.hpp"

namespace SK = dotModular::SubgateKnobs;
using dotModular::subgateMod::Route;
using dotModular::subgateMod::routeSubgateMod;
using dotModular::subgateMod::kVoltScale;

static int g_fail = 0, g_pass = 0;
#define CHECK(c, m) do { if (c) { ++g_pass; } else { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

// ── Independent oracle: the rule restated from scratch ───────────────────────
// unconnected or no channels -> everything 0, global plane.
// exactly 1 channel          -> global = v[0] * scale, own all 0.
// 2+ channels                -> own[c] = v[c] * scale for c < min(n, VOICES),
//                               own[rest] = 0, global = 0.
struct OracleRoute {
    bool perVoice = false;
    double global = 0.0;
    std::vector<double> own;
    OracleRoute() : own((std::size_t)SK::VOICES, 0.0) {}
};

static OracleRoute oracle(bool connected, int channels, const std::vector<float>& volts) {
    OracleRoute o;
    if (!connected || channels <= 0) return o;
    if (channels == 1) {
        o.perVoice = false;
        o.global = (double)volts[0] * 0.1;
        return o;
    }
    o.perVoice = true;
    int n = channels;
    if (n > SK::VOICES) n = SK::VOICES;
    for (int c = 0; c < n; ++c) o.own[(std::size_t)c] = (double)volts[(std::size_t)c] * 0.1;
    return o;
}

// The oracle restates the rule in DOUBLE on purpose — an independent recomputation,
// not a copy of the core's expression. The core scales in float, so comparisons are
// at float precision: a double 1e-9 tolerance here fails on correct code, which is
// what it did on the first run of this file.
static constexpr double kTol = 1e-6;

static bool agrees(const Route& got, const OracleRoute& want) {
    if (got.perVoice != want.perVoice) return false;
    if (std::fabs((double)got.global - want.global) > kTol) return false;
    for (std::size_t v = 0; v < (std::size_t)SK::VOICES; ++v)
        if (std::fabs((double)got.own[v] - want.own[v]) > kTol) return false;
    return true;
}

static std::vector<float> ramp(int n) {
    std::vector<float> v((std::size_t)(n > 0 ? n : 1), 0.f);
    for (int i = 0; i < n; ++i) v[(std::size_t)i] = -10.f + (20.f * (float)i / 15.f);
    return v;
}

int main() {
    std::printf("== SubgateModRoute (one jack, two readings) ==\n");

    // ── S1: every channel count agrees with the oracle ───────────────────────
    {
        bool all = true;
        for (int n = 0; n <= SK::VOICES + 2; ++n) {
            const std::vector<float> v = ramp(n > 0 ? n : 1);
            const Route got = routeSubgateMod(true, n, v.data());
            all = all && agrees(got, oracle(true, n, v));
        }
        CHECK(all, "every channel count 0..18 matches an independently restated rule");
    }

    // ── S2: unconnected modulates nothing, whatever the channel count says ───
    {
        const std::vector<float> v = ramp(16);
        const Route r = routeSubgateMod(false, 16, v.data());
        bool clean = !r.perVoice && r.global == 0.f;
        for (int i = 0; i < SK::VOICES; ++i) clean = clean && r.own[(std::size_t)i] == 0.f;
        CHECK(clean, "an unconnected jack modulates nothing");
        const Route nullv = routeSubgateMod(true, 4, nullptr);
        CHECK(!nullv.perVoice && nullv.global == 0.f, "a null buffer modulates nothing");
    }

    // ── S3: MONO is the global row, and today's behaviour exactly ────────────
    // Before this change the base always did getVoltage() * 0.1f -> global. A
    // 1-channel cable must still do precisely that and touch no per-voice cell.
    {
        const std::vector<float> v = { 5.f, 9.f, -3.f };
        const Route r = routeSubgateMod(true, 1, v.data());
        CHECK(!r.perVoice, "1 channel routes to the GLOBAL plane");
        CHECK(std::fabs(r.global - 0.5f) < 1e-7f, "global = ch0 * 0.1 (5V -> 0.5)");
        bool ownClear = true;
        for (int i = 0; i < SK::VOICES; ++i) ownClear = ownClear && r.own[(std::size_t)i] == 0.f;
        CHECK(ownClear, "a mono cable writes NO per-voice cell");
    }

    // ── S4: POLY is channel == voice ─────────────────────────────────────────
    {
        const std::vector<float> v = { 10.f, -10.f, 0.f, 2.5f };
        const Route r = routeSubgateMod(true, 4, v.data());
        CHECK(r.perVoice, "4 channels routes to the PER-VOICE plane");
        CHECK(r.global == 0.f, "the global plane is zeroed, not left to add on top");
        CHECK(std::fabs(r.own[0] - 1.0f) < 1e-7f, "channel 0 drives voice 0 (10V -> 1.0)");
        CHECK(std::fabs(r.own[1] + 1.0f) < 1e-7f, "channel 1 drives voice 1 (-10V -> -1.0)");
        CHECK(r.own[2] == 0.f, "channel 2 drives voice 2 (0V -> 0)");
        CHECK(std::fabs(r.own[3] - 0.25f) < 1e-7f, "channel 3 drives voice 3 (2.5V -> 0.25)");
    }

    // ── S5: the tail is SILENT, not a broadcast of ch0 ───────────────────────
    // The deliberate difference from Monsoon.cpp:362's quantiser-CV helper, which
    // does broadcast (`ch < n ? ch : 0`). A delta is not a pitch: a 2-channel cable
    // means two voices are modulated, and shifting the other fourteen by channel 0
    // would be invisible to the player. Mono already means "all voices, one value".
    {
        const std::vector<float> v = { 10.f, 10.f };
        const Route r = routeSubgateMod(true, 2, v.data());
        CHECK(std::fabs(r.own[0] - 1.0f) < 1e-7f && std::fabs(r.own[1] - 1.0f) < 1e-7f,
              "the two sent channels drive voices 0 and 1");
        bool tailSilent = true;
        for (int i = 2; i < SK::VOICES; ++i) tailSilent = tailSilent && r.own[(std::size_t)i] == 0.f;
        CHECK(tailSilent, "voices past the channel count get 0, NOT channel 0's value");
    }

    // ── S6: exclusivity — never both planes at once ──────────────────────────
    // The property the caller depends on: subgateDisplayThreshold adds global + own,
    // so if any count produced both, that jack would double its own modulation.
    {
        bool exclusive = true;
        for (int n = 0; n <= SK::VOICES; ++n) {
            const std::vector<float> v = ramp(n > 0 ? n : 1);
            const Route r = routeSubgateMod(true, n, v.data());
            bool ownLive = false;
            for (int i = 0; i < SK::VOICES; ++i) ownLive = ownLive || r.own[(std::size_t)i] != 0.f;
            if (r.global != 0.f && ownLive) exclusive = false;
        }
        CHECK(exclusive, "no channel count ever writes BOTH planes (resolve adds them)");
    }

    // ── S7: a full 16-channel cable reaches every voice, and 17+ is clamped ──
    {
        const std::vector<float> v = ramp(16);
        const Route r = routeSubgateMod(true, SK::VOICES, v.data());
        bool allLive = true;
        for (int i = 0; i < SK::VOICES; ++i)
            allLive = allLive && std::fabs((double)r.own[(std::size_t)i]
                                           - (double)v[(std::size_t)i] * 0.1) < kTol;
        CHECK(allLive, "16 channels drive all 16 voices — the axis exactly fills a cable");

        const Route over = routeSubgateMod(true, SK::VOICES + 3, v.data());
        CHECK(agrees(over, oracle(true, SK::VOICES + 3, v)),
              "a channel count above VOICES is clamped, not read past the buffer");
    }

    // ── S8: the scale is stated once ─────────────────────────────────────────
    {
        CHECK(std::fabs(kVoltScale - 0.1f) < 1e-9f, "kVoltScale is 0.1 (+/-10V -> +/-1)");
        const std::vector<float> v = { 7.f };
        const Route r = routeSubgateMod(true, 1, v.data());
        CHECK(std::fabs(r.global - 7.f * kVoltScale) < 1e-7f,
              "the core applies kVoltScale, so no caller re-scales");
    }

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
