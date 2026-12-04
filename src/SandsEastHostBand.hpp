#pragma once
// SandsEastHostBand — the East visual host's slot in the Sands East group.
//
// It declares the East host's 47 inputs and 7 outputs and places its controls: the lane
// editor and voice tabs, 28 CV jacks, 28 attenuverters, 7 spread trimpots, 7 warp-level knobs,
// 7 owner cells, 7 direction cells, 7 deleg-mod and 7 dir-mod jacks, 7 probability outs, and
// the voice-LOR strip's own row.
//
// EAST'S CONTROLS ARE PER-VOICE WHERE MACRO'S ARE GLOBAL. Macro edits getGlobalAtten(lane, c)
// and needs no voice at all; East edits getMacroAtten(SLOT, lane*4+c) for the selected tab.
// A store-backed setter resolves at call time and may be replayed by Rack history, so it
// cannot capture the widget whose member the selection would otherwise be -- which is why the
// selection lives on Monsoon::eastViewVoice. The standalone gets away with a widget member
// because its setters are the widget's own.
//
// It exists now for the same reason the Macro one does. Rack calls config() once per module
// and asserts on a re-call, so a container cannot grow its port space later. The East group's
// union is frozen at 103 in / 7 out (SandsEastIds.hpp), with the host on inputs 0..46 and
// Distribution starting at 47. Had the host been left out of the declared list until its
// panel existed, Distribution would have taken base 0 then and base 47 now -- moving every
// cable in every saved patch. That is why the reservation came first.
//
// Extent measured from the art it will host: res/panels/StraitsEastSandsVisual_48HP.svg,
// content 6.0..254.0 mm, per panel_src/measure_band_content.py. That is 48.82 HP of a 52 HP
// panel -- the container draws the chrome once, so the band contributes only its content.

#include <rack.hpp>

#include <algorithm>

#include "Monsoon.hpp"
#include "SandsEastHostBandGeometry.hpp"
#include "SandsEastIds.hpp"
#include "ui/FoldContainer.hpp"
#include "ui/GoldPolyPort.hpp"
#include "ui/ModuleLookup.hpp"
#include "ui/OwnerCell.hpp"            // OwnerCell, DirCell
#include "ui/SandsEditorFeed.hpp"      // the per-frame feed that makes the editor show anything
#include "ui/SandsVisualEditorV4.hpp"
#include "ui/StoreBound.hpp"           // placeStoreKnob
#include "ui/StoreEditAction.hpp"
#include "ui/TabButton.hpp"

namespace redDot {

struct SandsEastHostBand : fold::IFoldBand {
    static constexpr float ORIGIN_MM     = 6.f;
    static constexpr float BAND_RIGHT_MM = 254.f;
    static constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;   // 248 mm = 48.82 HP

    static constexpr int kBandId = sandsEast::kEastHost;

    // The group's port slice, handed in rather than assumed. Both bases are 0 today because
    // the host is first in the frozen band list, which is exactly why they are parameters: a
    // band that reads its base from "I am first" breaks silently the day anything precedes it.
    SandsEastHostBand(int inBase, int outBase) : inBase_(inBase), outBase_(outBase) {}

    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "EAST"; }
    // FOLLOWS THE COLUMN VISIBILITY: the container's minContentHp() reads this, so hiding a
    // group narrows the module. All groups shown it is BAND_WIDTH_MM plus the one jack radius
    // the centre-to-centre BAND_RIGHT_MM leaves out -- see COL_BOUND_MM.
    float       contentExtentPx() const override {
        return fold::mmToPx(columnLayout().widthMm);
    }
    // GROUP_PANEL_INVENTORY.md §3 marks the host JACKS, so it edge-pins.
    bool        isJackPanel()     const override { return true; }
    // East's host owns the group's 47 inputs and will carry its lane editor, the same job the
    // Macro host does. Hiding it would leave the Distribution knobs with no lanes to read
    // against and the group's whole jack field gone. The menu lists it as always shown.
    bool        alwaysOn()        const override { return true; }
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    int inCount()  const override { return sandsEast::kEastHostIn;  }
    int outCount() const override { return sandsEast::kEastHostOut; }

    // Empty on purpose: config() has reserved these ids from the counts above, and the port
    // widgets arrive with the host's controls. configInput here with no widget to point at
    // would put 47 tooltips on nothing -- the defect #434 removed from Intertropical.
    void declarePorts(rack::engine::Module* /*m*/, int /*inBase*/, int /*outBase*/) const override {}

