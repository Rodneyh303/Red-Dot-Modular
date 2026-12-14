// SandsDistributionExpander — widget + models (the module struct lives in the
// header; see there for the spec mapping and the role/snapping design notes).
#include "SandsDistributionExpander.hpp"

#include <cmath>

#include "ui/SvgPanelKit.hpp"        // Compose<ShapeQuery, Bind, Reload> + loadPanel/findNamed
#include "ui/SandsDistributionBuild.hpp"  // buildSandsDistributionControls — the shared control grid
#include "ui/StoreBound.hpp"         // bindStoreKnob (the de-param law)
#include "ui/Controls.hpp"           // Tag_Grey_Trim_Bar (the popup's knob face)
#include "ui/StraitsSeamFiller.hpp"  // the family seam (spec: StraitsSeamFiller-style continuity)
#include "ui/DexpFocusButton.hpp"  // the lane-focus dot (moved out so the band can re-host it)
#include "ui/ConnectMark.hpp"        // the connect mark (its own next-hop)
#include "ui/WarpCurvePopup.hpp"     // paramValue/withParam/warpParamSpec/distFromWarp/WarpStagesView
#include "ui/WarpCurveEditorBuild.hpp"  // buildWarpCurveEditor — the ONE WarpCurveEditor construction
#include "ui/SandsEditorFeed.hpp"       // feedDistributionEditor + distCurF/Stages/W — the SHARED feed
#include "ui/DistributionCurveWidget.hpp"  // the permanent editor (the enlarged popup editor)
#include "ui/MonsoonDiscovery.hpp"   // isSuiteChainModel (the hop set)
#include "dsp/VoiceResolver.hpp"     // the shared voice selection (read, never owned)
#include "dsp/WarpStages.hpp"        // kTiltMax / kAtomMassMax / kAtomLevelDefault

using namespace rack;

// ── module impl ───────────────────────────────────────────────────────────────

bool SandsDistributionExpander::isFamilyModel(const rack::Model* m) {
    // The Sands subpanel family (hop-through for the role walk and the left-link
    // check; the Macro send subpanel JOINS as promised — a Distribution expander
    // seated right of the send subpanel ([Macro][Send][Dist]) walks LEFT through
    // it to find the Macro visual, and the seams/marks read the whole run).
    // The PHASE DIST subpanel joins the same way (CC_PROMPT_PHASE_DISTORTION_PANEL
    // TASK 1 — it seats beside the family and edits this expander's store).
    return m == modelStraitsSandsMacroVisual
        || m == modelStraitsEastSandsVisual
        || m == modelSandsDistributionExpander
        || m == modelSandsMacroSendSubpanel
        || m == modelSandsPhaseDistSubpanel;
}

bool SandsDistributionExpander::resolveMacroRole() {
    // Memoized by the topology epoch (ModuleLookupCore): the walk runs once per
    // adjacency event, never per-sample (the L5 law). Macro must be CLAIMED —
    // a foreign boundary or a bare chain resolves PER-VOICE (the safe default).
    return redDot::lookupMemoizedT(this, 0, [](SandsDistributionExpander* self, int) -> bool {
        namespace R = SandsDistributionRole;   // a NAMESPACE alias — `using R = <ns>` is ill-formed
        const R::Host h = R::resolve(
            self->leftExpander.module,
            [](rack::Module* m) { return m ? m->leftExpander.module : nullptr; },
            [](rack::Module* m) -> R::Host {
                if (!m || !m->model) return R::Host::NONE;
                if (m->model == modelStraitsSandsMacroVisual) return R::Host::MACRO;
                if (m->model == modelStraitsEastSandsVisual)  return R::Host::EAST;
                return R::Host::NONE;
            },
            [](rack::Module* m) { return m && redDot::isSuiteChainModel(m->model); });
        return h == R::Host::MACRO;
    });
}

