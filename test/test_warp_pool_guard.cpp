// test_warp_pool_guard — a bad drawn-curve pool access degrades to the IDENTITY warp
// instead of aborting the plugin.
//
// WHY THIS EXISTS. DrawnWarp::invCDF/cdf/pdf and WarpBank::poolCurve used to open with
// `assert(pool != nullptr && idx < kWarpPoolCap)`. A failed assert calls abort(), and Rack
// runs plugins IN-PROCESS, so that takes down the host and the user's unsaved patch with it.
// Rack's own compile.mk sets only `-g -O3 -funsafe-math-optimizations -fno-omit-frame-pointer`
// and never defines NDEBUG, so those asserts were live in release builds, not just debug ones.
//
// The repo already had the lesson written down: the StrandLedger note in SequencerEngine.hpp
// records a hard assert crashing the plugin on a LOAD-TIME TRANSIENT (East's widget step()
// wrote a strand as EAST while Monsoon::process still saw cachedEastSandsVisual == nullptr and
// wrote the same strand as MACRO; the conflict cleared a frame later). Plugin invariants get
// violated transiently during load and teardown — precisely when a crash costs the most.
//
// REPRODUCE-FIRST: every CHECK below ABORTS this binary on the pre-fix header (SIGABRT from
// the assert, so the suite reports a crash rather than a failure). After the fix they return
// the identity warp and pass. The guard itself is NOT removed — it was preventing a real
// out-of-bounds read of pool[idx]; only the abort is gone.
//
// Compile: header-only (no engine). Registered in test/run_all.sh.
#include "dsp/WarpF.hpp"
#include <cstdio>
#include <cmath>

using namespace dotModular;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

static bool near(double a, double b) { return std::fabs(a - b) < 1e-12; }

int main() {
    std::printf("test_warp_pool_guard: a bad curve pool degrades to identity, it does not abort\n");

    // ── 1. NULL pool — the documented legitimate case ────────────────────────────────────
    // WarpF.hpp's own comment says the pool pointer "may be null for banks/slots that never
    // evaluate a drawn curve", so a null pool reaching an eval is reachable by construction,
    // not a hypothetical.
    {
        DrawnWarp d;   // idx = 0, in range
        CHECK(near(d.invCDF(0.00, nullptr), 0.00), "null pool: invCDF(0) = 0 (identity)");
        CHECK(near(d.invCDF(0.25, nullptr), 0.25), "null pool: invCDF(u) = u (identity)");
        CHECK(near(d.invCDF(1.00, nullptr), 1.00), "null pool: invCDF(1) = 1 (identity)");
        CHECK(near(d.cdf(0.75, nullptr),    0.75), "null pool: cdf(x) = x (identity)");
        CHECK(near(d.pdf(0.50, nullptr),    1.00), "null pool: pdf = 1 (the uniform density)");
    }

    // ── 2. Out-of-range idx with a VALID pool ────────────────────────────────────────────
    // The index, not the pointer, is what goes out of range when a slot is stale after a
    // pool rebuild. pool[kWarpPoolCap] would be the out-of-bounds read the assert caught.
    {
        MonotoneCurve pool[4];   // a real pool, far smaller than kWarpPoolCap
        DrawnWarp d; d.idx = (uint16_t)kWarpPoolCap;        // one past the end
        CHECK(near(d.invCDF(0.3, pool), 0.3), "idx == cap: invCDF falls back to identity");
        CHECK(near(d.cdf(0.3, pool),    0.3), "idx == cap: cdf falls back to identity");
        CHECK(near(d.pdf(0.3, pool),    1.0), "idx == cap: pdf falls back to the uniform density");
        DrawnWarp far; far.idx = (uint16_t)(kWarpPoolCap + 500);
        CHECK(near(far.invCDF(0.9, pool), 0.9), "idx far past cap: still identity, still no abort");
    }

    // ── 3. The fallback CLAMPS like the real curve does ──────────────────────────────────
    // MonotoneCurve::evalInverse pins u <= 0 to 0 and u >= 1 to 1. The fallback has to agree,
    // or a bad access would return out-of-range values into the probability path.
    {
        DrawnWarp d;
        CHECK(near(d.invCDF(-0.5, nullptr), 0.0), "fallback clamps u < 0 to 0, as evalInverse does");
        CHECK(near(d.invCDF( 1.5, nullptr), 1.0), "fallback clamps u > 1 to 1, as evalInverse does");
        CHECK(near(d.cdf(-0.5, nullptr),    0.0), "fallback clamps x < 0 to 0");
        CHECK(near(d.cdf( 1.5, nullptr),    1.0), "fallback clamps x > 1 to 1");
    }

    // ── 4. A VALID access is untouched ───────────────────────────────────────────────────
    // The guard must not change the normal path. A default MonotoneCurve is the identity
    // curve (reset(): two pinned endpoints = uniform), so a valid read of one returns the
    // same values as the fallback — read through the POOL, not around it.
    {
        MonotoneCurve pool[4];
        DrawnWarp d; d.idx = 2;
        CHECK(near(d.invCDF(0.4, pool), pool[2].evalInverse(0.4)), "valid access still reads pool[idx] (invCDF)");
        CHECK(near(d.cdf(0.4, pool),    pool[2].evalCDF(0.4)),     "valid access still reads pool[idx] (cdf)");
        CHECK(near(d.pdf(0.4, pool),    pool[2].pdf(0.4)),         "valid access still reads pool[idx] (pdf)");
    }

    // ── 5. The identity fallback is NEUTRAL in the warp chain ────────────────────────────
    // The point of choosing identity over any other fallback: a slot whose pool went bad
    // behaves as an unwarped slot, so a transient cannot audibly re-shape the distribution.
    {
        DrawnWarp d;
        bool monotone = true, inRange = true;
        double prev = -1.0;
        for (int i = 0; i <= 100; ++i) {
            const double u = i / 100.0;
            const double y = d.invCDF(u, nullptr);
            if (y < prev) monotone = false;
            if (y < 0.0 || y > 1.0) inRange = false;
            prev = y;
        }
        CHECK(monotone, "the identity fallback is monotone across the whole sweep");
        CHECK(inRange,  "the identity fallback stays inside [0,1] across the whole sweep");
    }

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
