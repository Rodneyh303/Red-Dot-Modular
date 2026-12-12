#pragma once
// SandsDistributionBuild.hpp — the ONE builder for the Distribution control grid.
//
// CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1 (Distribution). The three control
// families the panel places — 56 store knobs, 56 mod jacks, 7 lane-focus buttons —
// moved out of SandsDistributionExpander.cpp's widget ctor VERBATIM. Nothing about
// what each control is or what store field it touches changed; the no-impact wiring
// golden (test/goldens/wiring_sands_distribution.txt) pins that.
//
// WHY A SHARED BUILDER. The standalone and the fold band must place the SAME
// controls from ONE body, so a band can never re-derive a panel's placement (the
// bug class this arc exists to end). The builder is a free function over the kit:
// it calls the widget's OWN bind* (so the call sites are byte-identical and the
// golden is unchanged) after pointing the kit at a ControlSite. The standalone
// passes siteFromPanel (findNamed+centerOf verbatim — bit-identical placement); the
// band will pass siteFromBand (the §3 transform) in step 1b.
//
// W is the kit-composed ModuleWidget (SandsDistributionExpanderWidget): templated so
// the builder reaches the widget's knob registry (knobs_) and lane-focus state
// (editorLane_/themeLight_) and calls its kit bind* without a second type.
//
// resolveMon is the CALLER's "find the Monsoon" (CC_PROMPT_SANDS_STEP2_MACRO §2b.3). The
// builder used to call redDot::lookupMonsoon on the module it was handed, which forced that
// module to be one the chain walk starts from. Now the resolver is injected the way the role
// is: the standalone passes a walk from its own module, a band passes a walk from the
// container. The builder never names a module, so there is no module parameter: the two
// callables carry everything that was the module's job (the role read and the resolve).

#include <functional>
#include <string>

// src/ui/ headers reach siblings plain and other dirs with ../, the convention
// SandsEditorFeed.hpp uses (the plugin build has no -Isrc; includes resolve
// relative to this file's directory).
#include "ControlSite.hpp"
#include "../SandsDistributionBandGeometry.hpp"   // sandsDist::FOCUS_SIZE_MM — ONE copy of the button size
#include "ModuleLookup.hpp"          // redDot::lookupMonsoon
#include "StoreBound.hpp"            // bindStoreKnob (the de-param law)
#include "Controls.hpp"             // Tag_Grey_Trim_Bar (the popup's knob face)
#include "DexpFocusButton.hpp"       // the lane-focus dot
#include "FlatPort.hpp"            // FlatPJ301MPort (framebuffer-free jack)
#include "WarpCurvePopup.hpp"        // paramValue/withParam/warpParamSpec
#include "SandsEditorFeed.hpp"       // distCurF — the kind read must match what the editor draws
#include "../SandsDistributionExpander.hpp"  // SandsDistributionIds + Monsoon accessors
#include "../dsp/LaneMapping.hpp"    // dotModular::SandsLaneNames::EDITOR
#include "../dsp/WarpStages.hpp"     // kTiltMax / kAtomMassMax / kAtomLevelDefault

