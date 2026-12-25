#include "MonsoonExpanderManager.hpp"
#include "MonsoonLockManager.hpp"
#include "../SpreadInterp.hpp"
#include "../VoiceResolver.hpp"   // read-only shadow (step 1)
#include "../SandsTopology.hpp"   // step 3: solo/none write-guard migration
#include "../SandsModifierResolver.hpp"   // resolver step 3 (LorPolicy): combineLOR's delegation algebra — redDot::resolveLorItem; step 4 (DirPolicy): BOTH direction pushes — redDot::resolveDirItem
#include "../SpreadResolver.hpp"         // UI-to-resolver step 1: combineSpread rides SpreadResolver (SpreadPolicy) — the ONE spread delegation algebra
#include "../../Monsoon.hpp"
#include <cassert>
//#include "../../MonsoonDeepStraitsSands.hpp"
#include "../../StraitsEastSandsVisual.hpp"
#include "../../ui/VisualExpanderHelpers.hpp"   // legacy include (transitive Monsoon complete type); no walk helpers used here anymore — adjacency reads ride the memoized lookupMonsoon
#include "../../StraitsSandsMacroVisual.hpp"
#include "../../MonsoonChangeAlleyV2.hpp"           // single-module transforms
#include "../../MonsoonCantonment.hpp"             // containment boundary apply (the CA-sibling driver)
#include "../ChangeAlleyTransforms.hpp"           // restructure verbs (§10)

// LOCK_SCOPE_MENU: this file hard-codes SB_CA_R/M bit values (1<<4 / 1<<5) in the scatter-scope fire
// decision. Pin them to the ScopeBit enum so a renumber fails the build.
static_assert((uint32_t)dotModular::SB_CA_R == (1u << 4), "CA_R bit out of sync with ScopeBit");
static_assert((uint32_t)dotModular::SB_CA_M == (1u << 5), "CA_M bit out of sync with ScopeBit");

using namespace rack;

// Who owns V1/mono direction on lane? The ONE place that decides — see the header.
// Precedence (CC_PROMPT_UI_TO_RESOLVER_SPEC step 2, direction — the stale pre-QMIX
// `lane >= 4` carve-out DELETED, resolving the flagged CC_PROMPT_08 artifact):
//   Macro present  -> Macro's GLOBAL cell, ALL 7 lanes (delegated; Macro's globalDir
//                     store is 7-wide and the POLY direction push already follows it
//                     on every lane via redDot::resolveDirItem — the mono push now
//                     matches: VAR/LEG follow Macro like 0-4)
//   otherwise East -> East's V1 slot (East is the mono editor)
//   otherwise      -> nothing (caller leaves the lane Forward)
MonsoonExpanderManager::MonoDirSrc MonsoonExpanderManager::monoDirAuthority(int lane) const {
    MonoDirSrc r;
    if (lane < 0 || lane >= dotModular::NUM_STRANDS) return r;
    // (monoVis removed — Mono killed Step 6, cachedSandsVisualExpander always null)
    auto* macroVis = cachedMacroSandsVisual;
    auto* eastVis  = cachedEastSandsVisual;
    if (macroVis) { r.mod = macroVis->asModule(); r.eastMonoLane = lane; r.macroGlobal = true; return r; }
    // No Macro -> East's V1 slot.
    if (eastVis) { r.mod = eastVis; r.eastMonoLane = lane; return r; }   // field-backed (Monsoon::editor.laneDir V1 slot)
    return r;
}

