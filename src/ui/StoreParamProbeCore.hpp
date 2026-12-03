#pragma once
// src/ui/StoreParamProbeCore.hpp — the automation probe's VERDICT, as a pure function.
// No Rack, so it is unit-testable (test/test_store_param_probe.cpp).
//
// WHY THIS EXISTS. The first readout asked StoreParamQuantity::bypassed() and painted green
// when it was false. bypassed() opens with `if (!wrote_) return false;`, and wrote_ is set
// only by writeThrough(), which only setValue() calls. So when the host writes through the
// NON-VIRTUAL setImmediateValue -- the one case the probe was built to catch -- setValue never
// runs, wrote_ stays false, and bypassed() answers false forever.
//
// Rodney ran it in Bitwig on 2026-12-03 with a Monsoon attached and the lane sending -0.59.
// The readout said green, 0.000. Three different states were painting the success colour:
// the host bypassing us, no store to write to, and nothing having arrived at all.
//
// The fix is to stop inferring a verdict from one boolean and classify the facts.
#include <cmath>

namespace redDot {
namespace probe {

enum class State {
    NoStore,        // resolve() found no module: there is nothing to write to, so the store
                    // read is just the default and says nothing about automation.
    Bypassed,       // params[] holds a value the store does not, and we never put it there.
                    // Only a write that skipped setValue can do that.
    SetValuePath,   // we wrote through and params[] still agrees: the host's write reached
                    // the store. This is the answer that makes store-backed knobs automatable.
    Idle,           // nothing has moved. Not a verdict -- the test has not run yet.
};

struct Facts {
    bool  storeReachable = false;   // resolve() != nullptr
    bool  everWrote      = false;   // writeThrough() has run at least once (so setValue ran)
    float paramValue     = 0.f;     // params[] — what the host actually moved
    float storeValue     = 0.f;     // the store — what the instrument reads
    float lastWrote      = 0.f;     // the value writeThrough() last put in params[]
};

// ORDER MATTERS, and each branch answers a different question:
//  1. is there a store at all? Without one every other reading is meaningless.
//  2. did params[] move without us? Two signatures, and both are the same bug:
//       - everWrote: params[] no longer matches what we put there.
//       - never wrote: params[] disagrees with the store and we never touched it.
//     The second is the one the old logic could not see.
//  3. did our write stick?
//  4. otherwise nothing has happened.
//
// A patch load does not trip (2): params[] and the store are both restored from the same
// saved value, so they agree.
inline State classify(const Facts& f, float eps = 1e-4f) {
    if (!f.storeReachable) return State::NoStore;
    if (f.everWrote) {
        if (std::fabs(f.paramValue - f.lastWrote) > eps) return State::Bypassed;
        return State::SetValuePath;
    }
    if (std::fabs(f.paramValue - f.storeValue) > eps) return State::Bypassed;
    return State::Idle;
}

}  // namespace probe
}  // namespace redDot
