#pragma once
// SandsEditorFeed — the per-frame feed that makes a SandsVisualEditorV4 show anything.
//
// WHY THIS FILE EXISTS. The fold bands created an editor, placed it, sized it and wired its
// gesture callbacks, and it drew an empty grid with no playhead. Rodney, feel-testing
// 2026-12-04: "on both new sands modules the lanes aren't connected to the engine (no
// playhead) and the visual editor displays nothing."
//
// Nothing was broken. The editor is a SURFACE: it holds no engine pointer and polls nothing.
// Every bar, window, chevron and playhead is PUSHED into it each frame by whoever hosts it,
// and the standalone panels do that in their own step(). A band that places an editor and
// stops has built the display and not connected it.
//
// The feed lives here rather than in each band so the fold and the standalone cannot come to
// show different things from the same engine. The standalone panels still run their own copy
// (they do more besides: theme, snap family, subpanel docking); unifying them is a follow-on
// and is recorded in the band's comment.
//
// NOT Rack-free: it reads the engine and writes a widget. The parts worth testing without
// Rack are already elsewhere -- calcPlayhead and variationLanePlayheadForVoice in
// VisualExpanderHelpers.hpp, the bar values in SandsProbView.

#include <cstdio>
#include <cstring>
#include <algorithm>
#include <functional>
#include <memory>
#include <variant>

#include "../Monsoon.hpp"
#include "../dsp/SandsProbView.hpp"
#include "../dsp/WarpStages.hpp"       // ws:: gap/dual display helpers (the distribution feed)
#include "SandsGrid.hpp"
#include "SandsVisualEditorV4.hpp"
#include "TabButton.hpp"              // TabButtonGroup (the Macro voice tabs)
#include "WarpCurvePopup.hpp"          // WarpCurveEditor / WarpStagesView / MonotoneCurveView / distFromWarp
#include "VisualExpanderHelpers.hpp"
#include "../dsp/LaneMapping.hpp"      // dotModular::SandsLaneNames::EDITOR (the kind menu's lane name)