void MonsoonExpanderManager::sync(SequencerEngine& engine, bool caQueueFires) {
    // Poly-lane constants, named (never numbered) here so
    // the renumber tracks automatically and the parallel index conventions below
    // (polyLen[v][lane] / combineLOR(lane,..) / combineSpread(lane,..) /
    // SpreadInterp::applyMono/applyPoly(..,lane,..)) all move together.
    using PL = SequencerEngine;  // PL::PL_REST etc.
    //auto* deepEast   = cachedDeepStraitsSandsEastExpander;
    //auto* deepWest   = cachedDeepStraitsSandsWestExpander;
    auto* straits = cachedPolyVoiceExpander;
    auto* eastVisual  = cachedEastSandsVisual;

    auto* eastLOR   = eastVisual;// ? static_cast<rack::Module*>(eastVisual);

    // West retired: one Straits module now handles all poly voices (2..16 = 15 voices).
    // The poly cables are 16ch; the cap is simply "Straits present → up to 15 poly voices".
    const bool polyBaseActive = (straits != nullptr) && (engine.numPolyVoices >= 1);
    const int  polyOutCap = polyBaseActive ? 15 : 0;
    const int  effPolyVoices = math::clamp(engine.numPolyVoices, 0, polyOutCap);

    // STEP 3: single-authority config classification (presence-only — enough for the
    // solo/none write guards; per-lane ownership inputs are filled in later steps when
    // the combination guards migrate). See docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md.
    // (The topology build itself is buildTopology_() below — shared with the
    //  rate-manager producer so the two can never drift. STEP 3/5b comments live there.)
    const dotModular::SandsTopology topo = buildTopology_(engine);

    // Spread interpolation is now centralised in redDot::SpreadInterp (see
    // src/dsp/SpreadInterp.hpp) — the single source of truth shared with the
    // mono/macro path and the visual display.

    // (VAR/LEG delegation fallback DELETED 2026-11-30.) It defaulted every voice to
    // follow-mono so that "no East => follow mono" survived East being detached. There is
    // no follow-mono state left: VAR/LEG read their own position always, like the other
    // five lanes.

    // Change Alley V2: single module, runs INDEPENDENTLY of the old Change Alley.
    // (The V2 application was nested inside if(cachedChangeAlleyExpander) and never fired
    //  when V2 was used alone -- gates queued but nothing applied.) The pin PUSH to the
    // engine happens in MonsoonSandsManager::processDNA, same as Change Alley; here we only
    // apply the queued transforms to v2->rhythmSrc/melodySrc.
    if (cachedChangeAlleyV2) {
        auto* v2 = cachedChangeAlleyV2;
        // Boundary/unlock detection now lives in LockManager (ticked before sync); the QUEUE-fire
        // decision is passed in as caQueueFires. (Was: local caV2PrevStep_/caV2PrevLocked_ shadow.)
        // SCOPE (LOCK_SCOPE_MENU §6): a CA axis opted live under lock lets its transforms fire LIVE
        // (not only at unlock). axisMask tells applyPendingTransforms WHICH axes may commit now:
        //   normal queue fire (unlock/boundary) => BOTH axes (0b11);
        //   live-under-lock => only the axes whose CA scope bit is set.
        const bool caLiveR = engine.locked && (engine.scopeLiveMask & (1u << 4)) != 0;   // SB_CA_R
        const bool caLiveM = engine.locked && (engine.scopeLiveMask & (1u << 5)) != 0;   // SB_CA_M
        const bool caLiveQ = engine.locked && (engine.scopeLiveMask & (1u << 12)) != 0;  // SB_CA_Q (q-mix)
        const bool fireNow = caQueueFires || caLiveR || caLiveM || caLiveQ;
        // OWNER GUARD (CA_SHARED_EXPANDER_BUILD §Step4): applyPendingTransforms MUTATES the CA's pins,
        // so with a SHARED CA only ONE Monsoon may call it per block. The CA resets
        // transformsAppliedThisBlock at the top of its process(); the FIRST sync() to apply sets it,
        // so a second (reader) Monsoon skips the mutation and just READS rhythmSrc/melodySrc (staged in
        // SandsManager::processDNA, unchanged). Single-CA patches: the sole owner sets it once — inert.
        if (fireNow && !v2->transformsAppliedThisBlock) {
            const int vActive = std::max(1, engine.numPolyVoices + 1);   // OWNER's voice count = CA operating count
            // Which axes commit this call: queue fire => all three (rhythm/melody/q-mix); else only
            // the live-under-lock axes. BUGFIX: the queue-fire mask was 0b11 (rhythm+melody only), so
            // q-mix rows (type==2 → bit 0b100) never satisfied applyPendingTransforms's axis gate —
            // they queued, lit the pending lamp, but never committed or cleared. Now 0b111, with a
            // caLiveQ term for the live-under-lock branch (SB_CA_Q).
            const unsigned axisMask = caQueueFires
                ? 0b111u
                : ((caLiveR ? 0b001u : 0u) | (caLiveM ? 0b010u : 0u) | (caLiveQ ? 0b100u : 0u));
            // Apply is OWNED by the CA module (applyPendingTransforms); the manager decides WHEN and
            // which AXES. rhythm rows (type==0) → bit0, melody (type==1) → bit1, q-mix (type==2) → bit2.
            v2->applyPendingTransforms(vActive, axisMask);
            v2->transformsAppliedThisBlock = true;   // first caller this block = the owner
        }
    }
    // Containment (the CA sibling): SAME queue-fire semantics (phrase boundary while unlocked, or
    // the unlock flush) and the SAME owner-guard shape. The module owns its graph + pending
    // machinery (applyPendingTransforms -> CantonmentPending::applyAll); the manager decides WHEN
    // and passes the operating voice count (the owner's count — the CA convention). Rate::Phrase
    // is the boundary's first-class tier (fed in Monsoon::process right after lockManager.tick);
    // the fire rides lockManager.queueFires() exactly like CA's ("copy CA exactly" — the build
    // plan's TRANSFORM APPLICATION section). No live-under-lock scope bit yet (containment has no
    // LockManager Control entry) — the axisMask defaults to the commit plane; the out-of-axis
    // persistence machinery is core-tested (test_cantonment_pending) and narrows here when a
    // scope bit lands.
    if (cachedCantonment && caQueueFires && !cachedCantonment->transformsAppliedThisBlock) {
        cachedCantonment->applyPendingTransforms(std::max(1, engine.numPolyVoices + 1));
        cachedCantonment->transformsAppliedThisBlock = true;   // first caller this block = the owner
    }
    // Step 3 (plans/lane_direction_homes.md): poly direction is reset-then-pushed exactly like
    // delegation above. The reset is the half that was missing while the engine was direction's
    // home: nothing cleared laneDirV_, so pulling East out of the rack left poly direction
    // applied forever. Now no East => Forward, same as no East => no delegation.
    for (int dv = 0; dv < 16; ++dv)
        for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
            engine.voiceDirLatch_.stage(dv, l, SequencerEngine::LaneDir::Forward);
    // Step 4: mono direction reset — same pattern. No expander => Forward.
    for (int l = 0; l < dotModular::NUM_STRANDS; ++l)
        engine.macroDirLatch_.stage(l, SequencerEngine::LaneDir::Forward);
    // Push mono direction from the owning expander — ALL 7 lanes through the ONE
    // authority (monoDirAuthority) + the ONE resolver selection (resolveDirItem /
    // DirPolicy). Macro present → Macro's GLOBAL cell on every lane (VAR/LEG follow
    // Macro like 0-4); else East's V1 slot; else Forward (reset). The engine consumes
    // laneDirPending_ (advancePlayhead derives laneSign_), and the effective-direction
    // display (the per-lane playhead cue) reads those derived signs — one resolved
    // direction per (voice,lane), no second selection anywhere.
    //
    // (CC_PROMPT_RETIRE_MACRO_LANE_HOLDER) the macroLaneDir_/macroLOR_ side-push is
    // GONE with the display-only holder it fed — the Macro strip's playhead reads the
    // engine's derived view (macroLaneDisplay) off the per-voice latched truth.
    {
        // Read through the single authority helper — the same one East's V1 gate-mod writes
        // through, so the mod can never target a store the manager isn't reading.
        for (int l = 0; l < dotModular::NUM_STRANDS; ++l) {
            MonoDirSrc src = monoDirAuthority(l);
            if (!src.valid()) continue;   // nothing owns this lane -> leave Forward from reset
            if (src.isField()) {
                // Field-backed (MVC de-param): direction lives in the Monsoon store. Resolve the
                // Monsoon from ANY owning expander (Mono/Macro/East all hang off it). macroGlobal
                // picks Macro's globalDir vs the mono-lane dir (Mono/East V1) — the selection +
                // [0,3] clamp + lround ride the resolver (DirPolicy, step 4): src.macroGlobal IS
                // the delegated flag (monoDirAuthority sets it only on the Macro-owns arm), so
                // this is byte-identical to the old local ternary.
                if (auto* mm = owner) {
                    engine.macroDirLatch_.stage(l, (SequencerEngine::LaneDir)
                        redDot::resolveDirItem(src.macroGlobal,
                                               mm->getLaneDir(Monsoon::kMonoLaneDirRow, src.eastMonoLane),
                                               mm->getGlobalDir(src.eastMonoLane)));
                }
            } else if (src.paramId >= 0) {
                engine.macroDirLatch_.stage(l, (SequencerEngine::LaneDir)(int)std::lround(
                    math::clamp(src.mod->params[src.paramId].getValue(), 0.f, 3.f)));
            }
        }
    }

    if (eastLOR && (straits || eastVisual) && polyBaseActive) {
       // using namespace DeepStraitsSandsEastIds;
        using namespace StraitsEastVisualIds;

        // ── Base ownership + Macro-CV blend (per voice, per lane, per item) ───
        // Value equation, applied here (East runs last and owns the final write):
        //   base  = (owner==East) ? eastBase + eastCV : macroBase
        //   value = base + macroCVDelta · blendSend          (blend always added)
        // owner default = Macro; blendSend default = unity. Macro publishes its
        // per-(lane,item) base + CV-delta split (macroBase/macroCVDelta on the
        // visual) in processDNA just before this. When Macro is absent the macro
        // terms are zero and East owns everything (its own base + CV).
        // item index: 0=LEN 1=OFF 2=ROT 3=SPR. (Spr handled in the interp path.)
        auto* macroVis = cachedMacroSandsVisual;
        const bool macroPresent = (macroVis != nullptr);
        // MACRO atten/send migrated to Monsoon::editor (NUM_PARAMS_MIGRATION.md). Pointer for
        // the field reads in this loop (East owns atten, Macro owns send; same Monsoon).
        // Use the owner back-pointer (set in Monsoon::process) instead of the fragile
        // findMonsoonEitherSide chain walk — the manager IS a member of Monsoon, so it
        // always knows its owner. The chain walk could return null when a lane expander
        // or other module sat between East and Monsoon, making ALL store reads return 0.
        Monsoon* mmOwn = owner;

        // Stage 2a: cache spread lock axes once per sync() — the engine checks these at
        // step advance to decide whether to apply spread or leave the frozen value.
        engine.pe.cachedSpreadLiveR = dotModular::LockManager::liveNow(
            dotModular::Control::Spread, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/false);
        engine.pe.cachedSpreadLiveM = dotModular::LockManager::liveNow(
            dotModular::Control::Spread, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/true);
        engine.pe.cachedSpreadLiveQ = !engine.locked
            || (engine.scopeLiveMask & (1u << 13)) != 0;   // QMIX own axis (SB_SANDS_Q)
        engine.pe.cachedSpreadInitialized = true;   // Stage 2a: enable step-rate refresh

        for (int v = 1; v <= effPolyVoices; v++) {
            // v IS the voiceSlot (1..15 = V2..V16; Phase 2 unified this loop). The per-voice
            // store banks (lorBase/spread/macroAtten/macroSend) are slot-indexed (slot 0 =
            // V1/mono, slot k = V(k+1)) — use v directly.
            // DOUBLE-CONVERSION FIX: this was voiceSlot(v + kFirstPoly), written when v was a
            // 0-based poly bank index. After the loop became slot-based it computed v+1, so
            // every voice read the NEXT voice's store slot (V16 read slot 16, out of bounds) —
            // the "spread knob doesn't move voices-2+ probability bars" bug. Same class as the
            // polyVoice() display fix (2b9d5ec5).
            const int slot = v;

            // East's own base+CV for an L/O/R item. bank 0..3 = REST/MEL/OCT/ACC (== the
            // engine lane), item 0/1/2 = LEN/OFF/ROT. Base comes from the unified per-voice
            // store (Monsoon::editor.lorBase); r,c are the East CV jack coords.
            auto eastLorVal = [&](int bank, int item, int r, int c, float lo, float hi, bool withCv = true)-> float {
                float base = mmOwn ? mmOwn->getLorBase(slot, bank, item) : 0.f;
                if (withCv && eastVisual && eastVisual->inputs[cvId(r,c)].isConnected()) {
                    float att = mmOwn ? mmOwn->getMacroAtten(slot, r*4 + c) : 0.f;   // PER-VOICE depth
                    float cv  = eastVisual->inputs[cvId(r,c)].getPolyVoltage(v) / 10.f;
                    // CA3: the span scaling is the ONE shared primitive; the port reads above
                    // and the INTERMEDIATE clamp below stay here, both deliberately (see
                    // cvSpanOffset). Byte-identical: (cv*att)*(hi-lo) is how the old
                    // expression already grouped.
                    base = math::clamp(base + redDot::cvSpanOffset({true, cv, att}, lo, hi), lo, hi);
                }
                return base;
            };
            // Full equation for one L/O/R item → final int window value.
            //   lane: 0/1/2/3 (REST/MEL/OCT/ACC, also the lorBase bank)   item: 0/1/2 (LEN/OFF/ROT)
            //   r,c: East CV jack row/col
            auto combineLOR = [&](int lane, int item, int r, int c,
                                  float lo, float hi, bool withCv = true)-> int {
                // STEP 5b: poly write ownership via the resolver. Was:
                //   ownerEast = ownerId(v, lane) > 0.5f
                // owner() takes the voiceSlot (0 = V1/mono, 1..15 = V2..V16) — v already is
                // one. (Was owner(v + 1) from the 0-based-loop era: read the NEXT voice's
                // owner, and NONE at v=15 — fixed together with the slot double-conversion.)
                const int elc = lane;
                const bool ownerEast = (topo.owner(v, elc) == dotModular::SandsTopology::Role::EAST);
                // (step 5+6 cross-check assert removed — the resolver is now the single
                // source of truth; the old ownerId-match check fired on load-time transients
                // during attach/teardown. Same strip as the other 7 topology cross-checks.)
                // RESOLVER STEP 3: the delegation algebra — the ownership ternary (Macro
                // owns → Macro's CV-APPLIED value macroBase+macroCVDelta, not just the
                // base, so a lane delegated to Macro follows Macro's main LOR modulators
                // on East's display; no Macro → East owns everything, the V1 fallback),
                // the P9b tap-lerp Macro-CV blend (only meaningful when EAST owns the
                // lane — the send is a PER-VOICE attenuverter on macroCVDelta, default
                // 0 → opt-in, summed with East's own per-voice poly-CV term that
                // eastLorVal already folded into its result), the end-clamp and the (int)
                // truncation — now lives in SandsModifierResolver<LorPolicy> via
                // redDot::resolveLorItem (SandsModifierResolver.hpp). This lambda is the
                // WIRING only: eastLorVal's port reads + the send/tap store reads + the
                // Visual's published pre/post endpoints. BYTE-IDENTICAL to the old
                // inline algebra (pinned by test_resolver_lor_bridge: int equality +
                // same-BITS pre-cast float).
                const float east = eastLorVal(lane, item, r, c, lo, hi, withCv);   // port reads + INTERMEDIATE clamp — VERBATIM, unchanged (the mid-clamp is load-bearing: clamp(clamp(base+cv)+blend), not sum-once)
                const bool mp = macroPresent;
                // send/tap are read ONLY under the old blend guard (macroPresent && ownerEast
                // && mmOwn) — the same condition the old `if` used, so the no-Macro /
                // mmOwn-null behaviour is preserved bit-for-bit.
                const float send = (mp && ownerEast && mmOwn) ? mmOwn->getMacroSend(slot, lane, item) : 0.f;
                // P9b: THIS voice's tap selects between the published pre/post endpoints
                // (was the Macro-global tap baked into one macroSendDelta).
                // (item == 3 ? 1 : 0) is a DEAD ternary — item ∈ {0,1,2} here; copy-paste
                // residue of the shared template where item 3 meant "the spread item"
                // (getMacroTap slot 1 = the spread kind — combineSpread passes literal 1 —
                // slot 0 = the LOR kind). PRESERVED VERBATIM (the byte-identical law); a
                // future cleanup may rename it to literal 0. The same residue lives at
                // MonsoonSandsManager.cpp:306 and :534.
                const float tap = (mp && ownerEast && mmOwn) ? mmOwn->getMacroTap(slot, lane, (item == 3 ? 1 : 0)) : 1.f;
                return redDot::resolveLorItem(ownerEast, mp, east,
                                              macroVis ? macroVis->macroBase[lane][item] : 0.f,
                                              (withCv && macroVis) ? macroVis->macroCVDelta[lane][item] : 0.f,
                                              send,
                                              (withCv && macroVis) ? macroVis->macroPreDelta[lane][item] : 0.f,
                                              (withCv && macroVis) ? macroVis->macroPostDelta[lane][item] : 0.f,
                                              tap, lo, hi);
            };
            // (CC_PROMPT_CADENCE_C1B STAGE B) the per-lane base/CV split: the store
            // receives the BASE-only row (withCv=false — the same law, every CV term
            // absent, the same rounding); delta = combined − base_only goes to the
            // engine's pending lane-CV push (committed at the boundary, not folded
            // into the base store). With no CV patched the deltas are 0 and the
            // write is byte-identical to the pre-split combined write. The base
            // write is lorLaneLive-gated (the base pend under lock — the mono
            // readStrand's existing law, the poly twin); the CV pending pushes
            // regardless (the engine's commit gate holds it there).
            auto lorLaneLiveC1b = [&](int editorLane)->bool {
                if (!engine.locked) return true;
                if (editorLane == PL::PL_QMIX) return (engine.scopeLiveMask & (1u << 13)) != 0;   // SB_SANDS_Q (the mono law's own axis)
                const bool melodyAxis = (editorLane == PL::PL_MELODY || editorLane == PL::PL_OCTAVE);
                return dotModular::LockManager::liveNow(dotModular::Control::Lor, engine.locked, engine.scopeLiveMask, melodyAxis);
            };
            auto splitWriteLane = [&](int editorLane, int lane, int lenC, int offC, int rotC) {
                const int lenB = combineLOR(lane, 0, lane, 0, 1.f, (float)dotModular::kLaneLengthMax, false);
                const int offB = combineLOR(lane, 1, lane, 1, 0.f, (float)dotModular::kLaneOffsetMax, false);
                const int rotB = combineLOR(lane, 2, lane, 2, 0.f, (float)std::max(0, lenC - 1), false);
                const std::array<int, 3> d3 = { lenC - lenB, offC - offB, rotC - rotB };
                engine.pushLaneLorCvPoly(dotModular::VoiceResolver::slot(v + 1), editorLane, d3.data());
                if (lorLaneLiveC1b(editorLane)) {
                    engine.polyLenERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{editorLane}) = lenB;
                    engine.polyOffERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{editorLane}) = offB;
                    engine.polyRotERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{editorLane}) = rotB;
                }
            };

            // Spread (item 3) counterpart of combineLOR. owner picks East's own
            // per-voice interp vs Macro's global spread base; the Macro spread
            // CV-delta blends in via send item 3. Clamped bipolar [-1,1] because
            // interpolateAndClamp treats negative spread as inverting the target
            // (see the spread-sign fix). eastInterpVal already includes East's own
            // spread CV. NOTE: East's per-voice interp params are 0..1 while the
            // display trimpots + Macro spread are -1..1 — a pre-existing range
            // inconsistency, flagged separately; we clamp the COMBINED value to
            // [-1,1] so Macro ownership/blend can still reach negative spread.
            auto combineSpread = [&](int lane, float eastInterpVal)-> float {
                // STEP 5b: same poly write ownership via the resolver (spread path).
                // CC_PROMPT_UI_TO_RESOLVER_SPEC step 1: the delegation now rides the ONE
                // skeleton — SandsModifierResolver<SpreadPolicy>::effective — so every
                // spread amount the ONE effectiveProbability accessor reads is the
                // resolver's own output (this store, cachedPolySpread, is the Owner
                // lens's per-voice amount). BIT-IDENTICAL to the old inline shape by
                // expression order (resolveLorValue's wiring pattern):
                //   free      : constrain(eastVal + tappedDelta(tap)·send)
                //               == math::clamp(base + blend)   [non-NaN; the resolver's
                //               max/min constrain form differs only on NaN — the
                //               documented one-convention-for-the-resolver-file rule]
                //   delegated : constrain(macroBase + macroCVDelta)
                //               == math::clamp(macroBase[lane][3] + macroCVDelta[lane][3])
                // The delegated branch NEUTRALIZES the tap (pre == post == macroCVDelta):
                // the old delegated delta was the POST value directly — no lerp, no send.
                const int els = lane;
                const bool ownerEast = (topo.owner(v, els) == dotModular::SandsTopology::Role::EAST);
                // (step 5+6 cross-check assert removed — see the poly-write path above.)
                // No Macro → East is the sole owner (including V1). Only delegate to Macro
                // when Macro is actually present AND owns the lane. Without this, V1's
                // owner defaulted to Macro (getMonoMacroOwn returns false without Macro
                // ever connected), suppressing East's V1 spread → bars flat.
                redDot::SpreadResolver::Inputs sin;
                sin.delegated    = !ownerEast && macroPresent;
                sin.macroPresent = macroPresent;
                if (sin.delegated) {
                    sin.macroBase      = macroVis->macroBase[lane][3];
                    sin.macroPreDelta  = macroVis->macroCVDelta[lane][3];   // NEUTRALIZE the tap: pre == post
                    sin.macroPostDelta = macroVis->macroCVDelta[lane][3];   // → the lerp yields macroCVDelta bit-exactly
                } else {
                    sin.base = eastInterpVal;
                    if (macroPresent && ownerEast) {
                        sin.macroSend      = mmOwn ? mmOwn->getMacroSend(slot, lane, 3) : 0.f;
                        // P9b: per-voice tap (spread kind) selects between the endpoints.
                        sin.macroPreDelta  = macroVis->macroPreDelta[lane][3];
                        sin.macroPostDelta = macroVis->macroPostDelta[lane][3];
                        sin.macroTap       = (mmOwn ? mmOwn->getMacroTap(slot, lane, 1) : 1.f);
                    }
                }
                return redDot::SpreadResolver::effective(sin);
            };

            // REST lane (0): owner+blend equation. r/c are East CV jack coords.
            // F+G (CC_FIX_VOICE_RANGE_STRIP_INTERACTION): the poly lane windows take the
            // NAMED bounds — LEN 1..kLaneLengthMax, OFF 0..kLaneOffsetMax (was the literal
            // 1..16/0..15 spans — the same midpoint-snap class on the poly path). The LEN
            // lands FIRST (hoisted) so ROT's hi is the lane's own length − 1 (the lanes'
            // rule, the same clamp the editor and pushVoiceLorEditor apply).
            const int restLen = combineLOR(PL::PL_REST, 0, PL::PL_REST, 0, 1.f, (float)dotModular::kLaneLengthMax);
            const int restOff = combineLOR(PL::PL_REST, 1, PL::PL_REST, 1, 0.f, (float)dotModular::kLaneOffsetMax);
            const int restRot = combineLOR(PL::PL_REST, 2, PL::PL_REST, 2, 0.f, (float)std::max(0, restLen - 1));
            splitWriteLane(PL::PL_REST, PL::PL_REST, restLen, restOff, restRot);

            // ── EAST_EXTRA_LANES: per-voice VARIATION / LEGATO LOR ────────────────────────────
            // These are mono STRANDS, not PolyLanes, so they must use the EDITOR-order accessor
            // (polyLORRef masks & 7). polyLenERef would mask & 3 and silently alias VAR -> REST.
            // VAR/LEG now route through spread (see the VAR/LEG spread block below): the per-voice
            // Philox draws (f9c4189) give each voice its own slewed buffer and SpreadInterp lanes
            // 5/6 apply the spread knob. No Macro LOR blend — an owned LOR lane would annihilate
            // the per-voice divergence that IS the feature. This LOR push is the reading position,
            // independent of spread; spread (WITH Macro blend via combineSpread) is applied in the
            // per-voice block alongside REST/MEL/…/QMIX.
            if (eastLOR) {
                // The East-ONLY VAR/LEG LOR write (splitWriteVarleg, eastLorVal, no Macro
                // blend) was DELETED 2026-12-10. It was dead and its comment was worse than
                // dead -- it said "VAR/LEG stay East-owned ... so we call eastLorVal (East-only)
                // NOT combineLOR", which stopped being true on 2026-12-08 when the VAR/LEG block
                // further down this function started writing the same lorStore_ cells through
                // combineLOR, with full ownership resolution (Rodney: "all the places where
                // variation and legato are still an exception should not be exceptions ...
                // INCLUDING delegation").
                //
                // Both wrote the same destination -- polyLORRef and polyLenERef are both
                // lorStore_[v][lane][item] -- and the ownership-resolved block runs AFTER this
                // one in the same per-voice loop, so every value written here was overwritten
                // before anything read it. pushLaneLorCvPoly ASSIGNS rather than accumulates, so
                // the duplicate push was not a doubling bug either; just six redundant
                // eastLorVal evaluations per lane per voice per frame.
                //
                // The stale comment is the reason this is worth a commit rather than a quiet
                // tidy: read on its own it states the OPPOSITE of the live rule, and it is sitting
                // in the file anyone reads to learn how delegation works. The direction loop in
                // this same block already had this cleanup ("the old `l < POLY_LANES` else-arm
                // ... was DEAD CODE ... deleted together with its stale comment"); this is the
                // last instance of the same pattern.

                // Delegation toggles (§4d): 0 = follow mono (default, silent), 1 = Local East.
                // When Local East, the LOR pushed above is read; when delegating, the engine
                // ignores it and reads mono's VAR/LEG position instead. lane 0 = VAR, 1 = LEG.
                // SANDS CONSOLIDATION: East owning the VAR/LEG lane (macroOwn > 0.5) ALSO implies
                // Local East — the two flags are unified so taking East ownership of a VAR/LEG
                // lane automatically un-delegates (otherwise the per-voice LOR is written but
                // short-circuited before generation reads it; varlegDelegated is retired).
                // (the two setVarlegLocalEast pushes DELETED 2026-11-30 — the engine no
                //  longer has a VAR/LEG position-delegation flag to push to. Lane OWNERSHIP
                //  still reaches the engine through the normal per-lane path, so a VAR or LEG
                //  lane delegated to Macro still uses Macro's L/O/R values.)

                // Per-voice LANE DIRECTION, from East's bank — same shape as the delegation
                // push above. This is what frees direction from the widget: the editor owns the
                // datum, the manager pushes it module-side, the engine derives.
                //
                // Push ONLY laneDirVPending_, never laneSignV_/laneSignVPending_: advancePlayhead
                // derives the sign for Forward/Reverse and OWNS it for Pendulum/PingPong (flipping
                // at the LOR endpoint). Pushing a sign here would overwrite the bounce-induced flip
                // with laneDirSign(Pendulum)=+1 every pass and the lane would never turn around.
                if (mmOwn) {
                    for (int l = 0; l < dotModular::NUM_STRANDS; ++l) {
                        // MVC: resolve through ownership, UNIFORM across all 7 lanes — Macro owns
                        // → Macro's globalDir; East owns → the voice's own getLaneDir (cached for
                        // reclaim). VAR/LEG are full lanes: they follow Macro IFF their store
                        // ownership flag says so, exactly like every other lane. (The old
                        // `l < POLY_LANES` else-arm — "Lanes 4/5 (VAR/LEG) have no Macro
                        // ownership" — was DEAD CODE: this loop runs l < NUM_STRANDS and
                        // NUM_STRANDS == POLY_LANES == 7, static_asserted in ui/SandsGrid.hpp;
                        // deleted together with its stale comment.)
                        // Resolver step 4: the selection + [0,3] clamp + lround ride
                        // SandsModifierResolver<DirPolicy> — redDot::resolveDirItem —
                        // byte-identical to the old local ternary.
                        // Layer-2 §3 DECIDED — option B (Rodney 2026-10-21): delegated is
                        // the TOPOLOGY answer (owner()==MACRO), not a raw store read;
                        // direction joins warp's semantics ("Direction can't get anything
                        // from a missing module"). Byte-identical in every Macro-attached
                        // state (macroPresent parity verified); the ONE changed state is
                        // no-Macro ∧ store-0, where delegated flips true→false and
                        // direction plays East's own per the 3-case rule (case 1).
                        // getMacroOwn/getGlobalDir take the unified lane order — same as l
                        // (editor == engine == strand) — so l passes through directly.
                        const bool delegated = (topo.owner(v, l) == dotModular::SandsTopology::Role::MACRO);
                        engine.voiceDirLatch_.stage(v, l, (SequencerEngine::LaneDir)
                            redDot::resolveDirItem(delegated, mmOwn->getLaneDir(v, l), mmOwn->getGlobalDir(l)));
                    }
                }
#if RULE2_DEBUG
                {
                    // Throttled: ~15-line burst (covers all voices once) every ~131k iters.
                    static unsigned long r2c = 0;
                    // LEG store bank = POLY_LANES(5) + 1 = 6 (was the stale pre-QMIX bank 5).
                    const int legBank = dotModular::SandsGrid::POLY_LANES + 1;   // = 6
                    if ((r2c++ & 0x1FFFF) < 15)
                        INFO("[R2 push ] v=%2d legLOR=(%d,%d,%d)",
                            v,
                            (int)std::lround(math::clamp(mmOwn ? mmOwn->getLorBase(slot, legBank, 0) : 16.f, 1.f, (float)dotModular::kLaneLengthMax)),
                            (int)std::lround(math::clamp(mmOwn ? mmOwn->getLorBase(slot, legBank, 1) : 0.f, 0.f, (float)dotModular::kLaneOffsetMax)),
                            (int)std::lround(math::clamp(mmOwn ? mmOwn->getLorBase(slot, legBank, 2) : 0.f, 0.f, (float)dotModular::kLaneOffsetMax)));
                }
#endif
            }

            // Follow-CA spread: when the lane's mode is Follow CA (1), the "own" endpoint is the
            // voice's PRE-REMAP draw (before CA replaced it), not the post-remap. The "leader" is
            // the post-remap value (= src[v]'s material). Anchor V1 (0) = today's behaviour (own =
            // post-remap, leader = V1's post-remap). mmOwn is the Monsoon store (single source of
            // truth for the mode). Without this, follow-CA is a no-op: the remap already replaced
            // own with leader, so spread would blend leader with itself.
            // applyPoly reads the mode from pe.spreadTargetMode[lane] and handles both
            // original + target selection internally. No mmOwn lookup needed here.

            float restInterp = mmOwn ? mmOwn->getSpread(slot, PL::PL_REST) : 0.f;
            if (eastVisual && eastVisual->inputs[cvId(PL::PL_REST,3)].isConnected()) {
                float att = mmOwn ? mmOwn->getMacroAtten(slot, PL::PL_REST*4 + 3) : 0.f;   // PER-VOICE depth
                float cv  = eastVisual->inputs[cvId(PL::PL_REST,3)].getPolyVoltage(v) / 10.f;
                restInterp += cv * att * 2.f;   // ×2 = ±1 span. UNCLAMPED: summed with the Macro blend in
                    // combineSpread, which end-clamps the TOTAL once (per-term clamping
                    // discarded headroom and made East-then-Macro != Macro-then-East).
            }
            restInterp = combineSpread(PL::PL_REST, restInterp);   // owner + Macro-CV blend (spread)
            if (eastVisual) {
                eastVisual->polySpreadEffective[v][PL::PL_REST] = restInterp;
            }
            engine.pe.setPolySpread(v, PL::PL_REST, restInterp);   // Stage 2a: cache for step-rate refresh

            // if (deepEast) {
            //     engine.voices[dotModular::VoiceResolver::slot(v + 1)].restProb = deepEast->params[MonsoonIds::POLY_REST_PARAM_1 + v].getValue();
            // }

            // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
            
            float melodyInterp = mmOwn ? mmOwn->getSpread(slot, PL::PL_MELODY) : 0.f;
            const int melLen = combineLOR(PL::PL_MELODY, 0, PL::PL_MELODY, 0, 1.f, (float)dotModular::kLaneLengthMax);
            const int melOff = combineLOR(PL::PL_MELODY, 1, PL::PL_MELODY, 1, 0.f, (float)dotModular::kLaneOffsetMax);
            const int melRot = combineLOR(PL::PL_MELODY, 2, PL::PL_MELODY, 2, 0.f, (float)std::max(0, melLen - 1));
            splitWriteLane(PL::PL_MELODY, PL::PL_MELODY, melLen, melOff, melRot);
            if (eastVisual && eastVisual->inputs[cvId(PL::PL_MELODY,3)].isConnected()) {
                float att = mmOwn ? mmOwn->getMacroAtten(slot, PL::PL_MELODY*4 + 3) : 0.f;   // PER-VOICE depth
                float cv  = eastVisual->inputs[cvId(PL::PL_MELODY,3)].getPolyVoltage(v) / 10.f;
                melodyInterp += cv * att * 2.f;   // ×2 = ±1 span. UNCLAMPED: summed with the Macro blend in
                    // combineSpread, which end-clamps the TOTAL once (per-term clamping
                    // discarded headroom and made East-then-Macro != Macro-then-East).
            }
            melodyInterp = combineSpread(PL::PL_MELODY, melodyInterp);   // owner + Macro-CV blend (spread)
            if (eastVisual) eastVisual->polySpreadEffective[v][PL::PL_MELODY] = melodyInterp;
            engine.pe.setPolySpread(v, PL::PL_MELODY, melodyInterp);   // Stage 2a: cache for step-rate refresh

            // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
            
            // if (deepEast) {
            //     engine.polyLenERef(v, 1) = (int)deepEast->params[melodyBase].getValue();
            //     engine.polyOffERef(v, 1) = (int)deepEast->params[melodyBase + 1].getValue();
            //     engine.polyRotERef(v, 1) = (int)deepEast->params[melodyBase + 2].getValue();
            // }
            
            const int octLen = combineLOR(PL::PL_OCTAVE, 0, PL::PL_OCTAVE, 0, 1.f, (float)dotModular::kLaneLengthMax);
            const int octOff = combineLOR(PL::PL_OCTAVE, 1, PL::PL_OCTAVE, 1, 0.f, (float)dotModular::kLaneOffsetMax);
            const int octRot = combineLOR(PL::PL_OCTAVE, 2, PL::PL_OCTAVE, 2, 0.f, (float)std::max(0, octLen - 1));
            splitWriteLane(PL::PL_OCTAVE, PL::PL_OCTAVE, octLen, octOff, octRot);

            float octaveInterp = mmOwn ? mmOwn->getSpread(slot, PL::PL_OCTAVE) : 0.f;
            if (eastVisual && eastVisual->inputs[cvId(PL::PL_OCTAVE,3)].isConnected()) {
                float att = mmOwn ? mmOwn->getMacroAtten(slot, PL::PL_OCTAVE*4 + 3) : 0.f;   // PER-VOICE depth
                float cv  = eastVisual->inputs[cvId(PL::PL_OCTAVE,3)].getPolyVoltage(v) / 10.f;
                octaveInterp += cv * att * 2.f;   // ×2 = ±1 span. UNCLAMPED: summed with the Macro blend in
                    // combineSpread, which end-clamps the TOTAL once (per-term clamping
                    // discarded headroom and made East-then-Macro != Macro-then-East).
            }
            octaveInterp = combineSpread(PL::PL_OCTAVE, octaveInterp);   // owner + Macro-CV blend (spread)
            if (eastVisual) eastVisual->polySpreadEffective[v][PL::PL_OCTAVE] = octaveInterp;
            engine.pe.setPolySpread(v, PL::PL_OCTAVE, octaveInterp);   // Stage 2a: cache for step-rate refresh

            // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
            
            // ACCENT lane (3): per-voice base L/O/R from POLY_ACCENT_VOICE_* (default identity:
            // LEN 16). Now routed through combineLOR like REST/MEL/OCT so accent gets the owner
            // switch + Macro base + per-voice SEND blend (previously it read its base params
            // directly and bypassed combineLOR, so the accent send did nothing while the other
            // three lanes worked).
            {
                const int accLen = combineLOR(PL::PL_ACCENT, 0, PL::PL_ACCENT, 0, 1.f, (float)dotModular::kLaneLengthMax);
                const int accOff = combineLOR(PL::PL_ACCENT, 1, PL::PL_ACCENT, 1, 0.f, (float)dotModular::kLaneOffsetMax);
                const int accRot = combineLOR(PL::PL_ACCENT, 2, PL::PL_ACCENT, 2, 0.f, (float)std::max(0, accLen - 1));
                splitWriteLane(PL::PL_ACCENT, PL::PL_ACCENT, accLen, accOff, accRot);
                float accentInterp = math::clamp(mmOwn ? mmOwn->getSpread(slot, PL::PL_ACCENT) : 0.f, -1.f, 1.f);
                // Accent spread CV (cvId(PL_ACCENT,3)) — was missing, so accent spread
                // only responded to the manual knob, never to modulation. Mirror the
                // REST/MEL/OCT path: add CV×atten, then combineSpread (owner + Macro blend).
                if (eastVisual && eastVisual->inputs[cvId(PL::PL_ACCENT,3)].isConnected()) {
                    float att = mmOwn ? mmOwn->getMacroAtten(slot, PL::PL_ACCENT*4 + 3) : 0.f;   // PER-VOICE depth
                    float cv  = eastVisual->inputs[cvId(PL::PL_ACCENT,3)].getPolyVoltage(v) / 10.f;
                    accentInterp += cv * att * 2.f;   // ×2 = ±1 span. UNCLAMPED: summed with the Macro blend in
                    // combineSpread, which end-clamps the TOTAL once (per-term clamping
                    // discarded headroom and made East-then-Macro != Macro-then-East).
                }
                accentInterp = combineSpread(PL::PL_ACCENT, accentInterp);   // owner + Macro-CV blend (spread)
                if (eastVisual) eastVisual->polySpreadEffective[v][PL::PL_ACCENT] = accentInterp;   // accent spread → editor display
                engine.pe.setPolySpread(v, PL::PL_ACCENT, accentInterp);   // Stage 2a: cache for step-rate refresh

                // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
            }

            // QMIX lane (PL_QMIX=4): per-voice LOR + spread mirroring REST/MEL/OCT/ACCENT.
            // QMIX is a melody-family value lane, so its spread is on the MELODY axis (Task 4c).
            // LEN/OFF/ROT via combineLOR (same as REST/MEL/OCT/ACC) — previously MISSING, so
            // editing QMIX LOR on poly voices had no effect (the comment claimed a "main
            // POLY_LANES combineLOR loop above" that never existed; each lane was individual).
            {
                const int qmxLen = combineLOR(PL::PL_QMIX, 0, PL::PL_QMIX, 0, 1.f, (float)dotModular::kLaneLengthMax);
                const int qmxOff = combineLOR(PL::PL_QMIX, 1, PL::PL_QMIX, 1, 0.f, (float)dotModular::kLaneOffsetMax);
                const int qmxRot = combineLOR(PL::PL_QMIX, 2, PL::PL_QMIX, 2, 0.f, (float)std::max(0, qmxLen - 1));
                splitWriteLane(PL::PL_QMIX, PL::PL_QMIX, qmxLen, qmxOff, qmxRot);
                float qmixInterp = math::clamp(mmOwn ? mmOwn->getSpread(slot, PL::PL_QMIX) : 0.f, -1.f, 1.f);
                if (eastVisual && eastVisual->inputs[cvId(PL::PL_QMIX,3)].isConnected()) {
                    float att = mmOwn ? mmOwn->getMacroAtten(slot, PL::PL_QMIX*4 + 3) : 0.f;   // PER-VOICE depth
                    float cv  = eastVisual->inputs[cvId(PL::PL_QMIX,3)].getPolyVoltage(v) / 10.f;
                    qmixInterp += cv * att * 2.f;   // ×2 = ±1 span (end-clamped in combineSpread)
                }
                qmixInterp = combineSpread(PL::PL_QMIX, qmixInterp);   // owner + Macro-CV blend (spread)
                if (eastVisual) eastVisual->polySpreadEffective[v][PL::PL_QMIX] = qmixInterp;   // → editor display
                engine.pe.setPolySpread(v, PL::PL_QMIX, qmixInterp);   // Stage 2a: cache for step-rate refresh

                // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
            }

            // ── VAR/LEG (lanes 5/6): per-voice LOR + spread, WITH Macro blend ──────────────
            // LOR WAS MISSING HERE. splitWriteLane was called for exactly five lanes --
            // REST(382), MELODY(525), OCTAVE(548), ACCENT(573), QMIX(601) -- a hand unroll
            // with no VARIATION or LEGATO, so in EAST_PLUS_MACRO a poly voice's VAR/LEG
            // windows never took the ownership-resolved write. Their spread followed the
            // owner (the loop below) while their LOR did not, so a delegated voice showed
            // East's own window on those two lanes and Macro's on the other five -- visible
            // as East and Macro disagreeing on VAR/LEG alone for V2+ while V1 agreed (the
            // mono path at MonsoonSandsManager.cpp:381 already runs POLY_LANES).
            // This is the same unroll that cost QMIX ("previously MISSING, so editing QMIX
            // LOR on poly voices had no effect", :596) and VAR/LEG spread before it ("the
            // two lanes that keep being forgotten", 2026-12-01). Rodney, 2026-12-08: "all
            // the places where variation and legato are still an exception should not be
            // exceptions ... INCLUDING delegation."
            // lint_poly_lane_coverage.py now fails if any PL_* lane loses its write.
            // These lanes carry full per-voice Philox draws (slewedPolyVariation/Legato), so spread
            // is meaningful: applyPoly interpolates each voice's draw toward the mono (V1) anchor.
            // VAR/LEG now go through combineSpread — the SAME owner + Macro blend logic the 5 core
            // lanes use. When delegated to Macro (eastPolyOwner[pv][5/6] == false), combineSpread
            // returns macroBase[lane][3] + macroCVDelta[lane][3] (Macro's knob + CV), so turning
            // Macro's VAR/LEG spread knob reflects on East. When East-owned, the per-voice spread
            // knob + CV form the base, with Macro's send delta blended on top (same as REST/MEL/…).
            // SPR CV jack = cvId(lane,3); depth = getMacroAtten(slot, lane*4+3) — the UNIFIED store
            // VAR/LEG share with the 5 core lanes (sands consolidation Step 3).
            {
                static constexpr std::array<int, 2> VARLEG_LANES = { PL::PL_VARIATION, PL::PL_LEGATO };
                for (int vl = 0; vl < 2; ++vl) {
                    const int lane = VARLEG_LANES[vl];
                    // LOR first, exactly as the QMIX block does it: LEN lands before ROT so
                    // ROT's clamp hi is this lane's own length - 1 (the lanes' rule).
                    const int vlLen = combineLOR(lane, 0, lane, 0, 1.f, (float)dotModular::kLaneLengthMax);
                    const int vlOff = combineLOR(lane, 1, lane, 1, 0.f, (float)dotModular::kLaneOffsetMax);
                    const int vlRot = combineLOR(lane, 2, lane, 2, 0.f, (float)std::max(0, vlLen - 1));
                    splitWriteLane(lane, lane, vlLen, vlOff, vlRot);
                    float interp = math::clamp(mmOwn ? mmOwn->getSpread(slot, lane) : 0.f, -1.f, 1.f);
                    if (eastVisual && eastVisual->inputs[cvId(lane,3)].isConnected()) {
                        float att = mmOwn ? mmOwn->getMacroAtten(slot, lane*4 + 3) : 0.f;   // PER-VOICE SPR depth
                        float cv  = eastVisual->inputs[cvId(lane,3)].getPolyVoltage(v) / 10.f;
                        interp += cv * att * 2.f;   // ×2 = ±1 span. End-clamped in combineSpread.
                    }
                    interp = combineSpread(lane, interp);   // owner + Macro-CV blend (spread) — SAME as REST/MEL/OCT/ACC/QMIX
                    if (eastVisual) eastVisual->polySpreadEffective[v][lane] = interp;
                    engine.pe.setPolySpread(v, lane, interp);   // Stage 2a: cache for step-rate refresh

                    // Stage 2a: removed full-field applyPoly loop — engine refreshes at step advance
                }
            }

            // if (deepEast) {
            //     engine.polyLenERef(v, 2) = (int)deepEast->params[octaveBase].getValue();
            //     engine.polyOffERef(v, 2) = (int)deepEast->params[octaveBase + 1].getValue();
            //     engine.polyRotERef(v, 2) = (int)deepEast->params[octaveBase + 2].getValue();
            // }
        }
        
        // if (deepEast) {
        //     bool scrambleAll = deepEast->params[SCRAMBLE_ALL_PARAM].getValue() > 0.5f ||
        //                       deepEast->inputs[SCRAMBLE_ALL_INPUT].getVoltage() > 1.f;
        //     if (scrambleAll) {
        //         for (int v = 0; v < 7; v++) {
        //             int b = MonsoonIds::POLY_DNA_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //             deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //             b = MonsoonIds::POLY_MELODY_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //             deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //             b = MonsoonIds::POLY_OCTAVE_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //             deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //         }
        //     } else {
        //         for (int v = 0; v < 7; v++) {
        //             if (deepEast->params[SCRAMBLE_VOICE_1 + v].getValue() > 0.5f ||
        //                 deepEast->inputs[SCRAMBLE_VOICE_1_INPUT + v].getVoltage() > 1.f) {
        //                 int b = MonsoonIds::POLY_DNA_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //                 deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //                 b = MonsoonIds::POLY_MELODY_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //                 deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //                 b = MonsoonIds::POLY_OCTAVE_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(random::uniform() * 15.f + 1.f);
        //                 deepEast->params[b+1].setValue(random::uniform() * 15.f);
        //             }
        //         }
        //     }
            
        //     bool resetAllE = deepEast->params[RESET_ALL_PARAM].getValue() > 0.5f ||
        //                     deepEast->inputs[RESET_ALL_INPUT].getVoltage() > 1.f;
        //     if (resetAllE) {
        //         for (int v = 0; v < 7; v++) {
        //             int b = MonsoonIds::POLY_DNA_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //             b = MonsoonIds::POLY_MELODY_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //             b = MonsoonIds::POLY_OCTAVE_VOICE_1_LEN + v * 3;
        //             deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //         }
        //     } else {
        //         for (int v = 0; v < 7; v++) {
        //             if (deepEast->params[RESET_VOICE_1 + v].getValue() > 0.5f ||
        //                 deepEast->inputs[RESET_VOICE_1_INPUT + v].getVoltage() > 1.f) {
        //                 int b = MonsoonIds::POLY_DNA_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //                 b = MonsoonIds::POLY_MELODY_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //                 b = MonsoonIds::POLY_OCTAVE_VOICE_1_LEN + v * 3;
        //                 deepEast->params[b].setValue(16.f); deepEast->params[b+1].setValue(0.f); deepEast->params[b+2].setValue(0.f);
        //             }
        //         }
        //     }
        // }
    }
    // ── RATE MANAGER (CC_PROMPT_RATE_MANAGER_START, Stage 0 / S0b) ─────────────────
    // The MACRO-ONLY poly path (no East visual) WAS HERE — it is now the FIRST
    // Control-rate producer (macroPopulationProduce_ below), declared once via
    // declareRateProducers() and dispatched by Monsoon::process at this tick position
    // (between lockManager.tick and sync), with a skip-on-unchanged input+produced-cells
    // fingerprint. The measured Macro-only 3% (controlDiv sync 515-578 ns/sample vs 33
    // East+Macro) was this block re-populating 15×7 LOR cells + spread taps
    // unconditionally ~1500×/s. Behaviour-identical: same writes, same order, same
    // liveness gates — verbatim extraction; the guard (macroPopulationActive_) is the
    // else-if reachability recomputed.
}

