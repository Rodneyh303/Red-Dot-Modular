#pragma once
// ── VoiceSlot / LaneId — the STRONG per-voice/lane index types ─────────────────
// docs/design/CC_PROMPT_STRONG_TYPES_START.md (SEAM_ERADICATION_PLAN Stage 2):
// a WRONG per-voice/lane index must be a COMPILE ERROR, not a Rack-later bug.
//
//   VoiceSlot — the 16-wide per-voice STORAGE index (0 = V1/mono anchor … 15 = V16;
//               the ONE convention VoiceResolver documents). MINT-ONLY: the
//               constructor is private and VoiceResolver is the friend, so there is
//               no implicit int→VoiceSlot and no call-site VoiceSlot(0). The mono
//               ROLE (V1 = the anchor voice) is PRESERVED — but TYPED and searchable
//               (VoiceResolver::mono()), never an anonymous magic 0.
//   LaneId    — the canonical lane descriptor, 0..6 in PL_* order
//               (MEL0 OCT1 QMIX2 VAR3 LEG4 REST5 ACC6; == STRAND_* == editor lane,
//               the lane-index unification). Explicit construction only
//               (LaneId{PL_MELODY}); allLanes() iterates ALL 7 so a lane loop
//               cannot stop at 4 and silently drop VAR/LEG.
//
// Self-contained (no engine includes) so PatternEngine.hpp, SequencerEngine.hpp and
// manager/UI code can all include it. This is the ADDRESSING twin of the resolver
// (values) and the rate manager (timing): one authority, structure-enforced —
// "same thing decided in multiple places drifts" no longer compiles here.

#include <array>
#include <cstddef>   // std::size_t — QUALIFIED below: this header was relying on
                     // another header leaking size_t into the global namespace, so it
                     // failed to compile when included first or after only <cstdint>,
                     // which contradicted the self-contained claim above.
#include <concepts>  // ElementOwnershipPolicy (the resolver's pattern — a real concept)
#include <cstdint>   // uint8_t (Element::Kind)

