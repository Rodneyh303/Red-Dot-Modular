// test/test_store_param_probe.cpp — the automation probe's verdict.
//
// THE REGRESSION THIS PINS. The first readout painted green whenever
// StoreParamQuantity::bypassed() was false. bypassed() opens with
// `if (!wrote_) return false;`, and wrote_ is set only by writeThrough(), which only
// setValue() calls. So a host writing through the non-virtual setImmediateValue -- the one
// case the probe exists to catch -- left wrote_ false and bypassed() answering false forever.
//
// Rodney ran it in Bitwig on 2026-12-03: Monsoon attached, lane sending -0.59, readout green
// at 0.000. bitwigRun() below is that exact state. Against the old rule it classifies as the
// success path; against classify() it is Bypassed.
//
// Compile: see test/run_all.sh (the registry is the source of truth).
#include <cmath>
#include <cstdio>
#include <initializer_list>

#include "../src/ui/StoreParamProbeCore.hpp"

using redDot::probe::classify;
using redDot::probe::Facts;
using redDot::probe::State;

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

static const char* name(State s) {
    switch (s) {
        case State::NoStore:      return "NoStore";
        case State::Bypassed:     return "Bypassed";
        case State::SetValuePath: return "SetValuePath";
        case State::Idle:         return "Idle";
    }
    return "?";
}

static void expect(const Facts& f, State want, const char* what) {
    const State got = classify(f);
    if (got != want) {
        std::printf("  FAIL: %s — classify() said %s, expected %s "
                    "(store=%d wrote=%d param=%.3f storeVal=%.3f lastWrote=%.3f)\n",
                    what, name(got), name(want), (int)f.storeReachable, (int)f.everWrote,
                    (double)f.paramValue, (double)f.storeValue, (double)f.lastWrote);
        ++g_fail;
    }
}

// The state Rodney saw: a Monsoon attached, Bitwig's lane at -0.59 so params[] holds it, the
// store still 0 because setValue never ran, and therefore everWrote false.
static Facts bitwigRun() {
    Facts f;
    f.storeReachable = true;
    f.everWrote      = false;
    f.paramValue     = -0.59f;
    f.storeValue     = 0.f;
    f.lastWrote      = 0.f;
    return f;
}

// The rule the readout used before this fix, written out so the regression is explicit rather
// than described. It is bypassed() plus "anything else is the success path".
static State oldRule(const Facts& f, float eps = 1e-4f) {
    const bool bypassed = f.everWrote && std::fabs(f.paramValue - f.lastWrote) > eps;
    return bypassed ? State::Bypassed : State::SetValuePath;
}

int main() {
    std::printf("store param probe:\n");

    // ── the regression ────────────────────────────────────────────────────────────────────
    {
        const Facts f = bitwigRun();
        CHECK(oldRule(f) == State::SetValuePath,
              "the old rule should call the Bitwig run a success — if it does not, this test "
              "no longer pins the bug it was written for");
        expect(f, State::Bypassed,
               "Bitwig run: params[] moved to -0.59, store still 0, setValue never ran");
    }

    // ── no store ──────────────────────────────────────────────────────────────────────────
    {
        Facts f = bitwigRun();
        f.storeReachable = false;
        expect(f, State::NoStore, "no Monsoon in the chain");
        // and it stays NoStore however the numbers look: without a store the readings mean
        // nothing, so no other verdict may be drawn from them.
        f.everWrote = true; f.lastWrote = -0.59f; f.paramValue = -0.59f; f.storeValue = -0.59f;
        expect(f, State::NoStore, "no Monsoon, and every other reading agreeing");
    }

    // ── the answer we are hoping for ──────────────────────────────────────────────────────
    {
        Facts f;
        f.storeReachable = true; f.everWrote = true;
        f.paramValue = -0.59f; f.storeValue = -0.59f; f.lastWrote = -0.59f;
        expect(f, State::SetValuePath, "wrote through and params[] agrees");
    }

    // ── why the comparison is against lastWrote, not against the store ────────────────────
    // We wrote v, params[] still holds v, but the store reads back something else because the
    // slot quantised or clamped it. Nothing was bypassed -- our write arrived and the store
    // did what it does. Comparing params[] against the STORE here would call that a bypass.
    {
        Facts f;
        f.storeReachable = true; f.everWrote = true;
        f.lastWrote = 0.5f;
        f.paramValue = 0.5f;            // exactly what we put there
        f.storeValue = 0.4921875f;      // the store quantised it
        expect(f, State::SetValuePath,
               "we wrote 0.5, params[] holds 0.5, the store quantised to 0.492 — not a bypass");
    }

    // ── bypass, the signature the old rule COULD see ──────────────────────────────────────
    {
        Facts f;
        f.storeReachable = true; f.everWrote = true;
        f.lastWrote = 0.25f;            // what we put in params[]
        f.paramValue = -0.59f;          // what is there now — the host moved it
        f.storeValue = 0.25f;
        expect(f, State::Bypassed, "params[] no longer holds what we wrote");
        CHECK(oldRule(f) == State::Bypassed, "the old rule caught this one too");
    }

    // ── idle ──────────────────────────────────────────────────────────────────────────────
    {
        Facts f;
        f.storeReachable = true;
        expect(f, State::Idle, "nothing has moved yet");
        // a store with a non-zero saved value, params[] restored to match: still idle, NOT
        // bypass. This is the patch-load case the lastWrote_ comment warned about.
        f.paramValue = 0.4f; f.storeValue = 0.4f;
        expect(f, State::Idle, "patch load: params[] and the store restored to the same value");
    }

    // ── the epsilon ───────────────────────────────────────────────────────────────────────
    {
        Facts f;
        f.storeReachable = true;
        f.paramValue = 1e-5f;           // inside eps
        expect(f, State::Idle, "a difference below eps is not a bypass");
        f.paramValue = 1e-3f;           // outside eps
        expect(f, State::Bypassed, "a difference above eps is");
    }

    // ── sign and magnitude do not matter, only disagreement ───────────────────────────────
    {
        for (float v : {-1.f, -0.59f, -0.001f, 0.001f, 0.5f, 1.f}) {
            Facts f;
            f.storeReachable = true;
            f.paramValue = v;
            char msg[96];
            std::snprintf(msg, sizeof msg, "host sent %.3f, store untouched", (double)v);
            expect(f, State::Bypassed, msg);
        }
    }

    if (g_fail == 0) std::printf("  ok\n");
    return g_fail == 0 ? 0 : 1;
}
