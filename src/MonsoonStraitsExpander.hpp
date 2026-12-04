#pragma once
#include <rack.hpp>
#include "Monsoon.hpp"
#include "ui/ModuleLookupCore.hpp"   // THE lookup authority: the topology epoch (onExpanderChange bump — CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)

using namespace rack;
using namespace MonsoonIds;

// ── Straits — base poly expander (transit family) ────────────────────────────
// The refactor/simplification of the old Straits East/West pair. West retires;
// one Straits module houses all poly voices. It carries the per-poly-voice REST
// and ACCENT probability knobs (each voice's reaction to the probability rolls),
// laid out as a 4-col × 8-row grid, and exposes the poly voices as 16-CHANNEL
// POLY CABLES (gate / accent-gate / CV) — replacing the old 21 individual jacks.
//
// Poly-cable channel convention (matches Causeway CV in and Changi out):
//   ch0 = MONO voice (voice 1) ALWAYS — duplicated from the parent Monsoon.
//   ch1..15 = poly voices 2..16.
// Cables are always 16ch wide; voices beyond engine.numPolyVoices output
// gate-low / 0V. Voice count is set by the context menu on the parent Monsoon
// (engine.numPolyVoices); Straits just reads it.
//
// REST/ACCENT base-level PARAMS used to reuse MonsoonIds::POLY_REST_PARAM_* /
// POLY_ACCENT_PARAM_*. They are StraitsIds' own now (see ParamIds below for why:
// borrowing Monsoon's numbering made Straits size params[] to 140 and export 59
// nameless slots). Voices 2..16 = 15 poly voices; voice 1/mono's rest/accent
// lives on the parent Monsoon and is MIRRORED here, not owned.
//
// CV MODULATION of these levels moves OUT to the separate Causeway expander;
// per-voice mono OUT jacks move to the separate Changi expander. Straits itself
// carries only the base knobs + the poly-cable outs.
namespace StraitsIds {
    enum OutputIds {
        POLY_GATE_OUT,     // 16ch: ch0 = mono, ch1..15 = poly voices 2..16 (FUSED gate)
        POLY_STEP_GATE_OUT,// 16ch: the un-fused gate -- legato/tie REMOVED, every sub-note
                           //       articulated (see LEGATO_TIE_MODEL_NOTE.md). ENGINE EMISSION
                           //       PENDING: MonsoonOutputGenerator must compute the pre-fusion
                           //       gate; jack is wired so the panel + binding are ready.
        POLY_STEP_LEGATO_GATE_OUT,// 16ch: STEP GATE masked to SLURRED notes only (silent on
                           //       isolated notes) -- gsStep gated by slurForward||prevSlur,
                           //       per voice. The generative primitive (GATE+this => STEP via
                           //       one OR + latch). ENGINE EMISSION PENDING.
        POLY_CV_OUT,       // 16ch pitch
        POLY_ACCENT_OUT,   // 16ch accent gate
        NUM_OUTPUTS
    };
    // ── STRAITS' OWN PARAM SPACE, contiguous ───────────────────────────────────────────────
    // This enum used to open with VOICE_COUNT_PARAM = MonsoonIds::NUM_PARAMS and otherwise
    // borrow Monsoon's ids: the mono mirrors at Monsoon's own REST_PARAM/ACCENT_KNOB/etc., the
    // poly knobs at Monsoon's POLY_*_PARAM_1 + i. Straits therefore sized params[] to 140 and
    // configured 81 of them, so 59 slots reached the DAW nameless -- the same bug Monsoon had,
    // and the same cause: two modules sharing one id enum, each configuring a different subset
    // and each sizing its array to the whole thing.
    //
    // The ids are Straits' own now and run 0..80 with no holes. Nothing outside this module
    // needs Monsoon's numbering for them:
    //   - the MONO MIRRORS were never the same slots as Monsoon's. Straits configParam'd them
    //     at Monsoon's ids ON ITS OWN ARRAY, which is a different array; the parent's values
    //     are read separately off the parent (MonsoonStraitsExpander.cpp reads
    //     m->params[MonsoonIds::REST_PARAM], and still does -- that is the parent's slot and
    //     it has not moved).
    //   - the POLY KNOBS are read by Monsoon's engine off THIS module's array
    //     (MonsoonParameterManager's five getters), which now index these ids. Straits is the
    //     only model that can be cachedPolyVoiceExpander -- the field is typed
    //     MonsoonStraitsExpander* -- so there is no second host to keep in step.
    //
    // Param ids renumber, which moves them in saved patches. CLAUDE.md: no backward
    // compatibility for saved patches, and never shape a design around one.
    enum ParamIds {
        // Voice 1 (mono) mirrors of the parent's knobs. The PARENT stays authoritative; these
        // exist so the panel has knobs with ranges, driven each frame from the parent.
        MONO_REST_PARAM,
        MONO_ACCENT_PARAM,
        MONO_QMIX_PARAM,
        MONO_VARIATION_PARAM,
        MONO_LEGATO_PARAM,

