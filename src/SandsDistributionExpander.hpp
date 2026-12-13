// SandsDistributionExpander — the distribution sub-expander (dual role).
// Spec: docs/design/CC_PROMPT_SANDS_DISTRIBUTION_EXPANDER_SPEC.md (branch off
// lane-expander-refactor when scheduled — THIS is that build).
//
// THE ORGANIZING PRINCIPLE (spec §1): without this expander the Sands body is the
// pure moving-average GAUSSIAN COPULA (λ=0, no tail dependence); with it, warp,
// tilt, atoms (ℓ,m) and the shape params + MOD JACKS unlock the full
// reachable-structures space (REACHABLE_STRUCTURES_THEORY.md). ALL
// distribution-shaping controls live HERE — warp included (warp is already
// "leaving pure Gaussian", so it belongs with the layer the expander unlocks).
//
// DUAL ROLE BY HOST (spec §3) — ONE panel design, role by attachment:
//   - leftward host is the MACRO visual (modelStraitsSandsMacroVisual) →
//     CROSS-VOICE role: the knobs author Macro's per-lane global defaults
//     (editor.warp.globalWarp*) — the delegation source; the MOD jacks become
//     PER-VOICE SENDS on the Macro→East send bus (the decided §"MACRO:
//     distribution param mods BECOME per-voice sends").
//   - otherwise (East visual / Monsoon / standalone) → PER-VOICE role: the knobs
//     author the SHARED-SELECTED voice's own slots (editor.warp.warp*, the slot
//     the Sands main panel's voice tabs select — read LIVE each use, never
//     cached: VoiceResolver/PatternEngine::displayedVoice is the single source
//     of truth for voice identity/addressing); the MOD jacks write that voice's
//     own-mod plane.
// Controls are IDENTICAL in both roles; only the SCOPE differs (the spec's
// "one mechanism, addressing by context").
//
// SNAPPING (spec §HARD REQUIREMENT): the Straits subpanel pattern — chain via
// leftExpander from the host, resnap force-reposition (setModulePosForce) on
// drag-end + the periodic adjacency poll on the HOST side (ui/SandsSnap.hpp —
// the StraitsBase cluster, family-parameterised), hardening: the subpanel
// flags its own drag-end + left-link breaks (StraitsLaneExpander idiom).
// Attachment is RIGHT of the host main panel (the Straits lanes chain right —
// same direction, no flip).
//
// DE-PARAM LAW: every control is store-backed (StoreKnob onto Monsoon's
// editor.warp — the NUM_PARAMS_MIGRATION convention). The module exposes NO
// host params: config(0, NUM_MOD_INPUTS, 0, 0) — those are the MOD jack CV
// INPUTS (one per param per lane; "modulation sent to a param a distribution
// doesn't use is HARMLESS — a no-op" — the spec's unused-param ruling).
// NB the Rack config() signature is (numParams, numInputs, numOutputs,
// numLights) — an earlier draft passed the 42 in the numOutputs slot, which
// left inputs.size()==0 and made the ctor's first configInput() fire Rack's
// inputInfo() assert (portId < inputs.size()) — the browser-add crash on
// Rodney's Windows build (wassert -> abort under ModelBox::onButton).
#pragma once
#include <rack.hpp>
#include <array>
#include <atomic>
#include "Monsoon.hpp"
#include "dsp/LaneMapping.hpp"   // SandsLaneNames (the canonical lane-name table)
#include "ui/ModuleLookupCore.hpp"  // the topology epoch + lookupMemoizedT
#include "dsp/SandsDistributionRole.hpp"  // the dual-role walk (rack-free, unit-tested)
#include "dsp/DistributionTierSurface.hpp"  // the surface the ONE publisher (MonsoonSandsManager) reads through
#include "ui/SandsSnap.hpp"      // the guest mixin (the host's snap harvest reads it)
#include "ui/RateManager.hpp"  // redDot::RateManager -- the cadence authority

using namespace rack;

