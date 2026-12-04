#pragma once
// SandsMacroHostBand — the Macro visual host's slot in the Sands Macro group.
//
// It declares the Macro host's 39 inputs and 7 outputs AND places its controls: the lane
// editor and voice tabs, 28 CV jacks, 28 attenuverters, 7 spread trimpots, 7 warp-level knobs,
// 7 direction cells, 7 dir-mod jacks, 7 probability outs, and the voice-LOR strip's own row.
// It was a bare port reservation until 2026-12-04; the paragraphs below are why the
// reservation had to exist first, and they still hold.
//
// WHY IT EXISTS NOW RATHER THAN WITH ITS CONTROLS. Rack calls config() once per module and
// asserts on a re-call, so a container cannot grow its port space later. The Sands Macro
// group's union is frozen at 95 in / 7 out (SandsMacroIds.hpp), with the host occupying
// inputs 0..38 and outputs 0..6 and Distribution starting at input 39. If the host were left
// out of the declared band list until its panel was built, Distribution would be handed base
// 0 today and base 39 the day the host arrived -- and every cable in every saved patch would
// move to a different jack. Declaring the slot now is what keeps that from happening.
//
// It was DECLARED but not ENABLED for exactly as long as it had no controls: it contributed
// its ports to config() and nothing to the container's width. It is enabled now, and it
// answers alwaysOn() -- the band carries the group's lane editor, so the Sends and
// Distribution knobs have nothing to read against without it.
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
#include "ui/GoldPolyPort.hpp"        // the poly jacks on the dir-mod and prob-out columns
#include "ui/OwnerCell.hpp"           // DirCell
#include "ui/SandsEditorFeed.hpp"      // the per-frame feed that makes the editor show anything
#include "ui/StoreBound.hpp"          // placeStoreKnob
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

    // The group's port slice, handed in rather than assumed. The host happens to be first in
    // the frozen band list so both bases are 0 today, and that is exactly why it is a
    // parameter: a band that reads its own base from "I am first" breaks silently the day the
    // declared order gains anything before it.
    SandsMacroHostBand(int inBase, int outBase) : inBase_(inBase), outBase_(outBase) {}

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
        const auto gx = [&layout](int g) {
            return fold::columnSlotById(layout, g).xMm - ORIGIN_MM;
        };
        const auto on = [&layout](int g) { return fold::columnSlotById(layout, g).shown; };
        const float edXRel = gx(kColEditor);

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
        placed_.push_back(tabs_);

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
        placed_.push_back(editor_);

        // ────────────────────────────────────────────────────────────────────────────────────
        // THE COLUMNS. One guarded block each: a hidden group places nothing, and the groups
        // to its right were already laid out into the space it gave back, so there is no
        // "reflow" step -- the layout above is the reflow.
        //
        // Every station is gx(group) + colMemberXRel(authoredX, group), which moves a group as
        // one block and keeps the spacing the generator authored inside it.
        //
        // Lane rows are laneCentreY(l) for the 7 poly lanes; the voice-LOR strip's own hardware
        // row is RANGE_ROW_Y, in the SAME columns as the lanes (SandsGrid's VOICE-LOR PARITY).
        // ────────────────────────────────────────────────────────────────────────────────────
        static const char* const* EDN = dotModular::SandsLaneNames::EDITOR;
        const int inBase = inBase_, outBase = outBase_;
        auto themeGold = [hostModule](redDot::GoldPolyPort* pp) {
            pp->lightTheme = [hostModule]() {
                Monsoon* m = hostModule ? redDot::lookupMonsoon(hostModule) : nullptr;
                return m && m->lightTheme;
            };
        };

        // ── THE PORTS: one walk of the id space, placed where the station table says ──
        // Not a loop per column. A hand-written bound of 6 where the panel has 7 places six
        // jacks and nothing downstream notices, because the port is still declared and still
        // reachable from the engine -- it just has no hole in the panel. Walking the ids makes
        // the count right by construction, and the geometry header asserts that the stations
        // are distinct, agree with the id->group mapping, and sit inside their groups.
        //
        // The port TYPE follows the group: the CV columns are plain PJ301M, the dir-mod column
        // is poly (a gate there cycles the direction), as in the standalone.
        for (int li = 0; li < HOST_IN_COUNT; ++li) {
            const PortStation s = inputStation(li);
            if (!on(s.group)) continue;
            const rack::math::Vec c =
                rack::mm2px(at(gx(s.group) + colMemberXRel(s.xMm, s.group), s.yMm));
            if (s.group == kColDirMod) {
                auto* j = rack::createInputCentered<redDot::GoldPolyPort>(c, hostModule,
                                                                          inBase + li);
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
                rack::mm2px(at(gx(s.group) + colMemberXRel(s.xMm, s.group), s.yMm)),
                hostModule, outBase + lo);
            themeGold(o);
            host->addOutput(o);
            placed_.push_back(o);
        }

        // ── kColAtten: 28 lane attenuverters + the LOR strip's 3 ──
        // All store-backed (MVC step 1d), engine-indexed, editor lane == engine lane.
        if (on(kColAtten)) {
            static const char* const CN[4] = { "Length", "Offset", "Rotation", "Spread" };
            for (int l = 0; l < LANES; ++l)
                for (int c = 0; c < 4; ++c)
                    placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                        host, at(gx(kColAtten) + colMemberXRel(ATTEN_X[c], kColAtten),
                                 laneCentreY(l)),
                        mon, -1.f, 1.f, 0.f,
                        std::string(EDN[l]) + " " + CN[c] + " CV depth",
                        [l, c](Monsoon& m)          { return m.getGlobalAtten(l, c); },
                        [l, c](Monsoon& m, float v) { m.setGlobalAtten(l, c, v); }));
            static const char* const VCN[3] = { "Length", "Offset", "Rotation" };
            for (int i = 0; i < 3; ++i)
                placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                    host, at(gx(kColAtten) + colMemberXRel(ATTEN_X[i], kColAtten), RANGE_ROW_Y),
                    mon, -1.f, 1.f, 0.f,
                    std::string("Voice range ") + VCN[i] + " CV depth",
                    [i](Monsoon& m)          { return m.getVoiceLorAttenMacro(i); },
                    [i](Monsoon& m, float v) { m.setVoiceLorAttenMacro(i, v); }));
        }

        // ── kColSpread: the per-lane global spread trimpots ──
        // The standalone attaches mod-arcs on top of these (flushSpreadArcs); the arcs are
        // panel chrome and are not ported here yet.
        if (on(kColSpread)) {
            for (int l = 0; l < LANES; ++l)
                placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                    host, at(gx(kColSpread), laneCentreY(l)), mon, -1.f, 1.f, 0.f,
                    std::string(EDN[l]) + " spread",
                    [l](Monsoon& m)          { return m.getGlobalSpread(l); },
                    [l](Monsoon& m, float v) { m.setGlobalSpread(l, v); }));
        }

        // ── kColWarp: the delegated default warp depth per lane ──
        // SIGNED [-1,+1], 0 = no warp: positive blends uniform -> the selected distribution,
        // negative blends uniform -> its dual. The setter bumps the pending rebuild scope and
        // process() does the work on the audio thread.
        if (on(kColWarp)) {
            for (int l = 0; l < LANES; ++l)
                placed_.push_back(redDot::placeStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                    host, at(gx(kColWarp), laneCentreY(l)), mon, -1.f, 1.f, 0.f,
                    std::string(EDN[l]) + " warp level (delegated default)",
                    [l](Monsoon& m)          { return m.getGlobalWarpW(l); },
                    [l](Monsoon& m, float v) {
                        m.setGlobalWarpW(l, v);
                        m.requestWarpRebuildLaneDelegating(l);
                    }));
        }

        // ── kColDir: the per-lane direction cells + the LOR strip's own ──
        // Macro is the global editor, so these set the MONO direction.
        if (on(kColDir)) {
            static const NVGcolor laneCol[LANES] = {
                nvgRGB(0xd4,0xaf,0x37), nvgRGB(0xb8,0x86,0x0b),   // MEL gold, OCT dark gold
                nvgRGB(0x80,0x60,0xc0),                            // QMIX purple
                nvgRGB(0x50,0x50,0x50), nvgRGB(0xff,0x95,0x00),   // REST grey, ACC orange
                nvgRGB(0x20,0x80,0x20), nvgRGB(0x80,0x40,0x20)    // VAR green, LEG brown
            };
            const float cellW = dotModular::SandsGrid::DIR_CELL_W_MM;
            for (int l = 0; l < LANES; ++l) {
                auto* d = new DirCell();
                d->laneCol = laneCol[l];
                d->box.size = rack::mm2px(rack::math::Vec(cellW, LANE_H * 0.9f));
                d->box.pos  = rack::mm2px(at(gx(kColDir), laneCentreY(l)))
                                  .minus(d->box.size.div(2.f));
                d->getStateFn = [mon, l]() -> int {
                    Monsoon* m = mon();
                    return m ? (int)std::lround(m->getGlobalDir(l)) & 3 : 0;
                };
                d->setStateFn = [mon, l](int v) {
                    if (Monsoon* m = mon()) m->setGlobalDir(l, (float)(v & 3));
                };
                d->pushUndoFn = [mon, l](int oldV, int newV) {
                    Monsoon* m = mon(); if (!m) return;
                    redDot::applyAndPushStoreEdit<Monsoon>(m, "direction",
                        [l](Monsoon& mm, float val) { mm.setGlobalDir(l, val); },
                        (float)(oldV & 3), (float)(newV & 3));
                };
                d->lockWhen = [mon]() { return !mon(); };
                host->addChild(d);
                placed_.push_back(d);
            }
            // The strip's own direction cell: shorter, because the strip is RANGE_H not LANE_H.
            {
                auto* d = new DirCell();
                d->laneCol = nvgRGB(0xd8, 0xd8, 0xdc);   // silver: the strip is hue-neutral
                d->box.size = rack::mm2px(rack::math::Vec(cellW, RANGE_H * 0.9f));
                d->box.pos  = rack::mm2px(at(gx(kColDir), RANGE_ROW_Y))
                                  .minus(d->box.size.div(2.f));
                d->getStateFn = [mon]() -> int {
                    Monsoon* m = mon();
                    return m ? (int)std::lround(m->getVoiceLorMacroDir()) & 3 : 0;
                };
                d->setStateFn = [mon](int v) {
                    if (Monsoon* m = mon()) m->setVoiceLorMacroDir((float)(v & 3));
                };
                d->pushUndoFn = [mon](int oldV, int newV) {
                    Monsoon* m = mon(); if (!m) return;
                    redDot::applyAndPushStoreEdit<Monsoon>(m, "voice-range direction (Macro)",
                        [](Monsoon& mm, float val) { mm.setVoiceLorMacroDir(val); },
                        (float)(oldV & 3), (float)(newV & 3));
                };
                d->lockWhen = [mon]() { return !mon(); };
                host->addChild(d);
                placed_.push_back(d);
            }
        }

        // kColOwner places nothing: the owner block is PAINTED art (gen_macro_mono.py's
        // owner_block), with no widget in the standalone either. It is a group so the paint can
        // be hidden with the rest of the right-hand strip once draw() carries it.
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
    // RUNS EVERY FRAME, and the editor needs it to show anything at all.
    //
    // The editor is a SURFACE: it holds no engine pointer and polls nothing. Every bar,
    // window, chevron and playhead is PUSHED into it from here. Placing the editor and
    // wiring its gesture callbacks -- which is all this band did until 2026-12-04 -- builds
    // the display without connecting it, and it draws an empty grid with no playhead.
    //
    // The feed itself is ui/SandsEditorFeed.hpp so the fold and the standalone panel cannot
    // come to show different things from the same engine. FOLLOW-ON: the standalone still
    // runs its own copy of the same arithmetic in StraitsSandsMacroVisual::step(); it does
    // more besides (theme, snap family, subpanel docking), so unifying the two is its own
    // piece of work and has not been done here.
    void step(rack::app::ModuleWidget* host) override {
        if (!host) return;
        Monsoon* m = redDot::lookupMonsoon(host->module);

        if (tabs_ && m) {
            const int stored = std::max(1, std::min(m->macroViewVoice, 16));
            if (tabs_->selectedIdx != stored - 1) tabs_->selectTab(stored - 1);
        }
        // Fed even with no Monsoon reachable: the feed clears the playheads so the chevrons
        // do not freeze on the step that was live when the cable came out.
        if (editor_) {
            const int viewVoice = m ? std::max(0, std::min(m->macroViewVoice - 1, 15)) : 0;
            redDot::feedMacroEditor(editor_, m, viewVoice);
        }
    }

    void releasePlaced() override {
        for (rack::widget::Widget* w : placed_) {
            if (w && w->parent) w->parent->removeChild(w);
            delete w;
        }
        placed_.clear();
        // The editor and tabs are in placed_ too, so these are only the borrowed pointers.
        editor_ = nullptr;
        tabs_   = nullptr;
    }

    // The band's painted art, ported from gen_macro_mono.py. The widgets draw themselves as
    // children; this is what they sit in.
    //
    // DARK ONLY, like the rest of the fold work: the container owns theme and has not handed
    // the bands a light/dark flag yet. The colours are the generator's dark theme verbatim
    // (dotmod_design.py theme(dark=True)), so the band matches the standalone panel it came
    // from rather than approximating it.
    void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const override {
        using namespace redDot::sandsMacroHost;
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

        // ── the left control well ──
        // ONE rect over four column groups, so it spans the first SHOWING to the last. The
        // groups are contiguous in the table (asserted) and hidden ones are removed from the
        // layout with the rest sliding left, so the showing ones are a single run on screen.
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

            // The jacks/attenuverters separator, only when both are showing: with either gone
            // it marks nothing. Placed at the same fraction between the two groups the
            // generator used, in LAID-OUT space.
            if (on(kColJacks) && on(kColAtten)) {
                const float sx = gx(kColJacks)
                               + mm(WELL_SEP_AUTHORED_MM - COL_GROUP_X[kColJacks]);
                NVGcolor c = cGroupLn; c.a *= 0.6f;
                nvgBeginPath(vg);
                nvgMoveTo(vg, sx, mm(WELL_TOP_MM + 2.f));
                nvgLineTo(vg, sx, mm(WELL_BOT_MM - 2.f));
                nvgStrokeColor(vg, c);
                nvgStrokeWidth(vg, 0.75f);
                nvgStroke(vg);
            }
        }

        // ── the editor recess (always shown: kColEditor is always-on) ──
        {
            const float ex = gx(kColEditor);
            // the tab band's own strip, 5 mm finishing 1 mm above the editor box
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

            // The voice-LOR strip's bottom edge, then one divider per lane boundary. Both come
            // off laneTopY, so the painted rows and the live editor's lanes cannot drift.
            NVGcolor ln = cEdBorder; ln.a *= 0.7f;
            nvgStrokeColor(vg, ln);
            nvgStrokeWidth(vg, 0.75f);
            nvgBeginPath(vg);
            for (int k = 0; k < LANES; ++k) {           // k == 0 is the strip's bottom edge
                const float y = mm(laneTopY(k));
                nvgMoveTo(vg, ex + mm(1.f), y);
                nvgLineTo(vg, ex + mm(ED_W - 1.f), y);
            }
            nvgStroke(vg);
        }

        // ── the owner block: painted only, no widget here or in the standalone ──
        if (on(kColOwner)) {
            const float cellW = 6.f, pad = 1.6f, cellH = LANE_H * 0.9f;
            const float top = laneCentreY(0), bot = laneCentreY(LANES - 1);
            const float bx = gx(kColOwner) - mm(cellW * 0.5f + pad);
            const float by = mm(top - cellH * 0.5f - pad);
            const float bw = mm(cellW + 2.f * pad);
            const float bh = mm((bot - top) + cellH + 2.f * pad);
            nvgBeginPath(vg);
            nvgRoundedRect(vg, bx, by, bw, bh, mm(1.f));
            nvgFillColor(vg, nvgRGBAf(1.f, 1.f, 1.f, 0.05f));
            nvgFill(vg);

            // The separator from the editor grid sits just right of the editor, so it follows
            // the EDITOR's laid-out x rather than the owner column's.
            const float sx = gx(kColEditor) + mm(ED_W + 1.4f);
            NVGcolor c = cEdBorder; c.a *= 0.8f;
            nvgBeginPath(vg);
            nvgMoveTo(vg, sx, by);
            nvgLineTo(vg, sx, by + bh);
            nvgStrokeColor(vg, c);
            nvgStrokeWidth(vg, 1.2f);
            nvgStroke(vg);

            // one outline cell per lane row
            nvgStrokeColor(vg, c);
            nvgStrokeWidth(vg, 0.6f);
            nvgBeginPath(vg);
            for (int l = 0; l < LANES; ++l)
                nvgRect(vg, gx(kColOwner) - mm(cellW * 0.5f),
                        mm(laneCentreY(l) - cellH * 0.5f), mm(cellW), mm(cellH));
            nvgStroke(vg);
        }
    }

private:
    SandsVisualEditorV4* editor_ = nullptr;
    TabButtonGroup*      tabs_   = nullptr;

    int inBase_  = 0;
    int outBase_ = 0;
    std::vector<rack::widget::Widget*> placed_;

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