        // Voices 2..16, 15 each. Monsoon's engine reads these off this module by id, so the
        // five bases and the 15-wide stride are a cross-module contract: keep each family
        // contiguous and keep POLY_VOICES at 15.
        POLY_REST_PARAM_1,
        POLY_REST_PARAM_LAST = POLY_REST_PARAM_1 + 14,
        POLY_ACCENT_PARAM_1,
        POLY_ACCENT_PARAM_LAST = POLY_ACCENT_PARAM_1 + 14,
        POLY_QMIX_PARAM_1,
        POLY_QMIX_PARAM_LAST = POLY_QMIX_PARAM_1 + 14,
        POLY_VARIATION_PARAM_1,
        POLY_VARIATION_PARAM_LAST = POLY_VARIATION_PARAM_1 + 14,
        POLY_LEGATO_PARAM_1,
        POLY_LEGATO_PARAM_LAST = POLY_LEGATO_PARAM_1 + 14,

        VOICE_COUNT_PARAM,      // stepped 1..16; Monsoon READS this
        NUM_PARAMS
    };
    static constexpr int POLY_VOICES = 15;
    static_assert(POLY_REST_PARAM_LAST + 1 == POLY_ACCENT_PARAM_1
                  && POLY_ACCENT_PARAM_LAST + 1 == POLY_QMIX_PARAM_1
                  && POLY_QMIX_PARAM_LAST + 1 == POLY_VARIATION_PARAM_1
                  && POLY_VARIATION_PARAM_LAST + 1 == POLY_LEGATO_PARAM_1,
                  "each poly family must be 15 contiguous ids with the next starting right "
                  "after -- MonsoonParameterManager reads base + voiceIdx, so a gap would "
                  "read the neighbouring family's knob");
    static_assert(NUM_PARAMS == 81,
                  "Straits configures exactly 81 params: 5 mono mirrors, 5 poly families of "
                  "15, and the voice count. If this changes, the count is wrong somewhere -- "
                  "every declared slot is exported to the DAW whether configured or not");
    // Straits' OWN inputs (poly is gated on Straits being present, so the poly quantiser CV
    // in lives here). QUANTISER UNIFICATION Q2: the external note-CV source for the quantiser
    // modes — a 16-channel poly cable, ch0 = mono/voice 1, ch1..15 = poly voices 2..16 (the
    // SAME channel convention as Straits' poly-cable OUTputs). Monsoon READS this per-channel
    // into engine.quantiserCV[v] each quantiser step. Above MonsoonIds' input namespace so it
    // can't collide with the reused host input ids.
    enum InputIds {
        QUANT_CV_INPUT = MonsoonIds::NUM_INPUTS,   // 16ch external CV for the quantiser
        // SUBGATE MERGE (CC_PROMPT_SUBGATE_MERGE_ONTO_STRAITS_BASE): the 8 subgate
        // GLOBAL mod jacks, level-major (SG_MOD_0 + l*DECS + d). Rack's config()
        // may be called ONCE per module (a re-call ASSERTS — the crash Rodney's
        // Rack run caught), so the ports live in this SHARED namespace and the
        // parent's single config() sizes them: the plain Straits module carries
        // them unconfigured (unreachable — nothing binds them), StraitsBase's
        // ctor adds the tooltips.
        // VERIFIED STILL NEEDED (CC_PROMPT_SUBGATE_PANELS_DE_SPECIAL_CASE fix 3):
        // these slots serve the BASE's global mod jacks (kept by the merge — "a
        // knob ships with its jack"), NOT the per-voice panels' stripped jacks
        // (those were never on this module's config) and not the StoreKnobs
        // (which touch no Rack registry). If the base's global jacks ever go too
        // (pure Causeway), these slots die with them.
        // The count is DERIVED, not spelled. StraitsBase's bind loop walks
        // `l < LEVELS` x `d < DECS` and writes SG_MOD_0 + l*DECS + d, so the
        // block must be exactly LEVELS*DECS wide. It used to read `+ 8 - 1`
        // with "8 = LEVELS(2) x DECS(4)" in a comment: right arithmetic, but
        // the comment is not checked. Raise DECS for a fifth decision and the
        // loop would bind past NUM_INPUTS into whatever follows, while this
        // line went on saying 8. Same shape as the laneDir stride (CA8) and
        // the depth ceiling (CA12): one question, two places answering it.
        SG_MOD_0,
        SG_NUM_MOD_INPUTS = SG_MOD_0
                          + dotModular::SubgateKnobs::LEVELS * dotModular::SubgateKnobs::DECS
                          - 1,
        NUM_INPUTS = SG_NUM_MOD_INPUTS + 1
    };