namespace redDot {

// The MACRO tier's feed: the global editor, as StraitsSandsMacroVisual::step() does it.
//
// viewVoice is 0-based (tab index), matching the standalone's own `viewVoice`.
//
// A NULL MONSOON CLEARS THE PLAYHEADS rather than leaving them where they were. The editor
// keeps lanePlayStep across frames, so without this the chevrons freeze on whatever step was
// live when the cable came out, and the panel reads as running while the engine is gone.
// ── the Macro voice-range strip: ONE body, both fronts ───────────────────────────────────────
// The strip is four pushes that have to travel together: the committed row, the PENDING
// wireframe, the modViz gate that draws it, and the output mask under it. They were written
// twice -- here for the fold band, and inline in StraitsSandsMacroVisual::step() for the panel
// -- and the copies were NOT the same. The panel had all four; feedMacroEditor had only
// setRangeState. So a folded Macro showed the committed window and nothing else: no LOR mod
// arcs, no painted mask. Rodney, 2026-12-13, feel-testing the fold: "LOR modulation but no mod
// arcs", and the same panel standalone was fine.
//
// What made it survive is that SandsMacroHostBand.hpp said "The feed and the standalone share
// feedMacroEditor, so the fold and the panel cannot [drift]" -- an invariant asserted in a
// comment that the code did not hold, because the standalone never called it. The comment
// stopped anyone looking. lint_macro_range_strip_one_home.py now holds it instead.
//
// The label is the literal "GLOBAL": the panel passed a rangeLabel_ member that was initialised
// to "GLOBAL" and never written anywhere, so the two were already identical.
inline void feedMacroRangeStrip(SandsVisualEditorV4* ed, Monsoon* m) {
    if (!ed || !m) return;
    SequencerEngine& eng = m->engine;

    // The committed row. The read cell is the shared Macro FRAME's cell, not the displayed
    // voice's own: reading the voice's cell made the row track whichever tab was selected, and
    // "global" means voice-independent. The display reads the EFFECTIVE accessor (C1b: base
    // live + CV committed at the phrase), so what the strip shows is what the engine plays.
    int ml = 16, mo = 0, mr = 0;
    SequencerEngine::LaneDir md;
    eng.effectiveMacroRowLor(ml, mo, mr, md);
    const int rp = eng.started() ? eng.macroFrameRead() : -1;
    const int sg = eng.macroFrameSign();
    ed->setRangeState(std::max(1, ml), mo, mr, rp, sg, false, "GLOBAL");

    // The WIREFRAME row -- base + PENDING, the live-modulated window. This is the LOR mod arc:
    // the editor draws it only where it diverges from what plays, in "the mod-arc red family"
    // (SandsVisualEditorV4.hpp). Without it there is modulation with nothing to see.
    int pl = 16, po = 0, pr = 0;
    SequencerEngine::LaneDir pd;
    eng.effectiveMacroRowPreview(pl, po, pr, pd);
    ed->setRangePreview(pl, po, pr);

    // The gate the wireframe draws under -- the same flag that gates the spread arcs
    // (SandsMacroVisualBuild.hpp), so the two mod displays turn on and off together.
    ed->previewViz = m->modVizMacro;

    // The mask surface reads the ENGINE's effective pattern (display-reads-engine): cycle =
    // all-lit, range = the window, painted = the ANCHORED working copy.
    ed->setRangeMask(true, eng.effectiveOutputMaskMacro());
}

inline void feedMacroEditor(SandsVisualEditorV4* ed, Monsoon* m, int viewVoice) {
    if (!ed) return;
    if (!m) { ed->clearPlaySteps(); return; }

    SequencerEngine& eng = m->engine;
    const int lanes = dotModular::SandsGrid::POLY_LANES;

    // The editor's own light/dark, from the same source the panel art uses. In the standalone
    // this sat behind the panel's lastThemeLight edge check; here it is unconditional because
    // setTheme is a cheap field write and the fold band has no edge state to hang it off. Without
    // it a folded Macro's lane editor drew dark on a light rack while the panel around it was
    // light (found 2026-12-15, with the container flag that was never assigned).
    ed->setTheme(m->lightTheme);

    // STORE -> THE EDITOR'S EDIT VALUES (length / offset / rotation). The standalone called this
    // pullLOR and the fold band called nothing, so a folded Macro's lane editor showed whatever
    // length, offset and rotation it was built with -- a patch load, a CV change or an edit from
    // another panel never reached it. Suppressed while a lane gesture is live or it would fight
    // the hand: the move handler writes the edit values every move and the commit writes the
    // store on release, so between press and release the hand owns them.
    if (!ed->laneDragLive()) {
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l) {   // l = engine lane
            auto& lane = ed->currentState.lanes[l];
            lane.length   = std::max(1, (int)std::round(m->getGlobalLor(l, 0)));
            lane.offset   = (int)std::round(m->getGlobalLor(l, 1));
            lane.rotation = (int)std::round(m->getGlobalLor(l, 2));
        }
    }

    // BOTH stay false, and each for a reason worth keeping (moved here from the standalone
    // panel's step() when its inline copy of this body was collapsed into this one).
    //
    // inert: Macro's OWN global base (the V1 + V2..V16 LOR/spread knobs) edits Macro's own
    // params, which exist whether or not an expander is attached. East only supplies the poly
    // voice COUNT. Setting inert when East was absent used to kill ALL of Macro's editing,
    // which produced the asymmetry where Mono+Macro with no East blocked Macro's LOR while
    // spread -- a separate control -- stayed editable.
    //
    // readOnly: V1 editing is locked PER LANE via laneEditBlockedFn, set up in the panel's
    // constructor -- on the V1 tab with Mono attached a lane is locked iff Mono owns it, so
    // Macro-owned (delegated) lanes stay editable. That replaced a blunt `readOnly = tab1Mono`
    // which locked all of Macro's V1 whenever Mono was present.
    ed->inert    = false;
    ed->readOnly = false;

    // ── the bars: ONE accessor, the same one the probability CV out reads ──
    // SandsProbView::forMacro is the MacroOwn lens (published base draw + Macro's OWN spread
    // + the one warp composition; Macro never borrows East). Bars and out cannot diverge
    // because there is one producer.
    {
        const auto barVoice = dotModular::VoiceResolver::slot(viewVoice + 1);
        const auto view = dotModular::SandsProbView::forMacro(eng);
        for (int lane = 0; lane < lanes; ++lane)
            for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                ed->currentState.lanes[lane].probabilities[s] =
                    view.at(barVoice, dotModular::LaneId{lane}, s);
    }

