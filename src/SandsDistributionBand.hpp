#pragma once
// SandsDistributionBand — the Distribution panel re-hosted as a fold band.
//
// WHAT IS HERE: the 56 store-backed distribution knobs (7 lanes x 8 params), the 56 mod
// jacks, and the 7 lane-focus dots.
//
// WHAT IS NOT HERE YET: the permanent curve editor. Its space IS reserved -- the band's
// extent runs to the editor's right edge -- so the layout is final and only the editor's
// contents are missing. It is left out on purpose rather than for lack of time: the editor
// carries live view state (view_, stagesView_, kView_, memberView_, the dual atom/gap
// exchange) that is rebuilt per draw from the current lane and warp reading, and moving that
// into a band is the part most likely to go wrong silently. Shipping it separately means a
// feel-test of this band tells you about the knobs, jacks and placement rather than about
// the editor.
//
// THE ROLE IS THE GROUP'S, NOT A MODULE FLAG. The standalone expander branches every getter
// and setter on mod->macroRole, an atomic on the expander module. A band has no such module:
// it is hosted by the container. But the ROLE is fixed by which group hosts the band -- Macro
// for the Sands Macro container, East for the East one (GROUP_PANEL_INVENTORY.md §2 lists the
// two roles as separate band instances). So the role arrives as a constructor argument and
// the atomic disappears, which also makes the band reusable by the East group unchanged.
//
// Geometry comes from SandsDistributionBandGeometry.hpp, which is checked against the panel
// art by test/lint_dist_band_geometry.py. Port ids come from SandsMacroIds.hpp's frozen
// union, verified by test/test_sands_macro_ports.cpp.

#include <rack.hpp>

#include <string>
#include <vector>

#include "Monsoon.hpp"
#include "SandsDistributionBandGeometry.hpp"
#include "SandsDistributionExpander.hpp"   // SandsDistributionIds: modInputId, PARAM_CAPTIONS
#include "ui/Controls.hpp"                 // Tag_Grey_Trim_Bar
#include "ui/DexpFocusButton.hpp"          // the lane-focus dot
#include "ui/FoldContainer.hpp"
#include "ui/ModuleLookup.hpp"             // lookupMonsoon
#include "ui/StoreBound.hpp"               // placeStoreKnob
#include "ui/WarpCurvePopup.hpp"           // paramValue / withParam
#include "dsp/WarpStages.hpp"              // kTiltMax / kAtomMassMax / kAtomLevelDefault

namespace redDot {

struct SandsDistributionBand : fold::IFoldBand {
    static constexpr int LANES = sandsDist::LANES;
    static constexpr int NPAR  = sandsDist::NPAR;

    // THE BAND IS GROUP-AGNOSTIC. It used to hardcode sandsMacro::kDistribution as its id and
    // sandsMacro::inputBase() for its port base, which made it reusable in name only: the East
    // group gives Distribution band id 1 and port base 47, where Macro gives it 2 and 39.
    // Building the East container is what exposed that -- the role argument was there for reuse
    // while the ids silently were not.
    //
    // So the container supplies all three from its OWN frozen enum:
    //   macroRole - Macro writes the GLOBAL warp row, East the displayed voice's
    //   bandId    - this group's id for this band (persisted in FoldState)
    //   inBase    - this band's slice of this group's union
    // declarePorts cross-checks inBase against the base the container's port plan computes, so
    // the constructor value and the plan have to agree.
    SandsDistributionBand(bool macroRole, int bandId, int inBase)
        : macroRole_(macroRole), bandId_(bandId), inBase_(inBase) {}

