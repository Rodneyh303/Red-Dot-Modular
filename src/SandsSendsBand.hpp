#pragma once
// SandsSendsBand — the Sends panel as ONE IFoldBand, extracted from SandsFold.cpp.
//
// FOLD_CONTAINER_ARCHITECTURE build order step 1: "re-express the Sends-only fold as one band
// through the base (behaviour-identical - the regression pin)". This is that band. The knob
// placement, store getters/setters, ranges, defaults, labels and mm stations are SandsFold.cpp's
// verbatim - moved, not rewritten, so any behaviour difference is a bug rather than a decision.
//
// It is the recipe from the doc's "per-panel refactor" section, applied once:
//   place(host, x0)  the knob loop, + x0 on every mm station
//   draw(args, x0)   the captions and lane labels, + x0
//   declarePorts     nothing: the Sends panel has 98 knobs and NO ports, which is exactly why
//                    the doc puts it first. The port union lands at step 3.
//
// WHY A BAND NEEDS NO STORE POINTER: the store-bound helpers take a RESOLVER run at each knob
// access, not a pointer. lookupMonsoon is the topology-epoch lookup, so it must re-resolve when
// modules move; a pointer captured once at layout time is the stale thing the resolver exists to
// avoid. So place() takes only the host, and the band builds its own resolver from host->module.

#include <rack.hpp>
#include <string>
#include <vector>
#include "Monsoon.hpp"
#include "SandsMacroSendSubpanel.hpp"   // SandsMacroSendIds (counts + captions)
#include "ui/FoldContainer.hpp"         // IFoldBand
#include "ui/StoreBound.hpp"            // placeStoreKnob (the de-param law, Placement B)
#include "ui/ModuleLookup.hpp"          // lookupMonsoon (the topology-epoch store resolution)
#include "ui/Controls.hpp"              // Tag_Grey_Trim_Bar (the family's knob face)

namespace redDot {

struct SandsSendsBand : fold::IFoldBand {
    // ── the band's geometry (mm), SandsFold's verbatim ──
    // MUST match SandsMacroSendSubpanel.cpp / panel_src/gen_sands_macro_send.py; the subpanel's
    // copies are file-local, and the COUNTS are static_asserted against SandsMacroSendIds below.
    // The subpanel's mm stations, kept verbatim as the ABSOLUTE panel coordinates they
    // are in SandsMacroSendSubpanel.cpp, so the cross-reference stays true.
    static constexpr float SEND_X0 = 20.f, TAP_X0 = 58.f, DIST_X0 = 78.f, COL_DX = 9.f;
    static constexpr float ROW_TOP = 27.0f, ROW_PITCH = 12.6f;
    static constexpr int   LANES = 7, NITEM = 4, NTAP = 2, NPAR = 8;   // 7 x (4+2+8) = 98 knobs

    // A band is placed at an x0 the container chooses, so its own stations are RELATIVE to
    // that origin. SEND_X0 is where the first column sits on the finished panel, so the
    // band's origin is SEND_X0 and every station is measured from there. The container
    // supplies the 20 mm back as basePx, which puts every knob exactly where the subpanel
    // and the old SandsFold put it.
    static constexpr float ORIGIN_MM = SEND_X0;
    // the content extent: the last column + a knob-radius margin (the min-content rule's input)
    // The absolute right edge on the finished panel (what the old SandsFold measured), and
    // the band's OWN width, which is what contentExtentPx must report. Reporting the
    // absolute edge made the container add basePx on top of a figure that already contained
    // the left margin: 40 HP became 42.
    static constexpr float BAND_RIGHT_MM = DIST_X0 + (NPAR - 1) * COL_DX + 6.f;
    static constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;

    static constexpr int kBandId = 1;

    // the mm stations, band-local (x0 is added by the caller at place/draw time)
    static float sendX(int item) { return (SEND_X0 - ORIGIN_MM) + item * COL_DX; }
    static float tapX (int k)    { return (TAP_X0  - ORIGIN_MM) + k    * COL_DX; }
    static float distX(int p)    { return (DIST_X0 - ORIGIN_MM) + p    * COL_DX; }
    static float rowY (int l)    { return ROW_TOP + l    * ROW_PITCH; }   // y is absolute

    // ── IFoldBand ──
    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "SENDS"; }
    float       contentExtentPx() const override { return fold::mmToPx(BAND_WIDTH_MM); }
    bool        isJackPanel()     const override { return false; }   // knobs only
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    void releasePlaced() override {
        for (rack::widget::Widget* w : placed) {
            if (w && w->parent) w->parent->removeChild(w);
            delete w;
        }
        placed.clear();
    }

