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

#include "../Monsoon.hpp"
#include "../dsp/SandsProbView.hpp"
#include "SandsGrid.hpp"
#include "SandsVisualEditorV4.hpp"
#include "VisualExpanderHelpers.hpp"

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

}  // namespace redDot