namespace SandsDistributionIds {
    // ── the param set per lane (spec §2: five general params + warp; the
    // PHASE_DISTRIBUTION_SPEC adds the GAP pair) ──────────────────────────────
    // 0 P1, 1 P2 — the per-kind distribution shape params (the popup's p1/p2;
    //   windows are per-kind — WarpCurvePopup's spec tables are the authority);
    //   kinds without the param make the control a harmless no-op (the spec's
    //   unused-param ruling — no special-casing).
    // 2 TILT — the rail tilt p (every distribution has it; warpStages::kTiltMax).
    // 3 LEVEL — atom location ℓ ∈ [0,1] (interior default 0.5; inert at m=0).
    // 4 MASS — atom size m ∈ [0, kAtomMassMax] (0 = the neutral body).
    // 5 WARP — the w-mix depth ∈ [0,1] (0 = pure member curve).
    // 6 GAPLOC — the gap location a ∈ [0,1] (interior default 0.5; inert at
    //   width 0) — PHASE_DISTRIBUTION_SPEC §9: "TWO knobs (gap location, gap size)
    //   next to the atom knobs", the atom pair's twins.
    // 7 GAPSIZE — the gap size b−a ∈ [0,1] (0 = the neutral body; the eval side
    //   clamps b ≤ 1 and the MASS at 1−ε — the spec's own clamp ruling).
    // APPEND-ONLY LAW: the fold axis (WarpBank::DPARS) and these indices grew by
    // APPENDING — 0..5 keep their pre-gap meaning everywhere (the delta planes,
    // the persisted DistSend groups, every pinned fold test), so nothing pre-gap
    // reshuffles.
    // Both axes come from the store these ids index — WarpBank's delta/send planes
    // are [LANES][DPARS], and a mod jack is exactly one cell of that. Spelled as
    // literals before (7, with "dotModular::SandsGrid::POLY_LANES" in a comment, and
    // 8), which is how the lane count came to have four spellings in the tree.
    static constexpr int LANES           = dotModular::WarpBank::LANES;
    static constexpr int PARAMS_PER_LANE = dotModular::WarpBank::DPARS;
    static_assert(LANES == dotModular::NUM_STRANDS,
                  "the distribution lane axis must be the poly lane count");

    // ONE stride. This used to be two: ids 0..41 were lane*6 + p for the six pre-gap
    // params and 42..55 were the gap jacks bolted on at the end, kept that way
    // because Rack persists cables by port index and reshuffling would rewire old
    // patches. That is the layout the house rule says not to keep, and it cost two
    // extra id helpers and a branch in the one helper the loops call. The persisted
    // DistSend migration that forced it is gone from WarpBank::parse.
    static constexpr int NUM_MOD_INPUTS  = LANES * PARAMS_PER_LANE;
    inline constexpr int modInputId(int lane, int p) { return lane * PARAMS_PER_LANE + p; }

    // The ids must fill the declared block exactly: every (lane, p) in range, no two
    // on one jack, none left over. Not implied by the stride — lane*6 + p over 8
    // params collides, and that is the shape this replaced.
    inline constexpr bool modIdsCoverBlock() {
        std::array<bool, (std::size_t)NUM_MOD_INPUTS> seen{};
        for (int l = 0; l < LANES; ++l)
            for (int p = 0; p < PARAMS_PER_LANE; ++p) {
                const int id = modInputId(l, p);
                if (id < 0 || id >= NUM_MOD_INPUTS) return false;
                if (seen[(std::size_t)id]) return false;
                seen[(std::size_t)id] = true;
            }
        for (bool b : seen) if (!b) return false;
        return true;
    }
    static_assert(modIdsCoverBlock(),
                  "the distribution mod-jack ids do not fill NUM_MOD_INPUTS exactly");
    // the SVG anchor prefixes (panel_src/gen_sands_distribution.py emits them)
    static const char* const KNOB_ANCHOR = "param_dexp_";
    static const char* const MOD_ANCHOR  = "input_dexpmod_";
    static const char* const FOCUS_ANCHOR = "param_dfocus_";
    // column captions (widget-drawn lettering — nanosvg drops <text>); indexed by
    // PARAM index (the visual column order is the VISUAL_ORDER map below — the gap
    // pair sits immediately beside the atom pair, WARP trails, per the spec's
    // "the gap sits immediately beside the atom so the two read as a pair")
    static const char* const PARAM_CAPTIONS[PARAMS_PER_LANE] = {
        "P1", "P2", "TILT", "LEVEL", "MASS", "WARP", "GAPLOC", "GAPSIZE",
    };
    // visual column i shows param VISUAL_ORDER[i]: P1 P2 TILT LEVEL MASS | GAPLOC
    // GAPSIZE | WARP — the anchors are (lane, param)-named, so the SVG places each
    // anchor's column and the widget draws the caption under the SAME map.
    static constexpr int VISUAL_ORDER[PARAMS_PER_LANE] = {0, 1, 2, 3, 4, 6, 7, 5};
} // namespace SandsDistributionIds

