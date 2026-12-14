#pragma once
// DistributionTierSurface — what the distribution publish needs from whichever module HOSTS
// the distribution tier. The exact sibling of MacroTierSurface (dsp/MacroTierSurface.hpp),
// written for the same reason.
//
// WHY THIS EXISTS. The distribution mod jacks are read and published by ONE place
// (MonsoonSandsManager, at Control rate — the macroVis publish's twin). That reader has to
// reach the jacks without caring which module owns them. The standalone expander numbers them
// with SandsDistributionIds::modInputId(lane, p) on inputs[] base 0; a fold band numbers the
// SAME (lane, p) jack from the port slice the container handed it (kDistInBase + local id). So
// the port is reached through a virtual, not an id — exactly as MacroTierSurface reaches the
// Macro CV jacks.
//
// Before this, the publish lived in SandsDistributionExpander::process() and read the
// expander's OWN inputs[]. A fold has no such module and no process() to call, so the fold's
// 56 distribution mod jacks were declared, drew, took cables — and went nowhere (Rodney,
// 2026-12-13: "Folds macro - no sign of distribution modulation having any effect at all").
//
// WHAT THE MANAGER NEEDS, and nothing more:
//   1. THE MOD JACKS, reached through the host's own numbering.
//   2. THE ROLE. Distribution is dual-role (SandsDistributionExpander.hpp §3): CROSS-VOICE on
//      a Macro host (the jacks become per-voice sends — distGlobalDelta), PER-VOICE on an East
//      host (the shared-selected voice's own rows — distOwnDelta). The standalone resolves it
//      by a topology walk; a Macro-group fold IS cross-voice by construction. So the role is a
//      virtual the host answers, not something the manager re-derives.
//   3. THE HOSTING MODULE, for identity/lookup — a second base, so its address is not the
//      Module's; a virtual, not a reinterpret_cast at each site.
//
// WHAT IS NOT HERE, on purpose: the publish SHADOWS (lastGlob_/lastOwn_/lastDelegated_/
// lastOwnSlot_). Unlike the Macro scratchpad, those are not read by any panel — they are the
// publisher's own bookkeeping, and the deltas they shadow live in Monsoon's WarpBank (one per
// Monsoon), so they belong with the publisher (the manager, one per Monsoon), NOT per surface.
// See MonsoonSandsManager's DistPublishSig for the lifetime argument.

#include <rack.hpp>

namespace redDot {

struct DistributionTierSurface {
    virtual ~DistributionTierSurface() = default;

    // ── the mod CV jacks, reached through the host's own numbering ──
    // lane 0..6, param 0..DPARS-1 (P1/P2/TILT/LEVEL/MASS/WARP/GAPLOC/GAPSIZE). Returns nullptr
    // when the host has no such port, which a caller must treat as "not connected" rather than
    // as zero volts.
    virtual rack::engine::Input* distModPort(int lane, int param) = 0;

    // The ROLE: true = CROSS-VOICE (Macro host — jacks become per-voice sends into
    // distGlobalDelta), false = PER-VOICE (East host — the shared-selected voice's own rows in
    // distOwnDelta). A topology answer on the standalone, a constant on a Macro-group fold.
    virtual bool distMacroRole() = 0;

    // The hosting MODULE. Needed because callers resolve module identity from it. The surface
    // is a SECOND base, so its address is not the Module's and a cast between them is not a
    // no-op -- hence a virtual the host answers.
    virtual rack::engine::Module* asModule() = 0;

    // Convenience so the publish reads the same either way. A missing port is not connected,
    // which the publish treats as zero volts (the same as a disconnected jack).
    bool distModConnected(int lane, int param) {
        rack::engine::Input* p = distModPort(lane, param);
        return p && p->isConnected();
    }
    float distModVoltage(int lane, int param) {
        rack::engine::Input* p = distModPort(lane, param);
        return (p && p->isConnected()) ? p->getVoltage() : 0.f;
    }
};

}  // namespace redDot