    // ── IFoldBand ──
    int         bandId()          const override { return bandId_; }
    const char* title()           const override { return "DISTRIBUTION"; }
    // FOLLOWS THE COLUMN VISIBILITY: the container's minContentHp() reads this, so hiding a
    // group narrows the module. All groups shown it is exactly BAND_WIDTH_MM (asserted in the
    // geometry header, where the gaps sum to it).
    float       contentExtentPx() const override {
        return fold::mmToPx(columnLayout().widthMm);
    }
    // NOT a jack panel despite its 56 jacks. isJackPanel() drives EDGE-PINNING, and this is a
    // 48.75 HP band of knobs with a jack column inside it, not a narrow edge strip. See the
    // The cabled-removal guard used to key on this same flag, which was the wrong question to
    // ask of this band; it takes a port count now. See FoldContainer::toggleBand.
    bool        isJackPanel()     const override { return false; }
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    // The panel's own jack count, not a group constant: both groups host the same 56.
    int inCount()  const override { return LANES * NPAR; }
    int outCount() const override { return 0; }

    // The container passes this band's slice of the frozen union. Local id is the expander's
    // own modInputId(l, p), so the tooltips and the ordering match the standalone panel.
    void declarePorts(rack::engine::Module* m, int inBase, int /*outBase*/) const override {
        if (!m) return;
        // The container's port plan and the base this band was constructed with must agree.
        // They come from the same frozen enum by two routes (planPorts walks the declared band
        // list; the constructor is handed inputBase(id)), so a disagreement means the band list
        // and the enum have drifted apart -- which is how cables move in saved patches.
        if (inBase != inBase_) return;
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;
        for (int l = 0; l < LANES; ++l)
            for (int p = 0; p < NPAR; ++p)
                m->configInput(inBase + SandsDistributionIds::modInputId(l, p),
                               std::string(laneNames[l]) + " distribution "
                               + SandsDistributionIds::PARAM_CAPTIONS[p] + " mod");
    }

    // ── COLUMN GROUPS ──
    // The table is in the geometry header; this holds only which groups are shown. Default:
    // all of them, so a fresh module shows everything and the person hides what they do not
    // need.
    int  columnGroupCount() const override { return sandsDist::kColCount; }
    bool columnGroupVisible(int g) const override {
        return (g >= 0 && g < sandsDist::kColCount) ? colVisible_[g] : true;
    }
    // The editor's span is always on. Nothing is placed in it yet -- the curve editor is a
    // later piece -- and offering to hide reserved-but-empty space would be a menu entry that
    // appears to do nothing on a panel and then silently changes what the band is for.
    bool columnGroupAlwaysOn(int g) const override { return g == sandsDist::kColEditor; }
    void setColumnGroupVisible(int g, bool on) override {
        if (g >= 0 && g < sandsDist::kColCount) colVisible_[g] = on;
    }
    const char* columnGroupName(int g) const override {
        switch (g) {
            case sandsDist::kColFocus:    return "Lane focus";
            case sandsDist::kColKnobs:    return "Parameter knobs";
            case sandsDist::kColModJacks: return "Mod jacks";
            case sandsDist::kColEditor:   return "Curve editor";
            default:                      return "";
        }
    }
    // Derived by scanning the geometry header's one id -> group mapping, not a second table.
    void columnGroupPorts(int g, std::vector<int>& localIn,
                          std::vector<int>& /*localOut*/) const override {
        for (int i = 0; i < sandsDist::MOD_IN_COUNT; ++i)
            if (sandsDist::inputColGroup(i) == g) localIn.push_back(i);
    }

    std::vector<fold::ColumnGroup> columnGroups() const {
        std::vector<fold::ColumnGroup> g;
        g.reserve(sandsDist::kColCount);
        for (int i = 0; i < sandsDist::kColCount; ++i)
            g.push_back({i, sandsDist::COL_GROUP_X[i], colVisible_[i], columnGroupAlwaysOn(i)});
        return g;
    }
    fold::ColumnLayout columnLayout() const {
        return fold::layoutColumnGroups(columnGroups(), sandsDist::COL_BOUND_MM);
    }

