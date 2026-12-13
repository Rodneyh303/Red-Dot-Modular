#pragma once
#include <rack.hpp>
#include <array>   // D17's PopulationSig joins the P-B std::array plane (ARRAY_CONTAINER_AUDIT)
#include "../MacroTierSurface.hpp"   // the Macro tier's host, whichever module hosts it
#include "../DistributionTierSurface.hpp"   // the distribution tier's host (standalone expander OR fold)
#include "../SandsTopology.hpp"   // for SandsTopology::Inputs (the presence authority target)
#include "../../ui/RateManager.hpp"   // THE compute-rate authority (rack-free core — CC_PROMPT_RATE_MANAGER_START)

// Forward declarations
struct SequencerEngine;
struct Monsoon;
// Model externs for the lane-extension system (declared in Monsoon.hpp, but
// needed here before Monsoon.hpp reaches those lines). rack::Model comes from
// <rack.hpp> (included above); do NOT forward-declare it here — Clang treats a
// local namespace rack { struct Model; } as conflicting with the SDK's
// using plugin::Model; and reports every rack::Model reference as ambiguous.
extern rack::Model* modelStraitsBase;
extern rack::Model* modelStraitsLaneQMIX;
extern rack::Model* modelStraitsLaneREST;
extern rack::Model* modelStraitsLaneACCENT;
extern rack::Model* modelStraitsLaneVARIATION;
extern rack::Model* modelStraitsLaneLEGATO;
extern rack::Model* modelSandsMacroSendSubpanel;   // the Macro send subpanel (hop-through)
extern rack::Model* modelMonsoonShophouseMicro;
extern rack::Model* modelSandsDistributionExpander;   // the Sands subpanel (hop-through)
extern rack::Model* modelSandsFold;   // the Sands fold container (hop-through — step 1b)

// Forward declarations
struct MonsoonInterchangeExpander;
struct MonsoonChangeAlleyExpander;
struct MonsoonTemasekExpander;
struct MonsoonChangeAlleyV2;
struct MonsoonCantonment;
struct MonsoonSandsExpander;
struct MonsoonStraitsExpander;
struct MonsoonCausewayPolyExpander;
struct MonsoonChangiExpander;
struct MonsoonChangiT2Expander;
struct MonsoonShophouseExpander;
struct MonsoonStraitsSands;
struct MonsoonDeepStraitsSandsEast;
struct MonsoonDeepStraitsSandsWest;
// Poly visual DNA editors
struct StraitsEastSandsVisual;
struct StraitsSandsMacroVisual;

extern rack::Model* modelMonsoon;
extern rack::Model* modelMonsoonInterchangeExpander;
extern rack::Model* modelMonsoonRafflesExpander;
extern rack::Model* modelMonsoonJunctionExpander;
extern rack::Model* modelMonsoonChangeAlleyExpander;
extern rack::Model* modelMonsoonTemasekExpander;
extern rack::Model* modelMonsoonChangeAlleyV2;
extern rack::Model* modelCantonment;       // articulation-envelope routing (CA sibling; step 3 driver)
extern rack::Model* modelMonsoonSandsExpander;
extern rack::Model* modelSikit;            // tuning expander (microtonal Phase 1)
extern rack::Model* modelColonnades;       // tuning+scale authoring expander (microtonal Phase 2)
extern rack::Model* modelColonnadesDuo;    // tuning+scale authoring expander, 24-tone (microtonal Phase 3)
extern rack::Model* modelMonsoonStraitsExpander;
extern rack::Model* modelStraitsSubgatePanelRatchetRest;    // subgate per-voice panels — ONE per (level x decision)
                                                            //   (hop-through; the global tier is on StraitsBase)
