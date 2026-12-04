#pragma once
// SandsMacroHostBand — the Macro visual host's slot in the Sands Macro group.
//
// WHAT THIS IS, PLAINLY: a PORT RESERVATION, not a panel. It declares the Macro host's 39
// inputs and 7 outputs and places nothing. The host's own controls are a later piece of work.
//
// WHY IT EXISTS NOW RATHER THAN WITH ITS CONTROLS. Rack calls config() once per module and
// asserts on a re-call, so a container cannot grow its port space later. The Sands Macro
// group's union is frozen at 95 in / 7 out (SandsMacroIds.hpp), with the host occupying
// inputs 0..38 and outputs 0..6 and Distribution starting at input 39. If the host were left
// out of the declared band list until its panel was built, Distribution would be handed base
// 0 today and base 39 the day the host arrived -- and every cable in every saved patch would
// move to a different jack. Declaring the slot now is what keeps that from happening.
//
// So this band is DECLARED but not ENABLED: it contributes its ports to config() and nothing
// to the container's width. Popping it in once its controls exist will reveal port widgets
// that were already declared, which is the behaviour the union exists to give.
//
// Its extent is measured from the art it will host (res/panels/StraitsSandsMacroVisual_48HP.svg,
// content 6.0..248.0 mm per panel_src/measure_band_content.py) so the width arithmetic is
// already right when the controls land.

#include <rack.hpp>

#include <algorithm>

#include "Monsoon.hpp"
#include "SandsMacroIds.hpp"
#include "SandsMacroHostBandGeometry.hpp"
#include "ui/FoldContainer.hpp"
#include "ui/ModuleLookup.hpp"
#include "ui/SandsVisualEditorV4.hpp"
#include "ui/StoreEditAction.hpp"
#include "ui/TabButton.hpp"

namespace redDot {

struct SandsMacroHostBand : fold::IFoldBand {
    // ── the span, from the panel it will host ──
    // The file is named _48HP but is 51 HP wide; these are its CONTENT bounds, which is what
    // a band contributes. The container draws the chrome once.
    // These mirror SandsMacroHostBandGeometry's, which derives them from the generator's own
    // column constants; asserted equal below so the two cannot drift.
    static constexpr float ORIGIN_MM     = 6.f;
    static constexpr float BAND_RIGHT_MM = 248.f;
    static constexpr float BAND_WIDTH_MM = BAND_RIGHT_MM - ORIGIN_MM;   // 242 mm = 47.64 HP

    static_assert(ORIGIN_MM     == sandsMacroHost::ORIGIN_MM &&
                  BAND_RIGHT_MM == sandsMacroHost::BAND_RIGHT_MM,
                  "the band's declared span and the geometry header's must agree -- the port "
                  "reservation's width arithmetic was computed from these");

    static constexpr int kBandId = sandsMacro::kMacroHost;

    // ── IFoldBand ──
    int         bandId()          const override { return kBandId; }
    const char* title()           const override { return "MACRO"; }
    // FOLLOWS THE COLUMN VISIBILITY, which is what makes hiding a group give width back:
    // the container's minContentHp() reads this, so a narrower band narrows the module.
    // All groups shown, this is BAND_WIDTH_MM + one jack radius -- see COL_BOUND_MM for why
    // the bound is past the last column and what the 2 HP buys.
    float       contentExtentPx() const override {
        return fold::mmToPx(columnLayout().widthMm);
    }
    // The Macro host is the group's jack panel (GROUP_PANEL_INVENTORY.md §2 marks it JACKS),
    // so it edge-pins.
    bool        isJackPanel()     const override { return true; }
    // This band carries the group's lane editor and voice tabs. Hide it and the Sends and
    // Distribution knobs have nothing to read against: a column of taps with no lanes above
    // them. The menu lists it as always shown.
    bool        alwaysOn()        const override { return true; }
    fold::BandEdge edge()         const override { return fold::BandEdge::Interior; }

    int inCount()  const override { return sandsMacro::kMacroHostIn;  }
    int outCount() const override { return sandsMacro::kMacroHostOut; }

    // Deliberately empty, and empty is correct: config() has already reserved these ids from
    // the counts above, and the port WIDGETS arrive with the host's controls. Declaring a
    // configInput here with no widget to show would put 39 tooltips on a module with nothing
    // to point at, which is the "declared with a tooltip and no anchor" defect #434 removed
    // from Intertropical.
    void declarePorts(rack::engine::Module* /*m*/, int /*inBase*/, int /*outBase*/) const override {}

