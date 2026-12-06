#pragma once
// FoldBand — ONE band class, a DESCRIPTOR per panel (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE 1b §3).
//
// IFoldBand has 22 virtual members. 13 are pure data, 2 are per-instance column state, 6 carry
// behaviour — and of those six, declarePorts, columnGroupPorts and releasePlaced are mechanical
// over the column table and the placed set. So a panel is not a subclass: it is a constexpr
// FoldBandDescriptor, and this one FoldBand reads it. That is also what stops the next band
// re-deriving a panel's placement — there is no subclass to put a second implementation in. The
// three behaviour fields that remain are place (the shared builder), the per-frame feed, and the
// art.
//
// The band's coordinates are the §3 TRANSFORM of the standalone panel's, never a second copy:
// panelSite reads the standalone SVG's anchor centres, and siteFromBand shifts each by its column
// group's current displacement plus the container-given origin. A hidden group's controls resolve
// to "not shown" and the builder places nothing there.

#include <rack.hpp>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "FoldContainer.hpp"       // fold::IFoldBand, fold::ContainerModule, the column cores
#include "ControlSite.hpp"         // siteFromBand, ControlSite, Px
#include "ModuleLookup.hpp"        // redDot::lookupMonsoon — the band's resolveMon
#include "SandsBandHost.hpp"       // SandsBandHostWidget — what place() casts its host to

namespace redDot {

// A panel, as a table. Everything a FoldBand needs that is not per-INSTANCE (bandId / inBase,
// which the group assigns and which differ Macro vs East). constexpr so it lives in the binary
// and a new panel adds a table, not a type.
struct FoldBandDescriptor {
    // ── identity + layout (the pure-data virtuals, returned straight through) ──
    const char*     title;
    bool            isJackPanel;
    bool            flexible;
    bool            alwaysOn;
    fold::BandEdge  edge;
    int             rank;
    int             inCount;
    int             outCount;

    // ── the column table (ui/FoldColumnGroupCore): what shows and hides together ──
    int                 colCount;
    const float*        colGroupX;     // [colCount] authored panel-mm lefts
    float               colBoundMm;    // the band's right bound (a content edge)
    float               originMm;      // the band's leftmost authored content (for the transform)
    int                 editorGroup;   // the always-on column, or -1
    const char* const*  colNames;      // [colCount] menu labels

    // ── the port partition + labelling (declarePorts / columnGroupPorts, mechanical) ──
    int             modInCount;        // local port ids run 0..modInCount-1 == lane*npar + param
    int           (*inputColGroup)(int localIn);
    int             lanes, npar;
    const char* const* laneNames;      // [lanes]
    const char* const* paramCaptions;  // [npar]

    // ── the coordinate source + the name->group map (siteFromBand) ──
    const char*     svgPath;           // the standalone panel's SVG, read for anchor centres
    int           (*groupOf)(const std::string& name);

    // ── the group's role ──
    // true = a hosted Distribution band writes the GLOBAL warp row (the Macro group),
    // false = the displayed voice's own row (the East group). It lives HERE and not on the
    // container because it is not an independent setting: global-vs-per-voice IS the Macro/East
    // distinction, so the role is the identity of the group that hosts the band. The standalone
    // expander resolves the same fact by walking the chain for its host model
    // (SandsDistributionExpander::resolveMacroRole — "The role is a TOPOLOGY answer").
    // It was briefly an atomic<bool> on ContainerModule defaulting to true, which is a cached
    // copy of what the container already is, and wrong by default for East.
    bool            macroRole;

    // ── THE THREE BEHAVIOUR FIELDS (§3) ──
    // place: the shared builder, instantiated on SandsBandHostWidget. It takes no module: the
    //        role and the Monsoon resolver are injected as callables (CC_PROMPT_SANDS_STEP2_MACRO
    //        §2b.3), so the builder never walks a chain and a band supplies its own resolver.
    // feed:  the per-frame editor update (null until a band hosts a live editor — Distribution
    //        defers its curve editor, so it is null here).
    // draw:  band art (null = none; the container paints the background and dividers).
    void (*place)(SandsBandHostWidget* host, const ControlSite& site,
                  std::function<bool()> macroRoleOf, std::function<Monsoon*()> resolveMon);
    void (*feed)(SandsBandHostWidget* host, fold::ContainerModule* mod);
    void (*draw)(const rack::widget::Widget::DrawArgs& args, float x0Px);

