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
#include "SandsSendsBandGeometry.hpp"    // the band's stations, Rack-free
#include "ui/FoldContainer.hpp"         // IFoldBand
#include "ui/StoreBound.hpp"            // placeStoreKnob (the de-param law, Placement B)
#include "ui/ModuleLookup.hpp"          // lookupMonsoon (the topology-epoch store resolution)
#include "ui/Controls.hpp"              // Tag_Grey_Trim_Bar (the family's knob face)

namespace redDot {

struct SandsSendsBand : fold::IFoldBand {
    // ── the band's geometry ──
    // MOVED to SandsSendsBandGeometry.hpp (Rack-free) and aliased here, so every existing
    // SandsSendsBand::NAME reference keeps working. It moved because this header includes
    // rack.hpp through IFoldBand, which put the constants out of reach of
    // test/test_sands_band_ladder.cpp -- and this was the band still on the subpanel's own
    // 27.0/12.6 ladder while the other two had moved to SandsGrid's. The test could not see it.
    //
    // X still comes from panel_src/gen_sands_macro_send.py. Y now comes from SandsGrid, so the
    // rows no longer match the subpanel's art; test/lint_sends_band_geometry.py pins the gap.
    static constexpr float SEND_X0   = sandsSends::SEND_X0;
    static constexpr float TAP_X0    = sandsSends::TAP_X0;
    static constexpr float DIST_X0   = sandsSends::DIST_X0;
    static constexpr float COL_DX    = sandsSends::COL_DX;
    static constexpr float ROW_TOP   = sandsSends::ROW_TOP;
    static constexpr float ROW_PITCH = sandsSends::ROW_PITCH;
    static constexpr int   LANES = sandsSends::LANES, NITEM = sandsSends::NITEM,
                           NTAP  = sandsSends::NTAP,  NPAR  = sandsSends::NPAR;   // 7 x (4+2+8) = 98

    // A band is placed at an x0 the container chooses, so its own stations are RELATIVE to
    // that origin. SEND_X0 is where the first column sits on the finished panel, so the
    // band's origin is SEND_X0 and every station is measured from there. The container
    // supplies the 20 mm back as basePx, which puts every knob exactly where the subpanel
    // and the old SandsFold put it.
    static constexpr float ORIGIN_MM = sandsSends::ORIGIN_MM;
    // the content extent: the last column + a knob-radius margin (the min-content rule's input)
    // The absolute right edge on the finished panel (what the old SandsFold measured), and
    // the band's OWN width, which is what contentExtentPx must report. Reporting the
    // absolute edge made the container add basePx on top of a figure that already contained
    // the left margin: 40 HP became 42.
    static constexpr float BAND_RIGHT_MM = sandsSends::BAND_RIGHT_MM;
    static constexpr float BAND_WIDTH_MM = sandsSends::BAND_WIDTH_MM;

    static constexpr int kBandId = 1;

    // the mm stations, band-local (x0 is added by the caller at place/draw time)
    static float sendX(int item) { return sandsSends::sendXRel(item); }
    static float tapX (int k)    { return sandsSends::tapXRel(k); }
    static float distX(int p)    { return sandsSends::distXRel(p); }
    static float rowY (int l)    { return sandsSends::rowY(l); }   // y is absolute

    // ── IFoldBand ──
    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "SENDS"; }
    // FOLLOWS THE COLUMN VISIBILITY: the container's minContentHp() reads this, so hiding a
    // group narrows the module. All groups shown it is exactly BAND_WIDTH_MM (the geometry
    // header asserts the gaps sum to it). THIS BAND CAN REACH ZERO -- it is the only one with
    // no always-on group, because nothing on it is structurally required by another band.
    float       contentExtentPx() const override {
        return fold::mmToPx(columnLayout().widthMm);
    }
    bool        isJackPanel()     const override { return false; }   // knobs only
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    void releasePlaced() override {
        for (rack::widget::Widget* w : placed) {
            if (w && w->parent) w->parent->removeChild(w);
            delete w;
        }
        placed.clear();
    }

    // ── COLUMN GROUPS ──
    // The table is in the geometry header; this holds only which groups are shown. Default:
    // all three, so a fresh module shows everything and the person hides what they do not need.
    int  columnGroupCount() const override { return sandsSends::kColCount; }
    bool columnGroupVisible(int g) const override {
        return (g >= 0 && g < sandsSends::kColCount) ? colVisible_[g] : true;
    }
    // No always-on group. See the geometry header: nothing here is needed by another band, so
    // all three are hideable and this band alone can show nothing while still enabled.
    bool columnGroupAlwaysOn(int /*g*/) const override { return false; }
    void setColumnGroupVisible(int g, bool on) override {
        if (g >= 0 && g < sandsSends::kColCount) colVisible_[g] = on;
    }
    const char* columnGroupName(int g) const override {
        switch (g) {
            case sandsSends::kColSends:     return "Mix-in sends";
            case sandsSends::kColTaps:      return "PRE/POST taps";
            case sandsSends::kColDistSends: return "Distribution sends";
            default:                        return "";
        }
    }
    // columnGroupPorts stays the base's no-op: this band declares no ports at all, so no
    // column here can drop a cable and the removal guard never applies.