    // ── the lane display ──
    // The two widgets the standalone places by hand rather than by SVG anchor
    // (StraitsSandsMacroVisual.cpp: "Visual editor + view tabs are custom widgets -- placed
    // manually"), which is what makes them portable into a band: there are no named shapes to
    // look up on the container's panel, and these never needed any.
    //
    // x comes from the container; y is panel mm, the same split SandsDistributionBand uses.
    void place(rack::app::ModuleWidget* host, float x0Px) override {
        if (!host) return;
        rack::engine::Module* hostModule = host->module;
        auto mon = [hostModule]() -> Monsoon* { return redDot::lookupMonsoon(hostModule); };
        const float x0Mm = x0Px / fold::kMmPx;
        const auto at = [x0Mm](float mmX, float mmY) {
            return rack::math::Vec(mmX + x0Mm, mmY);
        };

        using namespace redDot::sandsMacroHost;

        // The editor's x comes from the COLUMN LAYOUT, not from its authored ED_X: with the
        // groups to its left hidden it slides left into the space they gave back. Everything
        // else on this band is placed from the same layout. (A fixed editorXRel() helper used
        // to live in the geometry header for this and is gone -- the layout supersedes it, and
        // leaving it there would have been a second, wrong answer to the same question.)
        const fold::ColumnLayout layout = columnLayout();
        const float edXRel = fold::columnSlotById(layout, kColEditor).xMm - ORIGIN_MM;

        // ── voice tabs, two rows of 8 above the editor ──
        tabs_ = new TabButtonGroup(16, 1, (int)TAB_ROWS,
                                   rack::mm2px(ED_W), rack::mm2px(TAB_BAND_H));
        tabs_->box.pos = rack::mm2px(at(edXRel, tabTopY()));
        // The standalone syncs the tab to Monsoon::macroViewVoice in its own step(). A band has
        // no step() of its own, so the press writes the store directly and step() below pulls
        // the other way for changes that did not come from a press.
        for (TabButton* t : tabs_->tabs) {
            if (!t) continue;
            t->onPressed = [this, mon](int voiceIdx) {
                if (tabs_) tabs_->selectTab(voiceIdx);
                if (Monsoon* m = mon()) m->macroViewVoice = voiceIdx + 1;
            };
        }
        host->addChild(tabs_);

        // ── the editor ──
        editor_ = new SandsVisualEditorV4(SandsVisualEditorV4::POLY);
        editor_->setLaneCount(LANES);
        editor_->box.pos  = rack::mm2px(at(edXRel, editorTopY()));
        editor_->box.size = rack::mm2px(rack::math::Vec(ED_W, ED_H));
        // Lanes fill the box evenly so they align with the painted lanes and the jack columns;
        // the control bar belongs to the standalone's chrome, which the container draws.
        editor_->layout.topPadding = 0.f;
        editor_->layout.botPadding = 0.f;
        editor_->showControlBar    = false;
        editor_->layout.rangeLaneH = rack::mm2px(rack::math::Vec(0.f, RANGE_H)).y;

        // ── the voice-LOR strip: ONE range, the global Macro row ──
        // Verbatim in behaviour from StraitsSandsMacroVisual: the strip shows and drags
        // editor.voiceLorMacro, the row every follow-Macro voice reads through.
        editor_->onRangeEdit = [mon](int L, int O, int R) {
            if (Monsoon* m = mon()) {
                m->setVoiceLorMacro(0, (float)L);
                m->setVoiceLorMacro(1, (float)O);
                m->setVoiceLorMacro(2, (float)R);
            }
        };
        editor_->onRangeCommit = [mon](const int before[3], const int after[3]) {
            Monsoon* m = mon(); if (!m) return;
            const int b0=before[0], b1=before[1], b2=before[2];
            const int a0=after[0],  a1=after[1],  a2=after[2];
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Global voice range edit",
                [b0,b1,b2,a0,a1,a2](Monsoon& mm, bool redo) {
                    mm.setVoiceLorMacro(0, (float)(redo?a0:b0));
                    mm.setVoiceLorMacro(1, (float)(redo?a1:b1));
                    mm.setVoiceLorMacro(2, (float)(redo?a2:b2));
                },
                false, true);
        };

        // ── mask painting ──
        // The first toggle of a stroke on a Range/Cycle row transitions it to Painted, seeded
        // from the engine's current effective global mask; the whole stroke is one history
        // action at the end. maskStroke_ carries the BEFORE state across the stroke.
        maskStroke_ = MaskStroke{};
        editor_->onMaskToggle = [this, mon](int cell, bool play) {
            Monsoon* m = mon(); if (!m) return;
            if (!maskStroke_.active) {
                maskStroke_.active = true;
                maskStroke_.kind   = (int)std::lround(m->getMaskMacroKind());
                maskStroke_.bits   = m->getMaskMacroPatternBits();
                if (maskStroke_.kind != 2) {
                    maskStroke_.kind = 2;
                    maskStroke_.bits = m->engine.effectiveOutputMaskMacro();
                    m->setMaskMacroKind(2.f);
                    m->setMaskMacroPatternBits(maskStroke_.bits);
                }
            }
            m->setMaskMacroCell(cell, play);
        };
        editor_->onMaskStrokeEnd = [this, mon]() {
            Monsoon* m = mon(); if (!m) return;
            if (!maskStroke_.active) return;
            maskStroke_.active = false;
            const uint64_t afterBits = m->getMaskMacroPatternBits();
            if ((int)std::lround(m->getMaskMacroKind()) == maskStroke_.kind &&
                afterBits == maskStroke_.bits) return;
            const int      bKind = maskStroke_.kind;
            const uint64_t bBits = maskStroke_.bits;
            redDot::applyAndPushStoreEdit<Monsoon>(m, "Global mask paint",
                [bKind, bBits, afterBits](Monsoon& mm, bool redo) {
                    mm.setMaskMacroKind(redo ? 2.f : (float)bKind);
                    mm.setMaskMacroPatternBits(redo ? afterBits : bBits);
                },
                false, true);
        };
        host->addChild(editor_);
    }

