// FoldPortPlanCore — Rack-free "which slice of the container's port space belongs to
// this band" core (docs/design/FOLD_CONTAINER_ARCHITECTURE.md build order step 3:
// "Freeze the union port enum (per group)").
//
// THE CONSTRAINT THIS EXISTS TO SATISFY. A port is owned by one Module, and Rack's
// config() may be called ONCE per module — a re-call asserts, which is a crash
// Rodney's Rack run already caught once (see the StraitsIds comment). So a fold
// container cannot grow its port list when a band pops out. It must reserve the
// UNION of every band's jacks up front, whether that band is currently showing or
// not.
//
// THE LAW, and the whole reason this is a core with tests rather than three lines
// inside ContainerModule: a band's slice is computed from the DECLARED band list,
// never from the ENABLED subset. If bases were assigned over the enabled bands, then
// popping band 2 out would shift band 3's jacks down, and every cable a patch had on
// band 3 would land on a different jack — silently, at load, with no error. Plan over
// `allBands()`; never over `enabledSpecs()`.
//
// Consequence worth stating plainly, because it is the cost of the above: the ORDER
// of the declared list is part of the frozen contract. Reordering it, or inserting a
// band anywhere but the end, renumbers every band after that point. test_fold_port_plan
// pins this both ways — stability under enable/disable, and the renumbering that a
// mid-list insert causes — so the contract is visible rather than discovered.
//
// Counts come from the bands themselves (IFoldBand::inCount/outCount in
// ui/FoldContainer.hpp). This core only does the arithmetic, so it is headless and
// unit-tested (test_fold_port_plan), like the other four fold cores.
#pragma once
#include <cstddef>
#include <vector>

namespace redDot { namespace fold {

// One band's declared port demand. `id` is the band's stable bandId — the same value
// FoldState persists, so a slice can be looked up by it.
struct BandPortSpec {
    int id       = -1;
    int inCount  = 0;
    int outCount = 0;
};

// Where that band's jacks live in the container's port space. inBase/outBase are the
// first index of its run; local id L maps to inBase + L.
struct BandPortSlice {
    int id       = -1;
    int inBase   = 0;
    int inCount  = 0;
    int outBase  = 0;
    int outCount = 0;
};

// The container's whole plan. totalIn/totalOut are what config() must reserve.
// `ok` is false when the input could not yield a usable plan — see planPorts.
struct PortPlan {
    std::vector<BandPortSlice> slices;
    int  totalIn  = 0;
    int  totalOut = 0;
    bool ok       = true;
};

// Assign each declared band a contiguous run of input ids and of output ids, in the
// order given. Inputs and outputs are INDEPENDENT spaces (Rack keeps them in separate
// vectors), so a band with 0 inputs and 3 outputs consumes nothing from the input
// space.
//
// A band with no ports still gets a slice, with count 0. Its base is the current high
// water mark, which is also the base of whichever band comes next — two bands sharing
// a base is correct and not a collision when one of them is empty, because an empty
// run contains no ids. coversPlan() below relies on that distinction.
//
// Negative counts are treated as 0, matching FoldBandSetCore's handling of a negative
// extentPx (a band never shrinks the thing it is part of).
//
// ok is false, with an empty plan, when two declared bands share an id: a lookup by
// bandId would be ambiguous, and FoldState persists those ids, so the ambiguity would
// decide which band a saved cable belongs to. Better to refuse than to pick.
inline PortPlan planPorts(const std::vector<BandPortSpec>& declared) {
    PortPlan plan;
    for (std::size_t i = 0; i < declared.size(); ++i)
        for (std::size_t j = i + 1; j < declared.size(); ++j)
            if (declared[i].id == declared[j].id) {
                plan.ok = false;
                return plan;                 // empty, so a caller that ignores ok reserves nothing
            }

    plan.slices.reserve(declared.size());
    int inNext = 0, outNext = 0;
    for (const BandPortSpec& s : declared) {
        const int ic = (s.inCount  > 0) ? s.inCount  : 0;
        const int oc = (s.outCount > 0) ? s.outCount : 0;
        BandPortSlice sl;
        sl.id       = s.id;
        sl.inBase   = inNext;
        sl.inCount  = ic;
        sl.outBase  = outNext;
        sl.outCount = oc;
        plan.slices.push_back(sl);
        inNext  += ic;
        outNext += oc;
    }
    plan.totalIn  = inNext;
    plan.totalOut = outNext;
    return plan;
}

// The slice for a band id, or nullptr when the id was never declared. A band that is
// popped IN still has its slice — that is the point of the union.
inline const BandPortSlice* findSlice(const PortPlan& plan, int bandId) {
    for (const BandPortSlice& s : plan.slices)
        if (s.id == bandId) return &s;
    return nullptr;
}

// Map a band-local port index to the container's index. Returns -1 for an unknown
// band or an out-of-range local id, so a caller cannot turn a mistake into a read of
// somebody else's jack — which is the failure the declared-vs-bound port gate exists
// to catch at the module level, and the same failure one layer down.
inline int globalInputId(const PortPlan& plan, int bandId, int localId) {
    const BandPortSlice* s = findSlice(plan, bandId);
    if (!s || localId < 0 || localId >= s->inCount) return -1;
    return s->inBase + localId;
}

inline int globalOutputId(const PortPlan& plan, int bandId, int localId) {
    const BandPortSlice* s = findSlice(plan, bandId);
    if (!s || localId < 0 || localId >= s->outCount) return -1;
    return s->outBase + localId;
}

// Every declared id lands in range, no two bands' runs overlap, and the runs together
// cover exactly totalIn / totalOut with nothing left over. Stated over the ids rather
// than by re-adding the counts, so it is a real check and not the same sum twice —
// the mistake that made the first SG_MOD width assert unfailable.
inline bool coversPlan(const PortPlan& plan) {
    if (!plan.ok) return false;
    if (plan.totalIn < 0 || plan.totalOut < 0) return false;
    std::vector<int> inSeen((std::size_t)plan.totalIn, 0);
    std::vector<int> outSeen((std::size_t)plan.totalOut, 0);
    for (const BandPortSlice& s : plan.slices) {
        if (s.inCount < 0 || s.outCount < 0) return false;
        for (int i = 0; i < s.inCount; ++i) {
            const int id = s.inBase + i;
            if (id < 0 || id >= plan.totalIn) return false;
            if (inSeen[(std::size_t)id]++) return false;
        }
        for (int i = 0; i < s.outCount; ++i) {
            const int id = s.outBase + i;
            if (id < 0 || id >= plan.totalOut) return false;
            if (outSeen[(std::size_t)id]++) return false;
        }
    }
    for (int v : inSeen)  if (v != 1) return false;
    for (int v : outSeen) if (v != 1) return false;
    return true;
}

}} // namespace redDot::fold