namespace dotModular {

struct VoiceResolver;   // the minter (VoiceResolver.hpp) — sole friend below

// ── VoiceSlot ─────────────────────────────────────────────────────────────────
struct VoiceSlot {
    int v;   // 0 = V1 (mono anchor) … 15 = V16. THE per-voice storage convention.
private:
    // MINT-ONLY (the enforcement): construction is internal. VoiceResolver (the
    // friend) hands these out via mono() / slot(V) / allSlots() — a call site can
    // neither write VoiceSlot(0) nor pass a bare 0 where a VoiceSlot is required.
    explicit constexpr VoiceSlot(int raw) : v(raw) {}
    friend struct VoiceResolver;
    friend constexpr VoiceSlot monoVoiceSlot_();   // the kMonoVoiceSlot mint (below)

public:
    constexpr bool operator==(VoiceSlot o) const { return v == o.v; }
    constexpr bool operator!=(VoiceSlot o) const { return v != o.v; }
};

// The named default-anchor constant. Member declarations that default to the mono
// slot init through this (engine headers cannot include VoiceResolver.hpp — the
// resolver includes the engine, so the ONE default mint lives here instead). Every
// OTHER slot value still mints via VoiceResolver::slot()/allSlots(); this constant
// is only ever the mono default — the same value mono() returns.
inline constexpr VoiceSlot monoVoiceSlot_() { return VoiceSlot(0); }
inline constexpr VoiceSlot kMonoVoiceSlot = monoVoiceSlot_();

// ── LaneId ────────────────────────────────────────────────────────────────────
struct LaneId {
    int l;   // 0..6, PL_* order (MEL0 OCT1 QMIX2 VAR3 LEG4 REST5 ACC6)
    explicit constexpr LaneId(int lane) : l(lane) {}
    constexpr bool operator==(LaneId o) const { return l == o.l; }
    constexpr bool operator!=(LaneId o) const { return l != o.l; }
};

// Lane count the types cover. Identity with PL_LANES / EDITOR_LANE_COUNT /
// NUM_STRANDS is pinned where those enums are visible (PatternEngine.hpp).
inline constexpr int kLaneIdCount = 7;

// ALL lanes — the supported "loop over lanes" range. Iterating allLanes() cannot
// stop at 4 and silently drop VAR/LEG (the lane-drop bug class).
inline constexpr std::array<LaneId, (std::size_t)kLaneIdCount> kAllLanes = {
    LaneId(0), LaneId(1), LaneId(2), LaneId(3), LaneId(4), LaneId(5), LaneId(6),
};
inline constexpr const std::array<LaneId, (std::size_t)kLaneIdCount>& allLanes() { return kAllLanes; }

// ── Element — the OWNABLE things on ONE voice ──────────────────────────────────
// Nine of them: the 7 probability lanes, the voice lane, the mask. Three TYPES with
// different operations (Rodney, 2026-11-30):
//
//   probability lane — LOR, direction, probability, spread, per-step values
//   voice lane       — LOR, direction, cycle mode.  ONE per voice.
//   mask             — painted pattern, kind. ONE per voice. Owns no L/O/R: it
//                      borrows timing from the voice lane (the abs1 window read).
//
// Element is deliberately NOT a widening of LaneId to 9. Two reasons:
//
//  1. LaneId indexes a REPEATED set. The voice lane and the mask are SINGLETONS per
//     voice — one each — so they are not members of such a set.
//  2. Widening would make every probability loop responsible for skipping the two
//     members that have no probability, and a forgotten skip is a silently wrong
//     answer rather than a compile error. That "iterate everything, skip what does
//     not apply" shape is exactly what let the voice lane slip past FOUR separate
//     unification passes — LaneMapping, VoiceLaneTypes, VoiceResolver and
//     SandsModifierResolver were each built to make voices and lanes consistent and
//     to find privileged ones, and all four ranged over the lane index, which the
//     voice lane has never been part of. See the 2026-11-30 addendum in
//     docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md.
//
// So allLanes() stays exactly 7 and keeps its static_assert, and ownership and time
// range over Element instead. They are different TYPES, so neither can be passed
// where the other is meant — the drift this file exists to prevent cannot come back
// through a loop that quietly covers the wrong set.
//
// Mint-only, like VoiceSlot: the constructor is private and the three named mints
// are the only way in, so there is no Element{2, 5} at a call site and no implicit
// conversion from a bare lane index.
struct Element {
    enum class Kind : uint8_t { ProbLane = 0, VoiceLane = 1, Mask = 2 };

    // ── The mints ─────────────────────────────────────────────────────────────
    static constexpr Element probLane(LaneId l) { return Element(Kind::ProbLane, l.l); }
    static constexpr Element voiceLane()        { return Element(Kind::VoiceLane, -1); }
    static constexpr Element mask()             { return Element(Kind::Mask, -1); }

    constexpr Kind kind() const        { return kind_; }
    constexpr bool isProbLane() const  { return kind_ == Kind::ProbLane; }
    constexpr bool isVoiceLane() const { return kind_ == Kind::VoiceLane; }
    constexpr bool isMask() const      { return kind_ == Kind::Mask; }

    // The probability lane this element IS. Only meaningful when isProbLane();
    // otherwise LaneId(-1), which every lane-indexed accessor rejects, so a stray
    // call lands as a loud bad index instead of silently reading lane 0.
    constexpr LaneId lane() const { return LaneId(isProbLane() ? lane_ : -1); }

    // ── Capabilities — what operations this element carries ───────────────────
    // Ask these instead of testing the kind at a call site: a new element type
    // then answers the existing questions rather than needing every site edited.
    // hasDirection covers BOTH lane types: probability lanes have per-voice
    // per-lane direction (laneDirV_[v][strand]), the voice lane has its own
    // (voiceLorDir_[v]). The mask has neither — its pattern is static.
    constexpr bool hasLor() const            { return kind_ != Kind::Mask; }
    constexpr bool hasDirection() const      { return kind_ != Kind::Mask; }
    constexpr bool hasProbability() const    { return isProbLane(); }
    constexpr bool hasSpread() const         { return isProbLane(); }
    constexpr bool hasPerStepValues() const  { return isProbLane(); }
    constexpr bool hasCycleMode() const      { return isVoiceLane(); }
    constexpr bool hasPaintedPattern() const { return isMask(); }
    // The mask reads its timing from the voice lane rather than owning any. Which
    // is why the voice lane's LOR delegation governs mask timing and maskLocalEast_
    // governs only pattern and kind (ruling, 2026-11-30).
    constexpr bool borrowsTiming() const     { return isMask(); }