    // ── TWO MORE, added for the Macro host band (CC_PROMPT_SANDS_STEP2_MACRO Part Two) ──
    // configPorts: name this band's inputs AND outputs at the plan-assigned bases (the jack
    //   tooltips). null means the default below — the Distribution band's regular
    //   lanes×npar "<lane> distribution <param> mod". A band whose ports do not fit that grid
    //   (the Macro host's 39 mixed CV/dir-mod/voice-range jacks + 7 prob-outs) supplies its own.
    // drawClippedSvg: paint the standalone panel's own art — the recesses, wells, lane dividers
    //   and labels — straight from its SVG, clipped to each visible column group and shifted to
    //   that group's laid-out x. No re-drawn nvg art, so the band cannot re-derive a panel the
    //   SVG already carries. false = the container's procedural background is the only art
    //   (Distribution's band paints nothing).
    //
    // A band's live lane editor + voice tabs are NOT a descriptor hook: the shared Macro builder
    // (place) constructs them when it runs (CC_PROMPT_SANDS_STEP2_FIXUP §1 deleted the old
    // placeEditor field), storing them on host->bandEditor_/bandTabs_. place() below tracks those
    // for teardown; the per-frame feed reads them.
    void (*configPorts)(rack::engine::Module* m, int inBase, int outBase);
    bool drawClippedSvg;
};

struct FoldBand : fold::IFoldBand {
    FoldBand(const FoldBandDescriptor& d, int bandId, int inBase, int outBase = 0)
        : d_(d), bandId_(bandId), inBase_(inBase), outBase_(outBase) {
        colVisible_.assign(d_.colCount, 1);   // all shown on a fresh module; the container persists hidden
    }

    // ── identity + layout (pure data) ──
    int            bandId()          const override { return bandId_; }
    const char*    title()           const override { return d_.title; }
    float          contentExtentPx() const override { return fold::mmToPx(columnLayout().widthMm); }
    bool           isJackPanel()     const override { return d_.isJackPanel; }
    bool           flexible()        const override { return d_.flexible; }
    bool           alwaysOn()        const override { return d_.alwaysOn; }
    fold::BandEdge edge()            const override { return d_.edge; }
    int            rank()            const override { return d_.rank; }
    int            inCount()         const override { return d_.inCount; }
    int            outCount()        const override { return d_.outCount; }

    // ── column groups ──
    int  columnGroupCount()        const override { return d_.colCount; }
    const char* columnGroupName(int g) const override {
        return (g >= 0 && g < d_.colCount) ? d_.colNames[g] : "";
    }
    bool columnGroupVisible(int g)  const override {
        return (g >= 0 && g < d_.colCount) ? (bool)colVisible_[g] : true;
    }
    bool columnGroupAlwaysOn(int g) const override { return g == d_.editorGroup; }
    void setColumnGroupVisible(int g, bool on) override {
        if (g >= 0 && g < d_.colCount) colVisible_[g] = on ? 1 : 0;
    }

    // Which local ports a group owns — derived by scanning the descriptor's one id->group map,
    // never a second table (mechanical, so it lives here not in the descriptor).
    void columnGroupPorts(int g, std::vector<int>& localIn,
                          std::vector<int>& /*localOut*/) const override {
        for (int i = 0; i < d_.modInCount; ++i)
            if (d_.inputColGroup(i) == g) localIn.push_back(i);
    }

    // ── ports ──
    // The container's port plan and the base this band was constructed with must agree (two
    // routes to the same frozen enum). Local id l*npar + p is the standalone's modInputId, so the
    // tooltips and order match the panel. Mechanical over the descriptor's arrays.
    void declarePorts(rack::engine::Module* m, int inBase, int outBase) const override {
        if (!m || inBase != inBase_) return;
        // A band whose ports do not fit the regular lanes×npar grid names them itself.
        if (d_.configPorts) { d_.configPorts(m, inBase, outBase); return; }
        for (int i = 0; i < d_.modInCount; ++i)
            m->configInput(inBase + i,
                           std::string(d_.laneNames[i / d_.npar]) + " distribution "
                           + d_.paramCaptions[i % d_.npar] + " mod");
    }