    // ── COLUMN GROUPS ──
    int  columnGroupCount() const override { return sandsEastHost::kColCount; }
    bool columnGroupVisible(int g) const override {
        return (g >= 0 && g < sandsEastHost::kColCount) ? colVisible_[g] : true;
    }
    bool columnGroupAlwaysOn(int g) const override { return g == sandsEastHost::kColEditor; }
    void setColumnGroupVisible(int g, bool on) override {
        if (g >= 0 && g < sandsEastHost::kColCount) colVisible_[g] = on;
    }
    const char* columnGroupName(int g) const override {
        using namespace redDot::sandsEastHost;
        switch (g) {
            case kColJacks:    return "CV jacks";
            case kColAtten:    return "Attenuverters";
            case kColSpread:   return "Spread";
            case kColWarp:     return "Warp level";
            case kColEditor:   return "Lane editor";
            case kColOwner:    return "Owner";
            case kColDir:      return "Direction";
            case kColDelegMod: return "Delegation mod";
            case kColDirMod:   return "Direction mod";
            case kColProbOut:  return "Probability outs";
            default:           return "";
        }
    }
    // Derived by scanning the geometry header's one id -> group mapping, not a second table.
    void columnGroupPorts(int g, std::vector<int>& localIn,
                          std::vector<int>& localOut) const override {
        using namespace redDot::sandsEastHost;
        for (int i = 0; i < HOST_IN_COUNT; ++i)
            if (inputColGroup(i) == g) localIn.push_back(i);
        for (int o = 0; o < HOST_OUT_COUNT; ++o)
            if (outputColGroup(o) == g) localOut.push_back(o);
    }
    std::vector<fold::ColumnGroup> columnGroups() const {
        using namespace redDot::sandsEastHost;
        std::vector<fold::ColumnGroup> g;
        g.reserve(kColCount);
        for (int i = 0; i < kColCount; ++i)
            g.push_back({i, COL_GROUP_X[i], colVisible_[i], columnGroupAlwaysOn(i)});
        return g;
    }
    fold::ColumnLayout columnLayout() const {
        return fold::layoutColumnGroups(columnGroups(), sandsEastHost::COL_BOUND_MM);
    }

    void releasePlaced() override {
        for (rack::widget::Widget* w : placed_) {
            if (w && w->parent) w->parent->removeChild(w);
            delete w;
        }
        placed_.clear();
        editor_ = nullptr;
        tabs_   = nullptr;
    }

    void place(rack::app::ModuleWidget* host, float x0Px) override;
    void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const override;

    // RUNS EVERY FRAME, and the editor needs it to show anything at all. The editor holds no
    // engine pointer and polls nothing: every bar, window, chevron and playhead is PUSHED
    // into it from here. See ui/SandsEditorFeed.hpp.
    void step(rack::app::ModuleWidget* host) override {
        if (!host) return;
        Monsoon* m = redDot::lookupMonsoon(host->module);

        if (tabs_ && m) {
            const int stored = std::max(1, std::min(m->eastViewVoice, 16));
            if (tabs_->selectedIdx != stored - 1) tabs_->selectTab(stored - 1);
        }
        if (editor_) {
            const int viewVoice = m ? std::max(0, std::min(m->eastViewVoice - 1, 15)) : 0;
            redDot::feedEastEditor(editor_, m, viewVoice);
        }
    }

private:
    // THE SELECTED VOICE SLOT, resolved at CALL TIME from the store. 0 = V1/mono, 1..15 =
    // V2..V16, which is what every East accessor below indexes. Nothing captures a widget.
    static int slotOf(Monsoon* m) {
        if (!m) return 0;
        const int voice = std::max(1, std::min(m->eastViewVoice, 16));
        const int slot = dotModular::VoiceResolver::voiceSlot(voice);
        return (slot >= 0 && slot < dotModular::VoiceResolver::kVoiceSlots) ? slot : 0;
    }

    SandsVisualEditorV4* editor_ = nullptr;
    TabButtonGroup*      tabs_   = nullptr;
    int inBase_  = 0;
    int outBase_ = 0;
    std::vector<rack::widget::Widget*> placed_;

    // All shown by default. The container persists the hidden ones.
    bool colVisible_[sandsEastHost::kColCount] = {
        true, true, true, true, true, true, true, true, true, true
    };
    static_assert(sandsEastHost::kColCount == 10,
                  "colVisible_'s initialiser is written out, so a new column group needs one "
                  "more true here -- without it the new group defaults to hidden on a fresh "
                  "module, which looks like the group was never built");
};

