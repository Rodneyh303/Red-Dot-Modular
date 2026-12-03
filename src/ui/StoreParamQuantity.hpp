#pragma once
// StoreParamQuantity — a real Rack paramId whose VALUE lives in a store, not in params[].
//
// THE PROBLEM. DAW automation needs a paramId: Rack Pro publishes a module's declared
// parameters to the host, and every mapping path (engine::ParamHandle is {moduleId, paramId})
// can only point at one. A store-backed control has none -- StoreKnob derives from
// widget::Widget, not ParamWidget, on purpose. So "automatable" and "store-backed" look
// mutually exclusive.
//
// THE WAY OUT. Quantity::getValue/setValue are VIRTUAL and ParamQuantity overrides them. So a
// subclass can declare the paramId -- which is what Rack publishes -- while reading and
// writing the STORE. The value never leaves Monsoon's EditorState, so:
//   - one authority: no dual-write mirror, the pattern this project retired;
//   - the delta plane survives (a param holds one number; the subgate bank holds a base plus
//     per-voice CV deltas, and only the store can hold both);
//   - the value stays on Monsoon rather than on the optional panel that edits it. A param can
//     only live on its declaring module, so param-as-authority would mean removing the panel
//     takes the setting with it.
//
// THE RISK, WHICH ONLY A TEST IN RACK CAN SETTLE. ParamQuantity has a NON-VIRTUAL second
// value path:
//     void  setValue(float) override;        // virtual  -> we catch this
//     float getValue() override;             // virtual  -> we catch this
//     void  setImmediateValue(float);        // NOT virtual -> writes params[] behind us
//     float getImmediateValue();             // NOT virtual -> reads params[] behind us
// and setDisplayValue, though virtual, is documented "Always sets immediate value".
//
// Which of those Rack Pro's automation uses is in Rack's closed plugin code. If it calls
// setValue we are fine; if it calls setImmediateValue, the write lands in params[] and the
// store never sees it -- the symptom being "the DAW moves the automation lane and nothing
// happens".
//
// SO THIS CLASS DIAGNOSES ITSELF. Every store write also writes params[] (a write-through --
// not a mirror, because reads NEVER consult params[], so the two can never fight). That makes
// params[] a record of what we last wrote. If something bypasses us, params[] moves and the
// store does not, and bypassed() reports the disagreement. One automation pass in a DAW then
// answers the question outright.

#include <rack.hpp>

#include <cmath>
#include <functional>

#include "StoreParamProbeCore.hpp"   // the verdict, Rack-free so it can be tested

namespace redDot {

template <class TModule>
struct StoreParamQuantity : rack::engine::ParamQuantity {
    // Resolved at every access, never cached: the topology-epoch lookup must re-resolve when
    // modules move, which is the same reason the store-bound widgets take a resolver.
    std::function<TModule*()>            resolve;
    std::function<float(TModule&)>       get;
    std::function<void(TModule&, float)> set;

    // ── the virtual value path: the store is the only read source ──
    float getValue() override {
        TModule* m = resolve ? resolve() : nullptr;
        return (m && get) ? get(*m) : getDefaultValue();
    }

    void setValue(float value) override {
        const float v = rack::math::clamp(value, getMinValue(), getMaxValue());
        TModule* m = resolve ? resolve() : nullptr;
        if (m && set) set(*m, v);
        writeThrough(v);
    }

    // setDisplayValue is documented "Always sets immediate value", so left alone it would
    // bypass the store. Routed back through setValue, which is the store.
    void setDisplayValue(float displayValue) override { setValue(displayValue); }
    float getDisplayValue() override { return getValue(); }

    // ── the diagnosis ──
    // Compares params[] against THE VALUE WE LAST WROTE THERE, not against the store. That
    // distinction matters: Rack writes params[] directly when a patch loads, and the store has
    // its own saved value, so a store-vs-params comparison would cry bypass on every load.
    // Against lastWrote_ the signature is exact -- params[] moved and we did not move it, which
    // only the non-virtual setImmediateValue path can do.
    // NOT const: Rack's Param::getValue() is non-const, so neither of these can be.
    bool bypassed(float eps = 1e-4f) {
        if (!wrote_) return false;          // nothing written yet: nothing to compare
        rack::engine::Param* p = getParam();
        return p && std::fabs(p->getValue() - lastWrote_) > eps;
    }
    // Lets a host show the bypassed value, so a feel-test can say WHAT the DAW sent as well as
    // that it was dropped.
    float bypassedValue() {
        rack::engine::Param* p = getParam();
        return p ? p->getValue() : 0.f;
    }

    // ── WHY bypassed() ALONE IS NOT ENOUGH (Rodney's Bitwig run, 2026-12-03) ────────────────
    // bypassed() returns false when wrote_ is false, and wrote_ is only set by writeThrough(),
    // which only setValue() calls. So if the host writes through the NON-VIRTUAL
    // setImmediateValue -- the exact case this class exists to detect -- setValue never runs,
    // wrote_ stays false, and bypassed() reports false forever. Rodney saw the symptom: a
    // Monsoon attached, Bitwig sending -0.59, and the readout green at 0.000. A check that
    // cannot fail for the reason it claims.
    //
    // The fix is to stop inferring and report the three facts separately. The caller can then
    // tell apart: no store to write to / the host moved params[] and we never did / we wrote
    // and it stuck / nothing has happened yet.
    bool storeReachable() { return (resolve ? resolve() : nullptr) != nullptr; }
    bool everWroteThrough() const { return wrote_; }
    float paramValue() {                    // params[] -- what the host actually moved
        rack::engine::Param* p = getParam();
        return p ? p->getValue() : 0.f;
    }
    float storeValue() { return getValue(); }   // the store -- what the instrument reads

    // The facts, for probe::classify(). Gathered here because only this class can reach
    // params[] and the store; the VERDICT is in StoreParamProbeCore.hpp so it can be tested
    // without Rack.
    probe::Facts facts() {
        probe::Facts f;
        f.storeReachable = storeReachable();
        f.everWrote      = wrote_;
        f.paramValue     = paramValue();
        f.storeValue     = storeValue();
        f.lastWrote      = lastWrote_;
        return f;
    }
    probe::State state(float eps = 1e-4f) { return probe::classify(facts(), eps); }

private:
    void writeThrough(float v) {
        if (rack::engine::Param* p = getParam()) p->setValue(v);
        lastWrote_ = v;
        wrote_ = true;
    }
    float lastWrote_ = 0.f;
    bool  wrote_ = false;
};

}  // namespace redDot