extern rack::Model* modelStraitsSubgatePanelRatchetLegato;  //   (hop-through; option (a))
extern rack::Model* modelStraitsSubgatePanelRatchetAccent;
extern rack::Model* modelStraitsSubgatePanelRatchetAdvance;
extern rack::Model* modelStraitsSubgatePanelGhostRest;
extern rack::Model* modelStraitsSubgatePanelGhostLegato;
extern rack::Model* modelStraitsSubgatePanelGhostAccent;
extern rack::Model* modelStraitsSubgatePanelGhostAdvance;
extern rack::Model* modelStraitsQmixOctPanel;   // qmix-octave per-voice panel (hop-through; docked after the subgate panels)
extern rack::Model* modelMonsoonCausewayPolyExpander;
extern rack::Model* modelMonsoonChangiExpander;
extern rack::Model* modelMonsoonChangiT2Expander;
extern rack::Model* modelMonsoonChangiT3Expander;
extern rack::Model* modelMonsoonShophouseExpander;
extern rack::Model* modelMonsoonStraitsSands;
extern rack::Model* modelMonsoonDeepStraitsSandsEast;
extern rack::Model* modelMonsoonDeepStraitsSandsWest;
extern rack::Model* modelStraitsEastSandsVisual;
extern rack::Model* modelStraitsSandsMacroVisual;
extern rack::Model* modelLantern;   // note-output visualiser — suite member, hop-only (see scan)
extern rack::Model* modelIntertropical;   // arranger/observer — suite member, hop-only (see scan)
extern rack::Model* modelSandsPhaseDistSubpanel;   // the expander phase-distortion subpanel (PHASE_DISTRIBUTION_SPEC §13 — the B comparison build; 8 phase in/out, per-channel sets, the ONE shared primitive; the expander model A stays)
/**
 * ExpanderManager handles the discovery and caching of Monsoon expander modules.
 * It walks the left and right expansion chains to identify connected modules.
 */
struct MonsoonExpanderManager {
    // Back-pointer to the owning Monsoon. Set in Monsoon::process() before sync().
    // Eliminates the fragile findMonsoonEitherSide chain walk for the store owner
    // (mmOwn) — the manager IS a member of Monsoon, so it always knows its owner.
    // Without this, mmOwn could be null if the chain walk hit a boundary, making ALL
    // store reads (getSpread/getLorBase/getMacroAtten/getMacroSend/…) return 0 →
    // spread bars flat, LOR/dir/sends at defaults — the spread/QMIX-arc/crash cluster.
    Monsoon* owner = nullptr;

    // ── Single source of truth for WHO owns V1/mono direction on a lane ───────────
    // The manager READS this to push laneDirPending_; East's V1 direction gate-mod WRITES
    // through it. Both must agree, or the mod writes one store while the manager pushes
    // another and the modulation silently does nothing (which is exactly what happened:
    // East's ch0 mod wrote East's monoDirId while the manager was pushing Macro's cell at
    // control rate, so V1 lanes 0..3 never moved). Encoding the precedence once is the point.
    struct MonoDirSrc {
        rack::Module* mod = nullptr;   // owning expander, or null if nothing owns the lane
        int paramId = -1;              // param-backed source (legacy; no live callers after de-param)
        // Field-backed sources (MVC de-param): direction lives in the Monsoon store, not a param.
        // eastMonoLane >= 0 marks a field source; macroGlobal selects WHICH store region:
        //   false → Monsoon::getLaneDir(kMonoLaneDirRow, eastMonoLane)  (Mono V1 or East V1)
        //   true  → Monsoon::getGlobalDir(eastMonoLane)    (Macro global — editor.globalDir[l])
        int eastMonoLane = -1;         // >=0 => field-backed; the lane index for the accessor
        bool macroGlobal = false;      // true => Macro global field (getGlobalDir), else getMonoLaneDir
        bool valid() const { return mod && (paramId >= 0 || eastMonoLane >= 0); }
        bool isField() const { return eastMonoLane >= 0; }
    };
    // lane = STRAND index 0..6. Precedence (CC_PROMPT_UI_TO_RESOLVER_SPEC step 2 — the
    // stale pre-QMIX lane>=4 carve-out DELETED): Macro → East's V1 slot → nothing.
    // ALL 7 lanes uniform — VAR/LEG follow Macro like 0-4 (Mono is dead; the "Macro has
    // no VAR/LEG lane" rule died with the 5-lane order — the POLY push already followed
    // Macro on all 7 lanes via resolveDirItem).
    MonoDirSrc monoDirAuthority(int lane) const;