    // ── the two positioned calls ──
    void place(rack::app::ModuleWidget* hostMW, float x0Px) override {
        auto* host = dynamic_cast<SandsBandHostWidget*>(hostMW);
        if (!host) return;
        lastHost_ = host;
        ensurePanel();

        // The live column layout -> the group transform. gx(g) is the group's laid-out panel-mm
        // x; the shift is how far it moved from its authored left when earlier groups hid.
        const fold::ColumnLayout L = columnLayout();
        const float originMm = x0Px / fold::kMmPx - d_.originMm;
        ControlSite site = siteFromBand(
            panelSite_,
            d_.groupOf,
            [this, L](int g) { return fold::columnSlotById(L, g).xMm - d_.colGroupX[g]; },
            [L](int g) { return fold::columnSlotById(L, g).shown; },
            originMm, inBase_, outBase_, d_.editorGroup);

        // Isolate THIS band's placed widgets even if the container kit is shared: the builder
        // records every control it binds in the kit's `bound` map by name, so the names that
        // appear after the call are ours to release.
        std::set<std::string> before;
        for (auto& kv : host->kit_.bound) before.insert(kv.first);

        // The shared editor/tabs slots are ONE pair on the container, not per band, so snapshot
        // them alongside the kit binds: the tail after place() must push onto placed_ only the
        // editor THIS band built, never one an earlier band in the same pass already set.
        rack::widget::Widget* edBefore   = host->bandEditor_;
        rack::widget::Widget* tabsBefore = host->bandTabs_;

        // The role is a constant for a band: fixed by the group that hosts it, read from the
        // descriptor, captured by value (only the standalone expander needs a live read). The
        // resolver walks the chain from the host's own module -- the band's "find the Monsoon",
        // the same answer the builder used to compute itself off the module it was handed.
        d_.place(host, site,
                 [role = d_.macroRole]() { return role; },
                 [host]() -> Monsoon* { return redDot::lookupMonsoon(host->module); });

        for (auto& kv : host->kit_.bound)
            if (before.find(kv.first) == before.end()) {
                placedNames_.push_back(kv.first);
                placed_.push_back(kv.second);
            }

        // A hosting band's live lane editor + voice tabs. The shared Macro builder constructs
        // them while it runs (CC_PROMPT_SANDS_STEP2_FIXUP §1 folded the old placeEditor hook into
        // it, placing the editor through site.locateEditor at the laid-out editor column). They
        // are NOT kit binds (the standalone makes its editor by hand too), so they sit outside
        // the wiring golden and the bound-diff above does not see them; track them here so
        // releasePlaced drops them on the next re-layout. The builder stored them on the host for
        // the feed.
        //
        // PUSH ONLY WHAT THIS place() BUILT, never the slot's current value. bandEditor_/bandTabs_
        // are ONE shared pair on the container (SandsBandHost: "one band per container hosts an
        // editor"), so a band placed earlier in the SAME pass leaves them set. Macro places and
        // sets them; Distribution places next on the same host, builds no editor, and an
        // unconditional push here would copy Macro's editor + tabs into Distribution's placed_ as
        // well -- then the next re-layout's releasePlaced deletes each twice and the second
        // delete frees an already-freed widget (the SIGSEGV on unticking Distribution). The
        // before/after diff -- the same idiom the kit binds use above -- pushes an editor only
        // when THIS place() changed the slot, so a band that builds none pushes nothing. Do NOT
        // instead null the slots at the top of place(): Distribution would then wipe Macro's
        // pointers and the feed would read a null editor.
        if (host->bandEditor_ && host->bandEditor_ != edBefore)   placed_.push_back(host->bandEditor_);
        if (host->bandTabs_   && host->bandTabs_   != tabsBefore) placed_.push_back(host->bandTabs_);

        // DIAG throwaway: extentPx = rightmost edge reached by this band's placed widgets
        // (0 if it placed none — the Distribution-not-returning tell).
        float extentPx = 0.f;
        for (auto* w : placed_) if (w) { const float r = w->box.pos.x + w->box.size.x; if (r > extentPx) extentPx = r; }
        INFO("[LAYDIAG] placed band=%d extentPx=%.1f widgets=%zu names=%zu",
             bandId(), extentPx, placed_.size(), placedNames_.size());
    }

    void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const override {
        if (d_.drawClippedSvg) drawPanelClippedByGroup(args, x0Px);
        if (d_.draw) d_.draw(args, x0Px);
    }

    // Drop the widgets this band added (removeChild + delete, the panel-band teardown), clear its
    // bound entries off the shared kit, and null the knob registry it wrote.
    void releasePlaced() override {
        const size_t diagDeleted = placed_.size();        // DIAG throwaway
        const size_t diagErased  = placedNames_.size();   // DIAG throwaway
        for (rack::widget::Widget* w : placed_) {
            if (!w) continue;
            if (w->parent) w->parent->removeChild(w);
            delete w;
        }
        if (lastHost_) {
            for (const std::string& n : placedNames_) lastHost_->kit_.bound.erase(n);
            for (int l = 0; l < SandsBandHostWidget::LANES; ++l)
                for (int p = 0; p < SandsBandHostWidget::NPAR; ++p)
                    lastHost_->knobs_[l][p] = nullptr;
            // The editor + tabs were deleted via placed_ above; drop the host's borrowed
            // pointers so the feed does not read freed widgets before the next place().
            //
            // THE TRAP: these slots are shared across every band on the container, so this
            // unconditional null is only correct because FoldContainer::rebuildLayout releases
            // EVERY band before it places ANY. If a future re-layout ever interleaved release and
            // place per band, a band releasing after the editor-owner had re-placed would null a
            // LIVE editor out from under the feed. Release-all-then-place-all is the invariant
            // that makes this safe; keep it.
            lastHost_->bandEditor_ = nullptr;
            lastHost_->bandTabs_   = nullptr;
        }
        placed_.clear();
        placedNames_.clear();
        INFO("[LAYDIAG] released band=%d deleted=%zu erased=%zu",
             bandId(), diagDeleted, diagErased);   // DIAG throwaway
    }