    // ── per lane: the window, the wireframe preview, the direction and the playhead ──
    // VoiceSlot, not int: VoiceResolver::slot returns a typed slot and the engine's
    // per-voice accessors take it, so the type stops a raw voice number being passed as a
    // slot (they differ -- slot 0 is the mono voice).
    // (CC_PROMPT_MACRO_LANE_LOR_AUTHORITY §4) the window and wireframe read the Macro lane
    // DISPLAY SEAM — the one answer to "which store is the Macro lane window", shared with
    // the standalone panel's feed so the two cannot diverge. It resolves to Macro's own
    // per-lane authority (macroLaneLor_ + CV), not a per-voice row nothing writes with no
    // Straits attached — the fix for the window stuck at 16.
    for (int l = 0; l < lanes; ++l) {
        int ownLen = 16, ownOff = 0, ownRot = 0;
        SequencerEngine::LaneDir ownDir;
        eng.macroLaneDisplayLor(l, ownLen, ownOff, ownRot, ownDir);
        ownLen = std::max(1, ownLen);
        ed->setLaneDisplayLOR(l, ownLen, ownOff, ownRot);

        int pl = ownLen, po = ownOff, pr = ownRot;
        SequencerEngine::LaneDir pd;
        eng.macroLaneDisplayPreview(l, pl, po, pr, pd);
        ed->setLanePreviewLOR(l, pl, po, pr);

        int vt = 0, vs = 1;
        eng.macroLaneDisplay(l, vt, vs);
        ed->setLanePlayDir(l, eng.lastPlayDir * vs);

        // STOPPED SHOWS NO PLAYHEAD (-1), so rotation CV moves the chevron and not the
        // playhead while the sequencer is stopped -- the standalone's law, kept.
        const int ph = eng.started() ? vt : -1;
        ed->setLanePlayStep(
            l, (l == SequencerEngine::PL_VARIATION)
                   ? variationLanePlayheadForVoice(eng, dotModular::VoiceResolver::slot(viewVoice + 1))
                   : calcPlayhead(ph, ownLen, ownOff, ownRot));
    }

    feedMacroRangeStrip(ed, m);
}