    constexpr bool operator==(Element o) const { return kind_ == o.kind_ && lane_ == o.lane_; }
    constexpr bool operator!=(Element o) const { return !(*this == o); }

private:
    constexpr Element(Kind k, int l) : kind_(k), lane_(l) {}
    Kind kind_;
    int  lane_;
};

// Count of ownable elements per voice: 7 probability lanes + voice lane + mask.
inline constexpr int kElementCount = kLaneIdCount + 2;

// EVERY ownable element on one voice, each exactly once — the range an ownership or
// time loop walks. Probability lanes first, in LaneId order, so the first 7 entries
// line up with allLanes() index for index.
inline constexpr std::array<Element, (std::size_t)kElementCount> kAllElements = {
    Element::probLane(LaneId(0)), Element::probLane(LaneId(1)),
    Element::probLane(LaneId(2)), Element::probLane(LaneId(3)),
    Element::probLane(LaneId(4)), Element::probLane(LaneId(5)),
    Element::probLane(LaneId(6)),
    Element::voiceLane(), Element::mask(),
};
inline constexpr const std::array<Element, (std::size_t)kElementCount>& allElements() { return kAllElements; }

// ── WHERE an element's OWNERSHIP lives — the tier matrix, declared ONCE ───────
// The problem this solves. Three sites switch on the element taxonomy by hand to find
// where an element's ownership is held:
//   SandsTopology::owner(voice, Element)      -> eastOwns / voiceLaneEastOwns / maskEastOwns
//   SequencerEngine::eastOwnsElement(v, e)    -> voiceLorLocalEast_ / maskLocalEast_ / none
//   the East panel's Macro-owned gate            -> via topology
// Nothing kept those in step but the tests written alongside them. That is the same shape
// as the defect this whole arc exists to unpick: one question answered independently in
// several places, drifting silently.
//
// What this CANNOT do, stated plainly: collapse them into one accessor. The three tiers do
// not share a type and must not — layering forbids the engine header including Monsoon, and
// SandsTopology stays free of both. So each tier still writes its own read. What it DOES do
// is make the per-element SHAPE one declaration that every tier derives from, and make the
// concept bite if an element kind is added without answering every tier. The resolver's
// SandsModifierPolicy is the model (src/dsp/SandsModifierResolver.hpp): a real C++20
// concept, not a static_assert fallback.
template <class P>
concept ElementOwnershipPolicy = requires {
    { P::kind }           -> std::convertible_to<Element::Kind>;
    { P::perLane }        -> std::convertible_to<bool>;   // indexed by (voice, lane), not voice alone
    { P::inMonsoonStore } -> std::convertible_to<bool>;   // Monsoon::editor holds the AUTHORED value
    { P::inEngineFlag }   -> std::convertible_to<bool>;   // the engine holds a PUSHED flag
    { P::inTopologyRow }  -> std::convertible_to<bool>;   // SandsTopology::Inputs carries a row
};

// A probability lane: owned per (voice, lane). Authored in Monsoon's eastOwns (16x7) and
// carried by topology's eastV1Owner/eastPolyOwner. NO engine flag — the control tier
// resolves it and the engine receives a resolved VALUE in lorStore_[v][lane], which is why
// SequencerEngine::eastOwnsElement answers false for it rather than falling through to the
// voice lane's flag.
struct ProbLaneOwnership {
    static constexpr Element::Kind kind = Element::Kind::ProbLane;
    static constexpr bool perLane        = true;
    static constexpr bool inMonsoonStore = true;
    static constexpr bool inEngineFlag   = false;
    static constexpr bool inTopologyRow  = true;
};
// The voice lane: one per voice. Monsoon editor.voiceLorLocalEast[16] (float, 0 = follow
// Macro) -> engine voiceLorLocalEast_[16] -> topology voiceLaneEastOwns[16].
struct VoiceLaneOwnership {
    static constexpr Element::Kind kind = Element::Kind::VoiceLane;
    static constexpr bool perLane        = false;
    static constexpr bool inMonsoonStore = true;
    static constexpr bool inEngineFlag   = true;
    static constexpr bool inTopologyRow  = true;
};
// The mask: one per voice. Monsoon editor.maskLocalEastMask[16] -> engine maskLocalEast_[16]
// -> topology maskEastOwns[16]. Governs the mask's PATTERN and KIND only; its TIMING comes
// from the voice lane (ruling 2026-11-30), which is why timeOwner redirects it.
struct MaskOwnership {
    static constexpr Element::Kind kind = Element::Kind::Mask;
    static constexpr bool perLane        = false;
    static constexpr bool inMonsoonStore = true;
    static constexpr bool inEngineFlag   = true;
    static constexpr bool inTopologyRow  = true;
};

static_assert(ElementOwnershipPolicy<ProbLaneOwnership>);
static_assert(ElementOwnershipPolicy<VoiceLaneOwnership>);
static_assert(ElementOwnershipPolicy<MaskOwnership>);


// The runtime view, for the tier reads that dispatch on a value rather than a type.
struct ElementOwnershipTiers {
    bool perLane, inMonsoonStore, inEngineFlag, inTopologyRow;
    constexpr bool operator==(const ElementOwnershipTiers&) const = default;
};
constexpr ElementOwnershipTiers ownershipTiersOf(Element::Kind k) {
    switch (k) {
        case Element::Kind::ProbLane:  return { ProbLaneOwnership::perLane,  ProbLaneOwnership::inMonsoonStore,
                                                ProbLaneOwnership::inEngineFlag,  ProbLaneOwnership::inTopologyRow };
        case Element::Kind::VoiceLane: return { VoiceLaneOwnership::perLane, VoiceLaneOwnership::inMonsoonStore,
                                                VoiceLaneOwnership::inEngineFlag, VoiceLaneOwnership::inTopologyRow };
        case Element::Kind::Mask:      return { MaskOwnership::perLane,      MaskOwnership::inMonsoonStore,
                                                MaskOwnership::inEngineFlag,      MaskOwnership::inTopologyRow };
    }
    return { false, false, false, false };   // unreachable for the three kinds above
}
constexpr ElementOwnershipTiers ownershipTiersOf(Element e) { return ownershipTiersOf(e.kind()); }
// The matrix, pinned. These are the facts the three tier reads derive from, so if a future
// element kind changes one of them the derived reads change with it instead of drifting.
static_assert(ownershipTiersOf(Element::Kind::ProbLane).perLane
          && !ownershipTiersOf(Element::Kind::VoiceLane).perLane
          && !ownershipTiersOf(Element::Kind::Mask).perLane,
              "exactly the probability lanes are owned per (voice, lane); the other two are per voice");
static_assert(!ownershipTiersOf(Element::Kind::ProbLane).inEngineFlag
          &&  ownershipTiersOf(Element::Kind::VoiceLane).inEngineFlag
          &&  ownershipTiersOf(Element::Kind::Mask).inEngineFlag,
              "the engine holds a pushed flag for the voice lane and the mask, and NONE for a "
              "probability lane (its ownership is resolved at the control tier and arrives as a value)");
static_assert(ownershipTiersOf(Element::Kind::ProbLane).inTopologyRow
          && ownershipTiersOf(Element::Kind::VoiceLane).inTopologyRow
          && ownershipTiersOf(Element::Kind::Mask).inTopologyRow,
              "SandsTopology::Inputs carries a row for all three kinds");
static_assert(ownershipTiersOf(Element::Kind::ProbLane).inMonsoonStore
          && ownershipTiersOf(Element::Kind::VoiceLane).inMonsoonStore
          && ownershipTiersOf(Element::Kind::Mask).inMonsoonStore,
              "all three are AUTHORED in Monsoon::editor — that is the tier the panels write");
static_assert(ownershipTiersOf(Element::probLane(LaneId(2))) == ownershipTiersOf(Element::Kind::ProbLane),
              "the Element overload agrees with the Kind overload");

// ── Compile-time self-checks (the voiceResolverIndexSelfTest_ pattern) ─────────
static_assert(kLaneIdCount == 7, "7 lanes: MEL OCT QMIX REST ACC VAR LEG");
static_assert(allLanes().size() == 7, "allLanes covers exactly the 7 lanes");
static_assert(allLanes()[0] == LaneId(0) && allLanes()[6] == LaneId(6), "allLanes spans 0..6");
static_assert(allLanes()[2] == LaneId(2) && allLanes()[5] == LaneId(5), "QMIX 2 / VAR 5 in range");
static_assert(LaneId(0) == LaneId(0) && LaneId(0) != LaneId(6), "LaneId compares by value");
static_assert(kMonoVoiceSlot.v == 0, "kMonoVoiceSlot is the mono anchor (slot 0)");

// Element: the count, the exact cover, the kinds, and the capability matrix. These
// are the pins that stop a new element type being added without its capabilities
// being decided, and stop allElements() drifting out of step with allLanes().
static_assert(kElementCount == 9, "9 ownable elements per voice: 7 prob lanes + voice lane + mask");
static_assert(kElementCount == kLaneIdCount + 2, "allElements is allLanes plus the two singletons");
static_assert(allElements().size() == (std::size_t)kElementCount, "allElements covers exactly kElementCount");
static_assert(allElements()[0] == Element::probLane(LaneId(0)), "prob lanes come first, in LaneId order");
static_assert(allElements()[6] == Element::probLane(LaneId(6)), "the 7th entry is LEG, the last prob lane");
static_assert(allElements()[7] == Element::voiceLane(), "the voice lane follows the prob lanes");
static_assert(allElements()[8] == Element::mask(),      "the mask is last");
static_assert(Element::probLane(LaneId(3)).lane() == LaneId(3), "a prob lane reports its own LaneId");
static_assert(Element::voiceLane().lane() == LaneId(-1), "the voice lane has no LaneId (-1, a loud bad index)");
static_assert(Element::mask().lane()      == LaneId(-1), "the mask has no LaneId (-1, a loud bad index)");
static_assert(Element::probLane(LaneId(2)) != Element::probLane(LaneId(5)), "prob lanes compare by lane");
static_assert(Element::voiceLane() != Element::mask(), "the two singletons are distinct elements");
// The capability matrix, stated once. Direction belongs to BOTH lane types.
static_assert(Element::probLane(LaneId(0)).hasLor()
           && Element::voiceLane().hasLor()
           && !Element::mask().hasLor(),            "LOR: both lane types, not the mask");
static_assert(Element::probLane(LaneId(0)).hasDirection()
           && Element::voiceLane().hasDirection()
           && !Element::mask().hasDirection(),      "direction: both lane types, not the mask");
static_assert(Element::probLane(LaneId(0)).hasProbability()
           && !Element::voiceLane().hasProbability()
           && !Element::mask().hasProbability(),    "probability: prob lanes only");
static_assert(Element::probLane(LaneId(0)).hasSpread()
           && !Element::voiceLane().hasSpread(),    "spread: prob lanes only (spread[112] is 16 x 7)");
static_assert(Element::probLane(LaneId(0)).hasPerStepValues()
           && !Element::mask().hasPerStepValues(),  "per-step values: prob lanes only");
static_assert(Element::voiceLane().hasCycleMode()
           && !Element::probLane(LaneId(0)).hasCycleMode()
           && !Element::mask().hasCycleMode(),      "cycle mode: the voice lane only");
static_assert(Element::mask().hasPaintedPattern()
           && !Element::probLane(LaneId(0)).hasPaintedPattern(), "painted pattern: the mask only");
static_assert(Element::mask().borrowsTiming()
           && !Element::voiceLane().borrowsTiming(), "only the mask borrows timing");
// (VoiceSlot minting math is asserted in VoiceResolver.hpp, where the friend lives.)

} // namespace dotModular