    void step(rack::app::ModuleWidget* hostMW) override {
        if (!d_.feed) return;
        if (auto* host = dynamic_cast<SandsBandHostWidget*>(hostMW))
            d_.feed(host, dynamic_cast<fold::ContainerModule*>(host->module));
    }

    // The column layout, from the descriptor's table + this band's visibility.
    std::vector<fold::ColumnGroup> columnGroups() const {
        std::vector<fold::ColumnGroup> g;
        g.reserve(d_.colCount);
        for (int i = 0; i < d_.colCount; ++i)
            g.push_back({i, d_.colGroupX[i], (bool)colVisible_[i], i == d_.editorGroup});
        return g;
    }
    fold::ColumnLayout columnLayout() const {
        return fold::layoutColumnGroups(columnGroups(), d_.colBoundMm);
    }

private:
    // Load the standalone SVG once and build panelSite from its anchor centres. The shared_ptr is
    // held so the NSVGshape pointers in the map stay valid for the band's life.
    void ensurePanel() {
        if (panelLoaded_) return;
        panelLoaded_ = true;
        svg_ = APP->window->loadSvg(rack::asset::plugin(pluginInstance, d_.svgPath));
        if (svg_ && svg_->handle)
            for (NSVGshape* s = svg_->handle->shapes; s; s = s->next)
                if (s->id[0] != '\0') anchors_[s->id] = s;
        std::map<std::string, NSVGshape*>* anchors = &anchors_;
        panelSite_ = ControlSite{
            [anchors](const std::string& name, Px& out) {
                auto it = anchors->find(name);
                if (it == anchors->end()) return false;
                const float* b = it->second->bounds;   // [minx, miny, maxx, maxy]
                out = Px{(b[0] + b[2]) / 2.f, (b[1] + b[3]) / 2.f};
                return true;
            }, 0, 0};
    }

    // Paint the standalone panel's own art, one visible column group at a time: scissor to the
    // group's laid-out span, translate so the group's authored left lands there, and draw the
    // whole SVG through the clip. A hidden group is simply skipped, and the groups to its right
    // slid left in the layout, so the showing groups tile the panel with the hidden ones cut out.
    // The SVG is in px (mm2px), the same scale fold::mmToPx uses, so authored mm map straight to
    // the laid-out px the controls were placed at.
    void drawPanelClippedByGroup(const rack::widget::Widget::DrawArgs& args, float x0Px) const {
        if (!svg_ || !svg_->handle) return;
        NVGcontext* vg = args.vg;
        const fold::ColumnLayout L = columnLayout();
        const float svgHpx = (float)svg_->handle->height;   // the panel's full height, for the clip
        for (int g = 0; g < d_.colCount; ++g) {
            const auto slot = fold::columnSlotById(L, g);
            if (!slot.shown) continue;
            const float authoredLeftMm  = d_.colGroupX[g];
            const float authoredRightMm = (g + 1 < d_.colCount) ? d_.colGroupX[g + 1]
                                                                : d_.colBoundMm;
            const float clipLeftPx = x0Px + fold::mmToPx(slot.xMm - d_.originMm);
            const float clipWpx    = fold::mmToPx(authoredRightMm - authoredLeftMm);
            nvgSave(vg);
            nvgIntersectScissor(vg, clipLeftPx, 0.f, clipWpx, svgHpx);
            nvgTranslate(vg, clipLeftPx - fold::mmToPx(authoredLeftMm), 0.f);
            rack::window::svgDraw(vg, svg_->handle);
            nvgRestore(vg);
        }
    }

    const FoldBandDescriptor& d_;
    int bandId_ = -1;
    int inBase_ = 0;
    int outBase_ = 0;
    std::vector<char> colVisible_;

    bool panelLoaded_ = false;
    std::shared_ptr<rack::window::Svg> svg_;
    std::map<std::string, NSVGshape*> anchors_;
    ControlSite panelSite_;

    SandsBandHostWidget* lastHost_ = nullptr;
    std::vector<rack::widget::Widget*> placed_;
    std::vector<std::string> placedNames_;
};

}  // namespace redDot