// The EAST tier's feed, as StraitsEastSandsVisual::step() does it.
//
// NOT Macro's with a different lens. East has TWO full paths -- the V1/mono tab reads the mono
// arrays (effectiveMonoLaneLor, laneTick_, laneSign_) and a V2+ tab reads the per-voice ones
// (effectiveLaneLor, laneTickV_, polyLaneSign) -- and an INERT state Macro has no equivalent
// of: without a poly expander a V2+ tab has no voice to show, so the surface says so instead
// of drawing an empty grid.
//
// viewVoice is 0-based (tab index); 0 is V1/mono.
inline void feedEastEditor(SandsVisualEditorV4* ed, Monsoon* m, int viewVoice) {
    if (!ed) return;
    if (!m) { ed->clearPlaySteps(); return; }

    SequencerEngine& eng = m->engine;
    const int lanes = dotModular::SandsGrid::EAST_LANES;

    ed->previewViz = m->modVizEast;

    // THE INERT GATE. A V2+ tab with no poly expander attached has nothing to display, and
    // clearing the playheads matters: without it the chevrons sit frozen on the step that was
    // live when the expander came out.
    const bool polyAvailable = m->expanderManager.cachedPolyVoiceExpander != nullptr
                               && eng.numPolyVoices >= 1;
    if (!polyAvailable && viewVoice >= 1) {
        ed->inert = true;
        ed->inertMessage = "Attach Straits East expander";
        ed->clearPlaySteps();
        return;
    }
    ed->inert    = false;
    ed->readOnly = false;          // V1 is always editable here; there is no Mono to mirror

    const int  pv   = dotModular::VoiceResolver::polyVoiceSlot(viewVoice + 1);  // -1 on V1
    const bool mono = (pv < 0);

    // ── the bars: the ONE accessor again, East's lens ──
    {
        const auto view = dotModular::SandsProbView::forEast(eng);
        const int  vs   = dotModular::VoiceResolver::voiceSlot(viewVoice + 1);
        const auto barVoice = mono ? dotModular::VoiceResolver::mono()
                                   : dotModular::VoiceResolver::slot(vs + 1);
        for (int lane = 0; lane < lanes; ++lane)
            for (int s = 0; s < SandsVisualEditorV4::STEP_COUNT; ++s)
                ed->currentState.lanes[lane].probabilities[s] =
                    view.at(barVoice, dotModular::LaneId{lane}, s);
    }

    // ── per lane: window, wireframe, direction, playhead ──
    // The display reads the LATCHED authority (effective*LaneLor: base live + CV committed at
    // the phrase edge), not the raw base store, so what the panel shows is what PLAYS and the
    // playhead uses the same trio.
    for (int l = 0; l < lanes; ++l) {
        int cvLen = 16, cvOff = 0, cvRot = 0;
        SequencerEngine::LaneDir cvDir;
        int pl = 16, po = 0, pr = 0;
        SequencerEngine::LaneDir pd;
        int ph = -1;
        int sign = 1;

        if (mono) {
            eng.effectiveMonoLaneLor(l, cvLen, cvOff, cvRot, cvDir);
            eng.effectiveMonoLanePreview(l, pl, po, pr, pd);
            ph   = eng.started() ? eng.laneTick_[l] : -1;
            sign = eng.laneSign_[l];
        } else {
            const auto slot = dotModular::VoiceResolver::slot(pv + 1);
            eng.effectiveLaneLor(slot, dotModular::LaneId{l}, cvLen, cvOff, cvRot, cvDir);
            eng.effectiveLanePreview(slot, dotModular::LaneId{l}, pl, po, pr, pd);
            // The PER-VOICE tick, not mono's: on mono's the poly playhead would follow
            // mono's direction and ignore the voice's own DirCell.
            ph   = eng.started() ? eng.laneTickV_[pv][l] : -1;
            sign = eng.polyLaneSign(pv, l);
        }

        cvLen = std::max(1, cvLen);
        ed->setLaneDisplayLOR(l, cvLen, cvOff, cvRot);
        ed->setLanePreviewLOR(l, pl, po, pr);
        ed->setLanePlayDir(l, eng.lastPlayDir * sign);
        ed->setLanePlayStep(
            l, (l == SequencerEngine::PL_VARIATION)
                   ? (mono ? variationLanePlayhead(eng)
                           : variationLanePlayheadForVoice(
                                 eng, dotModular::VoiceResolver::slot(pv + 1)))
                   : calcPlayhead(ph, cvLen, cvOff, cvRot));
    }

    // ── the voice-range strip: THIS voice's effective row, animated by its own frame ──
    {
        int L = 16, O = 0, R = 0;
        SequencerEngine::LaneDir vd;
        eng.effectiveVoiceLor(viewVoice, L, O, R, vd);
        (void)vd;   // the direction cue comes from the walk-sign cache, not the row's setting
        const auto vslot = dotModular::VoiceResolver::slot(viewVoice + 1);
        const int  rp = eng.started() ? eng.voiceReadPosition(vslot) : -1;
        const int  sg = eng.voiceReadSign(vslot);
        char label[16];
        std::snprintf(label, sizeof(label), "V%d", viewVoice + 1);

        // NOT PORTED: the standalone passes `!independent` here, which marks the strip when
        // Macro owns this voice's lane row. That flag comes from its elementOwnedByMacroTopo,
        // which needs its buildTopo() -- a 30-line SandsTopology::Inputs builder that is still
        // standalone-local. It is a display CUE, not the window or the playhead, so the strip
        // is correct without it and reads as East-owned. Porting buildTopo() to a shared
        // header is what this needs and is its own piece of work.
        ed->setRangeState(std::max(1, L), O, R, rp, sg, false, label);
    }
}