namespace redDot {

// macroRoleOf: true = write the GLOBAL warp row, false = the displayed voice's own row.
// It is a CALLABLE, not a bool, because the two callers differ in kind. For the standalone
// expander the role is a TOPOLOGY answer that changes while the patch runs -- drag it from a
// Macro chain to an East one and every knob below must follow -- so it passes a live read of
// its own memo. For a fold band the role is fixed by which group hosts it, so FoldBand passes
// its descriptor's constant. Nothing stores a copy: the container used to carry an
// atomic<bool> macroRole, which was a cached answer to "which module am I" and defaulted to
// true, so an East container would have silently written the global row.
template <class W>
void buildSandsDistributionControls(W* w, const ControlSite& site,
                                    std::function<bool()> macroRoleOf,
                                    std::function<Monsoon*()> resolveMon) {
    using namespace rack;
    using namespace dotModular;   // WarpF / WarpCurvePopup / warpEffKind / SandsLaneNames,
                                  // the same names the .cpp's anon namespace pulled in
    namespace warpStages = dotModular::warpStages;

    // Point every bind* below at the site (§2 seam). siteFromPanel wraps the kit's
    // own findNamed+centerOf, so the standalone places bit-identically; a band's
    // siteFromBand shifts the same names by the §3 transform.
    w->kitBindSite(site);

    constexpr int LANES = SandsDistributionIds::LANES;
    constexpr int NPAR  = SandsDistributionIds::PARAMS_PER_LANE;

    static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;

    // ── the 56 store-backed distribution controls (7 lanes x 8 params) ────
    // SETTER LIFETIME LAW: setters may be replayed by Rack history, so they
    // capture ONLY the role callable (which itself holds a module pointer or a
    // constant bool — the same class of anchor Rack's own history entries hold)
    // + by-value indices; the shared slot resolves at CALL time off the Monsoon
    // StoreKnob already resolved. The widget never rides a setter (it dies with
    // the module; a replay window would dangle), so the setter does not capture
    // resolveMon — StoreKnob hands it the live Monsoon as m.
    for (int l = 0; l < LANES; ++l) {
        for (int p = 0; p < NPAR; ++p) {
            float lo = 0.f, hi = 1.f, def = 0.f;
            if (p == 2) { lo = -(float)warpStages::kTiltMax; hi = (float)warpStages::kTiltMax; def = 0.f; }
            if (p == 3) { lo = 0.f; hi = 1.f; def = (float)warpStages::kAtomLevelDefault; }
            if (p == 4) { lo = 0.f; hi = (float)warpStages::kAtomMassMax; def = 0.f; }
            // 5 WARP — THE BIDIRECTIONAL DEPTH: a SIGNED axis [-1,+1], 0 = no warp,
            // the sign IS the reading (+ the member's quantile, - the dual's).
            if (p == 5) { lo = -1.f; hi = 1.f; def = 0.f; }
            if (p == 6) { lo = 0.f; hi = 1.f; def = (float)warpStages::kGapLocDefault; }   // GAPLOC
            if (p == 7) { lo = 0.f; hi = 1.f; def = (float)warpStages::kGapSizeDefault; }  // GAPSIZE
            auto* k = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                w, "param_dexp_" + std::to_string(l) + "_" + std::to_string(p),
                resolveMon, lo, hi, def,
                std::string(laneNames[l]) + " " + SandsDistributionIds::PARAM_CAPTIONS[p],
                // getValue — NULLARY (StoreKnob calls it at draw/drag time;
                // role + shared slot resolve LIVE).
                [macroRoleOf, l, p](Monsoon& m) -> float {
                    const bool role = macroRoleOf();
                    const int slot = W::slotLiveFrom(&m);
                    switch (p) {
                        case 0: case 1: {
                            const WarpF f = role ? m.getGlobalWarpF(l) : m.getWarpF(slot, l);
                            return (float)WarpCurvePopup::paramValue(f, p);
                        }
                        case 2: return role ? m.getGlobalWarpTilt(l)      : m.getWarpTilt(slot, l);
                        case 3: return role ? m.getGlobalWarpAtomLevel(l) : m.getWarpAtomLevel(slot, l);
                        case 4: return role ? m.getGlobalWarpAtomMass(l)  : m.getWarpAtomMass(slot, l);
                        case 5: return role ? m.getGlobalWarpW(l)         : m.getWarpW(slot, l);
                        case 6: return role ? m.getGlobalWarpGapLoc(l)    : m.getWarpGapLoc(slot, l);
                        case 7: return role ? m.getGlobalWarpGapSize(l)   : m.getWarpGapSize(slot, l);
                        default: return role ? m.getGlobalWarpW(l)        : m.getWarpW(slot, l);
                    }
                },
                [macroRoleOf, l, p](Monsoon& m, float v) {
                    const bool role = macroRoleOf();
                    const int slot = W::slotLiveFrom(&m);
                    switch (p) {
                        case 0: case 1: {
                            const WarpF f = role ? m.getGlobalWarpF(l) : m.getWarpF(slot, l);
                            WarpF nf = WarpCurvePopup::withParam(f, p, (double)v, m.editor.warp);
                            if (role) { m.setGlobalWarpF(l, nf); m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpF(slot, l, nf);  m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        }
                        case 2:
                            if (role) { m.setGlobalWarpTilt(l, v);      m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpTilt(slot, l, v);      m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        case 3:
                            if (role) { m.setGlobalWarpAtomLevel(l, v); m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpAtomLevel(slot, l, v); m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        case 4:
                            if (role) { m.setGlobalWarpAtomMass(l, v);  m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpAtomMass(slot, l, v);  m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        case 5:
                            if (role) { m.setGlobalWarpW(l, v);         m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpW(slot, l, v);         m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        case 6:
                            if (role) { m.setGlobalWarpGapLoc(l, v);    m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpGapLoc(slot, l, v);    m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        case 7:
                            if (role) { m.setGlobalWarpGapSize(l, v);   m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpGapSize(slot, l, v);   m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                        default:
                            if (role) { m.setGlobalWarpW(l, v);         m.requestWarpRebuildLaneDelegating(l); }
                            else      { m.setWarpW(slot, l, v);         m.requestWarpRebuildVoiceLane(slot, l); }
                            break;
                    }
                });
            w->knobs_[l][p] = k;
            // P1/P2: the kind window (refreshDistKindWindows, below) + the lock.
            // (the spec's unused-param law: absent -> a locked, harmless control.)
            if (p <= 1) {
                k->lockWhen = [macroRoleOf, resolveMon, l, p]() -> bool {
                    Monsoon* m = resolveMon();
                    if (!m) return true;
                    const bool role = macroRoleOf();
                    const WarpF& f = role ? m->getGlobalWarpF(l) : m->getWarpF(W::slotLiveFrom(m), l);
                    const int kind = dotModular::warpEffKind(f);
                    const auto spec = WarpCurvePopup::warpParamSpec(kind, p);
                    if (!spec.present) return true;        // the kind has no such param
                    // THE INERT-PARAM LOCK (2026-12-10). A param can be present for its KIND and
                    // still be powerless at the SIBLING's current value, because some authoring
                    // bases have a degenerate corner. Kumaraswamy is the one Rodney hit: its
                    // basis is (mode, conc), and at conc == 1 the distribution IS uniform --
                    // abFromModeConc returns a = b = 1 "uniform; the mode is irrelevant" for
                    // EVERY mode, and modeConcFromAb reads (1,1) back as the 0.5 sentinel. So
                    // P1 jumped to 0.5 and then would not move until P2 came off its floor.
                    // That is correct maths saying nothing: the uniform distribution has no mode.
                    //
                    // Stated generally rather than special-cased: write BOTH ends of this
                    // param's own window and READ EACH BACK. If the member cannot tell them
                    // apart, moving the knob cannot change anything, so lock it. Two mints per
                    // knob per draw (14 knobs here), pure arithmetic.
                    //
                    // Compared through warpParamValue rather than with WarpF == WarpF. The
                    // variant comparison links fine on clang and gcc/ELF and FAILS on MinGW:
                    // std::__detail::__variant::__compare instantiates lambdas that ld cannot
                    // export from the plugin DLL ("symbol wrong type (4 vs 3)"), which broke
                    // Rodney's Windows build. Nothing else in the tree compares a WarpF -- the
                    // editor feed's change-detector uses memcmp -- so this was the only site
                    // that pulled those symbols in. Do NOT reintroduce operator== on a WarpF.
                    const double atLo = dotModular::warpParamValue(
                        dotModular::warpWithParam(f, p, spec.lo), p);
                    const double atHi = dotModular::warpParamValue(
                        dotModular::warpWithParam(f, p, spec.hi), p);
                    return atLo == atHi;
                };
            }
        }
    }

    // ── the 56 mod jacks (one per param per lane — the spec's patchable
    // dynamic-MO surface; inert until the send-bus commit; the gap jacks are
    // APPENDED at input ids 42..55, the pre-gap 42 keep their ids) ──────────
    for (int l = 0; l < LANES; ++l)
        for (int p = 0; p < NPAR; ++p)
            // FlatPJ301MPort, not PJ301MPort: 56 stock jacks means 56 GL framebuffers to
            // allocate and first-paint, which is what made them fill in row by row while
            // the framebuffer-free StoreKnobs beside them appeared at once. See FlatPort.hpp.
            w->template bindInput<FlatPJ301MPort>(
                "input_dexpmod_" + std::to_string(l) + "_" + std::to_string(p),
                SandsDistributionIds::modInputId(l, p));

    // ── the 7 lane-focus buttons (which lane the editor shows) ────────────
    for (int l = 0; l < LANES; ++l) {
        w->template bindWidget<DexpFocusButton>(
            "param_dfocus_" + std::to_string(l),
            std::function<void(DexpFocusButton*)>([w, l](DexpFocusButton* b) {
                b->lane = l;
                b->selected = &w->editorLane_;
                b->isLight = [w]() { return w->themeLight_; };
                b->box.size = mm2px(Vec(sandsDist::FOCUS_SIZE_MM, sandsDist::FOCUS_SIZE_MM));
            }));
    }
}

// ── THE PER-KIND P1/P2 WINDOW REFRESH (shared, 2026-12-10) ──────────────────────────────────
// Moved out of SandsDistributionExpander's step() VERBATIM, because the fold band never had it
// and the omission showed in Rack two ways at once (Rodney, 2026-12-10): the band's P1 and P2
// knobs froze, and the band's curve editor drew a distribution unlike the standalone's for the
// same settings.
//
// Why exactly those two symptoms: P1/P2 are the only params whose WINDOW depends on the
// distribution KIND, and this loop is the only thing that moves it. The builder above registers
// every knob into w->knobs_ and sets P1/P2's lockWhen -- and its own comment says the window
// refresh happens "in step()", which only the standalone implemented. So the band's P1/P2 kept
// the range they were CONSTRUCTED with: a value outside that range clamps, the knob stops
// responding, and the editor then draws a curve built from the clamped value instead of the
// authored one. It bit only for kinds whose window differs from the construction default, which
// is why both symptoms were intermittent.
//
// Call per frame from EVERY front; it does nothing until a lane's kind flips.
// W must carry knobs_[LANES][NPAR], lastKind_[LANES] (init -1) and slotLiveFrom.
template <class W>
inline void refreshDistKindWindows(W* w,
                                   const std::function<Monsoon*()>& resolveMon,
                                   const std::function<bool()>& macroRoleOf) {
    if (!w) return;
    Monsoon* m = resolveMon ? resolveMon() : nullptr;
    if (!m) return;
    const bool role = macroRoleOf ? macroRoleOf() : false;
    const int  slot = W::slotLiveFrom(m);
    for (int l = 0; l < SandsDistributionIds::LANES; ++l) {
        // the DUAL-aware kind: a dual's windows are its MEMBER's windows
        const int kind = dotModular::warpEffKind(redDot::distCurF(m, l, role, slot));
        if (kind == w->lastKind_[l]) continue;
        w->lastKind_[l] = kind;
        for (int p = 0; p <= 1; ++p) {
            auto* k = w->knobs_[l][p];
            if (!k) continue;
            const auto spec = dotModular::WarpCurvePopup::warpParamSpec(kind, p);
            k->minValue = spec.lo; k->maxValue = spec.hi; k->defaultValue = spec.def;
            k->label = std::string(dotModular::SandsLaneNames::EDITOR[l]) + " warp "
                     + (spec.present ? spec.label : "\u2014");
        }
    }
}

}  // namespace redDot
