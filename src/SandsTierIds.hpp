#pragma once
// SandsTierIds — the ONE copy of the id arithmetic the Sands Macro and East tiers share.
//
// WHY THIS FILE EXISTS. StraitsMacroVisualIds and StraitsEastVisualIds each spelled out the
// same port-id arithmetic over their own enums, and the two fold-group headers (SandsMacroIds,
// SandsEastIds) each spelled out the same band-union mapper. Rodney, 2026-12-07, on the risk:
//
//   "SandsFold maps its jacks as kMacroHostInBase + macroCvId(...). East's band will need
//   kEastHostInBase + East's cvId(...) — the same START + lane*4 + col, written separately in
//   each header. Share the formulas before East's band or surface lands, or the container ends
//   up mapping two tiers through two sets of arithmetic."
//
// The formulas live here so there is one copy to change (doubling the column stride for a
// wider grid, say) and one place for East's forthcoming host band and surface to call.
//
// RACK-FREE. Only constexpr int over ints — no Rack types — so the rack-free band id headers
// (SandsMacroIds, SandsEastIds) and the Rack-including panel headers can all include it.
//
// NOT every base+index in the plugin belongs here. laneColId is the distinctive 4-columns-
// per-lane tier formula (the one lint_tier_id_formulas.py polices). laneId wraps the plain
// base+lane only for the specific tier functions §1 names, so both namespaces read as
// delegations; it is not a general ban on base+index, which is the universal port idiom.

namespace redDot {
namespace sandsTierIds {

// The lane/column port-id formula. A tier's CV, attenuator and send-display jacks are laid
// out 4 columns per lane (LEN/OFF/ROT/SPR), so a jack is base + lane*4 + col. This is the
// duplication Rodney named — "the same START + lane*4 + col, written separately in each
// header" — written once.
constexpr int laneColId(int base, int lane, int col) { return base + lane * 4 + col; }

// The per-lane port-id formula: one id per lane off a base (direction display, direction and
// delegation gate-mods, owner proxies, and the voice-range row's L/O/R items).
constexpr int laneId(int base, int lane) { return base + lane; }

// The fold band-union mapper: a band's local jack -> the container's global port, or -1 when
// the band id is unknown or the local id falls outside that band's run. globalInput and
// globalOutput in each Sands*Ids group header delegate here, so the container maps all of its
// tiers' jacks through one piece of arithmetic instead of a copy per group.
constexpr int bandLocalToGlobal(int base, int count, int localId) {
    return (base < 0 || localId < 0 || localId >= count) ? -1 : base + localId;
}

}  // namespace sandsTierIds
}  // namespace redDot