// ── the DISTRIBUTION tier's feed: the permanent curve editor (WarpCurveEditor) ──────────────
//
// CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §1. The Distribution expander did this inline in its
// own step()+refreshEditor; the fold band needs the SAME display and must not re-derive it (the
// feedMacroEditor lesson: the standalone's live feed had drifted from the shared one). So the
// refresh lives here, and the standalone calls it too.
//
// Unlike the lane-editor feed, the WarpCurveEditor keeps NO display state of its own — the view
// objects it points at (the member view, the composed stages view, the always-K density view) are
// unique_ptrs the HOST owns and the editor borrows. DistEditorViews is that owned state plus the
// change-detector; the standalone holds one as a member, the band one on its host.

struct DistEditorViews {
    std::unique_ptr<dotModular::Distribution>    memberView_, view_;
    dotModular::WarpStagesView*                  stagesView_ = nullptr;   // view_'s derived alias
    std::unique_ptr<dotModular::WarpStagesView>  kView_;                  // the always-K density view
    // the change-detector: refresh only when the addressed warp actually moved (the CPU gate)
    dotModular::WarpF  lastF_{};
    double lastTilt_ = -1e9, lastLevel_ = -1e9, lastMass_ = -1e9, lastGapLoc_ = -1e9, lastGapSize_ = -1e9;
    float  lastW_ = -1e9f;
    bool   lastRole_ = false;
    int    lastSlot_ = -1, lastLane_ = -1;
};

// The East-local delta row a lane's cells take: the per-voice row for the shared slot, NULL on a
// delegated lane (delegated cells mirror the Macro row — the display must match the engine or it
// would show a modulation the cells never play). Moved verbatim from the standalone's distOwnRow_.
// THE MACRO VOICE TABS, one body for both placements. Returns the 0-based view voice.
//
// The standalone did the greying and the clamp here and pushed store->tabs only once, at init;
// the fold band pushed store->tabs every frame and did NEITHER. So a folded Macro greyed no tab
// however few poly voices were active, and -- worse, because it is silent -- never clamped the
// view voice to numPolyVoices, so it could feed the editor a voice that is not there.
//
// Order matters. setActiveCount decides which tabs are disabled and selectTab REFUSES a disabled
// one, so the greying has to be current before the selection is pushed, or a stored voice past
// the poly count is judged against last frame's greying. Then the selection is read BACK, because
// a refused selectTab leaves the group on its previous tab.
//
// The store is the truth (Monsoon::setMacroViewVoice is its one writer and the tab press path
// goes through it), so the tabs follow it rather than the reverse.
inline int feedMacroVoiceTabs(TabButtonGroup* tabs, Monsoon* m) {
    if (!m) return 0;
    const int stored = std::max(1, std::min(m->macroViewVoice, 16));
    if (!tabs) return std::min(stored - 1, m->engine.numPolyVoices);

    tabs->setActiveCount(dotModular::VoiceResolver(m->engine).activeVoiceCount());
    if (tabs->getSelectedTab() != stored - 1) tabs->selectTab(stored - 1);

    const int viewVoice = std::min(tabs->getSelectedTab(), m->engine.numPolyVoices);
    // Settle the store on the fallback. Without this a stored voice past the poly count is
    // refused by the greying on every frame for the life of the patch while the store keeps
    // claiming it -- the standalone's init comment called this "the diff republishes the
    // fallen-back tab", and the fold had no diff to do it.
    if (viewVoice + 1 != m->macroViewVoice) m->setMacroViewVoice(viewVoice + 1);
    return viewVoice;
}

inline const float* distOwnRow(Monsoon* m, bool role, int lane, int slot) {
    if (role) return nullptr;
    if (m->engine.pe.warpDelegated_[slot][lane]) return nullptr;
    return m->editor.warp.distOwnDelta[slot][lane];
}

// The send amounts this cell's global term is scaled by, under the SAME gate as distOwnRow --
// and that sameness is the point. nullptr = identity (no scaling).
//
// The engine's gate is resolveWarpCell's `delegated ? nullptr : b.distSend[v][lane]` (#532). The
// display must use the same one or the editor draws a modulation the cells do not play. This
// used to key on ROLE alone, which agreed with the engine only while the engine scaled delegated
// cells too; when that changed -- Macro was sending its own modulation to itself -- this had to
// follow, or an East panel viewing a DELEGATED lane would scale a term the engine leaves whole.
//   role      -> Macro's own view reads the global plane; its own modulation is never a send.
//   delegated -> the cell mirrors Macro entirely, so no send reaches it.
inline const float* distSendRow(Monsoon* m, bool role, int lane, int slot) {
    if (role) return nullptr;
    if (m->engine.pe.warpDelegated_[slot][lane]) return nullptr;
    return m->editor.warp.distSend[slot][lane];
}