    void releasePlaced() override {
        for (rack::widget::Widget* w : placed) {
            if (w && w->parent) w->parent->removeChild(w);
            delete w;
        }
        placed.clear();
    }

    void place(rack::app::ModuleWidget* host, float x0Px) override {
        if (!host) return;
        rack::engine::Module* hostModule = host->module;
        auto resolveMon = [hostModule]() -> Monsoon* { return redDot::lookupMonsoon(hostModule); };
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;

        // The expander's own slot law, verbatim: the DISPLAYED voice, resolved at call time.
        // Note this is displayedVoice(), not the Sends band's sendVoice() -- the two bands read
        // different slots and sharing a helper would have quietly picked one.
        const auto slotLiveFrom = [](Monsoon* mm) {
            return mm ? mm->engine.pe.displayedVoice().v : 0;
        };
        const bool role = macroRole_;

        // x0 arrives in PIXELS; the stations are in the mm the generator emits.
        const float x0Mm = x0Px / fold::kMmPx;
        const auto at = [x0Mm](float mmX, float mmY) {
            return rack::math::Vec(mmX + x0Mm, mmY);
        };

        // The column layout: a hidden group places nothing, and the groups right of it were
        // already laid out into the space it gave back. gx() is a group's laid-out x in
        // band-relative mm, so it replaces the authored knobXRel/jackXRel/focusXRel.
        const fold::ColumnLayout layout = columnLayout();
        const auto gx = [&layout](int g) {
            return fold::columnSlotById(layout, g).xMm - sandsDist::ORIGIN_MM;
        };
        const auto on = [&layout](int g) { return fold::columnSlotById(layout, g).shown; };

        // ── the 56 store-backed distribution knobs ──
        // SETTER LIFETIME: the expander's comment applies unchanged -- setters may be replayed
        // by Rack history, so they capture by-value indices only and resolve the slot at call
        // time. The band captures no module pointer at all, which is one fewer thing to dangle
        // than the expander had.
        if (on(sandsDist::kColKnobs)) for (int l = 0; l < LANES; ++l) {
            for (int p = 0; p < NPAR; ++p) {
                float lo = 0.f, hi = 1.f, def = 0.f;
                if (p == 2) { lo = -(float)dotModular::warpStages::kTiltMax; hi = (float)dotModular::warpStages::kTiltMax; def = 0.f; }
                if (p == 3) { lo = 0.f; hi = 1.f; def = (float)dotModular::warpStages::kAtomLevelDefault; }
                if (p == 4) { lo = 0.f; hi = (float)dotModular::warpStages::kAtomMassMax; def = 0.f; }
                if (p == 5) { lo = -1.f; hi = 1.f; def = 0.f; }   // WARP: signed, the sign is the reading
                if (p == 6) { lo = 0.f; hi = 1.f; def = (float)dotModular::warpStages::kGapLocDefault; }
                if (p == 7) { lo = 0.f; hi = 1.f; def = (float)dotModular::warpStages::kGapSizeDefault; }

                placed.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(host,
                    at(gx(sandsDist::kColKnobs)
                       + sandsDist::colMemberXRel(sandsDist::KNOB_X0
                                                  + (float)visualCol(p) * sandsDist::KNOB_DX,
                                                  sandsDist::kColKnobs),
                       sandsDist::rowY(l)),
                    resolveMon, lo, hi, def,
                    std::string(laneNames[l]) + " " + SandsDistributionIds::PARAM_CAPTIONS[p],
                    [l, p, role, slotLiveFrom](Monsoon& m) -> float {
                        const int slot = slotLiveFrom(&m);
                        switch (p) {
                            case 0: case 1: {
                                const dotModular::WarpF f = role ? m.getGlobalWarpF(l) : m.getWarpF(slot, l);
                                return (float)dotModular::WarpCurvePopup::paramValue(f, p);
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
                    [l, p, role, slotLiveFrom](Monsoon& m, float v) {
                        const int slot = slotLiveFrom(&m);
                        switch (p) {
                            case 0: case 1: {
                                const dotModular::WarpF f = role ? m.getGlobalWarpF(l) : m.getWarpF(slot, l);
                                dotModular::WarpF nf = dotModular::WarpCurvePopup::withParam(f, p, (double)v, m.editor.warp);
                                if (role) { m.setGlobalWarpF(l, nf); m.requestWarpRebuildLaneDelegating(l); }
                                else      { m.setWarpF(slot, l, nf); m.requestWarpRebuildVoiceLane(slot, l); }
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
                            default: break;
                        }
                    }));
            }
        }

        // ── the 56 mod jacks ──
        // The port widget is just a child (Rack's addInput "just calls addChild() with
        // additional checking", and getInput scans children), so releasePlaced's
        // removeChild + delete is the right teardown for these too.
        const int inBase = inBase_;   // this group's slice, handed in at construction
        if (on(sandsDist::kColModJacks)) for (int l = 0; l < LANES; ++l)
            for (int p = 0; p < NPAR; ++p) {
                const rack::math::Vec c = at(
                    gx(sandsDist::kColModJacks)
                        + sandsDist::colMemberXRel(sandsDist::JACK_X0
                                                   + (float)visualCol(p) * sandsDist::JACK_DX,
                                                   sandsDist::kColModJacks),
                    sandsDist::rowY(l));
                auto* jack = rack::createInputCentered<rack::componentlibrary::PJ301MPort>(
                    rack::mm2px(c), hostModule,
                    inBase + SandsDistributionIds::modInputId(l, p));
                host->addInput(jack);   // == addChild plus Rack's own port checking
                placed.push_back(jack);
            }

        // ── the 7 lane-focus dots ──
        if (on(sandsDist::kColFocus)) for (int l = 0; l < LANES; ++l) {
            auto* b = new DexpFocusButton();
            b->lane = l;
            b->selected = &editorLane_;
            b->isLight = []() { return false; };    // the container owns theme; dark for now
            b->box.size = rack::mm2px(rack::math::Vec(5.4f, 5.4f));
            b->box.pos = rack::mm2px(at(gx(sandsDist::kColFocus), sandsDist::rowY(l)))
                             .minus(b->box.size.div(2.f));
            host->addChild(b);
            placed.push_back(b);
        }
    }

    void draw(const rack::widget::Widget::DrawArgs& /*args*/, float /*x0Px*/) const override {
        // No band art yet. The container paints the background and the dividers; the knobs,
        // jacks and dots draw themselves as children. The painted lane recesses and the
        // editor well arrive with the editor.
    }

private:
    // The panel draws the params in VISUAL_ORDER, not store order: gen_sands_distribution.py
    // lists [0,1,2,3,4,6,7,5], so warp (store index 5) is drawn LAST, after the gap pair. A
    // band that walked columns in store order would put warp where gaploc belongs.
    static int visualCol(int storeParam) {
        constexpr int kVisualOrder[sandsDist::NPAR] = { 0, 1, 2, 3, 4, 6, 7, 5 };
        for (int col = 0; col < sandsDist::NPAR; ++col)
            if (kVisualOrder[col] == storeParam) return col;
        return storeParam;
    }

    bool macroRole_ = true;
    int  bandId_ = -1;
    int  inBase_ = 0;
    // All shown by default. The container persists the hidden ones.
    bool colVisible_[sandsDist::kColCount] = { true, true, true, true };
    static_assert(sandsDist::kColCount == 4,
                  "colVisible_'s initialiser is written out, so a new column group needs one "
                  "more true here -- without it the new group defaults to hidden on a fresh "
                  "module, which looks like it was never built");

    int  editorLane_ = 0;      // which lane the (not yet placed) editor would show
    std::vector<rack::widget::Widget*> placed;
};

}  // namespace redDot