    // No width assert here on purpose. An earlier draft asserted
    // SG_MOD_0 + (LEVELS-1)*DECS + (DECS-1) == SG_NUM_MOD_INPUTS, which expands to
    // SG_MOD_0 + LEVELS*DECS - 1 on both sides: it can never fail. The derivation
    // above is what fixes this, and SubgateKnobs pins the index itself
    // (level-major, bijective onto its cells), which is the part that could drift.
}

struct MonsoonStraitsExpander : Module {
    MonsoonStraitsExpander() {
        // Sized to the main MonsoonIds param/input namespace (the expander reuses
        // those IDs), PLUS Straits' own params (the voice-count knob) and its own inputs
        // (the poly quantiser CV in), plus the local poly-cable outputs.
        config(StraitsIds::NUM_PARAMS, StraitsIds::NUM_INPUTS, StraitsIds::NUM_OUTPUTS, 0);

        // Poly voice count: stepped 1..16, set-and-forget (Slot widget on panel). Straits
        // OWNS this -- poly mode is gated on Straits being present, so the count lives here
        // and Monsoon READS it from the connected Straits. Default 1 (mono only) so adding
        // Straits doesn't silently change behaviour until the user dials voices.
        configParam(StraitsIds::VOICE_COUNT_PARAM, 1.f, 16.f, 1.f, "Poly voice count");
        getParamQuantity(StraitsIds::VOICE_COUNT_PARAM)->snapEnabled = true;

        // Voice 1 (mono) rest/accent: these knobs MIRROR the parent Monsoon's mono rest/accent
        // (driven each frame in process()). Configured here so the params exist with range; the
        // parent stays authoritative (see getRest/getAccent in the parameter manager).
        configParam(StraitsIds::MONO_REST_PARAM,  0.f, 1.f, 0.1f, "Voice 1 (mono) Rest Probability - follows Monsoon");
        configParam(StraitsIds::MONO_ACCENT_PARAM, 0.f, 1.f, 0.f,  "Voice 1 (mono) Accent Probability - follows Monsoon");
        // Voice 1 (mono) q-mix LEVEL mirror — like rest/accent above, this knob MIRRORS the parent
        // Monsoon's QMIX_LEVEL_PARAM (driven from the widget each frame). Configured here so the param
        // exists with range; the parent stays authoritative (the engine reads Monsoon's own knob).
        configParam(StraitsIds::MONO_QMIX_PARAM, 0.f, 1.f, 0.f, "Voice 1 (mono) Q-mix Level - follows Monsoon");
        // Voice 1 (mono) VARIATION + LEGATO mirrors — like rest/accent/q-mix above, these knobs
        // MIRROR the parent Monsoon's mono VARIATION_PARAM / LEGATO_PARAM (driven each frame).
        configParam(StraitsIds::MONO_VARIATION_PARAM, 0.f, 1.f, 0.5f, "Voice 1 (mono) Variation - follows Monsoon");
        configParam(StraitsIds::MONO_LEGATO_PARAM,    0.f, 1.f, 0.0f, "Voice 1 (mono) Legato - follows Monsoon");

        // Per-poly-voice REST + ACCENT + Q-MIX + VARIATION + LEGATO knobs (voices 2..16 = 15 each).
        // Voice 1 (mono) params live on the parent Monsoon (mirrored above).
        for (int i = 0; i < StraitsIds::POLY_VOICES; i++) {
            configParam(StraitsIds::POLY_REST_PARAM_1 + i, 0.f, 1.f, 0.1f,
                        "Voice " + std::to_string(i + 2) + " Rest Probability");
            configParam(StraitsIds::POLY_ACCENT_PARAM_1 + i, 0.f, 1.f, 0.f,
                        "Voice " + std::to_string(i + 2) + " Accent Probability");
            configParam(StraitsIds::POLY_QMIX_PARAM_1 + i, 0.f, 1.f, 0.f,
                        "Voice " + std::to_string(i + 2) + " Q-mix Level");
            configParam(StraitsIds::POLY_VARIATION_PARAM_1 + i, 0.f, 1.f, 0.5f,
                        "Voice " + std::to_string(i + 2) + " Variation Probability");
            configParam(StraitsIds::POLY_LEGATO_PARAM_1 + i, 0.f, 1.f, 0.0f,
                        "Voice " + std::to_string(i + 2) + " Legato Probability");
        }

        configOutput(StraitsIds::POLY_GATE_OUT,           "Poly gate (16ch: ch1 = mono, ch2.. = poly)");
        configOutput(StraitsIds::POLY_STEP_GATE_OUT,      "Poly STEP gate (16ch: legato removed -- every sub-note articulated)");
        configOutput(StraitsIds::POLY_STEP_LEGATO_GATE_OUT,"Poly STEP LEGATO gate (16ch: sub-note articulations inside slurs only)");
        configOutput(StraitsIds::POLY_CV_OUT,             "Poly CV / pitch (16ch)");
        configOutput(StraitsIds::POLY_ACCENT_OUT,         "Poly accent gate (16ch)");

        // QUANTISER UNIFICATION Q2: the poly note-CV IN for the quantiser modes (C/D). 16ch:
        // ch1 = mono/voice 1, ch2.. = poly voices 2..16 (same layout as the poly cable OUTs).
        // Monsoon reads it per-channel into engine.quantiserCV[v]. A 1-channel cable normals to
        // all voices (getPolyVoltage), so a mono source drives every voice in unison.
        configInput(StraitsIds::QUANT_CV_INPUT, "Quantiser CV in (16ch: ch1 = mono, ch2.. = poly)");
    }

    // The parent Monsoon writes the poly-cable outputs via the cached pointer (see
    // MonsoonOutputGenerator). The voice-1 (mono) knobs MIRROR the parent's mono rest/accent for
    // display — driven from the WIDGET each frame (matching the Sands visual-expander mirror idiom,
    // which does its param mirroring widget-side, not on the audio thread), since the mirror is
    // display-only (the engine reads Monsoon's own knob; see getRest/getAccent). Nothing per-sample.
    void process(const ProcessArgs& args) override {}

    // LOOKUP AUTHORITY (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START): the event is THE trigger — bump
    // the global topology epoch so this module's adjacency (the lookup* memos) re-resolves on the
    // next read, engine + widget threads.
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
    }
};