// ── place() ────────────────────────────────────────────────────────────────────────────────
// x comes from the container; y is panel mm, the same split every band uses.
//
// Each column group is a guarded block: a hidden group places nothing, and the groups to its
// right were already laid out into the space it gave back, so there is no reflow step.
//
// EVERY SETTER RESOLVES THE SLOT AT CALL TIME via slotOf(mon()). Nothing captures the slot,
// because Rack's history can replay a setter long after the tab moved, and a captured slot
// would then write to whichever voice happened to be selected when the knob was built.
inline void SandsEastHostBand::place(rack::app::ModuleWidget* host, float x0Px) {
    if (!host) return;
    using namespace redDot::sandsEastHost;

    rack::engine::Module* hostModule = host->module;
    auto mon = [hostModule]() -> Monsoon* { return redDot::lookupMonsoon(hostModule); };

    const float x0Mm = x0Px / fold::kMmPx;
    const auto at = [x0Mm](float mmX, float mmY) { return rack::math::Vec(mmX + x0Mm, mmY); };

    const fold::ColumnLayout layout = columnLayout();
    const auto gx = [&layout](int g) {
        return fold::columnSlotById(layout, g).xMm - ORIGIN_MM;
    };
    const auto on = [&layout](int g) { return fold::columnSlotById(layout, g).shown; };
    const auto colX = [&gx](int g, float authoredX) {
        return gx(g) + colMemberXRel(authoredX, g);
    };

    static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;
    const int inBase = inBase_, outBase = outBase_;
    auto themeGold = [hostModule](redDot::GoldPolyPort* pp) {
        pp->lightTheme = [hostModule]() {
            Monsoon* m = hostModule ? redDot::lookupMonsoon(hostModule) : nullptr;
            return m && m->lightTheme;
        };
    };

    // ── kColEditor (always on): the voice tabs and the lane editor ──
    tabs_ = new TabButtonGroup(16, 1, (int)TAB_ROWS,
                               rack::mm2px(ED_W), rack::mm2px(TAB_BAND_H));
    tabs_->box.pos = rack::mm2px(at(gx(kColEditor), TAB_TOP));
    for (TabButton* tb : tabs_->tabs) {
        if (!tb) continue;
        tb->onPressed = [this, mon](int voiceIdx) {
            if (tabs_) tabs_->selectTab(voiceIdx);
            // The press writes the STORE, which is what every knob below reads back. step()
            // pulls the other way for changes that did not come from a press.
            if (Monsoon* m = mon()) m->eastViewVoice = voiceIdx + 1;
        };
    }
    host->addChild(tabs_);
    placed_.push_back(tabs_);

    editor_ = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
    editor_->setLaneCount(LANES);
    editor_->box.pos  = rack::mm2px(at(gx(kColEditor), editorTopY()));
    editor_->box.size = rack::mm2px(rack::math::Vec(ED_W, ED_H));
    editor_->layout.topPadding = 0.f;
    editor_->layout.botPadding = 0.f;
    editor_->showControlBar    = false;
    editor_->layout.rangeLaneH = rack::mm2px(rack::math::Vec(0.f, RANGE_H)).y;
    host->addChild(editor_);
    placed_.push_back(editor_);

    // ── THE PORTS: one walk of the id space, placed where the station table says ──
    for (int li = 0; li < HOST_IN_COUNT; ++li) {
        const PortStation s = inputStation(li);
        if (!on(s.group)) continue;
        const rack::math::Vec c = rack::mm2px(at(colX(s.group, s.xMm), s.yMm));
        // The type follows the group: the CV columns are plain PJ301M, the two gate-mod
        // columns are poly, as on the standalone.
        if (s.group == kColDirMod || s.group == kColDelegMod) {
            auto* j = rack::createInputCentered<redDot::GoldPolyPort>(c, hostModule, inBase + li);
            themeGold(j);
            host->addInput(j);
            placed_.push_back(j);
        } else {
            auto* j = rack::createInputCentered<rack::componentlibrary::PJ301MPort>(
                c, hostModule, inBase + li);
            host->addInput(j);
            placed_.push_back(j);
        }
    }
    for (int lo = 0; lo < HOST_OUT_COUNT; ++lo) {
        const PortStation s = outputStation(lo);
        if (!on(s.group)) continue;
        auto* o = rack::createOutputCentered<redDot::GoldPolyPort>(
            rack::mm2px(at(colX(s.group, s.xMm), s.yMm)), hostModule, outBase + lo);
        themeGold(o);
        host->addOutput(o);
        placed_.push_back(o);
    }

    // ── kColAtten: 28 lane CV depths + the LOR strip's 3 ──
    if (on(kColAtten)) {
        static const char* const CN[4] = { "Length", "Offset", "Rotation", "Spread" };
        for (int l = 0; l < LANES; ++l)
            for (int c = 0; c < 4; ++c)
                placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                    host, at(colX(kColAtten, ATTEN_X[c]), laneCentreY(l)), mon,
                    -1.f, 1.f, 0.f, std::string(EDN[l]) + " " + CN[c] + " depth",
                    [l, c](Monsoon& m)          { return m.getMacroAtten(slotOf(&m), l * 4 + c); },
                    [l, c](Monsoon& m, float v) { m.setMacroAtten(slotOf(&m), l * 4 + c, v); }));
        static const char* const VCN[3] = { "Length", "Offset", "Rotation" };
        for (int i = 0; i < 3; ++i)
            placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                host, at(colX(kColAtten, ATTEN_X[i]), RANGE_ROW_Y), mon,
                -1.f, 1.f, 0.f, std::string("Voice range ") + VCN[i] + " depth",
                [i](Monsoon& m)          { return m.getVoiceLorAttenEast(slotOf(&m), i); },
                [i](Monsoon& m, float v) { m.setVoiceLorAttenEast(slotOf(&m), i, v); }));
    }

    // ── kColSpread: the per-lane spread base ──
    // NOT on the voice-LOR row: the strip has neither spread nor warp (gen_east_clean.py,
    // "NO spread/wlevel/CRV -- the directive's cut").
    if (on(kColSpread))
        for (int l = 0; l < LANES; ++l)
            placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                host, at(gx(kColSpread), laneCentreY(l)), mon, -1.f, 1.f, 0.f,
                std::string(EDN[l]) + " spread",
                [l](Monsoon& m)          { return m.getSpread(slotOf(&m), l); },
                [l](Monsoon& m, float v) { m.setSpread(slotOf(&m), l, v); }));

    // ── kColWarp: the per-voice warp depth ──
    if (on(kColWarp))
        for (int l = 0; l < LANES; ++l)
            placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                host, at(gx(kColWarp), laneCentreY(l)), mon, -1.f, 1.f, 0.f,
                std::string(EDN[l]) + " warp level",
                [l](Monsoon& m)          { return m.getWarpW(slotOf(&m), l); },
                [l](Monsoon& m, float v) {
                    const int slot = slotOf(&m);
                    m.setWarpW(slot, l, v);
                    m.requestWarpRebuildVoiceLane(slot, l);
                }));

    // ── kColOwner: one OwnerCell per lane + the strip's own ──
    // REAL WIDGETS, unlike Macro's painted owner block: East can cede a lane to Macro, and the
    // cell is what does it. The 4 owner LIGHTS the standalone also drives are NOT ported -- the
    // containers config() zero lights, and OwnerCell draws its own state from getOwnsFn, so the
    // light was a second display of a fact the cell already shows.
    if (on(kColOwner)) {
        const float cellW = dotModular::SandsGrid::OWNER_CELL_W_MM;
        for (int l = 0; l < LANES; ++l) {
            auto* w = new OwnerCell();
            w->laneCol = sandsLaneColorEditor(l);
            w->box.size = rack::mm2px(rack::math::Vec(cellW, LANE_H * 0.9f));
            w->box.pos  = rack::mm2px(at(gx(kColOwner), laneCentreY(l)))
                              .minus(w->box.size.div(2.f));
            w->getOwnsFn = [mon, l]() {
                Monsoon* m = mon(); if (!m) return true;
                return m->ownerIsEast(slotOf(m), l);
            };
            w->setOwnsFn = [mon, l](bool b) {
                if (Monsoon* m = mon()) m->setOwnerEast(slotOf(m), l, b);
            };
            w->pushUndoFn = [mon, l](bool oldB, bool newB) {
                Monsoon* m = mon(); if (!m) return;
                redDot::applyAndPushStoreEdit<Monsoon>(m, "lane owner",
                    [l](Monsoon& mm, float val) { mm.setOwnerEast(slotOf(&mm), l, val != 0.f); },
                    oldB ? 1.f : 0.f, newB ? 1.f : 0.f);
            };
            w->lockWhen = [mon]() { return !mon(); };
            host->addChild(w);
            placed_.push_back(w);
        }
        auto* w = new OwnerCell();
        w->laneCol = nvgRGB(0xd8, 0xd8, 0xdc);   // silver: the voice frame is hue-neutral
        w->box.size = rack::mm2px(rack::math::Vec(cellW, RANGE_H * 0.9f));
        w->box.pos  = rack::mm2px(at(gx(kColOwner), RANGE_ROW_Y)).minus(w->box.size.div(2.f));
        w->getOwnsFn = [mon]() {
            Monsoon* m = mon(); if (!m) return true;
            return m->getVoiceLorLocalEast(slotOf(m)) != 0.f;
        };
        w->setOwnsFn = [mon](bool b) {
            if (Monsoon* m = mon()) m->setVoiceLorLocalEast(slotOf(m), b ? 1.f : 0.f);
        };
        w->pushUndoFn = [mon](bool oldB, bool newB) {
            Monsoon* m = mon(); if (!m) return;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "voice-range owner (East)",
                [](Monsoon& mm, float val) { mm.setVoiceLorLocalEast(slotOf(&mm), val); },
                oldB ? 1.f : 0.f, newB ? 1.f : 0.f);
        };
        w->lockWhen = [mon]() { return !mon(); };
        host->addChild(w);
        placed_.push_back(w);
    }

    // ── kColDir: one DirCell per lane + the strip's own ──
    if (on(kColDir)) {
        const float cellW = dotModular::SandsGrid::DIR_CELL_W_MM;
        for (int l = 0; l < LANES; ++l) {
            auto* d = new DirCell();
            d->laneCol = sandsLaneColorEditor(l);
            d->box.size = rack::mm2px(rack::math::Vec(cellW, LANE_H * 0.9f));
            d->box.pos  = rack::mm2px(at(gx(kColDir), laneCentreY(l)))
                              .minus(d->box.size.div(2.f));
            d->getStateFn = [mon, l]() -> int {
                Monsoon* m = mon();
                return m ? (int)std::lround(m->getLaneDir(slotOf(m), l)) & 3 : 0;
            };
            d->setStateFn = [mon, l](int v) {
                if (Monsoon* m = mon()) m->setLaneDir(slotOf(m), l, (float)(v & 3));
            };
            d->pushUndoFn = [mon, l](int oldV, int newV) {
                Monsoon* m = mon(); if (!m) return;
                redDot::applyAndPushStoreEdit<Monsoon>(m, "lane direction",
                    [l](Monsoon& mm, float val) { mm.setLaneDir(slotOf(&mm), l, val); },
                    (float)(oldV & 3), (float)(newV & 3));
            };
            d->lockWhen = [mon]() { return !mon(); };
            host->addChild(d);
            placed_.push_back(d);
        }
        auto* d = new DirCell();
        d->laneCol = nvgRGB(0xd8, 0xd8, 0xdc);
        d->box.size = rack::mm2px(rack::math::Vec(cellW, RANGE_H * 0.9f));
        d->box.pos  = rack::mm2px(at(gx(kColDir), RANGE_ROW_Y)).minus(d->box.size.div(2.f));
        d->getStateFn = [mon]() -> int {
            Monsoon* m = mon();
            return m ? (int)std::lround(m->getVoiceLorEastDir(slotOf(m))) & 3 : 0;
        };
        d->setStateFn = [mon](int v) {
            if (Monsoon* m = mon()) m->setVoiceLorEastDir(slotOf(m), (float)(v & 3));
        };
        d->pushUndoFn = [mon](int oldV, int newV) {
            Monsoon* m = mon(); if (!m) return;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "voice-range direction (East)",
                [](Monsoon& mm, float val) { mm.setVoiceLorEastDir(slotOf(&mm), val); },
                (float)(oldV & 3), (float)(newV & 3));
        };
        d->lockWhen = [mon]() { return !mon(); };
        host->addChild(d);
        placed_.push_back(d);
    }
}