    MonsoonInterchangeExpander*  cachedScaleExpander              = nullptr;
    rack::Module*                cachedRafflesExpander           = nullptr;
    rack::Module*                cachedJunctionExpander          = nullptr;
    MonsoonChangeAlleyV2*        cachedChangeAlleyV2             = nullptr;
    MonsoonCantonment*          cachedCantonment               = nullptr;
    int  caPrevStep_   = 0;
    bool caPrevLocked_ = false;  // unlock-edge detect for restructure queue
    //MonsoonSandsExpander*        cachedDnaExpander                = nullptr;
    // (cachedSandsVisualExpander deleted 2026-11-30 — Mono visual killed Step 6, its
    //  Model is permanently nullptr, so the cache could never be populated.)
    MonsoonStraitsExpander*      cachedPolyVoiceExpander          = nullptr;
    MonsoonCausewayPolyExpander* cachedCausewayPolyExpander       = nullptr;
    MonsoonChangiExpander*       cachedChangiExpander             = nullptr;
    MonsoonChangiT2Expander*     cachedChangiT2Expander           = nullptr;
    MonsoonShophouseExpander*    cachedShophouseExpander          = nullptr;
    rack::Module*                cachedSikitExpander              = nullptr;   // tuning source (Sikit)
    rack::Module*                cachedColonnadesExpander         = nullptr;   // tuning+scale source (Colonnades)
    MonsoonStraitsSands*         cachedStraitsSandsExpander       = nullptr;
    //MonsoonDeepStraitsSandsEast* cachedDeepStraitsSandsEastExpander = nullptr;
    //MonsoonDeepStraitsSandsWest* cachedDeepStraitsSandsWestExpander = nullptr;
    // Poly visual DNA editors
    StraitsEastSandsVisual*      cachedEastSandsVisual            = nullptr;
    // THE MACRO TIER'S HOST, not necessarily the standalone panel. Typed as the shared
    // surface (dsp/MacroTierSurface.hpp) so a fold container hosting the same tier sets the
    // same cache and the manager runs ONE publish path. Was StraitsSandsMacroVisual*, which
    // is why a fold-hosted Macro published nothing at all.
    redDot::MacroTierSurface*    cachedMacroSandsVisual           = nullptr;
    // THE DISTRIBUTION TIER'S HOST, not necessarily the standalone expander. Typed as the
    // shared surface (dsp/DistributionTierSurface.hpp) so a fold hosting the same tier sets the
    // same cache and the manager runs ONE distribution publish path. Before this the publish
    // lived in SandsDistributionExpander::process(), so a fold-hosted distribution published
    // nothing at all (Rodney: "folds macro - no sign of distribution modulation").
    redDot::DistributionTierSurface* cachedDistTier               = nullptr;

    int scaleExpanderCount              = 0;
    int dnaExpanderCount                = 0;
    int polyExpanderCount               = 0;
    int straitsSandsExpanderCount       = 0;
    int deepStraitsSandsEastExpanderCount = 0;
    int deepStraitsSandsWestExpanderCount = 0;
    int eastSandsVisualCount            = 0;
    int macroSandsVisualCount           = 0;