// ── RATE MANAGER (Stage 0) ─────────────────────────────────────────────────────
// The topology build sync's head used inline; shared with the producer so the two can
// never drift. STEP 3: single-authority config classification (presence-only — enough
// for the solo/none write guards; per-lane ownership inputs are filled in later steps
// when the combination guards migrate). See docs/design/SANDS_TOPOLOGY_RESOLVER_PLAN.md.
dotModular::SandsTopology MonsoonExpanderManager::buildTopology_(const SequencerEngine& engine) const {
    dotModular::SandsTopology::Inputs topoIn;
    fillPresence(topoIn, engine.numPolyVoices);   // single presence authority
    // STEP 5b: populate per-voice East ownership so the topology can drive the POLY write
    // guards (not just presence/V1). Source is East's persistent ownerId (engine-ordered)
    // and monoOwnerId; converted to editor lane so topo speaks editor lane (decision 1).
    // The full lane complement, editor order (MEL/OCT/QMIX/REST/ACC/VAR/LEG).
    if (cachedEastSandsVisual) {
        Monsoon* mmTopo = owner;   // back-pointer (set in Monsoon::process)
        // CC_PROMPT_07 → layer-2 (ZAI_PROMPT_delegation_decision.md §2A): the ONE
        // store→topo fill is SandsTopology::Inputs::fillOwnersFromStore — the hand-written
        // lambda is gone so the two topologies can never drift (that drift left the warp
        // delegation matrix at its struct defaults). voiceSlot rows throughout: v=0 → V1,
        // 1..15 → V2..V16 (the old loop stopped at effPolyVoices; the store holds all 16
        // rows and owner() is only queried for live voices, so filling 1..15 is a safe
        // superset). The old noMacro guard's effect lives on as the helper's !macroPresent
        // term: no Macro attached ⇒ East is the sole owner of V1 and everything (without
        // that term V1's spread knob locked inert and its bars fell to engine.spreadE).
        // The helper takes the boolean store directly (editor.eastOwns) — the
        // boolean-model migration (Rodney, 2026-10-22) removed the float `> 0.5f` and
        // with it the last threshold between the store and the topology. The helper
        // still cannot include Monsoon and no longer needs any of its values: plain
        // bool*, which is exactly what keeps it rig-testable (test_ownership_flip).
        // owner (mmTopo) is non-null here by construction: Monsoon.cpp sets
        // expanderManager.owner = this immediately before sync() (verified at brief
        // execution) — the old lambda's `mmTopo &&` term guarded a null that cannot be.
        topoIn.fillOwnersFromStore(mmTopo->editor.eastOwns, /*eastPresent=*/true,
                                   /*macroPresent=*/cachedMacroSandsVisual != nullptr);
        // (UAS 2026-11-30) the two SINGLETON elements — the voice lane and the mask —
        // alongside the 7 probability lanes. Without this, owner(voice, Element) and
        // timeOwner(voice, Element) answer those two from the Inputs struct defaults
        // (all-false = Macro-owned) instead of the live stores.
        topoIn.fillSingletonOwnersFromStore(mmTopo->editor.voiceLorLocalEast,
                                            mmTopo->editor.maskLocalEastMask, /*eastPresent=*/true,
                                            /*macroPresent=*/cachedMacroSandsVisual != nullptr);
    }
    return dotModular::SandsTopology::build(topoIn);
}