// The role-aware WarpF the lane controls address, live: the store + the send-bus deltas, the same
// fold the engine runs at rebuild time, so the editor breathes with the mods as the cells do.
// Moved verbatim from the standalone's curF (role/slot are now parameters, not live reads).
inline dotModular::WarpF distCurF(Monsoon* m, int lane, bool role, int slot) {
    using dotModular::WarpF;
    if (!m) return WarpF{};
    WarpF f = role ? m->getGlobalWarpF(lane) : m->getWarpF(slot, lane);
    if (m->editor.warp.distDeltasActive) {
        const float* glob = m->editor.warp.distGlobalDelta[lane];
        const float* own  = distOwnRow(m, role, lane, slot);
        const float* sendRow = distSendRow(m, role, lane, slot);
        const int kind = dotModular::warpEffKind(f);   // a dual's params are the MEMBER's
        for (int p = 0; p <= 1; ++p) {
            const float d = glob[p] * (sendRow ? sendRow[p] : 1.f) + (own ? own[p] : 0.f);
            if (d == 0.f) continue;
            const dotModular::WarpParamSpec win = dotModular::warpParamSpec(kind, p);
            if (!win.present) continue;                    // unused-param: the no-op
            const double base = dotModular::warpParamValue(f, p);
            f = dotModular::warpWithParam(f, p,
                std::clamp(base + (double)d, (double)win.lo, (double)win.hi));
        }
    }
    return f;
}

// The composing-view stage inputs (tilt / atom level+mass / gap loc+size), store + deltas. Moved
// verbatim from the standalone's curStages.
inline void distCurStages(Monsoon* m, int lane, bool role, int slot,
                          double& tp, double& al, double& am, double& gl, double& gs) {
    namespace ws = dotModular::warpStages;
    tp = role ? (m ? m->getGlobalWarpTilt(lane) : 0.f)
              : (m ? m->getWarpTilt(slot, lane) : 0.f);
    al = role ? (m ? m->getGlobalWarpAtomLevel(lane) : 0.5f)
              : (m ? m->getWarpAtomLevel(slot, lane) : 0.5f);
    am = role ? (m ? m->getGlobalWarpAtomMass(lane) : 0.f)
              : (m ? m->getWarpAtomMass(slot, lane) : 0.f);
    gl = role ? (m ? m->getGlobalWarpGapLoc(lane) : (float)ws::kGapLocDefault)
              : (m ? m->getWarpGapLoc(slot, lane) : (float)ws::kGapLocDefault);
    gs = role ? (m ? m->getGlobalWarpGapSize(lane) : 0.f)
              : (m ? m->getWarpGapSize(slot, lane) : 0.f);
    if (m && m->editor.warp.distDeltasActive) {
        const float* glob = m->editor.warp.distGlobalDelta[lane];
        const float* own  = distOwnRow(m, role, lane, slot);
        const float* sendRow = distSendRow(m, role, lane, slot);
        const float g2 = glob[2] * (sendRow ? sendRow[2] : 1.f);
        const float g3 = glob[3] * (sendRow ? sendRow[3] : 1.f);
        const float g4 = glob[4] * (sendRow ? sendRow[4] : 1.f);
        const float g6 = glob[6] * (sendRow ? sendRow[6] : 1.f);
        const float g7 = glob[7] * (sendRow ? sendRow[7] : 1.f);
        tp += g2 + (own ? own[2] : 0.f);
        al += g3 + (own ? own[3] : 0.f);
        am += g4 + (own ? own[4] : 0.f);
        gl += g6 + (own ? own[6] : 0.f);
        gs += g7 + (own ? own[7] : 0.f);
    }
}

