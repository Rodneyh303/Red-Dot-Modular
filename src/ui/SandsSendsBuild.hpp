#pragma once
// SandsSendsBuild.hpp — the ONE builder for the Sends control grid.
//
// CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §2 (the Sends band on the kSandsMacroHostDescriptor
// pattern). The three control families the panel places — 28 mix-in sends, 14 PRE/POST taps,
// 56 distribution-param sends (98 store-backed knobs, NO jacks) — moved out of
// SandsMacroSendSubpanel.cpp's widget ctor VERBATIM. Nothing about what each control is or what
// store field it touches changed; the no-impact wiring golden
// (test/goldens/wiring_sands_macro_send.txt) pins that, and audit_anchor_bind.py now scans this
// header alongside the .cpp so the binds it records are the same lines.
//
// WHY A SHARED BUILDER, the same reason as SandsDistributionBuild.hpp: the standalone and the
// fold band must place the SAME controls from ONE body, so a band can never re-derive a panel's
// placement. The builder is a free function over the kit: it calls the widget's OWN bind* after
// pointing the kit at a ControlSite. The standalone passes siteFromPanel (findNamed+centerOf
// verbatim — bit-identical placement); the band passes siteFromBand (the §3 transform). The
// panel and the band both read SandsGrid's lane ladder now (gen_sands_macro_send.py was
// regenerated off it, like gen_sands_distribution.py), so the band needs no vertical override:
// the SVG anchors the site reads already sit on the shared ladder.
//
// THE SEND VOICE is the addressing, not the displayed voice (CC_FIX_SEND_VOICE_FROM_MACRO): the
// Macro strip's voice tab publishes PatternEngine::sendVoice and this panel authors THAT voice's
// row, resolved LIVE per read. So the builder carries its OWN slot resolver (sendVoice), NOT
// W::slotLiveFrom — the band host's W::slotLiveFrom reads displayedVoice, which is East's own
// selection and the wrong row for a send.
//
// macroRoleOf is in the signature only to match FoldBandDescriptor::place (the shape FoldBand
// calls). The sends have no global-vs-per-voice role — they always write the send voice's own
// row — so it is unused here; the standalone passes a dummy.

#include <functional>
#include <string>

// src/ui/ headers reach siblings plain and other dirs with ../, the convention
// SandsDistributionBuild.hpp uses (the plugin build has no -Isrc).
#include "ControlSite.hpp"
#include "StoreBound.hpp"                   // bindStoreKnob (the de-param law)
#include "Controls.hpp"                     // Tag_Grey_Trim_Bar (the family's knob face)
#include "../SandsMacroSendSubpanel.hpp"    // SandsMacroSendIds (counts + captions)
#include "../Monsoon.hpp"                    // Monsoon accessors + dotModular::WarpBank
#include "../dsp/LaneMapping.hpp"           // dotModular::SandsLaneNames::EDITOR

namespace redDot {

template <class W>
void buildSandsSendsControls(W* w, const ControlSite& site,
                             std::function<bool()> /*macroRoleOf*/,
                             std::function<Monsoon*()> resolveMon) {
    using namespace rack;

    // Point every bind* below at the site (§2 seam). siteFromPanel wraps the kit's own
    // findNamed+centerOf, so the standalone places bit-identically; a band's siteFromBand shifts
    // the same names by the §3 transform.
    w->kitBindSite(site);

    constexpr int LANES = SandsMacroSendIds::LANES;
    constexpr int NITEM = SandsMacroSendIds::SEND_ITEMS;
    constexpr int NTAP  = SandsMacroSendIds::TAP_KINDS;
    constexpr int NPAR  = SandsMacroSendIds::DIST_PARAMS;

    static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;

    // The SEND VOICE, resolved LIVE per read — the subpanel's static slotLiveFrom, moved here.
    // Capture-less, so the setters below hold it by value the same way they hold their indices.
    const auto slotLiveFrom = [](Monsoon* m) { return m ? m->engine.pe.sendVoice().v : 0; };

    // SETTER LIFETIME LAW: setters capture ONLY by-value indices + the capture-less slot resolver
    // (no widget, no module pointer — the store module arrives as the argument); the shared slot
    // resolves at CALL time off the Monsoon the StoreKnob already resolved.

    // 1) the mix-in sends (bipolar -1..1, default 0 = opt-in) — anchor param_msend_<l>_<item>,
    //    store editor.macroSend.
    for (int l = 0; l < LANES; ++l)
        for (int item = 0; item < NITEM; ++item)
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
                "param_msend_" + std::to_string(l) + "_" + std::to_string(item),
                resolveMon, -1.f, 1.f, 0.f,
                std::string(laneNames[l]) + " mix-in "
                    + SandsMacroSendIds::SEND_CAPTIONS[item] + " (send voice)",
                [l, item, slotLiveFrom](Monsoon& m) { return m.getMacroSend(slotLiveFrom(&m), l, item); },
                [l, item, slotLiveFrom](Monsoon& m, float v) { m.setMacroSend(slotLiveFrom(&m), l, item, v); });

    // 2) the PRE/POST taps (0..1, default 1.0 = POST) — anchor param_mtap_<l>_<k>, store
    //    editor.macroTap.
    for (int l = 0; l < LANES; ++l)
        for (int k = 0; k < NTAP; ++k)
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
                "param_mtap_" + std::to_string(l) + "_" + std::to_string(k),
                resolveMon, 0.f, 1.f, 1.f,
                std::string(laneNames[l]) + " "
                    + SandsMacroSendIds::TAP_CAPTIONS[k] + " send tap (PRE-POST, send voice)",
                [l, k, slotLiveFrom](Monsoon& m) { return m.getMacroTap(slotLiveFrom(&m), l, k); },
                [l, k, slotLiveFrom](Monsoon& m, float v) { m.setMacroTap(slotLiveFrom(&m), l, k, v); });

    // 3) the distribution-param send amounts (0..1, default full; the setter pairs the write with
    //    the pending rebuild scope so the changed fold lands in the baked mirror) — anchor
    //    param_mdist_<l>_<p>, store editor.warp.distSend.
    for (int l = 0; l < LANES; ++l)
        for (int p = 0; p < NPAR; ++p)
            redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(w,
                "param_mdist_" + std::to_string(l) + "_" + std::to_string(p),
                resolveMon, 0.f, 1.f, dotModular::WarpBank::kDistSendDefault,
                std::string(laneNames[l]) + " dist-send "
                    + SandsMacroSendIds::DIST_CAPTIONS[p] + " (send voice)",
                [l, p, slotLiveFrom](Monsoon& m) { return m.getDistSend(slotLiveFrom(&m), l, p); },
                [l, p, slotLiveFrom](Monsoon& m, float v) {
                    const int slot = slotLiveFrom(&m);
                    m.setDistSend(slot, l, p, v);
                    m.requestWarpRebuildVoiceLane(slot, l);
                });
}

}  // namespace redDot
