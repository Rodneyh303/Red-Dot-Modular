#pragma once
// SandsProbView — the GENERATED probability for (voice, lane): what the Sands bars display
// and what the probability OUT jacks carry. One module, one view, one lens.
//
// WHAT "GENERATED" MEANS HERE (Rodney, 2026-12-01): the drawn value after everything that
// shapes it — spread and its modulation, warp and its modulation, LOR and its modulation,
// slew, scrub, and Change Alley's remap and its modulation. NOT the threshold it is later
// compared against: that is CONSUMPTION (the gate decision's `draw >= restProb`), a different
// signal, and the OUT jacks are not about it. `SequencerEngine::effectiveProbability` already
// composes exactly this list; this type exists to stop consumers disagreeing about WHICH view
// of it they are reading.
//
// THE DEFECT CLASS THIS CLOSES (CONCEPT_ODR_AUDIT.md CA6, and the wider case found with it).
// The lens used to be chosen at the call site, which let two things go wrong at once:
//
//   1. CA6: `if (isMono(v)) lensA else lensB` INSIDE the accessor made the lens a property of
//      the VOICE. East's ch0 therefore read Macro's tier, which with East alone nothing had
//      written, so ch0 showed neither spread nor warp while ch1+ showed both.
//
//   2. The wider case: East's bars read effectiveProbability(Owner), but East's OUT read
//      `polyLaneProbability` -> `pe.warpRow` for ch1..ch15 — the consumption mirror, under a
//      comment saying "the CV out reports what the voice will CONSUME". So 15 of 16 channels
//      reported a different quantity from the bars beside them.
//
// Both are the same mistake: the answer depended on who was asking rather than on which
// module's view was wanted. Macro's view and East's view of the SAME cell are legitimately
// different numbers — that is what lane delegation means — so the fix cannot be one shared
// value. It has to be one view per module, used by every consumer in that module.
//
// WHY MINT-ONLY. The constructor is private and the only ways in are forMacro/forEast. A call
// site cannot name a lens, so it cannot pick the wrong one, and a new consumer cannot invent a
// third. Same pattern as Element in VoiceLaneTypes.hpp.
//
// NO CACHE HERE, DELIBERATELY. Probabilities change at step rate and both consumers already
// throttle: Macro's prob-CV sweep is step-cached by the module, and East's out sweep recomputes
// only on `rateManager.ticked(redDot::Rate::Control)` (/16). A cache inside this view would be
// a third copy of that policy. If one is ever wanted it belongs here and the module caches go.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include "VoiceLaneTypes.hpp"

namespace dotModular {

class SandsProbView {
public:
    // One sample of a lane: the cell the voice is on, and its generated value. Returned
    // together because the OUT jacks need the step for sample-and-hold edge detection and
    // computing it twice invites the two from drifting apart.
    struct Sample { int step; float value; };

    // Macro's view: Macro's own resolved amounts, East-unwritable by construction (the
    // one-way borrowing rule — Macro never borrows East).
    static SandsProbView forMacro(const SequencerEngine& e) {
        return SandsProbView(e, SequencerEngine::ProbLens::MacroOwn);
    }
    // East's view: the OWNER's resolved amounts. On a Macro-owned lane those already ARE
    // Macro's values, because the manager publishes them through SpreadResolver::effective
    // with delegated = monoOwnedByMacro(lane), and warp delegates the same way through
    // warpDisplayMix's warpDelegated_. Ownership decides, not the caller.
    static SandsProbView forEast(const SequencerEngine& e) {
        return SandsProbView(e, SequencerEngine::ProbLens::Owner);
    }

    // At an EXPLICIT step: the bars (which render every step of a row) and Macro's OUT
    // (which samples every voice at Macro's own global LOR step).
    float at(VoiceSlot voice, LaneId lane, int step) const {
        return eng_->effectiveProbability(voice, lane, step, lens_);
    }

    // At the voice's OWN lane step: East's OUT, which reports the cell the voice is on.
    // voiceNumber is 1..16 (V1..V16), the convention the OUT loop already uses.
    //
    // The step comes from VoiceResolver::laneStep, which still dispatches mono vs poly
    // because V1's lane tick lives in laneTick_ while V2..V16 live in laneTickV_ with row 0
    // never advanced. That split is CA7's remaining root and is not this type's to fix; when
    // it collapses, this call stops branching without any change here.
    Sample sampleNow(int voiceNumber, LaneId lane) const {
        VoiceResolver r(*eng_);
        const int step = r.laneStep(voiceNumber, lane.l);
        if (step < 0) return { -1, 0.f };
        return { step, at(VoiceResolver::slot(voiceNumber), lane, step) };
    }

    SequencerEngine::ProbLens lens() const { return lens_; }

private:
    SandsProbView(const SequencerEngine& e, SequencerEngine::ProbLens l) : eng_(&e), lens_(l) {}
    const SequencerEngine* eng_;
    SequencerEngine::ProbLens lens_;
};

}   // namespace dotModular