    void update(rack::Module* module) {
        cachedScaleExpander              = nullptr;
        cachedRafflesExpander           = nullptr;
        cachedJunctionExpander          = nullptr;
        cachedChangeAlleyV2             = nullptr;
        cachedCantonment               = nullptr;
        //cachedDnaExpander                = nullptr;
        cachedPolyVoiceExpander          = nullptr;
        cachedCausewayPolyExpander       = nullptr;
        cachedChangiExpander             = nullptr;
        cachedChangiT2Expander           = nullptr;
        cachedShophouseExpander          = nullptr;
        cachedSikitExpander              = nullptr;
        cachedColonnadesExpander         = nullptr;
        cachedStraitsSandsExpander       = nullptr;
       // cachedDeepStraitsSandsEastExpander = nullptr;
        //cachedDeepStraitsSandsWestExpander = nullptr;
        cachedEastSandsVisual            = nullptr;
        cachedMacroSandsVisual           = nullptr;
        cachedDistTier                   = nullptr;

        scaleExpanderCount              = 0;
        //dnaExpanderCount                = 0;
        polyExpanderCount               = 0;
        straitsSandsExpanderCount       = 0;
        //deepStraitsSandsEastExpanderCount = 0;
        deepStraitsSandsWestExpanderCount = 0;
        eastSandsVisualCount            = 0;
        macroSandsVisualCount           = 0;

        auto scan = [&](rack::Module* start, bool left) {
            rack::Module* curr = start;
            int depth = 0;
            // Depth cap = max expanders that can chain on ONE side. The suite has 12 modules:
            // Monsoon (parent) + 11 expander types, so up to 11 could all be on one side. Cap at
            // 12 for a little headroom (duplicates, future modules) without unbounded walking.
            while (curr && depth < 12) {
                // Rule 3: a Monsoon is NOT an expander of another Monsoon. Treat
                // it (and anything unrecognised) as foreign and stop this side.
                if (curr->model == modelMonsoon) break;

                // Rule 2: at most one pointer per type — only record into an
                // empty slot. (Counts kept for diagnostics.)
                if (curr->model == modelMonsoonInterchangeExpander) {
                    if (!cachedScaleExpander) cachedScaleExpander = reinterpret_cast<MonsoonInterchangeExpander*>(curr);
                    scaleExpanderCount++;
                } else if (curr->model == modelMonsoonRafflesExpander) {
                    if (!cachedRafflesExpander) cachedRafflesExpander = curr;
                } else if (curr->model == modelMonsoonJunctionExpander) {
                    if (!cachedJunctionExpander) cachedJunctionExpander = curr;
                } else if (curr->model == modelMonsoonChangeAlleyV2) {
                    if (!cachedChangeAlleyV2)
                        cachedChangeAlleyV2 = reinterpret_cast<MonsoonChangeAlleyV2*>(curr);
                } else if (curr->model == modelCantonment) {
                    // Containment (the CA sibling): first-found = the claimed mutator. The sync()
                    // fire block drives ONLY the claimed instance (the owner-guard precedent — a
                    // second Containment in the chain stays a reader).
                    if (!cachedCantonment)
                        cachedCantonment = reinterpret_cast<MonsoonCantonment*>(curr);
                // } else if (curr->model == modelMonsoonSandsExpander) {
                //     if (!cachedDnaExpander) cachedDnaExpander = reinterpret_cast<MonsoonSandsExpander*>(curr);
                //     dnaExpanderCount++;
                // (Mono visual branch deleted 2026-11-30: modelMonsoonSandsVisualExpander is
                //  permanently nullptr, and no module carries a null model, so it never matched.)
                } else if (curr->model == modelMonsoonStraitsExpander
                           || curr->model == modelStraitsBase) {
                    // StraitsBase is a subclass of MonsoonStraitsExpander — same param/IO layout,
                    // so the reinterpret_cast is safe. Lane expanders are NOT poly-voice expanders
                    // (they have no IO); only the base is.
                    if (!cachedPolyVoiceExpander) cachedPolyVoiceExpander = reinterpret_cast<MonsoonStraitsExpander*>(curr);
                    polyExpanderCount++;
                } else if (curr->model == modelMonsoonCausewayPolyExpander) {
                    if (!cachedCausewayPolyExpander) cachedCausewayPolyExpander = reinterpret_cast<MonsoonCausewayPolyExpander*>(curr);
                } else if (curr->model == modelMonsoonChangiExpander) {
                    if (!cachedChangiExpander) cachedChangiExpander = reinterpret_cast<MonsoonChangiExpander*>(curr);
                } else if (curr->model == modelMonsoonChangiT2Expander) {
                    if (!cachedChangiT2Expander) cachedChangiT2Expander = reinterpret_cast<MonsoonChangiT2Expander*>(curr);
                } else if (curr->model == modelMonsoonShophouseExpander) {
                    if (!cachedShophouseExpander) cachedShophouseExpander = reinterpret_cast<MonsoonShophouseExpander*>(curr);
                } else if (curr->model == modelSikit) {
                    // Tuning expander (Sikit). First found = the tuning-source claimant (resolved in
                    // updateExpanderPointers). Cache the pointer AND hop through (do NOT break) so a
                    // Sikit placed between Monsoon and other expanders doesn't stop discovery.
                    if (!cachedSikitExpander) cachedSikitExpander = curr;
                } else if (curr->model == modelColonnades || curr->model == modelColonnadesDuo) {
                    // Colonnades / Colonnades Duo (tuning + scale authoring, 12 or 24 degrees). Both fill
                    // the SAME single mask-authoring slot (one-Micro-per-Monsoon: a Colonnades OR a Duo,
                    // never both — MONSOON_MICRO_SPEC §62). First-found + hop-through like Sikit; the
                    // single-claimant resolution across Sikit/Colonnades happens in updateExpanderPointers.
                    if (!cachedColonnadesExpander) cachedColonnadesExpander = curr;
                // } else if (curr->model == modelMonsoonStraitsSands) {
                //     if (!cachedStraitsSandsExpander) cachedStraitsSandsExpander = reinterpret_cast<MonsoonStraitsSands*>(curr);
                //     straitsSandsExpanderCount++;
                // } else if (curr->model == modelMonsoonDeepStraitsSandsEast) {
                //     if (!cachedDeepStraitsSandsEastExpander) cachedDeepStraitsSandsEastExpander = reinterpret_cast<MonsoonDeepStraitsSandsEast*>(curr);
                //     deepStraitsSandsEastExpanderCount++;
                // } else if (curr->model == modelMonsoonDeepStraitsSandsWest) {
                //     if (!cachedDeepStraitsSandsWestExpander) cachedDeepStraitsSandsWestExpander = reinterpret_cast<MonsoonDeepStraitsSandsWest*>(curr);
                //     deepStraitsSandsWestExpanderCount++;
                } else if (curr->model == modelStraitsEastSandsVisual) {
                    if (!cachedEastSandsVisual) cachedEastSandsVisual = reinterpret_cast<StraitsEastSandsVisual*>(curr);
                    eastSandsVisualCount++;
                } else if (curr->model == modelStraitsSandsMacroVisual) {
                    // dynamic_cast, not reinterpret_cast: the surface is a SECOND base, so its
                    // address is not the Module's. The old reinterpret_cast happened to work
                    // only because the cache was the module type.
                    if (!cachedMacroSandsVisual)
                        cachedMacroSandsVisual = dynamic_cast<redDot::MacroTierSurface*>(curr);
                    macroSandsVisualCount++;
                } else if (curr->model == modelLantern
                        || curr->model == modelMonsoonChangiT3Expander
                        || curr->model == modelIntertropical
                        || curr->model == modelStraitsLaneQMIX
                        || curr->model == modelStraitsLaneREST
                        || curr->model == modelStraitsLaneACCENT
                        || curr->model == modelStraitsLaneVARIATION
                        || curr->model == modelStraitsLaneLEGATO
                        || curr->model == modelStraitsSubgatePanelRatchetRest
                        || curr->model == modelStraitsSubgatePanelRatchetLegato
                        || curr->model == modelStraitsSubgatePanelRatchetAccent
                        || curr->model == modelStraitsSubgatePanelRatchetAdvance
                        || curr->model == modelStraitsSubgatePanelGhostRest
                        || curr->model == modelStraitsSubgatePanelGhostLegato
                        || curr->model == modelStraitsSubgatePanelGhostAccent
                        || curr->model == modelStraitsSubgatePanelGhostAdvance
                        || curr->model == modelStraitsQmixOctPanel   // QMIX_OCTAVE Stage 3: the qmix-oct per-voice panel
                                                                     //   (docks after the subgate panels — hop-through,
                                                                     //   the same law: mid-chain it must NOT act as a
                                                                     //   foreign boundary)
                        || curr->model == modelSandsDistributionExpander
                        || curr->model == modelMonsoonShophouseMicro
                        || curr->model == modelSandsPhaseDistSubpanel
                        || curr->model == modelSandsMacroSendSubpanel   // the Macro SEND subpanel:
                            //   hop-through on the widget side (isSuiteChainModel) and MISSING here,
                            //   so the engine walk broke at it while the widget side treated it as a
                            //   suite member. Pre-existing; found by lint_chain_model_lockstep.py on
                            //   its first run. Same class as the fold models were.
                        || curr->model == modelSandsFold   // the Sands fold container (step 1b):
                            //   REJOINED here and in isSuiteChainModel together (LOCKSTEP). It now
                            //   hosts the MACRO host band as well as Distribution, and SandsFold
                            //   implements MacroTierSurface, so it is a hop-through that DOES set
                            //   the macro cache -- through the claim below, not a slot of its own.
                            //   (Until 2026-12-11 it answered no surface while declaring a
                            //   macroRole band, so the claim's cast found nothing and the global
                            //   publish never ran: Rodney's "fold macro spread knob does nothing".)
                            //   The SandsEastFold arm is still out until that model returns, when
                            //   it must rejoin BOTH sets at once.
                    ) {
                    // A HOP-THROUGH MODULE MAY STILL HOST THE MACRO TIER. The fold containers do:
                    // they have no cache slot of their own, but one of their bands is the Macro
                    // host, so they answer the surface. Claiming it here is what makes
                    // publishGlobalProduce_ run for a fold at all -- without it the fold hops
                    // through, nothing sets the cache, and the publish returns on its first line
                    // (the "lane lengths stuck at 16, spread does nothing" report).
                    if (!cachedMacroSandsVisual) {
                        if (auto* s = dynamic_cast<redDot::MacroTierSurface*>(curr)) {
                            cachedMacroSandsVisual = s;
                            macroSandsVisualCount++;
                        }
                    }

                    // THE SAME CLAIM FOR THE DISTRIBUTION TIER. Both the standalone
                    // SandsDistributionExpander and a fold hosting the Distribution band answer
                    // DistributionTierSurface; both hop through here (neither has a cache slot of
                    // its own). Claiming it is what makes the ONE publisher (MonsoonSandsManager)
                    // read a fold's distribution jacks at all -- without it the fold hops through,
                    // nothing sets the cache, and no distribution mod reaches the engine.
                    if (!cachedDistTier) {
                        if (auto* s = dynamic_cast<redDot::DistributionTierSurface*>(curr))
                            cachedDistTier = s;
                    }

                    // Hop-through modules (no cache slot): observer/follower suite modules (Lantern;
                    // Changi T3) AND lane-extension sub-modules (StraitsLaneQMIX/REST/ACCENT/
                    // VARIATION/LEGATO) AND the Straits subgate surfaces (SubgateBase + its two
                    // per-voice panels — the CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC chain, which may
                    // dock after the lane run) AND ShophouseMicro. These live in the chain between
                    // Monsoon and other expanders, so HOP through them instead of stopping (Rule 1).
                    // Without this, anything past a
                    // lane expander was never cached → cachedEastSandsVisual stayed null → mmOwn null →
                    // getSpread returned 0 → polySpreadEffective written 0 → spread bars flat (the
                    // spread/QMIX-arc/de-param crash cluster — one root cause). Kept in LOCKSTEP with
                    // MonsoonDiscovery.hpp isSuiteChainModel (both must agree suite-vs-foreign).
                } else break;   // Rule 1: stop at first foreign module.

                // (No early-out. Chains are at most depth-8 per side, so the cost of always
                //  walking both sides is negligible, and it keeps discovery ORDER-STABLE: the
                //  result never depends on whether all types happened to be found on one side
                //  first. Each type still caches the FIRST instance found — left side, then right.)

                curr = left ? curr->leftExpander.module : curr->rightExpander.module;
                depth++;
            }
        };

        if (module) {
            // Always scan BOTH sides fully. First-match-wins per type (left before right) is the
            // one intentional order rule; everything else is order-independent.
            scan(module->leftExpander.module, true);
            scan(module->rightExpander.module, false);
        }
    }