    // ── COLUMN GROUPS ──
    // The table lives in the geometry header (COL_GROUP_X, asserted ascending and spanning the
    // band); this holds only which of them are shown. Default: all of them, so a fresh module
    // shows everything and the person hides what they do not need.
    int  columnGroupCount() const override { return sandsMacroHost::kColCount; }
    bool columnGroupVisible(int g) const override {
        return (g >= 0 && g < sandsMacroHost::kColCount) ? colVisible_[g] : true;
    }
    bool columnGroupAlwaysOn(int g) const override {
        return g == sandsMacroHost::kColEditor;   // the lanes are what the rest reads against
    }
    void setColumnGroupVisible(int g, bool on) override {
        if (g >= 0 && g < sandsMacroHost::kColCount) colVisible_[g] = on;
    }
    const char* columnGroupName(int g) const override {
        using namespace redDot::sandsMacroHost;
        switch (g) {
            case kColJacks:   return "CV jacks";
            case kColAtten:   return "Attenuverters";
            case kColSpread:  return "Spread";
            case kColWarp:    return "Warp level";
            case kColEditor:  return "Lane editor";
            case kColOwner:   return "Owner";
            case kColDir:     return "Direction";
            case kColDirMod:  return "Direction mod";
            case kColProbOut: return "Probability outs";
            default:          return "";
        }
    }

    // The group's ports, DERIVED by scanning the geometry header's one id -> group mapping.
    // Not a second table: inputColGroup/outputColGroup is the only place that says which jack
    // belongs where, and the header static_asserts that the mapping partitions all 39 inputs
    // and 7 outputs.
    void columnGroupPorts(int g, std::vector<int>& localIn,
                          std::vector<int>& localOut) const override {
        using namespace redDot::sandsMacroHost;
        for (int i = 0; i < HOST_IN_COUNT; ++i)
            if (inputColGroup(i) == g) localIn.push_back(i);
        for (int o = 0; o < HOST_OUT_COUNT; ++o)
            if (outputColGroup(o) == g) localOut.push_back(o);
    }

    // The groups as the core wants them, visibility filled in.
    std::vector<fold::ColumnGroup> columnGroups() const {
        using namespace redDot::sandsMacroHost;
        std::vector<fold::ColumnGroup> g;
        g.reserve(kColCount);
        for (int i = 0; i < kColCount; ++i)
            g.push_back({i, COL_GROUP_X[i], colVisible_[i], columnGroupAlwaysOn(i)});
        return g;
    }
    fold::ColumnLayout columnLayout() const {
        return fold::layoutColumnGroups(columnGroups(), sandsMacroHost::COL_BOUND_MM);
    }

    // The tab follows the store when something other than a press moved it -- a patch load, or
    // another panel. The press path writes the store directly (see place()), so this only has
    // to pull, never push.
    void step(rack::app::ModuleWidget* host) override {
        if (!tabs_ || !host) return;
        Monsoon* m = redDot::lookupMonsoon(host->module);
        if (!m) return;
        const int stored = std::max(1, std::min(m->macroViewVoice, 16));
        if (tabs_->selectedIdx != stored - 1) tabs_->selectTab(stored - 1);
    }

    // The container deletes the child widgets; the band only drops its borrowed pointers.
    void releasePlaced() override { editor_ = nullptr; tabs_ = nullptr; }

    void draw(const rack::widget::Widget::DrawArgs& /*args*/, float /*x0Px*/) const override {
        // No band art yet. The editor and the tabs draw themselves as children; the painted
        // lane recesses and the editor well are the next piece, with the jack and atten columns.
    }

private:
    SandsVisualEditorV4* editor_ = nullptr;
    TabButtonGroup*      tabs_   = nullptr;

    // All shown by default. The container persists the hidden ones.
    bool colVisible_[sandsMacroHost::kColCount] = {
        true, true, true, true, true, true, true, true, true
    };
    static_assert(sandsMacroHost::kColCount == 9,
                  "colVisible_'s initialiser is written out, so a new column group needs one "
                  "more true here -- without it the new group defaults to hidden on a fresh "
                  "module, which looks like the group was never built");

    struct MaskStroke { bool active = false; int kind = 0; uint64_t bits = 0; };
    MaskStroke maskStroke_;
};

}  // namespace redDot
