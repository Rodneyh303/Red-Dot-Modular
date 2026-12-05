#pragma once
// MacroTierSurface — what the Macro tier needs from whichever module HOSTS it.
//
// WHY THIS EXISTS. MonsoonSandsManager::publishGlobalProduce_ writes the global LOR and the
// global spread into the engine, and it opens with
//
//     auto* macroVis = expanderManager.cachedMacroSandsVisual;
//     if (!macroVis) return;   // the reachability guard
//
// That cache was set only by `curr->model == modelStraitsSandsMacroVisual` -- the STANDALONE
// panel. A Macro tier hosted in a fold container never set it, so the publish returned on its
// first line: lane lengths stuck at their default and spread knobs with no effect. Rodney,
// feel-testing 2026-12-04: "the probability lane lengths can't be changed from 16 and spread
// knobs have no effect."
//
// WHAT THE MANAGER ACTUALLY NEEDS, which is less than it looks. The Macro tier's AUTHORITY is
// the store on Monsoon -- the manager already reads it directly (gMon->getGlobalLor,
// getGlobalSpread). The hosting module supplies only two things:
//
//   1. THE CV JACKS. The manager reads them to apply CV to the store's bases. The standalone
//      numbers them with Macro::macroCvId(lane, param); a fold band numbers them from the
//      port slice it was handed. So the port is reached through a virtual, not an id.
//   2. A SCRATCHPAD. The manager COMPUTES macroBase/macroCVDelta/macroPre/PostDelta/
//      spreadEffective and WRITES THEM BACK into the host, where the panels read them for
//      display and East reads them for its blend. They are the manager's output, not the
//      host's input -- which is why a fold host has nothing to recompute and the two hosts
//      cannot drift.
//
// So the arrays live HERE, with the names they already had, and the ~85 existing read sites
// (macroVis->macroBase[...] and friends) keep compiling unchanged.

#include <array>

#include <rack.hpp>

#include "../ui/SandsGrid.hpp"

namespace redDot {

struct MacroTierSurface {
    virtual ~MacroTierSurface() = default;

    // ── 1. the CV jacks, reached through the host's own numbering ──
    // lane 0..6, param 0..3 (LEN/OFF/ROT/SPR). Returns nullptr when the host has no such
    // port, which a caller must treat as "not connected" rather than as zero volts.
    virtual rack::engine::Input* macroCvPort(int lane, int param) = 0;

    // The hosting MODULE. Needed because callers resolve the owning Monsoon from it
    // (lookupMonsoon) and compare module identity. The surface is a SECOND base, so its
    // address is not the Module's and a cast between them is not a no-op -- hence a virtual
    // the host answers rather than a reinterpret_cast at each site.
    virtual rack::engine::Module* asModule() = 0;

    // The VOICE-LOR CV jacks -- a different port family from the per-lane ones above
    // (3 of them: L/O/R for the voice-range row, not 7x4 for the lanes). item 0..2.
    virtual rack::engine::Input* macroVoiceLorCvPort(int item) = 0;
    bool  macroVoiceLorCvConnected(int item) {
        rack::engine::Input* p = macroVoiceLorCvPort(item);
        return p && p->isConnected();
    }
    float macroVoiceLorCvVoltage(int item) {
        rack::engine::Input* p = macroVoiceLorCvPort(item);
        return (p && p->isConnected()) ? p->getVoltage() : 0.f;
    }

    // Convenience so call sites read the same either way. A missing port is not connected.
    bool  macroCvConnected(int lane, int param) {
        rack::engine::Input* p = macroCvPort(lane, param);
        return p && p->isConnected();
    }
    float macroCvVoltage(int lane, int param) {
        rack::engine::Input* p = macroCvPort(lane, param);
        return (p && p->isConnected()) ? p->getVoltage() : 0.f;
    }

    // ── 2. the scratchpad the MANAGER writes and the panels read ──
    // Names and shapes unchanged from StraitsSandsMacroVisual, so every existing reader
    // compiles as it stands. item: 0=LEN 1=OFF 2=ROT 3=SPR.
    std::array<float, dotModular::SandsGrid::POLY_LANES> spreadEffective = {};
    std::array<std::array<float, 4>, dotModular::SandsGrid::POLY_LANES> macroBase      = {};
    std::array<std::array<float, 4>, dotModular::SandsGrid::POLY_LANES> macroCVDelta   = {};
    std::array<std::array<float, 4>, dotModular::SandsGrid::POLY_LANES> macroPreDelta  = {};
    std::array<std::array<float, 4>, dotModular::SandsGrid::POLY_LANES> macroPostDelta = {};

    // The delta a receiving voice gets: lerp between the published endpoints by that voice's
    // own tap (0..1). Pure arithmetic over the arrays above.
    float tappedDelta(float tap, int lane, int item) const {
        const float pre  = macroPreDelta[lane][item];
        const float post = macroPostDelta[lane][item];
        return pre + (post - pre) * tap;
    }

    // ── the LOR drag gesture, read by Monsoon.cpp ──
    // Which of L/O/R the user is dragging right now, so the engine can hold the window
    // steady under the drag instead of chasing it.
    bool lorGestureActive = false;
    std::array<bool, 3> lorGestureItems = {};
};

// THE ONLY WAY TO CALL asModule() ON A CACHED SURFACE. Use this, never `p->asModule()`;
// test/lint_as_module_null.py fails the suite on the bare form.
//
// WHY: cachedMacroSandsVisual is null whenever no Macro is in the chain, and asModule() is
// PURE VIRTUAL, so `p->asModule()` on null dereferences the vtable and segfaults AT THE CALL
// SITE -- before the callee's own null check can run. Every consumer here already handles a
// null Module* (macroSpreadModulatesLane opens with `if (!macro ...) return false;`), so
// passing null is the correct, pre-existing behaviour and crashing is not.
//
// This is not hypothetical. Before the MacroTierSurface retype these sites passed the
// concrete pointer straight through as a Module*, where null was harmless. The retype
// mechanically rewrote them to `macroVis->asModule()`, which compiles, passes all 211
// suites, and kills Rack the moment someone drops an East Sands Visual with no Macro
// attached: StraitsEastSandsVisual's isActive lambda ran it every frame from
// ModArcOverlay::draw. The guard one line above it read `macroVis && !eastOwnsLane(lane)`,
// which looks like a null check and guards only that expression.
inline rack::engine::Module* asModuleOrNull(MacroTierSurface* s) {
    return s ? s->asModule() : nullptr;
}
inline rack::engine::Module* asModuleOrNull(const MacroTierSurface* s) {
    return s ? const_cast<MacroTierSurface*>(s)->asModule() : nullptr;
}

// NOT DONE: the EAST tier needs the same treatment -- cachedEastSandsVisual is still typed
// StraitsEastSandsVisual*, so an East tier hosted in a fold sets nothing and everything keyed
// on "is there an East?" answers no for it. I started it and backed it out: scoping it by
// grepping three variable names found 2 member reads, and the retype then broke five files on
// port families and three lorGesture* members my grep had missed. It needs its own pass with
// the members enumerated first, the way this one was.

}  // namespace redDot