void SandsDistributionExpander::process(const ProcessArgs&) {
    // NO GATE HERE, deliberately. The divider only FEEDS the Control tier; the manager decides
    // when the publish runs (see the note at controlDiv_ in the header, and
    // CC_PROMPT_RATE_MANAGER_SPEC.md: "there is NO public 'compute now' and NO raw divider").
    rateManager.advance(redDot::Rate::Control, controlDiv_.process());
    rateManager.dispatch(redDot::Rate::Control);

    // The heartbeat is NOT part of the producer, and that is load-bearing: a producer only runs
    // when its fingerprint MOVED, so a steady CV would never run it -- and a frozen heartbeat is
    // exactly what Monsoon's watchdog reads as "this publisher died", which would then clear a
    // perfectly live plane after 0.5 s. Liveness is a property of the TICK, not of the inputs, so
    // it rides ticked() instead.
    if (rateManager.ticked(redDot::Rate::Control)) {
        if (Monsoon* m = redDot::lookupMonsoon(this))
            ++m->editor.warp.distPublishSeq[macroRole.load(std::memory_order_relaxed) ? 0 : 1];
    }
}

// compare(): did any input the produce reads move? EARLY-OUT on the first one that did.
// The test is kPubEps against the SAME shadow the produce publishes from (lastGlob_/lastOwn_),
// so this returns false for exactly the changes the produce would have discarded -- sub-eps
// jitter never reaches the produce at all. The manager gates this on everRan, so the first run
// always happens and the shadow is always valid here.
// NOTE (Rodney, 2026-12-12): none of the distribution mod jacks have attenuverters yet. When
// they land, mind which side of this compare they sit on, because the last two bugs in this
// producer were both a missing input -- the selected voice, then delegation. An input the
// produce reads and the compare does not means the producer never wakes: turn the knob with a
// static CV and nothing happens until the CV next moves.
//
// Two shapes, and the second avoids this file entirely:
//   (a) attenuate HERE, before the kPubEps test. Then the attenuverter is an input and needs a
//       shadow in this function, exactly like lastDelegated_ below.
//   (b) follow distSend, which is already a per-voice scaler of the Macro-sent deltas read by
//       foldDistDeltas at FOLD time: store the raw CV, keep the depth in its own plane, and let
//       the knob setter call requestWarpRebuildVoiceLane itself (Monsoon.hpp documents that
//       pairing). The planes then keep meaning "the CV" and the knobs "how much", and this
//       producer needs no new input at all.
// (b) is the established pattern in this family and the safer default.
bool SandsDistributionExpander::publishCompare_() {
    namespace ID = SandsDistributionIds;
    const bool macro = resolveMacroRole();                     // memoized by the topology epoch
    if (macro != macroRole.load(std::memory_order_relaxed)) return true;   // role flip

    Monsoon* m = redDot::lookupMonsoon(this);
    if (!m) return false;                                      // isolated: nothing to publish into

    // The per-voice publish targets the SHARED-SELECTED voice, so a voice switch is an input
    // change even when every jack is still -- without this its zero-and-rebuild would not fire.
    if (!macro && m->engine.pe.displayedVoice().v != lastOwnSlot_) return true;

    // A delegation flip is an input change on its own (see lastDelegated_ in the header).
    if (!macro) {
        const int slot = m->engine.pe.displayedVoice().v;
        for (int l = 0; l < ID::LANES; ++l)
            if (m->engine.pe.warpDelegated(slot, l) != lastDelegated_[l]) return true;
    }

    // Explicit pointer, not `const auto&`: the ternary decays both arrays to
    // float(*)[PARAMS_PER_LANE], so a reference would bind to a temporary pointer. Correct
    // either way, but the pointer says what it is.
    const float (*shadow)[ID::PARAMS_PER_LANE] = macro ? lastGlob_ : lastOwn_;
    for (int l = 0; l < ID::LANES; ++l)
        for (int p = 0; p < ID::PARAMS_PER_LANE; ++p) {
            const int   id = ID::modInputId(l, p);
            const float d  = inputs[id].isConnected() ? inputs[id].getVoltage() * 0.1f : 0.f;
            if (std::fabs(d - shadow[l][p]) > kPubEps) return true;
        }
    return false;
}

// capture(): nothing to store. The produce IS the capture here -- publishMacroSends/
// publishOwnMods write lastGlob_/lastOwn_ for exactly the params they published, macroRole for
// the role and lastOwnSlot_ for the slot, which is every field compare() reads. Re-storing them
// would mean a second scan of the 56 jacks per change for no gain, and writing the shadow for
// params the produce did NOT publish would be WRONG: a CV drifting slower than kPubEps per tick
// would have its drift absorbed each tick and would never accumulate past the threshold, so it
// would never publish at all.
void SandsDistributionExpander::publishCapture_() {}