// The else-if reachability guard, recomputed. sync's chain is
//   if (eastLOR && (straits || eastVisual) && polyBaseActive) { East }
//   else if (cachedMacroSandsVisual && polyBaseActive)          { Macro-only }
// with eastLOR == eastVisual, so the Macro-only branch is reachable iff
//   macroVis && polyBaseActive && !(eastVisual && straits && polyBaseActive).
// The produce must be INERT exactly when the chain would NOT reach it (the East
// branch owns the cells then). All guard inputs are fingerprint fields too.
bool MonsoonExpanderManager::macroPopulationActive_(const SequencerEngine& engine) const {
    const bool straits = cachedPolyVoiceExpander != nullptr;
    const bool eastVisual = cachedEastSandsVisual != nullptr;
    const bool polyBaseActive = straits && engine.numPolyVoices >= 1;
    return cachedMacroSandsVisual != nullptr && polyBaseActive && !(eastVisual && straits);
}

// D17 compare-in-place halves (the byte-image macroPopulationFingerprint_ is DELETED —
// deletion is the enforcement). The compare's field walk is the capture's MIRROR: same
// fields, same order, adjacent functions. The pointer words are compared FIRST so a
// presence flip short-circuits the walk; when a pointer is null the capture stored
// zeros for its region (the img{} zero-init below) and the compare skips the region —
// the same information the byte image carried, read without building it. The compare
// is what runs EVERY control tick now (previously: the full image build + copy +
// compare); the early-out matters most here — 315 polyLOR reads + 75 tap reads sit
// behind the first fields.
bool MonsoonExpanderManager::macroPopulationCompare_(const SequencerEngine& engine) const {
    using PL = SequencerEngine;
    const PopulationSig& sig = popSig_;
    if ((uint64_t)(uintptr_t)cachedMacroSandsVisual    != sig.macroVis)    return true;
    if ((uint64_t)(uintptr_t)cachedEastSandsVisual     != sig.eastVisual)  return true;
    if ((uint64_t)(uintptr_t)cachedPolyVoiceExpander   != sig.straits)     return true;
    const bool polyBaseActive = (cachedPolyVoiceExpander != nullptr) && (engine.numPolyVoices >= 1);
    if ((int32_t)(polyBaseActive ? math::clamp(engine.numPolyVoices, 0, 15) : 0) != sig.effPolyVoices) return true;
    { const uint8_t l = engine.locked ? 1 : 0;      if (l != sig.locked) return true; }
    if (engine.scopeLiveMask != sig.scopeLiveMask) return true;
    if (const auto* macroVis = cachedMacroSandsVisual) {
        if (std::memcmp(macroVis->macroBase.data(), sig.macroBase.data(), sizeof sig.macroBase) != 0) return true;
        for (int l = 0; l < 7; ++l) {
            { const float v = macroVis->macroPreDelta[l][3];  if (std::memcmp(&v, &sig.preD3[l], sizeof v) != 0) return true; }
            { const float v = macroVis->macroPostDelta[l][3]; if (std::memcmp(&v, &sig.postD3[l], sizeof v) != 0) return true; }
        }
        // const_cast: the memo's signature takes Module* (a read-only resolve here;
        // the compare must not mutate anything — memcmp inputs only).
        if (const Monsoon* mmV = redDot::lookupMonsoon(const_cast<redDot::MacroTierSurface*>(macroVis)->asModule())) {
            for (int v = 1; v <= 15; ++v)
                for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
                    const float t = mmV->getMacroTap(v, lane, 1);
                    if (std::memcmp(&t, &sig.tapPost[v - 1][lane], sizeof t) != 0) return true;
                }
        } else {
            // The null-host default the capture stores (the 1.f fill).
            for (int v = 1; v <= 15; ++v)
                for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
                    const float t = 1.f;
                    if (std::memcmp(&t, &sig.tapPost[v - 1][lane], sizeof t) != 0) return true;
                }
        }
    }
    for (int v = 1; v <= 15; ++v) {
        const auto vs = dotModular::VoiceResolver::slot(v + 1);
        for (int lane = 0; lane < 7; ++lane) {
            const auto lid = dotModular::LaneId{lane};
            if (engine.polyLenE(vs, lid) != sig.polyLOR[v - 1][lane][0]) return true;
            if (engine.polyOffE(vs, lid) != sig.polyLOR[v - 1][lane][1]) return true;
            if (engine.polyRotE(vs, lid) != sig.polyLOR[v - 1][lane][2]) return true;
        }
        for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
            const float s = engine.pe.cachedPolySpread[v][lane];
            if (std::memcmp(&s, &sig.cachedSpread[v - 1][lane], sizeof s) != 0) return true;
        }
    }
    // Per-call (NOT static — a static local would freeze the first engine's array
    // addresses; the audit's Finding-C rule). 5 pointers of stack, negligible.
    for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
        if (std::memcmp(engine.pe.random_[0][lane].data(), sig.monoFinals[lane].data(),
                        sizeof sig.monoFinals[lane]) != 0) return true;
    for (int s = 0; s < 7; ++s)
        for (int i = 0; i < 3; ++i)
            if (engine.lor(s, i) != sig.strandLOR[s][i]) return true;
    if ((uint8_t)(engine.pe.cachedSpreadLiveR ? 1 : 0)        != sig.liveR)        return true;
    if ((uint8_t)(engine.pe.cachedSpreadLiveM ? 1 : 0)        != sig.liveM)        return true;
    if ((uint8_t)(engine.pe.cachedSpreadLiveQ ? 1 : 0)        != sig.liveQ)        return true;
    if ((uint8_t)(engine.pe.cachedSpreadInitialized ? 1 : 0)  != sig.spreadInited) return true;
    return false;
}