    // (allTypesFound DELETED 2026-11-30.) It had NO callers anywhere, so the
    // "stop once everything's found" early-out its comment described did not exist.
    // That comment also recorded fixing an earlier version that "could NEVER be true"
    // because it required caches whose scan branches were commented out — and the fixed
    // version then required cachedSandsVisualExpander, which became permanently null
    // when the Mono visual was killed in Step 6. So it could never be true again either:
    // the same defect twice, inside the function whose comment described curing it.
    // If an early-out is wanted, write one against the live module set rather than
    // repairing this.

    /// Synchronizes data between the engine and specific expanders (Deep Straits, Visual Editors, etc.)
    void sync(SequencerEngine& engine, bool caQueueFires);

    // ── RATE MANAGER (CC_PROMPT_RATE_MANAGER_START, Stage 0 / S0b) ──────────────────
    // The MACRO-ONLY sync population — the measured Macro-only 3% (controlDiv sync
    // 515-578 ns/sample vs 33 East+Macro; the 15×7 LOR+spread re-population ran every
    // control cycle UNCONDITIONALLY) — is the FIRST Control-rate producer: work handed
    // to the manager, dispatched at the population's old position in the control tick,
    // SKIPPED while its fingerprint is unchanged. The fingerprint covers every input
    // the population reads AND the cells it writes (self-healing: the runtime engine
    // reset foreign-writes the LOR store; the image detects it and the producer
    // re-asserts, exactly as the old per-tick code did — the SweepSig live-store
    // compare, generalized). Declared ONCE (Monsoon's ctor) via declareRateProducers().
    void declareRateProducers(redDot::RateManager& rm, Monsoon& ownerMon);
    /// The else-if reachability guard, recomputed: the produce must be INERT exactly
    /// when sync's chain would NOT have reached the MACRO-ONLY branch (the East branch
    /// owns the cells then). The guard's inputs are fingerprint fields too.
    bool macroPopulationActive_(const SequencerEngine& engine) const;
    /// D17 compare-in-place halves (the byte-image macroPopulationFingerprint_ is
    /// DELETED — deletion is the enforcement): compare_ walks the LIVE inputs
    /// field-by-field against popSig_ (the typed shadow below) with early-out — no
    /// image build, no copy through the manager; capture_ stores the post-run image
    /// into popSig_ after a run. The compare is the capture's MIRROR — same fields,
    /// same order, adjacent functions, one enumeration each (drift = stale state; the
    /// RateManager R9 coverage test pins the property).
    bool macroPopulationCompare_(const SequencerEngine& engine) const;
    void macroPopulationCapture_(const SequencerEngine& engine);
    /// The extracted population — VERBATIM (same writes, same order, same liveness gates).
    void macroPopulationProduce_(SequencerEngine& engine);