// The work. Identical to what process() used to do inline, moved behind the declaration.
void SandsDistributionExpander::publishProduce_() {
    // The role is a TOPOLOGY answer — event-driven via the epoch memo above.
    const bool macro    = resolveMacroRole();
    const bool wasMacro = macroRole.load(std::memory_order_relaxed);
    macroRole.store(macro, std::memory_order_relaxed);
    Monsoon* m = redDot::lookupMonsoon(this);
    if (!m) {
        // Isolated from the suite (dragged away / host gone): nothing to publish
        // into — the heartbeat freezes and Monsoon's watchdog drops whatever this
        // expander last published. Nothing latches, including isolation.
        return;
    }

    // Role flip (drag between hosts / host vanished): drop the plane this expander
    // stops owning and reset the publish bookkeeping — nothing stale crosses the
    // flip (rare event; the wide mirror rebuild inside the clear is fine).
    if (macro != wasMacro) {
        if (wasMacro) m->clearDistGlobalDeltas();
        else          m->clearDistOwnDeltas();
        lastOwnSlot_ = -1;
        for (int l = 0; l < SandsDistributionIds::LANES; ++l)
            for (int p = 0; p < SandsDistributionIds::PARAMS_PER_LANE; ++p) {
                lastGlob_[l][p] = 0.f;
                lastOwn_[l][p]  = 0.f;
            }
    }

    zeroedAny_ = false;
    if (macro) publishMacroSends(m);
    else       publishOwnMods(m);

    // THE FLAG CAN NOW GO FALSE AGAIN. setDistGlobalDelta/setDistOwnDelta only ever set
    // distDeltasActive TRUE ("if (x != 0.f) ... = true"), and the only thing that cleared it
    // was a full clearDist*Deltas() on a role flip or watchdog death. So once any delta had
    // ever been nonzero the flag latched, and every resolveWarpCell in the bank went on
    // calling foldDistDeltas forever -- after the cables were unpatched, after every delta was
    // back to zero. Correct output (the fold early-outs on d == 0), permanently wasted work.
    //
    // Re-evaluating costs one early-out scan of 7*8 + 16*7*8 cells, and only on a publish that
    // actually wrote a zero over something -- cable removal, a delegation change, a voice
    // switch. Steady modulation never reaches it.
    if (zeroedAny_) m->recomputeDistDeltasActive();
}

// ── the CROSS-VOICE publish (Macro host): the jacks' unit deltas land in
// distGlobalDelta — the Macro-sent component every voice receives (delegated
// cells fold it into Macro's default, own cells take it as the send). A changed
// lane rebuilds the FULL lane (the Macro-edit scope can't express "delegated
// AND own") — rebuildWarpMirrorLane, inline on this audio thread.
void SandsDistributionExpander::publishMacroSends(Monsoon* m) {
    namespace ID = SandsDistributionIds;   // a NAMESPACE alias — `using ID = <ns>` is ill-formed
    for (int l = 0; l < ID::LANES; ++l) {
        bool laneDirty = false;
        for (int p = 0; p < ID::PARAMS_PER_LANE; ++p) {
            const int   id = ID::modInputId(l, p);   // one stride: lane * PARAMS_PER_LANE + p
            const float d  = inputs[id].isConnected() ? inputs[id].getVoltage() * 0.1f : 0.f;
            if (std::fabs(d - lastGlob_[l][p]) > kPubEps) {
                if (d == 0.f && lastGlob_[l][p] != 0.f) zeroedAny_ = true;   // see publishProduce_
                m->setDistGlobalDelta(l, p, d);
                lastGlob_[l][p] = d;
                laneDirty = true;
            }
        }
        if (laneDirty) m->engine.pe.rebuildWarpMirrorLane(l);
    }
}