// The capture: the old fingerprint body verbatim, landing in popSig_ instead of dst
// (runs only after a produce — the rare path; the img{} zero-init keeps the
// null-presence regions at zero, exactly as the byte image had them).
void MonsoonExpanderManager::macroPopulationCapture_(const SequencerEngine& engine) {
    using PL = SequencerEngine;
    PopulationSig img{};
    img.macroVis   = (uint64_t)(uintptr_t)cachedMacroSandsVisual;
    img.eastVisual = (uint64_t)(uintptr_t)cachedEastSandsVisual;
    img.straits    = (uint64_t)(uintptr_t)cachedPolyVoiceExpander;
    const bool polyBaseActive = (cachedPolyVoiceExpander != nullptr) && (engine.numPolyVoices >= 1);
    img.effPolyVoices = polyBaseActive ? math::clamp(engine.numPolyVoices, 0, 15) : 0;
    img.locked        = engine.locked ? 1 : 0;
    img.scopeLiveMask = engine.scopeLiveMask;
    if (const auto* macroVis = cachedMacroSandsVisual) {
        std::memcpy(img.macroBase.data(), macroVis->macroBase.data(), sizeof img.macroBase);
        for (int l = 0; l < 7; ++l) {
            img.preD3[l]  = macroVis->macroPreDelta[l][3];
            img.postD3[l] = macroVis->macroPostDelta[l][3];
        }
        for (int v = 1; v <= 15; ++v)
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                img.tapPost[v - 1][lane] = 1.f;   // the null-host default the produce uses
        // const_cast: the memo's signature takes Module* (a read-only resolve here;
        // the capture must not mutate anything — memcmp inputs only).
        if (const Monsoon* mmV = redDot::lookupMonsoon(const_cast<redDot::MacroTierSurface*>(macroVis)->asModule()))
            for (int v = 1; v <= 15; ++v)
                for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
                    img.tapPost[v - 1][lane] = mmV->getMacroTap(v, lane, 1);
    }
    for (int v = 1; v <= 15; ++v) {
        const auto vs = dotModular::VoiceResolver::slot(v + 1);
        for (int lane = 0; lane < 7; ++lane) {
            const auto lid = dotModular::LaneId{lane};
            img.polyLOR[v - 1][lane][0] = engine.polyLenE(vs, lid);
            img.polyLOR[v - 1][lane][1] = engine.polyOffE(vs, lid);
            img.polyLOR[v - 1][lane][2] = engine.polyRotE(vs, lid);
        }
        for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
            img.cachedSpread[v - 1][lane] = engine.pe.cachedPolySpread[v][lane];
    }
    for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane)
        std::memcpy(img.monoFinals[lane].data(), engine.pe.random_[0][lane].data(), 16 * sizeof(float));
    for (int s = 0; s < 7; ++s) {
        img.strandLOR[s][0] = engine.lor(s, 0);
        img.strandLOR[s][1] = engine.lor(s, 1);
        img.strandLOR[s][2] = engine.lor(s, 2);
    }
    img.liveR       = engine.pe.cachedSpreadLiveR ? 1 : 0;
    img.liveM       = engine.pe.cachedSpreadLiveM ? 1 : 0;
    img.liveQ       = engine.pe.cachedSpreadLiveQ ? 1 : 0;
    img.spreadInited = engine.pe.cachedSpreadInitialized ? 1 : 0;
    popSig_ = img;
}

