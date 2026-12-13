#pragma once
#include "SandsModifierResolver.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// SpreadResolver — API-COMPATIBLE SHELL over SandsModifierResolver<SpreadPolicy>.
//
// Spread was the ONE tested delegation authority for "effective spread amount"
// (the bipolar value in [-1,1] fed to redDot::SpreadInterp::apply); the resolver
// step-1 extraction turned its proven arithmetic into the FIRST POLICY of the
// shared per-(voice,lane) skeleton. The math, the policy and the contract
// comments now live in SandsModifierResolver.hpp (SpreadPolicy); this header
// only keeps every historical name resolving so the production call sites
// (MonsoonSandsManager.cpp :393/:659/:723) and the tests link UNCHANGED:
//   SpreadResolver, ::CvTerm (alias to the shared, RAW term), ::Inputs,
//   ::effective, ::tappedDelta, ::clampSpread, ::kBipolarSpan. (::kSpreadLanes deleted 2026-12-09.)
// effective()/tappedDelta() are one-line delegates, so outputs are byte-
// identical by construction — pinned same-BITS by test_resolver_spread_bridge.cpp
// (seeded fuzz vs a verbatim copy of the OLD formula) and by test_spread_resolver /
// test_send_tap, which pass unchanged.
//
// The ×2 note: kBipolarSpan's single definition now lives in SpreadPolicy (it is
// spread-specific — the bipolar CV reach); this shell aliases it. CvTerm::
// contribution() returns the RAW uV·atten product; SpreadPolicy::scaleCv applies
// the ×2 inside the resolver, so effective() outputs are unchanged.
//
// Layering (mirrors the topology/LOR resolvers, unchanged by the extraction):
//   • SandsTopology resolves OWNERSHIP/PRESENCE  → who owns the lane, who's here.
//     The caller wires topology's already-resolved booleans (delegated /
//     macroPresent) into Inputs; they are never re-derived here.
//   • The RESOLVER resolves the AMOUNT given that → a pure arithmetic function.
//   • SpreadInterp resolves the INTERPOLATION of the amount into the draw.
//
// Lane index is the PL_*/strand lane, matching spreadEffective[] and SpreadInterp's lane
// arg (SpreadInterp speaks PL_* since the lane unification).
//
// WAS: "the SPREAD/engine lane (0=REST,1=MEL,2=OCT,3=ACC), matching spreadEffective[],
// sprId(), and SpreadInterp's lane arg. There are exactly 4 spread lanes; VAR/LEG
// (editor 4,5) have no spread and are never resolved here." Three things wrong with that
// by 2026-12-09: sprId was deleted with Macro's dead param-id space; the 0=REST order is
// the pre-unification spread order; and VAR/LEG DO have spread -- test_varleg_spread_
// equal_footing pins it, from Rodney's 2026-12-01 "wherever we have probability lane
// processing variation and legato must be on equal footing".
//
// kSpreadLanes == 4 went with it (2026-12-09), along with SpreadManager -- whose spread[16][7]
// src/ only ever wrote. Spread is lane-generic over all 7 lanes.
// ─────────────────────────────────────────────────────────────────────────────

namespace redDot {

struct SpreadResolver {
    // kSpreadLanes DELETED 2026-12-09. It said 4 (REST, MEL, OCT, ACC in the pre-unification
    // spread order) for seven lanes. Never a loop bound in src/; its only reader was
    // test_resolver_spread_bridge asserting it had not drifted, so it held a wrong number in
    // place rather than catching anything. Spread is lane-generic over all 7 -- the engine
    // store is PatternEngine::cachedPolySpread[16][7], published through setPolySpread.
    // The ×2 bipolar CV reach — single definition in SpreadPolicy, aliased here.
    static constexpr float kBipolarSpan = SpreadPolicy::kBipolarSpan;

    // The shared CV term (contribution() is RAW uV·atten; scaleCv scales).
    using CvTerm = redDot::CvTerm;
    // The resolver's Inputs (Value=float fields + Policy::Extra, empty for spread).
    using Inputs = SandsModifierResolver<SpreadPolicy>::Inputs;

    // One-line delegates — byte-identical by construction.
    static float tappedDelta(const Inputs& in) { return SandsModifierResolver<SpreadPolicy>::tappedDelta(in); }
    static float effective(const Inputs& in)   { return SandsModifierResolver<SpreadPolicy>::effective(in); }
    static float clampSpread(float v)          { return SpreadPolicy::constrain(v, {}); }
};

} // namespace redDot