// ── the PER-VOICE publish (East host): the jacks modulate the SHARED-SELECTED
// voice's own rows (distOwnDelta[slot]) — the spec's "read the selected voice
// from the shared state, don't have their own independent voice-select". On a
// voice switch the previously written row is zeroed (and its lanes rebuilt) so
// the mod follows the selection without leaving anything stale behind.
void SandsDistributionExpander::publishOwnMods(Monsoon* m) {
    namespace ID = SandsDistributionIds;   // a NAMESPACE alias — `using ID = <ns>` is ill-formed
    const int slot = m->engine.pe.displayedVoice().v;
    if (slot != lastOwnSlot_) {
        if (lastOwnSlot_ >= 0) {
            for (int l = 0; l < ID::LANES; ++l) {
                bool rowHad = false;
                for (int p = 0; p < ID::PARAMS_PER_LANE; ++p) {
                    if (m->editor.warp.distOwnDelta[lastOwnSlot_][l][p] != 0.f) {
                        m->setDistOwnDelta(lastOwnSlot_, l, p, 0.f);
                        rowHad = true;
                        zeroedAny_ = true;
                    }
                    lastOwn_[l][p] = 0.f;
                }
                if (rowHad) m->engine.pe.rebuildWarpMirrorVoiceLane(lastOwnSlot_, l);
            }
        }
        lastOwnSlot_ = slot;
    }
    for (int l = 0; l < ID::LANES; ++l) {
        bool laneDirty = false;
        // DELEGATED LANES TAKE NOTHING FROM HERE. resolveWarpCell passes the own-delta row as
        // `nullptr` for a delegated cell -- "the own component reaches only the voice's own
        // cells" -- so publishing this lane's jacks would write a value nobody can read and
        // rebuild 32 cells that cannot change. Worse, a nonzero own delta keeps the GLOBAL
        // distDeltasActive flag true, which makes every resolveWarpCell in the bank pay
        // foldDistDeltas for nothing. So skip it, and zero any row left behind by the lane
        // having been owned a moment ago.
        lastDelegated_[l] = m->engine.pe.warpDelegated(slot, l);
        if (lastDelegated_[l]) {
            bool had = false;
            for (int p = 0; p < ID::PARAMS_PER_LANE; ++p) {
                if (m->editor.warp.distOwnDelta[slot][l][p] != 0.f) {
                    m->setDistOwnDelta(slot, l, p, 0.f);
                    had = true;
                }
                lastOwn_[l][p] = 0.f;
            }
            if (had) {
                zeroedAny_ = true;
                m->engine.pe.rebuildWarpMirrorVoiceLane(slot, l);
            }
            continue;
        }
        for (int p = 0; p < ID::PARAMS_PER_LANE; ++p) {
            const int   id = ID::modInputId(l, p);   // one stride: lane * PARAMS_PER_LANE + p
            const float d  = inputs[id].isConnected() ? inputs[id].getVoltage() * 0.1f : 0.f;
            if (std::fabs(d - lastOwn_[l][p]) > kPubEps) {
                if (d == 0.f && lastOwn_[l][p] != 0.f) zeroedAny_ = true;
                m->setDistOwnDelta(slot, l, p, d);
                lastOwn_[l][p] = d;
                laneDirty = true;
            }
        }
        if (laneDirty) m->engine.pe.rebuildWarpMirrorVoiceLane(slot, l);
    }
}

// ── widget ────────────────────────────────────────────────────────────────────