    // The input + produced-cells shadow (packed struct, ≈2.5 KB — the old byte-image
    // layout, D17-typed; the compare never builds it, the capture zero-inits it).
    // EVERY input the population reads is here — a missed input = stale cells. The
    // produced cells are here TOO (self-healing, the SweepSig live-store compare
    // generalized): the runtime engine reset (SequencerEngine::reset) foreign-writes
    // the LOR store + strands; the shadow detects ANY foreign write and the producer
    // re-asserts, exactly as the old unconditional per-tick code did. The pointer
    // words stay FIRST so a presence flip short-circuits the walk.
    struct PopulationSig {
        // ── inputs ──
        uint64_t macroVis, eastVisual, straits;   // presence/identity (monoVis deleted 2026-11-30)
        int32_t  effPolyVoices;
        uint8_t  locked;
        uint32_t scopeLiveMask;
        std::array<std::array<float, 4>, 7> macroBase = {};  // LOR items 0-2 + spread base item 3
        std::array<float, 7> preD3 = {};   // tappedDelta's item-3 endpoints (the spread taps read these)
        std::array<float, 7> postD3 = {};
        // Seven lanes, indexed BY LANE. getMacroTap is editor.macroTap[(v*7 + lane)*2 + which]
        // -- stride seven -- so a five-wide signature could never see a VARIATION or LEGATO
        // tap change, and the republish it should have triggered never fired. It was five
        // wide and read through a TAPLANE[5] permutation, so entry k was not lane k either.
        std::array<std::array<float, 7>, 15> tapPost = {};   // getMacroTap(v, lane, 1), v=1..15 x 7 lanes
        // ── produced cells (self-healing read-backs) ──
        std::array<std::array<std::array<int32_t, 3>, 7>, 15> polyLOR = {};  // polyLenE/polyOffE/polyRotE, v=1..15 × 7 lanes
        // pe.cachedPolySpread is [voice][lane] over the full complement; this watched five
        // of them through a second, DIFFERENTLY ordered permutation (TAPLANE2), so VARIATION
        // and LEGATO spread changes went unnoticed here too.
        std::array<std::array<float, 7>, 15> cachedSpread = {};  // pe.cachedPolySpread, v=1..15 x 7 lanes
        // Seven lanes, indexed BY LANE. PatternEngine's seven named mono arrays are
        // reference views onto random_[0][lane] (PatternEngine.hpp: "The 7 mono named
        // arrays below are REFERENCE VIEWS onto random_[0][lane]"), so this reads the
        // backing store directly and needs no table. It was five wide and filled through a
        // monoFinalSrc[5] list ordered rhythm/accent/melody/octave/qmix -- {3,4,0,1,2}
        // against STRAND_* -- a third permutation in this file, and one that left VARIATION
        // and LEGATO mono probability changes unable to trigger a republish.
        std::array<std::array<float, 16>, 7> monoFinals = {};    // random_[0][lane], first 16 steps
        std::array<std::array<int32_t, 3>, 7> strandLOR = {};  // the mono strands setStrand writes (reset foreign-writes these)
        uint8_t  liveR, liveM, liveQ, spreadInited;
    } popSig_{};
    /// The topology build sync's head uses (shared with produce_ — one place, no drift).
    dotModular::SandsTopology buildTopology_(const SequencerEngine& engine) const;

    // ── Single presence authority for SandsTopology ─────────────────────────────
    // THE one place the topology's presence/base fields are populated. Every consumer
    // (managers AND widgets) calls this instead of hand-setting eastPresent/macroPresent/
    // monoPresent/polyBaseActive — which previously diverged (widgets hard-coded their own
    // presence as true, managers read the cache; polyBaseActive was defined 3 ways). The
    // authoritative source of "is X present" is ALWAYS the expander-scan cache pointer, never
    // a widget's self-knowledge: a widget that Monsoon's scan hasn't cached is NOT topologically
    // present (this is what produced the MACRO-then-EAST strand clobber). numPolyVoices is passed
    // because this manager doesn't hold the engine.
    void fillPresence(dotModular::SandsTopology::Inputs& in, int numPolyVoices) const {
        // SANDS CONSOLIDATION Step 7: monoPresent removed (Mono killed Step 6).
        in.eastPresent     = (cachedEastSandsVisual     != nullptr);
        in.macroPresent    = (cachedMacroSandsVisual    != nullptr);
        in.polyBaseActive  = (cachedPolyVoiceExpander   != nullptr) && (numPolyVoices >= 1);
        in.polyVoiceCount  = numPolyVoices;
    }
};