// The effective depth the cells take — authored w folded through the same algebra + clampW. Moved
// verbatim from the standalone's curW.
inline float distCurW(Monsoon* m, int lane, bool role, int slot) {
    if (!m) return 0.f;
    float w = role ? m->getGlobalWarpW(lane) : m->getWarpW(slot, lane);
    if (m->editor.warp.distDeltasActive) {
        const float* glob = m->editor.warp.distGlobalDelta[lane];
        const float* own  = distOwnRow(m, role, lane, slot);
        const float* sendRow = distSendRow(m, role, lane, slot);
        const float d = glob[5] * (sendRow ? sendRow[5] : 1.f) + (own ? own[5] : 0.f);
        w = redDot::WarpPolicy::clampW(w + d);   // the fold's own clamp, verbatim
    }
    return w;
}

// Push the addressed lane's distribution into the curve editor, rebuilding the view objects only
// when it changed (the standalone's step()-detector, moved in). The editor shows a chosen LANE;
// the voice is the shared displayed voice (read live, the old slotLive). role is the GROUP's
// (Macro = global, East = per-voice), read live through roleOf because the standalone's is a
// topology answer that follows a drag. isLight is NOT wired here (it depends on neither lane nor
// the warp) — the caller wires it once at construction.
//
// (Signature note: the prompt sketched feedDistributionEditor(ed, m, viewVoice). The editor is
// addressed by LANE not voice, and both the Monsoon and the role must be read LIVE, so this takes
// the two callables the Sands builders already pass plus the focused lane; the viewVoice is the
// shared displayed voice, read live inside.)
inline void feedDistributionEditor(dotModular::WarpCurveEditor* ed, DistEditorViews& v,
                                   const std::function<Monsoon*()>& resolveMon,
                                   const std::function<bool()>& roleOf, int lane) {
    namespace ws = dotModular::warpStages;
    using dotModular::WarpF;
    using dotModular::WarpStagesView;
    using dotModular::MonotoneCurveView;
    using dotModular::PchipDistribution;
    using dotModular::DrawnWarp;
    using dotModular::kWarpPoolCap;
    using dotModular::WarpCurvePopup;
    if (!ed) return;
    Monsoon* m = resolveMon ? resolveMon() : nullptr;
    if (!m) return;   // the standalone's refreshEditor returns on !m; the editor keeps its last view
    const bool role = roleOf ? roleOf() : false;
    const int  slot = m->engine.pe.displayedVoice().v;

    // ── the change-detector: nothing moved since the last rebuild → leave the views alone ──
    const WarpF f = distCurF(m, lane, role, slot);
    double tp = 0, al = 0.5, am = 0, gl = 0.5, gs = 0;
    distCurStages(m, lane, role, slot, tp, al, am, gl, gs);
    const float w = distCurW(m, lane, role, slot);
    if (std::memcmp(&f, &v.lastF_, sizeof(WarpF)) == 0
            && tp == v.lastTilt_ && al == v.lastLevel_ && am == v.lastMass_
            && gl == v.lastGapLoc_ && gs == v.lastGapSize_
            && w == v.lastW_ && role == v.lastRole_ && slot == v.lastSlot_ && lane == v.lastLane_)
        return;

    // ── rebuild (the standalone's refreshEditor body, verbatim) ──
    ed->editCurve = nullptr;
    const WarpF& member = f;
    if (const auto* dw = std::get_if<DrawnWarp>(&member)) {
        if (dw->idx < kWarpPoolCap) {
            v.memberView_ = std::make_unique<MonotoneCurveView>(m->editor.warp.pool[dw->idx]);
            ed->editCurve = &m->editor.warp.pool[dw->idx];
        } else {
            v.memberView_ = std::make_unique<PchipDistribution>();
        }
    } else {
        v.memberView_ = WarpCurvePopup::distFromWarp(member);
    }
    v.lastF_ = f; v.lastTilt_ = tp; v.lastLevel_ = al; v.lastMass_ = am;
    v.lastGapLoc_ = gl; v.lastGapSize_ = gs;
    v.lastW_ = w;
    v.lastRole_ = role; v.lastSlot_ = slot; v.lastLane_ = lane;
    v.view_ = std::make_unique<WarpStagesView>(v.memberView_.get(), tp, al, am);
    v.stagesView_ = static_cast<WarpStagesView*>(v.view_.get());
    v.stagesView_->gapLoc = gl; v.stagesView_->gapSize = gs; v.stagesView_->dual = (w < 0.f);
    v.kView_ = std::make_unique<WarpStagesView>(v.memberView_.get(), tp, al, am);
    v.kView_->gapLoc = gl; v.kView_->gapSize = gs; v.kView_->dual = false;
    ed->dist = v.view_.get();

    double barLevel = al, barMass = am, bandLo = gl, bandHi = gl + gs;
    if (v.stagesView_->dual) {
        const double a = ws::clampGapLoc(gl), b = ws::clampGapLoc(gl + gs);
        ws::dualMarkers(a, b, al, am,
                        [&](double x) { return v.memberView_->cdf(ws::tiltMapInv(x, ws::clampTilt(tp))); },
                        [&](double x) { return ws::gapCdf(x, a, b,
                            [&](double xx) { return v.memberView_->cdf(ws::tiltMapInv(xx, ws::clampTilt(tp))); }); },
                        barLevel, barMass, bandLo, bandHi);
    }
    ed->atomLevel = barLevel;
    ed->atomMass  = barMass;
    ed->gapLo = ws::clampGapLoc(bandLo);
    ed->gapHi = ws::clampGapLoc(bandHi);
    ed->warpDepth = v.lastW_;
    const bool dualReading = (v.lastW_ < 0.f);
    ed->warpTDual = dualReading;
    DistEditorViews* vp = &v;
    ed->warpT    = [vp](double u) { return vp->view_ ? vp->view_->invCDF(u) : u; };
    ed->warpTpdf = [vp, dualReading](double u) {
        if (!vp->kView_) return 1.0;
        return dualReading ? vp->kView_->pdf(u) : vp->kView_->pdf(vp->kView_->invCDF(u));
    };
    // Drawn edits → the scoped mirror rebuild, resolving the Monsoon + role + the live slot the
    // same way the standalone's onEdit did (macroRoleNow / slotLive, both live).
    ed->onEdit = [resolveMon, roleOf, lane]() {
        Monsoon* mm = resolveMon ? resolveMon() : nullptr;
        if (!mm) return;
        if (roleOf && roleOf()) mm->requestWarpRebuildLaneDelegating(lane);
        else                    mm->requestWarpRebuildVoiceLane(mm->engine.pe.displayedVoice().v, lane);
    };
    ed->hostGeneration++;   // the change-gate's host pin (CC_FIX_CURVE_WIDGET_CPU)
}