// The extracted MACRO-ONLY population — VERBATIM (same writes, same order, same
// liveness gates). Runs only when the manager dispatches Control AND the fingerprint
// changed (inputs OR a foreign write to the produced cells).
void MonsoonExpanderManager::macroPopulationProduce_(SequencerEngine& engine) {
    if (!macroPopulationActive_(engine)) return;
    using PL = SequencerEngine;
    // sync-head locals the block had in scope:
    const bool polyBaseActive = (cachedPolyVoiceExpander != nullptr) && (engine.numPolyVoices >= 1);
    const int  polyOutCap = polyBaseActive ? 15 : 0;
    const int  effPolyVoices = math::clamp(engine.numPolyVoices, 0, polyOutCap);
    const dotModular::SandsTopology topo = buildTopology_(engine);

    // ── PER-VOICE LANE DIRECTION (F4, DIRECTION_COMPOSITION_AUDIT.md) ────
    // The twin of the push in sync's East-gated block, which is the ONLY other writer
    // of voiceDirLatch_. Without it, Macro-only reset every poly lane to Forward at
    // :139 and never pushed anything back, so NO poly lane could reverse, bounce or
    // ping-pong with Macro as the sole Sands visual editor — the symptom Rodney
    // reported 2026-12-16 ("no lane reverses ping pongs or pendulums ... except
    // variation"). It is the same omission this function was extracted to fix for
    // polyLen/Off/Rot and spread; direction was simply left out of it.
    //
    // The precedence is NOT invented here. test_mono_dir_authority pins it for the
    // mono tier — Macro present -> Macro's cell on ALL 7 lanes; else East; else
    // Forward — and resolveDirItem is the same one selection the East branch uses, so
    // the two tiers answer with one law instead of disagreeing about whose datum this
    // is. In this path Macro is the sole editor, so topo.owner reports MACRO and the
    // resolver takes Macro's globalDir; the per-voice arm is still passed for the
    // reclaim case rather than being short-circuited to a constant.
    //
    // Stage ONLY the direction, never the sign: advancePlayhead derives the sign for
    // Forward/Reverse and OWNS it for Pendulum/PingPong, flipping at the LOR endpoint.
    // Pushing a sign here would overwrite the bounce flip every pass and the lane would
    // never turn around (the same note guards the East-branch push).
    if (owner) {
        for (int v = 1; v <= effPolyVoices; ++v) {
            for (int l = 0; l < dotModular::NUM_STRANDS; ++l) {
                const bool delegated =
                    (topo.owner(v, l) == dotModular::SandsTopology::Role::MACRO);
                engine.voiceDirLatch_.stage(v, l, (SequencerEngine::LaneDir)
                    redDot::resolveDirItem(delegated, owner->getLaneDir(v, l),
                                                      owner->getGlobalDir(l)));
            }
        }
    }

    // ── MACRO-ONLY poly path (no East visual) ────────────────────────────
    // When Macro is the sole Sands visual editor, Macro OWNS every lane, so its
    // GLOBAL per-lane values drive all voices (there are no per-voice East params
    // and no ownership split). The East-gated block in sync is the ONLY other writer
    // of engine.polyLen/Off/Rot and the spread-applied polyRhythmRandom — so without
    // this, Macro-only left polyLen at defaults and polyRhythmRandom un-spread
    // (LOR only appeared to work because the WIDGET draws its window from Macro's own
    // params; the engine never saw it). macroBase/macroSendDelta are published by
    // MonsoonSandsManager::processDNA (macroDrivesOutput is true here).
    using namespace StraitsMacroVisualIds;
    auto* macroVis = cachedMacroSandsVisual;
    // Spread scope (LOCK_SCOPE_MENU): PER-AXIS. msR gates rhythm arrays (rhythm/accent), msM the
    // melody arrays (melody/octave), for both the V1 mono finals and the poly voices. The LOR
    // sub-loop inside keeps its OWN per-strand Lor gate (LOR runs under lock; spread does not).
    // Stage 2a: cache spread lock axes for step-rate refresh
    engine.pe.cachedSpreadLiveR = dotModular::LockManager::liveNow(dotModular::Control::Spread, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/false);
    engine.pe.cachedSpreadLiveM = dotModular::LockManager::liveNow(dotModular::Control::Spread, engine.locked, engine.scopeLiveMask, /*melodyAxis=*/true);
    engine.pe.cachedSpreadLiveQ = !engine.locked || (engine.scopeLiveMask & (1u << 13)) != 0;   // == dotModular::SB_SANDS_Q (q-mix own axis)
    engine.pe.cachedSpreadInitialized = true;   // Stage 2a: enable step-rate refresh
    const bool msR = engine.pe.cachedSpreadLiveR;
    const bool msM = engine.pe.cachedSpreadLiveM;
    const bool msQ = engine.pe.cachedSpreadLiveQ;
    if (msR || msM || msQ) {
        // V1 (mono final arrays + mono strand LOR): Macro owns V1 too when it is the
        // sole visual. The hasMonoVisual block (which normally does this) is skipped
        // with no Mono editor, so apply Macro's global LOR/spread to the mono strand
        // here. (engine strand order: REST/MEL/OCT/ACC = macroBase lanes 0/1/2/3.)
        // BUT: when a Mono visual IS present, Mono owns V1 per-lane and
        // MonsoonSandsManager::readStrand already writes the mono strands/finals from
        // Mono's own params (respecting each lane's owner). Writing them here too would
        // clobber Mono's V1 LOR every frame with Macro's global base — the editor's
        // window then never matched the edit values (uneditable-looking V1 in
        // Mono+Macro). So skip the V1/mono-strand writes when Mono is attached; the
        // poly-voice writes below still run (Mono only owns V1, not V2+).
        // STEP 3 migration: this V1/mono-strand sub-block is the MACRO_SOLE case.
        // At this site East-visual is absent (the East branch is an if, this is its
        // else), so "no Mono" here means exactly MACRO_SOLE.
        if (topo.config == dotModular::SandsTopology::Config::MACRO_SOLE) {
            // Macro's OWN value (it has no receiving voice) → the POST endpoint
            // (P9b: identical to the old expression at the default tap 1.0).
            const float spR = math::clamp(macroVis->macroBase[PL::PL_REST][3]   + macroVis->macroPostDelta[PL::PL_REST][3],   -1.f, 1.f);
            const float spM = math::clamp(macroVis->macroBase[PL::PL_MELODY][3] + macroVis->macroPostDelta[PL::PL_MELODY][3], -1.f, 1.f);
            const float spO = math::clamp(macroVis->macroBase[PL::PL_OCTAVE][3] + macroVis->macroPostDelta[PL::PL_OCTAVE][3], -1.f, 1.f);
            const float spA = math::clamp(macroVis->macroBase[PL::PL_ACCENT][3] + macroVis->macroPostDelta[PL::PL_ACCENT][3], -1.f, 1.f);
            const float spQ = math::clamp(macroVis->macroBase[PL::PL_QMIX][3]   + macroVis->macroPostDelta[PL::PL_QMIX][3],   -1.f, 1.f);   // QMIX (Task 4c)
            for (int j = 0; j < 16; ++j) {
                if (msR) {
                    engine.pe.rhythmRandom[j] = redDot::SpreadInterp::applyPoly(engine.pe, PL::PL_REST, 0,   j, spR);
                    engine.pe.accentRandom[j] = redDot::SpreadInterp::applyPoly(engine.pe, PL::PL_ACCENT, 0, j, spA);
                }
                if (msM) {
                    engine.pe.melodyRandom[j] = redDot::SpreadInterp::applyPoly(engine.pe, PL::PL_MELODY, 0, j, spM);
                    engine.pe.octaveRandom[j] = redDot::SpreadInterp::applyPoly(engine.pe, PL::PL_OCTAVE, 0, j, spO);
                }
                if (msQ) {
                    engine.pe.qmixRandom[j]   = redDot::SpreadInterp::applyPoly(engine.pe, PL::PL_QMIX, 0,   j, spQ);   // QMIX own axis (SB_SANDS_Q)
                }
            }
            // Warp mirror (CC_PROMPT_03): the mono writes above — refresh row 0's
            // mirror cells (voice scope). The poly rows below only cache spread
            // values; their random_ cells refresh at step rate (cell scope).
            engine.pe.rebuildWarpMirrorVoice(0);
            // Mono strand LOR from Macro globals. LANE INDEX == STRAND INDEX — the identity
            // law stated at LaneMapping.hpp ("editor lane == strand index"), which the strand
            // renumber (RHYTHM 2→3, ACCENT 3→4, VARIATION 4→5, LEGATO 5→6) exists to make true.
            // There was a STRND[7] lookup here holding the PRE-renumber order
            // {RHYTHM, MELODY, OCTAVE, ACCENT, QMIX, VARIATION, LEGATO} = {3,0,1,4,2,5,6},
            // indexed by a PL_* lane. Five of the seven entries were wrong, so every Macro-
            // authored window, rotation and direction for MELODY/OCTAVE/QMIX/REST/ACCENT
            // landed on another lane's strand; VARIATION and LEGATO were the only fixed
            // points, which is exactly how it presented in Rack ("only variation reverses").
            // SANDS CONSOLIDATION Step 1 widened that table 5→7 and appended the two new
            // entries in the NEW order while leaving the first five in the old one, which is
            // why those two worked. test_lane_strand_identity pins the law; the lint forbids
            // any lane->strand table from coming back.
            for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
                // SCOPE (LOCK_SCOPE_MENU): per-strand — MELODY/OCTAVE = melody axis; QMIX = its OWN
                // axis (SB_SANDS_Q); else rhythm.
                const bool lorMelAxis = (lane == SequencerEngine::PL_MELODY || lane == SequencerEngine::PL_OCTAVE);
                const bool lorLive = (lane == SequencerEngine::PL_QMIX)
                    ? (!engine.locked || (engine.scopeLiveMask & (1u << 13)) != 0)   // == dotModular::SB_SANDS_Q
                    : dotModular::LockManager::liveNow(dotModular::Control::Lor, engine.locked, engine.scopeLiveMask, lorMelAxis);
                if (lorLive)   // LOR LATCH: skip re-push under lock
                engine.setStrand(StrandWriter::MACRO, lane,
                                 (int)std::round(macroVis->macroBase[lane][0]),
                                 (int)std::round(macroVis->macroBase[lane][1]),
                                 (int)std::round(macroVis->macroBase[lane][2]));
            }
        }
        // voiceSlot loop (1..effPolyVoices = V2..V16). Slot 0 is V1, whose
        // strands the MACRO_SOLE mono block above already writes; the old
        // 0-based loop clobbered V1's store slot with the globals AND
        // dropped V16 (slot 15).
        // PERF (perf round 2): the host walk below is loop-invariant — hoisted out
        // of the per-voice loop (was up to 15 dynamic_cast chain walks per control
        // tick). BIT-IDENTICAL: same pure function, same argument, and the chain
        // cannot change within one tick (Rack rewrites expander pointers
        // between process() calls, never during one). LOOKUP AUTHORITY: the
        // memoized lookupMonsoon — one walk per generation, not per tick.
        // LINT-OK(macro-surface): macroVis cannot be null here. This sits inside the
        // `topo.config == SandsTopology::Config::MACRO_SOLE` branch, and MACRO_SOLE means the
        // Macro visual IS the sole tier surface. The unconditional macroBase reads at the top
        // of that branch would fault first if it ever were. Stated rather than left implicit
        // because asModule() is pure virtual and a null call is an immediate segfault.
        auto* mmV = redDot::lookupMonsoon(macroVis->asModule());
        for (int v = 1; v <= effPolyVoices; ++v) {
            // Global LOR per lane (Macro owns → no per-voice/ownership branch).
            // macroBase[lane][item]: item 0=LEN 1=OFF 2=ROT, engine-lane indexed.
            for (int lane = 0; lane < PL::PL_LANES; ++lane) {
                // F+G: the delegated-poly push takes the named bounds — LEN clamped to
                // the lane length max, OFF/ROT normalised on the RING (setStrand's own
                // law; was the literal 16 — the same fold-to-0..15 snap for Macro-authored
                // 16..31 starts).
                engine.polyLenERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{lane}) = (int)math::clamp(std::round(macroVis->macroBase[lane][0]), 1.f, (float)dotModular::kLaneLengthMax);
                engine.polyOffERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{lane}) = ((int)std::round(macroVis->macroBase[lane][1]) % dotModular::kMaskRing + dotModular::kMaskRing) % dotModular::kMaskRing;
                engine.polyRotERef(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{lane}) = ((int)std::round(macroVis->macroBase[lane][2]) % dotModular::kMaskRing + dotModular::kMaskRing) % dotModular::kMaskRing;
            }
            // Global spread per lane → spread-applied final arrays for this voice.
            // P9b: each voice v selects its OWN tap between the published endpoints
            // (this loop is per-voice — v is a receiving voice tracking Macro, so the
            // ceding-voice rule applies, not the Macro-display rule).
            // VAR/LEG equal footing (Rodney, 2026-12-01): this was a five-lane unroll, so
            // in MACRO_SOLE the poly voices' VARIATION and LEGATO spread came from a cell
            // no publisher wrote and was applied as amount 0, while V1 got both. The tap
            // and the base are lane-generic, so the unroll bought nothing and cost the two
            // lanes that keep being forgotten. Stage 2a: cached for step-rate refresh.
            for (int lane = 0; lane < PL::PL_LANES; ++lane) {
                const float tap = (mmV ? mmV->getMacroTap(v, lane, 1) : 1.f);
                const float sp  = math::clamp(macroVis->macroBase[lane][3]
                                                  + macroVis->tappedDelta(tap, lane, 3),
                                              -1.f, 1.f);
                engine.pe.setPolySpread(v, lane, sp);
            }
        }
    }
}

// Declared ONCE (Monsoon's ctor). The lambdas capture the OWNER (Monsoon outlives its
// member managers) — the engine is ownerMon.engine. Dispatch position: Monsoon::process,
// between lockManager.tick and expanderManager.sync (the block's old tick position).
void MonsoonExpanderManager::declareRateProducers(redDot::RateManager& rm, Monsoon& ownerMon) {
    rm.declareProducer(
        redDot::Rate::Control,
        [this, &ownerMon]() -> bool { return macroPopulationCompare_(ownerMon.engine); },
        [this, &ownerMon]()           { macroPopulationCapture_(ownerMon.engine); },
        [this, &ownerMon]()           { macroPopulationProduce_(ownerMon.engine); });
}