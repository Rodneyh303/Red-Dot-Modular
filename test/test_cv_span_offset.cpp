// test_cv_span_offset — redDot::cvSpanOffset is bit-identical to the expression it replaced.
//
// WHY (CONCEPT_ODR_AUDIT.md CA3): `base + cv*att*(hi-lo)` then clamp existed twice, verbatim
// — MonsoonExpanderManager's eastLorVal (East's per-voice jack) and MonsoonSandsManager's
// applyMacroCV (Macro's global jack), the latter self-documented as "copied VERBATIM from
// processDNA's local helper". One of the two is now the other's caller: both go through
// cvSpanOffset.
//
// WHY NOT "route it through the resolver", which is what CA3 proposed. The resolver
// deliberately does not own this math, for two reasons recorded with LorPolicy: the reads are
// interleaved with module ports (a pure policy cannot take port reads), and the INTERMEDIATE
// clamp is load-bearing — poly East-owned resolves clamp(clamp(base+cv) + blend), and summing
// once differs (hi=16, base+cv=21, blend=-3 gives 13 vs 16). CA3's suggested shape was
// written before that decision. So the shared part is the span scaling; the port reads and
// the clamp stay at each site.
//
// WHAT THIS PINS. Bit equality, not approximate equality. The managers are Rack-dependent and
// cannot be compiled here, so this suite is the only local proof that the substitution is
// exact — CI compiles the call sites, this asserts the arithmetic. Float multiplication is
// not associative, so "same operations in the same order" is a claim that has to be measured,
// not asserted: cvSpanOffset computes (cv*att)*(hi-lo) and the old line wrote
// cv * att * (hi - lo), which C++ groups the same way. If someone later "simplifies" the
// primitive to cv*(att*(hi-lo)) this suite fails, which is the point.
//
// Compile: header-only. Registered in test/run_all.sh.
#include "SandsModifierResolver.hpp"
#include <cstdio>
#include <cstring>
#include <cstdint>

static int failures = 0;
static int checks   = 0;
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

static bool sameBits(float a, float b) { return std::memcmp(&a, &b, sizeof(float)) == 0; }

// The expression as it stood at both call sites, kept verbatim as the oracle.
static float oldSpanOffset(float cv, float att, float lo, float hi) {
    return cv * att * (hi - lo);
}

// A cheap deterministic generator — no <random>, so the fixture is reproducible across
// toolchains and the failure is always the same one.
static uint32_t rngState = 0x9E3779B9u;
static float nextFloat(float lo, float hi) {
    rngState = rngState * 1664525u + 1013904223u;
    const float u = (float)(rngState >> 8) / (float)(1u << 24);
    return lo + u * (hi - lo);
}

int main() {
    std::printf("test_cv_span_offset: the shared CV-span primitive is bit-identical (CA3)\n");

    // ── 1. The real LOR spans, which is what the call sites actually pass ──────────────
    // LEN {1, kLaneLengthMax}, OFF {0, kLaneOffsetMax}, ROT {0, len-1} — the windows named
    // in LorPolicy::Extra. Attenuverters are -1..1 and a unit voltage is -1..1 (jack / 10).
    {
        struct Span { const char* name; float lo, hi; };
        const Span spans[4] = { {"LEN", 1.f, 32.f}, {"OFF", 0.f, 31.f},
                                {"ROT", 0.f, 15.f}, {"ROT at len 1", 0.f, 0.f} };
        for (const auto& sp : spans)
            for (int i = 0; i < 400; ++i) {
                const float cv  = nextFloat(-1.f, 1.f);
                const float att = nextFloat(-1.f, 1.f);
                const float want = oldSpanOffset(cv, att, sp.lo, sp.hi);
                const float got  = redDot::cvSpanOffset({true, cv, att}, sp.lo, sp.hi);
                CHECKF(sameBits(want, got),
                       "%s span: cv=%.9g att=%.9g -> %.9g, old expression gives %.9g "
                       "(not bit-identical)",
                       sp.name, (double)cv, (double)att, (double)got, (double)want);
            }
    }

    // ── 2. An unconnected jack contributes nothing ────────────────────────────────────
    // Both call sites guard on isConnected() before building the term, so `connected` is
    // always true there today. Pinned anyway: if a caller ever stops guarding, the term
    // must be inert rather than reading a stale voltage.
    {
        for (int i = 0; i < 50; ++i) {
            const float cv  = nextFloat(-1.f, 1.f);
            const float att = nextFloat(-1.f, 1.f);
            CHECKF(sameBits(redDot::cvSpanOffset({false, cv, att}, 0.f, 31.f), 0.f),
                   "an unconnected term contributed %.9g",
                   (double)redDot::cvSpanOffset({false, cv, att}, 0.f, 31.f));
        }
    }

    // ── 3. The grouping is the one the old line had ───────────────────────────────────
    // Float multiplication is not associative, so this is the leg that would catch a
    // "simplification" to cv*(att*(hi-lo)). Values chosen so the two groupings differ in
    // the last bits rather than relying on luck.
    {
        int differedSomewhere = 0;
        for (int i = 0; i < 2000; ++i) {
            const float cv  = nextFloat(-1.f, 1.f);
            const float att = nextFloat(-1.f, 1.f);
            const float lo = 0.f, hi = 31.f;
            const float regrouped = cv * (att * (hi - lo));
            if (!sameBits(regrouped, oldSpanOffset(cv, att, lo, hi))) ++differedSomewhere;
            CHECK(sameBits(redDot::cvSpanOffset({true, cv, att}, lo, hi),
                           oldSpanOffset(cv, att, lo, hi)),
                  "the primitive left the old grouping");
        }
        CHECKF(differedSomewhere > 0,
               "vacuous: regrouping the multiplication never changed a bit in %d samples, so "
               "leg 3 is not actually testing associativity", 2000);
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