namespace {

using namespace dotModular;
namespace ws = dotModular::warpStages;   // the gap/dual display helpers (WarpStages.hpp)

// The lane-focus button (which lane the permanent editor shows — spec §"LANE/VOICE
// FOCUS BUTTONS"). UI-only state, deliberately NOT a store/param: a VIEW choice,
// not musical state (the graphView precedent). Voice focus lives on the Sands
// main panel (the shared selection — this widget only READS it).

struct SandsDistributionExpanderWidget : ModuleWidget,
    dotModular::Compose<SandsDistributionExpanderWidget,
                        dotModular::ShapeQuery, dotModular::Bind, dotModular::Reload> {

    static constexpr int LANES = SandsDistributionIds::LANES;
    static constexpr int NPAR  = SandsDistributionIds::PARAMS_PER_LANE;

    // panel + theme (the lane-widget idiom)
    std::shared_ptr<window::Svg> panelSvgDark, panelSvgLight;
    int lastThemeLight = -1;
    bool themeLight_ = false;

    // the seam (family continuity, spec §HARD REQUIREMENT)
    redDot::StraitsSeamFiller* leftFiller  = nullptr;
    redDot::StraitsSeamFiller* rightFiller = nullptr;
    redDot::ConnectMark* connectMark = nullptr;

    // the permanent editor + its view holders + change-detector, now the SHARED feed's state
    // (ui/SandsEditorFeed.hpp) so the fold band shows the same thing from the same code.
    WarpCurveEditor* curve = nullptr;   // the popup's editor subclass (the onEdit hook)
    redDot::DistEditorViews distViews_;

    // lane focus (UI-only) + knob registry for the dynamic per-kind windows
    int editorLane_ = 0;
    redDot::StoreKnob<Monsoon>* knobs_[LANES][NPAR] = {};
    int lastKind_[LANES] = {-1, -1, -1, -1, -1, -1, -1};

    SandsDistributionExpander* mod() const {
        return dynamic_cast<SandsDistributionExpander*>(module);
    }

    // The shared voice selection — READ, never owned (spec: "read the selected
    // voice from the shared state, don't have their own independent voice-select").
    // PatternEngine::displayedVoice is THE shared state (the East visual's voice
    // tabs publish it; every subpanel honours it).
    static int slotLiveFrom(Monsoon* m) { return m ? m->engine.pe.displayedVoice().v : 0; }
    int slotLive() const { return slotLiveFrom(redDot::lookupMonsoon(module)); }
    bool macroRoleNow() const {
        SandsDistributionExpander* s = mod();
        return s && s->macroRole.load(std::memory_order_relaxed);
    }

    // curF forwards to the SHARED distribution feed (ui/SandsEditorFeed.hpp): the role/slot/lane
    // readers and the curve-editor rebuild moved there so the fold band shows the same thing from
    // the same code (the feedMacroEditor drift lesson). role is live (macroRoleNow, a topology
    // answer), slot is the shared displayed voice. Used by the per-kind window loop + the kind menu.
    WarpF curF(int lane) const {
        return redDot::distCurF(redDot::lookupMonsoon(module), lane, macroRoleNow(), slotLive());
    }

    // Push the focused lane into the permanent editor — the standalone's old refreshEditor, now
    // redDot::feedDistributionEditor with the change-detector inside (it returns early when nothing
    // moved). resolveMon/roleOf are the live reads the feed needs.
    void feedEditor() {
        redDot::feedDistributionEditor(
            curve, distViews_,
            [this]() -> Monsoon* { return redDot::lookupMonsoon(module); },
            [this]() -> bool { return macroRoleNow(); },
            editorLane_);
    }

    // The permanent editor's kind picker (Rodney: "Popup panel has a context menu
    // to select the distribution type, missing from the distribution expander").
    // The SAME menu the popup builds — ONE authority, dotModular::openWarpKindMenu,
    // aimed at the expander's OWN addressing: the focused lane, the role-appropriate
    // store (cross-voice = globalWarpF[lane], the delegated default; per-voice = the
    // SHARED-selected voice's slot) + the matching scoped rebuild — the knobs'
    // authoring path verbatim, so a menu pick and a knob write land identically.
    void openEditorKindMenu() {
        redDot::openSandsDistKindMenu(
            [this]() -> Monsoon* { return redDot::lookupMonsoon(module); },
            [this]() -> bool { return macroRoleNow(); },
            editorLane_,
            [this]() { feedEditor(); });   // the standalone forces an immediate refresh
    }

    SandsDistributionExpanderWidget(SandsDistributionExpander* mod) {
        setModule(mod);
        // Browser preview creates widgets with mod=nullptr; guard against that.
        if (!mod) {
            loadPanel(asset::plugin(pluginInstance, "res/panels/SandsDistribution_dark.svg"));
            return;
        }

        // Panel SVG paths (both themes, the lane-widget idiom).
        panelSvgDark  = APP->window->loadSvg(asset::plugin(pluginInstance, "res/panels/SandsDistribution_dark.svg"));
        panelSvgLight = APP->window->loadSvg(asset::plugin(pluginInstance, "res/panels/SandsDistribution_light.svg"));
        loadPanel(asset::plugin(pluginInstance, "res/panels/SandsDistribution_dark.svg"));

        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
        addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
        addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

        // ── the control grid: 56 store knobs, 56 mod jacks, 7 lane-focus buttons ──
        // ONE builder, placed through a ControlSite so the fold band re-hosts the
        // SAME body at a shifted origin (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1).
        // siteFromPanel is findNamed+centerOf verbatim, so the standalone places
        // bit-identically; the wiring golden (wiring_sands_distribution.txt) pins it.
        // The role reads LIVE: resolveMacroRole() is a topology walk behind an epoch memo, and
        // dragging this expander between a Macro chain and an East one must follow immediately.
        redDot::buildSandsDistributionControls(
            this, redDot::siteFromPanel(this),
            [mod]() { return mod && mod->macroRole.load(std::memory_order_relaxed); },
            [mod]() -> Monsoon* { return mod ? redDot::lookupMonsoon(mod) : nullptr; });

        // ── the permanent DistributionCurveWidget (spec: "the ENLARGED popup
        // editor ... gets a PERMANENT HOME on the Distribution expander") ─────
        curve = redDot::buildWarpCurveEditor(this,
            mm2px(Vec(164.0f, 20.0f)), mm2px(Vec(96.16f, 90.0f)));
        // Right-click on the editor = the warp KIND menu (the popup's 10 kinds —
        // the ONE authority; Rodney's "missing from the distribution expander").
        curve->onKindMenu = [this]() { openEditorKindMenu(); };
        curve->isLight = [this]() { return themeLight_; };   // wired once (theme-, not lane-dependent)
        feedEditor();

        // ── the seam fillers (family continuity — the lane-widget wiring) ─────
        // RULE-FREE + host bg: the Sands family's seam design is the HOSTS'
        // (dotmod_design: #16181c/#e8e8ea, no red top rule) — see the generator
        // note. The filler bridges the sub-pixel seam with bg only; a red rule
        // here would draw onto host panels that carry no rule.
        leftFiller = new redDot::StraitsSeamFiller();
        leftFiller->isLeft = true;
        leftFiller->box.pos = Vec(-2, 0);
        leftFiller->box.size.y = box.size.y;
        leftFiller->ruleHeightPx = 0.f;
        addChild(leftFiller);
        rightFiller = new redDot::StraitsSeamFiller();
        rightFiller->isLeft = false;
        rightFiller->box.pos = Vec(box.size.x - 2, 0);
        rightFiller->box.size.y = box.size.y;
        rightFiller->ruleHeightPx = 0.f;
        addChild(rightFiller);

        // ── the connect mark (its own next-hop: the left neighbour is the host
        // visual or another family subpanel) ──────────────────────────────────
        if (auto* s = findNamed("light_connect")) {
            connectMark = redDot::makeConnectMark(module, centerOf(s), mm2px(8.f));
            connectMark->connected = [this]() {
                if (!module) return false;
                auto* left = module->leftExpander.module;
                return left && SandsDistributionExpander::isFamilyModel(left->model);
            };
            addChild(connectMark);
        }
    }

    // ── per-frame upkeep: theme swap, seam toggles, per-kind windows, editor ──
    void step() override {
        ModuleWidget::step();
        kitStep();
        if (!module) return;
        Monsoon* mm = redDot::lookupMonsoon(module);
        themeLight_ = (mm && mm->lightTheme);

        // theme swap (the lane-widget idiom)
        int wantLight = themeLight_ ? 1 : 0;
        if (wantLight != lastThemeLight) {
            lastThemeLight = wantLight;
            for (Widget* child : children) {
                if (auto* sp = dynamic_cast<app::SvgPanel*>(child)) {
                    sp->setBackground(wantLight ? panelSvgLight : panelSvgDark);
                    break;
                }
            }
        }

        // seam fillers: family neighbours (the lane's isStraitsRPanel predicate,
        // family swapped) — bg is the HOSTS' (dotmod_design), not the Straits lanes'
        NVGcolor bg = themeLight_ ? nvgRGB(0xe8, 0xe8, 0xea) : nvgRGB(0x16, 0x18, 0x1c);
        auto familyModel = [](rack::Module* m) -> bool {
            return m && SandsDistributionExpander::isFamilyModel(m->model);
        };
        if (leftFiller)  { leftFiller->active  = familyModel(module->leftExpander.module);  leftFiller->bgColour  = bg; }
        if (rightFiller) { rightFiller->active = familyModel(module->rightExpander.module); rightFiller->bgColour = bg; }

        // per-kind windows for P1/P2 (+label) — now the SHARED body, so the fold band gets it
        // too (it did not, and that was the 2026-12-10 frozen-P1/P2 + wrong-curve pair).
        redDot::refreshDistKindWindows(
            this,
            [this]() -> Monsoon* { return redDot::lookupMonsoon(module); },
            [this]() -> bool { return macroRoleNow(); });

        // the permanent editor: the shared feed rebuilds it on ANY external change and skips when
        // nothing moved (its own memcmp/stage/role/slot/lane detector, moved out of here).
        feedEditor();
    }

    // ── lettering (nanosvg drops <text> — the Cantonment widget-lettering idiom)
    void draw(const DrawArgs& args) override {
        ModuleWidget::draw(args);
        std::shared_ptr<window::Font> font = APP->window->uiFont;
        if (!font) return;
        NVGcontext* vg = args.vg;
        nvgFontFaceId(vg, font->handle);
        const bool lit = themeLight_;
        const NVGcolor ink = lit ? nvgRGB(0x2a, 0x2a, 0x2e) : nvgRGB(0xe8, 0xe2, 0xd0);
        const NVGcolor dim = lit ? nvgRGB(0x88, 0x8d, 0x96) : nvgRGB(0x8a, 0x85, 0x78);
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

        // title
        nvgFillColor(vg, ink);
        nvgFontSize(vg, mm2px(3.6f));
        nvgTextLetterSpacing(vg, mm2px(0.4f));
        nvgText(vg, box.size.x * 0.5f, mm2px(8.f), "DISTRIBUTION", NULL);
        nvgTextLetterSpacing(vg, 0.f);

        // column captions over the knob block + the mod block — the VISUAL order
        // (P1 P2 TILT LEVEL MASS | GAPLOC GAPSIZE | WARP) is the generator's column
        // order; the anchors are (lane, param)-named, so the map lives HERE and in
        // gen_sands_distribution.py (one geometry, two files, kept in sync).
        nvgFillColor(vg, dim);
        nvgFontSize(vg, mm2px(1.8f));
        for (int col = 0; col < NPAR; ++col) {
            const int p = SandsDistributionIds::VISUAL_ORDER[col];
            const float knobXmm = (20.0f + col * 10.0f);
            nvgText(vg, mm2px(knobXmm), mm2px(21.5f), SandsDistributionIds::PARAM_CAPTIONS[p], NULL);
            const float jackXmm = (100.0f + col * 8.4f);
            nvgText(vg, mm2px(jackXmm), mm2px(21.5f), "MOD", NULL);
        }

        // lane names, left of each focus button
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;
        nvgFontSize(vg, mm2px(2.0f));
        for (int l = 0; l < LANES; ++l) {
            const float rowYmm = 27.0f + l * 12.6f;
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgText(vg, mm2px(9.6f), mm2px(rowYmm), laneNames[l], NULL);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        }

        // the editor caption: what the permanent editor shows + the role badge
        if (module) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "EDITOR: %s", laneNames[editorLane_]);
            nvgFillColor(vg, ink);
            nvgFontSize(vg, mm2px(2.2f));
            nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
            nvgText(vg, mm2px(164.f), mm2px(115.5f), buf, NULL);
            const bool role = macroRoleNow();
            nvgFillColor(vg, dim);
            nvgFontSize(vg, mm2px(1.8f));
            nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
            nvgText(vg, mm2px(260.f), mm2px(115.5f),
                    role ? "CROSS-VOICE (MACRO) — MODS BECOME PER-VOICE SENDS"
                         : "PER-VOICE (EAST) — FOLLOWS THE SHARED VOICE SELECT", NULL);
            nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        }
    }

    // ── the resnap hardening: the SUBPANEL's own drag-end flags (the host's
    // poll/consumer re-seats the run) ─────────────────────────────────────────
    void onDragEnd(const rack::event::DragEnd& e) override {
        ModuleWidget::onDragEnd(e);
        if (auto* g = dynamic_cast<redDot::SandsSnapGuest*>(module))
            g->needsResnap.store(true, std::memory_order_relaxed);
    }
};

} // namespace

// ── model ─────────────────────────────────────────────────────────────────────
Model* modelSandsDistributionExpander =
    createModel<SandsDistributionExpander, SandsDistributionExpanderWidget>("SandsDistributionExpander");