// ── draw() ─────────────────────────────────────────────────────────────────────────────────
// The band's painted art, from gen_east_clean.py. The widgets draw themselves as children;
// this is what they sit in.
//
// Dark only, like the rest of the fold work: the container owns theme and has not handed the
// bands a light/dark flag. The colours are the generator's dark theme verbatim.
//
// NOT a copy of the Macro band's draw with different numbers. Two differences come off the
// panel: East's control well has no jacks/attenuverters separator, and its owner block paints
// no outline cells because the live OwnerCell draws each one.
inline void SandsEastHostBand::draw(const rack::widget::Widget::DrawArgs& args,
                                    float x0Px) const {
    using namespace redDot::sandsEastHost;
    NVGcontext* vg = args.vg;
    const fold::ColumnLayout layout = columnLayout();
    const auto gx = [&layout, x0Px](int g) {
        return x0Px + fold::mmToPx(fold::columnSlotById(layout, g).xMm - ORIGIN_MM);
    };
    const auto on = [&layout](int g) { return fold::columnSlotById(layout, g).shown; };
    const auto mm = [](float v) { return fold::mmToPx(v); };

    const NVGcolor cGroup    = nvgRGB(0x13, 0x15, 0x1a);
    const NVGcolor cGroupLn  = nvgRGB(0x26, 0x2b, 0x33);
    const NVGcolor cEdRecess = nvgRGB(0x10, 0x12, 0x16);
    const NVGcolor cEdBorder = nvgRGB(0x2a, 0x2f, 0x37);
    const NVGcolor cTabBand  = nvgRGB(0x20, 0x28, 0x33);

    // ── the left control well: one rect over four column groups ──
    const WellSpan well = wellSpan(layout);
    if (well.any) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, x0Px + mm(well.leftMm), mm(WELL_TOP_MM),
                       mm(well.rightMm - well.leftMm),
                       mm(WELL_BOT_MM - WELL_TOP_MM), mm(WELL_RADIUS_MM));
        nvgFillColor(vg, cGroup);
        nvgFill(vg);
        nvgStrokeColor(vg, cGroupLn);
        nvgStrokeWidth(vg, 1.f);
        nvgStroke(vg);
        // No separator line: see the note at WELL_PAD_R_MM in the geometry header.
    }

    // ── the editor recess (always shown) ──
    {
        const float ex = gx(kColEditor);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, ex, mm(LANE_TOP - 6.f), mm(ED_W), mm(5.f), mm(1.f));
        NVGcolor tb = cTabBand; tb.a *= 0.6f;
        nvgFillColor(vg, tb);
        nvgFill(vg);

        nvgBeginPath(vg);
        nvgRoundedRect(vg, ex, mm(LANE_TOP), mm(ED_W), mm(ED_H), mm(1.5f));
        nvgFillColor(vg, cEdRecess);
        nvgFill(vg);
        nvgStrokeColor(vg, cEdBorder);
        nvgStrokeWidth(vg, 1.f);
        nvgStroke(vg);

        // The voice-LOR strip's bottom edge, then one divider per lane boundary -- both off
        // laneTopY, so the painted rows and the live editor's lanes cannot drift.
        NVGcolor ln = cEdBorder; ln.a *= 0.7f;
        nvgStrokeColor(vg, ln);
        nvgStrokeWidth(vg, 0.75f);
        nvgBeginPath(vg);
        for (int k = 0; k < LANES; ++k) {
            const float y = mm(laneTopY(k));
            nvgMoveTo(vg, ex + mm(1.f), y);
            nvgLineTo(vg, ex + mm(ED_W - 1.f), y);
        }
        nvgStroke(vg);
    }

    // ── the owner block's container: backing, separator, label. No cells. ──
    if (on(kColOwner)) {
        const float bx = gx(kColOwner) - mm(OWNER_CELL_W_MM * 0.5f + OWNER_PAD_MM);
        const float by = mm(OWNER_BOX_TOP_MM);
        const float bw = mm(OWNER_CELL_W_MM + 2.f * OWNER_PAD_MM);
        const float bh = mm(OWNER_BOX_BOT_MM - OWNER_BOX_TOP_MM);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, bx, by, bw, bh, mm(1.f));
        nvgFillColor(vg, nvgRGBAf(1.f, 1.f, 1.f, 0.05f));
        nvgFill(vg);

        // The separator from the editor grid follows the EDITOR's laid-out x, not the owner
        // column's: it marks where the editor ends.
        const float sx = gx(kColEditor) + mm(ED_W + 1.4f);
        NVGcolor c = cEdBorder; c.a *= 0.8f;
        nvgBeginPath(vg);
        nvgMoveTo(vg, sx, by);
        nvgLineTo(vg, sx, by + bh);
        nvgStrokeColor(vg, c);
        nvgStrokeWidth(vg, 1.2f);
        nvgStroke(vg);

        nvgFontSize(vg, mm(2.f));
        nvgTextAlign(vg, NVG_ALIGN_CENTER | NVG_ALIGN_BASELINE);
        nvgFillColor(vg, c);
        nvgText(vg, gx(kColOwner), by - mm(1.4f), "SRC", NULL);
    }
}

}  // namespace redDot