// The warp-KIND right-click menu for a distribution curve editor, shared by the standalone
// expander and the fold band (the standalone's openEditorKindMenu is now a call to this). role is
// the group's (read live — a topology answer in the standalone), lane the focused lane; both the
// ✓-read and the commit go through the SAME role/slot addressing the feed uses, so a menu pick and
// a knob write land identically. afterCommit lets the caller force an immediate refresh (the
// standalone does; the band's per-frame feed catches it next frame, so it passes a no-op).
inline void openSandsDistKindMenu(const std::function<Monsoon*()>& resolveMon,
                                  const std::function<bool()>& roleOf, int lane,
                                  const std::function<void()>& afterCommit) {
    dotModular::WarpKindMenuTarget t;
    t.resolveMon = resolveMon;
    t.cur = [resolveMon, roleOf, lane]() -> dotModular::WarpF {
        Monsoon* m = resolveMon ? resolveMon() : nullptr;
        if (!m) return dotModular::WarpF{};
        const bool role = roleOf && roleOf();
        return distCurF(m, lane, role, m->engine.pe.displayedVoice().v);
    };
    t.commitF = [resolveMon, roleOf, lane](const dotModular::WarpF& f) {
        Monsoon* m = resolveMon ? resolveMon() : nullptr;
        if (!m) return;
        if (roleOf && roleOf()) {
            m->setGlobalWarpF(lane, f);
            m->requestWarpRebuildLaneDelegating(lane);
        } else {
            const int s = m->engine.pe.displayedVoice().v;
            m->setWarpF(s, lane, f);
            m->requestWarpRebuildVoiceLane(s, lane);
        }
    };
    t.afterCommit = afterCommit ? afterCommit : std::function<void()>([]() {});
    t.laneName    = dotModular::SandsLaneNames::EDITOR[lane];
    dotModular::openWarpKindMenu(t);
}

}  // namespace redDot