    std::vector<fold::ColumnGroup> columnGroups() const {
        std::vector<fold::ColumnGroup> g;
        g.reserve(sandsSends::kColCount);
        for (int i = 0; i < sandsSends::kColCount; ++i)
            g.push_back({i, sandsSends::COL_GROUP_X[i], colVisible_[i], false});
        return g;
    }
    fold::ColumnLayout columnLayout() const {
        return fold::layoutColumnGroups(columnGroups(), sandsSends::COL_BOUND_MM);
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

        // The column layout: a hidden group places nothing, and the groups right of it were
        // already laid out into the space it gave back. gx() is a group's laid-out x in
        // band-relative mm, replacing the authored sendX/tapX/distX.
        const fold::ColumnLayout layout = columnLayout();
        const auto gx = [&layout](int g) {
            return fold::columnSlotById(layout, g).xMm - sandsSends::ORIGIN_MM;
        };
        const auto on = [&layout](int g) { return fold::columnSlotById(layout, g).shown; };
        const auto colX = [&gx](int g, float authoredX) {
            return gx(g) + sandsSends::colMemberXRel(authoredX, g);
        };

        // 1) the mix-in sends (bipolar -1..1, default 0 = opt-in) - param_msend_<l>_<item>,
        //    store editor.macroSend
        if (on(sandsSends::kColSends))
        for (int l = 0; l < LANES; ++l)
            for (int item = 0; item < NITEM; ++item)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(colX(sandsSends::kColSends,
                          sandsSends::SEND_X0 + (float)item * sandsSends::COL_DX), rowY(l)),
                    resolveMon, -1.f, 1.f, 0.f,
                    std::string(laneNames[l]) + " mix-in "
                        + SandsMacroSendIds::SEND_CAPTIONS[item] + " (send voice)",
                    [l, item, slotLiveFrom](Monsoon& mm) { return mm.getMacroSend(slotLiveFrom(&mm), l, item); },
                    [l, item, slotLiveFrom](Monsoon& mm, float v) { mm.setMacroSend(slotLiveFrom(&mm), l, item, v); }));

        // 2) the PRE/POST taps (0..1, default 1.0 = POST) - param_mtap_<l>_<k>, store editor.macroTap
        if (on(sandsSends::kColTaps))
        for (int l = 0; l < LANES; ++l)
            for (int k = 0; k < NTAP; ++k)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(colX(sandsSends::kColTaps,
                          sandsSends::TAP_X0 + (float)k * sandsSends::COL_DX), rowY(l)),
                    resolveMon, 0.f, 1.f, 1.f,
                    std::string(laneNames[l]) + " "
                        + SandsMacroSendIds::TAP_CAPTIONS[k] + " send tap (PRE-POST, send voice)",
                    [l, k, slotLiveFrom](Monsoon& mm) { return mm.getMacroTap(slotLiveFrom(&mm), l, k); },
                    [l, k, slotLiveFrom](Monsoon& mm, float v) { mm.setMacroTap(slotLiveFrom(&mm), l, k, v); }));

        // 3) the distribution-param send amounts (0..1, default full; the setter pairs the write
        //    with the pending rebuild scope - verbatim) - param_mdist_<l>_<p>,
        //    store editor.warp.distSend
        if (on(sandsSends::kColDistSends))
        for (int l = 0; l < LANES; ++l)
            for (int p = 0; p < NPAR; ++p)
                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(colX(sandsSends::kColDistSends,
                          sandsSends::DIST_X0 + (float)p * sandsSends::COL_DX), rowY(l)),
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
    // All shown by default. The container persists the hidden ones.
    bool colVisible_[sandsSends::kColCount] = { true, true, true };
    static_assert(sandsSends::kColCount == 3,
                  "colVisible_'s initialiser is written out, so a new column group needs one "
                  "more true here -- without it the new group defaults to hidden on a fresh "
                  "module, which looks like it was never built");

    std::vector<rack::widget::Widget*> placed;
};

// the band's knob counts are the SUBPANEL'S law - never a second opinion
static_assert(SandsSendsBand::LANES == SandsMacroSendIds::LANES);
static_assert(SandsSendsBand::NITEM == SandsMacroSendIds::SEND_ITEMS);
static_assert(SandsSendsBand::NTAP  == SandsMacroSendIds::TAP_KINDS);
static_assert(SandsSendsBand::NPAR  == SandsMacroSendIds::DIST_PARAMS);

} // namespace redDot