    void place(rack::app::ModuleWidget* host, float x0Px) override {
        if (!host) return;
        // the store resolver - re-resolved at every knob access, never captured as a pointer
        rack::engine::Module* hostModule = host->module;
        auto resolveMon = [hostModule]() -> Monsoon* { return redDot::lookupMonsoon(hostModule); };
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;

        // the send-voice slot law - the SUBPANEL'S, verbatim (the shared slot resolves at CALL
        // time; the store module arrives as the argument)
        const auto slotLiveFrom = [](Monsoon* m) { return m ? m->engine.pe.sendVoice().v : 0; };

        // x0 arrives in PIXELS (the rects are px) and placeStoreKnob takes MM, so convert once
        // here rather than inventing a px overload: the band's own stations stay in the mm the
        // generator emits, and the only new term is the band's origin.
        const float x0Mm = x0Px / fold::kMmPx;
        const auto at = [x0Mm](float mmX, float mmY) {
            return rack::math::Vec(mmX + x0Mm, mmY);
        };

        // 1) the mix-in sends (bipolar -1..1, default 0 = opt-in) - param_msend_<l>_<item>,
        //    store editor.macroSend
        for (int l = 0; l < LANES; ++l)
            for (int item = 0; item < NITEM; ++item)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(sendX(item), rowY(l)),
                    resolveMon, -1.f, 1.f, 0.f,
                    std::string(laneNames[l]) + " mix-in "
                        + SandsMacroSendIds::SEND_CAPTIONS[item] + " (send voice)",
                    [l, item, slotLiveFrom](Monsoon& mm) { return mm.getMacroSend(slotLiveFrom(&mm), l, item); },
                    [l, item, slotLiveFrom](Monsoon& mm, float v) { mm.setMacroSend(slotLiveFrom(&mm), l, item, v); }));

        // 2) the PRE/POST taps (0..1, default 1.0 = POST) - param_mtap_<l>_<k>, store editor.macroTap
        for (int l = 0; l < LANES; ++l)
            for (int k = 0; k < NTAP; ++k)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(tapX(k), rowY(l)),
                    resolveMon, 0.f, 1.f, 1.f,
                    std::string(laneNames[l]) + " "
                        + SandsMacroSendIds::TAP_CAPTIONS[k] + " send tap (PRE-POST, send voice)",
                    [l, k, slotLiveFrom](Monsoon& mm) { return mm.getMacroTap(slotLiveFrom(&mm), l, k); },
                    [l, k, slotLiveFrom](Monsoon& mm, float v) { mm.setMacroTap(slotLiveFrom(&mm), l, k, v); }));

        // 3) the distribution-param send amounts (0..1, default full; the setter pairs the write
        //    with the pending rebuild scope - verbatim) - param_mdist_<l>_<p>,
        //    store editor.warp.distSend
        for (int l = 0; l < LANES; ++l)
            for (int p = 0; p < NPAR; ++p)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(distX(p), rowY(l)),
                    resolveMon, 0.f, 1.f, dotModular::WarpBank::kDistSendDefault,
                    std::string(laneNames[l]) + " dist-send "
                        + SandsMacroSendIds::DIST_CAPTIONS[p] + " (send voice)",
                    [l, p, slotLiveFrom](Monsoon& mm) { return mm.getDistSend(slotLiveFrom(&mm), l, p); },
                    [l, p, slotLiveFrom](Monsoon& mm, float v) {
                        const int slot = slotLiveFrom(&mm);
                        mm.setDistSend(slot, l, p, v);
                        mm.requestWarpRebuildVoiceLane(slot, l);
                    }));
    }

    void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const override {
        NVGcontext* vg = args.vg;
        const auto X = [x0Px](float mm) { return rack::mm2px(mm) + x0Px; };

        // the column captions (the subpanel's text law, same mm stations)
        nvgFillColor(vg, nvgRGB(0x9a, 0x9a, 0xa2));
        nvgFontSize(vg, rack::mm2px(1.8f));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);
        nvgText(vg, X((sendX(0) + sendX(NITEM - 1)) * 0.5f), rack::mm2px(17.5f), "SEND", NULL);
        nvgText(vg, X((tapX(0)  + tapX(NTAP - 1))   * 0.5f), rack::mm2px(17.5f), "TAP", NULL);
        nvgText(vg, X((distX(0) + distX(NPAR - 1))  * 0.5f), rack::mm2px(17.5f), "DIST SEND", NULL);
        for (int i = 0; i < NITEM; ++i)
            nvgText(vg, X(sendX(i)), rack::mm2px(21.5f), SandsMacroSendIds::SEND_CAPTIONS[i], NULL);
        for (int k = 0; k < NTAP; ++k)
            nvgText(vg, X(tapX(k)), rack::mm2px(21.5f), SandsMacroSendIds::TAP_CAPTIONS[k], NULL);
        for (int p = 0; p < NPAR; ++p)
            nvgText(vg, X(distX(p)), rack::mm2px(21.5f), SandsMacroSendIds::DIST_CAPTIONS[p], NULL);

        // the lane labels (left of the band, one per row)
        nvgTextAlign(vg, NVG_ALIGN_RIGHT | NVG_ALIGN_MIDDLE);
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;
        for (int l = 0; l < LANES; ++l)
            nvgText(vg, X(SEND_X0 - 4.f), rack::mm2px(rowY(l)), laneNames[l], NULL);
    }

private:
    std::vector<rack::widget::Widget*> placed;
};

// the band's knob counts are the SUBPANEL'S law - never a second opinion
static_assert(SandsSendsBand::LANES == SandsMacroSendIds::LANES);
static_assert(SandsSendsBand::NITEM == SandsMacroSendIds::SEND_ITEMS);
static_assert(SandsSendsBand::NTAP  == SandsMacroSendIds::TAP_KINDS);
static_assert(SandsSendsBand::NPAR  == SandsMacroSendIds::DIST_PARAMS);

} // namespace redDot