// (the role walk lives in dsp/SandsDistributionRole.hpp — rack-free and
// unit-tested there; the module feeds it the production predicates below.)
struct SandsDistributionExpander : rack::Module, redDot::SandsSnapGuest,
                                   redDot::DistributionTierSurface {

    // ── THE ROLE (host detection, memoized by the topology epoch) ────────────
    std::atomic<bool> macroRole{false};   // CROSS-VOICE (Macro host) vs PER-VOICE

    // ── DistributionTierSurface: this module hosts the tier directly, so the ports ARE its
    // own inputs[] at base 0 (the standalone's modInputId numbering), the role is the live
    // topology walk, and the module is itself. The fold's implementation (SandsFold) maps the
    // same (lane, param) through the frozen union instead. The ONE publisher
    // (MonsoonSandsManager) reads the jacks through these and no longer touches inputs[] here.
    rack::engine::Input* distModPort(int lane, int param) override {
        const int id = SandsDistributionIds::modInputId(lane, param);
        if (id < 0 || id >= (int) inputs.size()) return nullptr;
        return &inputs[id];
    }
    bool distMacroRole() override { return resolveMacroRole(); }
    rack::engine::Module* asModule() override { return this; }

    // ── THE PHASE-DISTORTION STORE MOVED (CC_FIX_PHASE_STORE_ON_SUBPANEL): the
    // eight-set PhaseDistStore lived HERE (§14's adopted model made this expander
    // its owner) and now lives on SandsPhaseDistSubpanel — the phase AUTHORING
    // surface, self-contained like the standalone PhaseDistortion module. This
    // expander only ever shared the distribution MATHS with the phase tier, not a
    // reason to share a MODULE: Distribution modifies probabilities; phase
    // distortion modifies transport — the surprise dependency (the subpanel inert
    // until a Distribution expander existed) is GONE. The persistence block moved
    // with the store (the same additive key "phaseDistSets" on the subpanel's JSON;
    // a stale key left by pre-move patches is simply unread here). This expander
    // keeps its distribution role unchanged (probabilities — the deltas, the role
    // walk, the seating below).


    // ── THE PHASE-DISTORTION STORE MOVED (CC_FIX_PHASE_STORE_ON_SUBPANEL): the
    // eight-set PhaseDistStore lived HERE (§14's adopted model made this expander
    // its owner) and now lives on SandsPhaseDistSubpanel — the phase AUTHORING
    // surface, self-contained like the standalone PhaseDistortion module. This
    // expander only ever shared the distribution MATHS with the phase tier, not a
    // reason to share a MODULE: Distribution modifies probabilities; phase
    // distortion modifies transport — the surprise dependency (the subpanel inert
    // until a Distribution expander existed) is GONE. The persistence block moved
    // with the store (the same additive key "phaseDistSets" on the subpanel's JSON;
    // a stale key left by pre-move patches is simply unread here). This expander
    // keeps its distribution role unchanged (probabilities — the deltas, the role
    // walk, the seating below).

    // ── snapping (the StraitsLane idiom: the subpanel FLAGS, the host decides) ─
    // The flag lives in SandsSnapGuest (needsResnap): set by the widget's
    // onDragEnd (the hardening's "resnap also triggers on the SUBPANEL's own
    // drag-end") and by onExpanderChange when the left link is not family.
    // Consumed by the HOST's step() poll/consumer (ui/SandsSnap.hpp).

    // ── CROSS-VOICE publisher state: the deltas themselves live in MONSOON's bank
    // (WarpBank::distGlobalDelta / distOwnDelta — see the send-bus plumbing block
    // below for why the bank owns them, not this module); here only the
    // change-gate shadows (what THIS expander last published) + the bookkeeping.
    // POST-form only: the distribution expander's jacks are raw unit CV (no
    // Macro-side attenuverter), so there is no pre/post pair to carry — the
    // per-voice scaling lives in the receiving side's send amounts (the Macro
    // send subpanel, when it lands).

    // ── PER-VOICE bookkeeping: the last selected slot whose own-mod row this
    // expander wrote. On a voice-switch the previously written row is CLEARED
    // (a CV modulating voice 3 must not keep modulating it after the user
    // selects voice 4 — the mod addresses the shared selection, so it follows
    // it; nothing stale stays behind).
    int lastOwnSlot_ = -1;

    // ── THE MOD-JACK PLUMBING (the send-bus commit — spec §"MACRO: distribution
    // param mods BECOME per-voice sends"): process() publishes the 42 live jack
    // deltas into Monsoon's bank planes (WarpBank::distGlobalDelta for the
    // CROSS-VOICE role — every voice receives them, delegated or not;
    // distOwnDelta[slot] rows for the PER-VOICE role — the shared-selected
    // voice's own cells) and performs the matching scoped mirror rebuilds inline
    // (audio thread — the same thread Monsoon::process rebuilds on, so warped_
    // keeps its single writer). Publish is change-gated (kPubEps on param units —
    // a steady CV costs nothing; the publish overwrites, nothing latches), the
    // heartbeat bumps every CONTROL TICK, and a frozen heartbeat is Monsoon's watchdog
    // signal to drop the plane (module deleted/bypassed). CV scale: volts/10 —
    // the CvTerm unit convention (±10 V = a full unit of the param).
    static constexpr float kPubEps = 1e-4f;
    // Set by a publish that wrote a ZERO over a nonzero delta, so publishProduce_ knows to
    // re-evaluate distDeltasActive. Not persisted: it is per-publish scratch.
    bool zeroedAny_ = false;
    // compare()'s shadow for DELEGATION. Delegation is an input to the per-voice publish now
    // (a delegated lane is skipped and its row zeroed), so a delegation flip has to wake the
    // producer even when every jack is perfectly still -- otherwise the skip-and-zero would
    // never run. Per-voice only: the Macro publish does not consult delegation.
    bool lastDelegated_[SandsDistributionIds::LANES] = {};
    float lastGlob_[SandsDistributionIds::LANES][SandsDistributionIds::PARAMS_PER_LANE] = {};
    float lastOwn_[SandsDistributionIds::LANES][SandsDistributionIds::PARAMS_PER_LANE]  = {};
    void publishMacroSends(Monsoon* m);
    void publishOwnMods(Monsoon* m);

    // The declared Control producer, in the D17 compare-in-place shape rather than with a
    // fingerprint image, because this producer ALREADY owns its shadow and its own change
    // threshold: lastGlob_/lastOwn_ are the shadow and kPubEps is the test. A fingerprint would
    // duplicate both and be strictly worse on three counts --
    //   · it compares RAW voltage, so sub-kPubEps jitter on any of the 56 jacks would run the
    //     produce 1500x/second to discover there is nothing to publish;
    //   · RateManager::dispatch calls fingerprint() TWICE on a run (once to compare, once to
    //     re-snapshot after), so a change cost three jack scans instead of two;
    //   · it builds and memcmps a 229-byte image per tick that the eps test does not need.
    // compare() early-outs on the FIRST field that moved, so the common cases are cheap: a
    // steady patch scans and finds nothing, and a moving CV stops at its first jack.
    bool publishCompare_();
    void publishCapture_();
    void publishProduce_();

    // ── the CONTROL-RATE cadence (2026-12-12) ────────────────────────────────────────────
    // This publish is NOT per-sample work, and until now it was. Rack calls process() once
    // per SAMPLE; a module only gets a coarser rate by dividing, and this one never did.
    // Every comment here said "per block", which is not a thing a Rack module has.
    //
    // What that cost: a CV moving more than kPubEps (1 mV, after the volts/10 scale) marks
    // its lane dirty, and a dirty lane calls rebuildWarpMirrorLane -- 16 voices x 32 steps
    // = 512 cells, each a full warpMixCell -> resolveWarpCell -> foldDistDeltas -> invCDF
    // chain. With all 7 lanes moving that is ~3,584 cell evaluations EVERY SAMPLE, on the
    // audio thread. CC_PROMPT_EAST_DIST_PER_VOICE_MOD.md had already found it ("that is the
    // cost that matters") and left the divider as its open Q3.
    //
    // Nobody needed that freshness. The cadence arc (CC_PROMPT_CADENCE_C1/C1b/C4) is explicit
    // that modulation commits on a cadence and not per sample, and for PROBABILITY the engine
    // consumes at STEP rate while the display reads at FRAME rate -- both orders of magnitude
    // slower. Both Sands visuals already run their probability CV OUTPUTS at /32, commented
    // "CONTROL rate (~1.5 kHz @48k)". This input was the one probability path left at audio
    // rate, so it now joins the same tier.
    //
    // 1.5 kHz is the plugin's control rate, matching Keppel and Woodlands verbatim rather
    // than inventing a number, and sample-rate aware so 96 kHz does not double the cost.
    // Still ~25x the display's frame rate and far above any step rate. The watchdog above
    // tolerates 0.5 s of silence, so a ~0.67 ms tick has roughly 750x of margin.
    //
    // WHO OWNS THE CADENCE (2026-12-12, second pass). The first version of this gated the
    // body with `if (!controlDiv_.process()) return;`, which fixed the cost but used the exact
    // mechanism CC_PROMPT_RATE_MANAGER_SPEC.md exists to retire: "ENFORCEMENT: there is NO
    // public 'compute now' and NO raw divider. A producer only DECLARES (Rate, fn); the manager
    // owns WHEN it runs." So the publish is now a DECLARED Control producer and process() holds
    // no gate at all -- the divider only FEEDS the tier, which is the spec's Stage 0 wrapper
    // pattern and exactly what both Sands visuals already do with probOutDiv.
    //
    // The manager is this module's OWN, not the host's, even though spec step 4 wants expanders
    // to share an injected one. RateManager has no undeclare -- producers_ is append-only
    // push_back -- so a producer declared on the host would outlive this module and leave the
    // host dispatching a lambda holding a dangling `this`. Both Sands visuals own theirs for the
    // same reason. Sharing needs a removal API first.
    redDot::RateManager rateManager;
    rack::dsp::ClockDivider controlDiv_;
    void setControlRate(float sr) {
        int d = (int) std::round(sr / 1500.f);
        controlDiv_.setDivision(d < 1 ? 1 : d);
    }
    void onSampleRateChange(const SampleRateChangeEvent& e) override { setControlRate(e.sampleRate); }

    SandsDistributionExpander() {
        config(0, SandsDistributionIds::NUM_MOD_INPUTS, 0, 0);
        setControlRate(APP->engine->getSampleRate());
        // Declare the publish ONCE, at Control. The manager runs it only on that tier's tick,
        // at most once per tick, and only when the fingerprint moved -- so a steady CV costs a
        // fingerprint compare and nothing else.
        rateManager.declareProducer(
            redDot::Rate::Control,
            [this]() { return publishCompare_(); },
            [this]() { publishCapture_(); },
            [this]() { publishProduce_(); });
        // configInput with the canonical lane names + the param captions — the
        // tooltips the DAW/host sees for the 56 mod jacks (the 42 pre-gap ids
        // FROZEN; the gap jacks appended at 42..55).
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;
        for (int l = 0; l < SandsDistributionIds::LANES; ++l)
            for (int p = 0; p < SandsDistributionIds::PARAMS_PER_LANE; ++p)
                configInput(SandsDistributionIds::modInputId(l, p),
                    std::string(laneNames[l]) + " distribution "
                    + SandsDistributionIds::PARAM_CAPTIONS[p] + " mod");
    }

    // The role walk, memoized: raw walks must not run per-sample (the L5 law) —
    // lookupMemoizedT caches per (self, epoch) and the epoch moves ONLY on
    // onExpanderChange events, so adjacency changes re-resolve immediately and
    // steady state costs one compare.
    bool resolveMacroRole();
    void process(const ProcessArgs& args) override;

    // ── topology events: bump the epoch (the ONLY legal bump site) + the
    // left-link hardening check (StraitsLaneExpander's hook, family swapped).
    static bool isFamilyModel(const rack::Model* m);
    // Deletion is the event onExpanderChange cannot see: removing a module with no
    // adjacent neighbour fires no slot-change handler anywhere, so an event-only
    // epoch keeps every memoized pointer to the removed module alive after free
    // (ModuleLookupCore). onRemove is the missing bump (L6 grep-gate pins this).
    void onRemove(const RemoveEvent& e) override {
        rack::Module::onRemove(e);
        redDot::bumpTopologyEpoch();
    }
    void onExpanderChange(const ExpanderChangeEvent& e) override {
        redDot::bumpTopologyEpoch();
        rack::Module* left = leftExpander.module;
        if (!(left && isFamilyModel(left->model)))
            needsResnap.store(true, std::memory_order_relaxed);
    }
};
