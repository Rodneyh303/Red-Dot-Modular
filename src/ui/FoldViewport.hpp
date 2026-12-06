#pragma once
// FoldViewport — the Straits group's show-N-and-scroll band, and the container state it needs.
//
// FOLD_CONTAINER_ARCHITECTURE build order step 4. The Straits group has 14 subpanels (8 subgate
// + 5 lane expanders + the Q-MIX/Octave panel) and all of them at once blows past any sane
// width, so Rodney's 2026-11-22 ruling is a VIEWPORT: the player picks an HP that shows N of
// them (1/2/4/6) and scrolls across the rest.
//
// THE SHAPE: a viewport is ONE BAND that contains bands. That falls out of what already
// exists rather than being a new mechanism:
//   - its extent is viewportContentPx(visible, panelPx, gapPx), so FoldBandSetCore sizes the
//     module from it like any other band;
//   - it claims flexible(), so extra width goes to the viewport instead of to whichever band
//     sorts last -- which is what that flag was added for;
//   - the host jacks and Causeway stay edge-pinned around it, untouched.
// So ContainerWidget needs no change: the width law already handles a flexible band, and the
// only new widget behaviour is the scroll arrows and the size menu.
//
// WHY THE SUBPANELS CAN SHARE ONE WIDTH. Measured, not assumed: all 14 are 11.00 HP panels
// with 17 anchors and 6.02 HP of content between 12.65 mm and 43.23 mm -- identical to two
// decimal places. That is why FoldViewportCore::viewportContentPx takes a single panelWidthPx.
// A group whose subpanels differed would need a different core.

#include <rack.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

#include "FoldContainer.hpp"
#include "FoldViewportCore.hpp"

namespace redDot {
namespace fold {

// ── the container state a viewport needs, and nobody else does ──────────────────────────
// Kept in a ContainerModule SUBCLASS rather than on ContainerModule itself: SandsFold and
// SandsEastFold have no viewport, and fields they can never use invite the question of what
// their scroll position means.
struct ViewportContainerModule : ContainerModule {
    int viewScroll  = 0;   // index of the leftmost visible subpanel
    int viewVisible = 2;   // how many show at once; one of FoldViewportCore::kViewportChoices

    // How many subpanels the viewport holds. The concrete container answers; the base cannot,
    // because the count is the group's business.
    virtual int viewportPanelCount() const = 0;

    void setViewVisible(int n) {
        const int total = viewportPanelCount();
        viewVisible = clampVisible(n, total);
        viewScroll  = reclampScrollOnVisibleChange(viewScroll, viewVisible, total);
    }
    void setViewScroll(int s) {
        viewScroll = clampScroll(s, viewportPanelCount(), viewVisible);
    }
    void scrollBy(int delta) { setViewScroll(viewScroll + delta); }

    bool canLeft()  const { return canScrollLeft(viewScroll, viewportPanelCount(), viewVisible); }
    bool canRight() const { return canScrollRight(viewScroll, viewportPanelCount(), viewVisible); }

    // The base writes panelHp and enabledBands; this adds the two viewport fields. Separate
    // methods rather than an override so a concrete container composes them explicitly and a
    // reader can see both halves are saved.
    json_t* viewportStateToJson() {
        json_t* rootJ = foldStateToJson();
        if (!rootJ) return rootJ;
        json_object_set_new(rootJ, "viewScroll", json_integer(viewScroll));
        json_object_set_new(rootJ, "viewVisible", json_integer(viewVisible));
        return rootJ;
    }
    void viewportStateFromJson(json_t* rootJ) {
        foldStateFromJson(rootJ);
        if (!rootJ) return;
        // Order matters: visible first, then scroll, because the scroll clamp depends on it.
        // Both go through the setters, so a hand-edited or stale patch cannot land an
        // out-of-range window -- the never-trusted law the width clamp already follows.
        if (json_t* v = json_object_get(rootJ, "viewVisible"))
            setViewVisible((int)json_integer_value(v));
        if (json_t* s = json_object_get(rootJ, "viewScroll"))
            setViewScroll((int)json_integer_value(s));
    }
};

// ── the band that contains bands ────────────────────────────────────────────────────────
// Holds an ORDERED run of child bands and shows a contiguous window of them. The children are
// ordinary IFoldBands: a subpanel does not know it is inside a viewport, which is what lets the
// same band adapters work in a plain container.
struct FoldViewportBand : IFoldBand {
    FoldViewportBand(int bandId, ViewportContainerModule* owner, float panelWidthPx, float gapPx)
        : bandId_(bandId), owner_(owner), panelPx_(panelWidthPx), gapPx_(gapPx) {}

    // The container fills this once, in declared order. Not owned: the children live on the
    // module like every other band.
    std::vector<IFoldBand*> children;

    int         bandId()          const override { return bandId_; }
    const char* title()           const override { return "SUBPANELS"; }
    bool        isJackPanel()     const override { return false; }
    BandEdge    edge()            const override { return BandEdge::Interior; }
    // The viewport absorbs slack: extra width here shows ANOTHER subpanel, which is the one
    // place in the group where more width buys something.
    bool        flexible()        const override { return true; }

    float contentExtentPx() const override {
        const int visible = owner_ ? owner_->viewVisible : 1;
        return viewportContentPx(clampVisible(visible, (int)children.size()), panelPx_, gapPx_);
    }

    // The viewport declares NO ports of its own. Its children's ports are declared by the
    // container directly from the group's frozen union, because a port must exist whether or
    // not its subpanel is currently scrolled into view -- the same law that keeps a popped-out
    // band's cables valid, applied one level down.
    int  inCount()  const override { return 0; }
    int  outCount() const override { return 0; }

    void releasePlaced() override {
        for (IFoldBand* c : children) if (c) c->releasePlaced();
    }

    void place(rack::app::ModuleWidget* host, float x0Px) override {
        if (!host || !owner_) return;
        for (IFoldBand* c : children) if (c) c->releasePlaced();
        for (const ViewportSlot& sl : slots())
            if (IFoldBand* c = childAt(sl.panel)) c->place(host, x0Px + sl.x0Px);
    }

    void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const override {
        for (const ViewportSlot& sl : slots())
            if (const IFoldBand* c = childAt(sl.panel)) c->draw(args, x0Px + sl.x0Px);
    }

    // Exposed so the widget can draw the arrows and the "3 of 14" readout without recomputing
    // the window, which is how the two would drift apart.
    std::vector<ViewportSlot> slots() const {
        if (!owner_) return {};
        return viewportPlacements(owner_->viewScroll,
                                  clampVisible(owner_->viewVisible, (int)children.size()),
                                  (int)children.size(), panelPx_, gapPx_);
    }

private:
    IFoldBand* childAt(int i) {
        return (i >= 0 && i < (int)children.size()) ? children[(std::size_t)i] : nullptr;
    }
    const IFoldBand* childAt(int i) const {
        return (i >= 0 && i < (int)children.size()) ? children[(std::size_t)i] : nullptr;
    }

    int                      bandId_   = -1;
    ViewportContainerModule* owner_    = nullptr;
    float                    panelPx_  = 0.f;
    float                    gapPx_    = 0.f;
};

// ── the widget half: the arrows and the size menu ───────────────────────────────────────
// Everything else -- the width, the procedural background, the screw anchoring, the neighbour
// push, the undo, the band tiling -- is ContainerWidget's, unchanged. A viewport adds exactly
// two things a plain container has no use for: a way to move the window, and a way to choose
// how wide it is in subpanels rather than in HP.
struct FoldViewportWidget : ContainerWidget {
    // The band the arrows drive. The concrete container sets this after building its bands.
    FoldViewportBand* viewport = nullptr;

    ViewportContainerModule* viewportModule() const {
        return dynamic_cast<ViewportContainerModule*>(module);
    }

    // Scrolling changes WHICH subpanels are placed, so the layout has to be rebuilt -- the
    // slots do not move, their occupants do (FoldViewportCore::viewportPlacements).
    bool scrollBy(int delta) {
        ViewportContainerModule* m = viewportModule();
        if (!m) return false;
        const int before = m->viewScroll;
        m->scrollBy(delta);
        if (m->viewScroll == before) return false;   // already at an end: nothing to redraw
        rebuildLayout();
        return true;
    }

    // Choosing how many subpanels show changes the module's WIDTH, so this goes through the
    // same resize-with-history path a width menu choice does; the window is re-clamped first
    // so a narrower choice cannot leave the scroll past the new end.
    bool setVisible(int n) {
        ViewportContainerModule* m = viewportModule();
        if (!m) return false;
        m->setViewVisible(n);
        resizeWithHistory(m->minContentHp());
        rebuildLayout();
        return true;
    }

    // Mouse wheel over the panel scrolls the window. Shift is the usual horizontal modifier,
    // but a viewport IS horizontal, so either axis moves it -- a trackpad user flicking
    // sideways and a mouse user rolling a wheel should both get the next subpanel.
    void onHoverScroll(const rack::event::HoverScroll& e) override {
        const float d = (std::fabs(e.scrollDelta.x) > std::fabs(e.scrollDelta.y))
                            ? e.scrollDelta.x : e.scrollDelta.y;
        if (d != 0.f && scrollBy(d > 0.f ? -1 : 1)) { e.consume(this); return; }
        ContainerWidget::onHoverScroll(e);
    }

    void appendContextMenu(rack::ui::Menu* menu) override {
        ContainerWidget::appendContextMenu(menu);     // the width menu and Rack's own entries
        ViewportContainerModule* m = viewportModule();
        if (!m || !viewport) return;

        const int total = (int)viewport->children.size();
        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel(
            rack::string::f("Subpanels shown (%d total)", total)));
        // DEDUPED for the same reason the width menu is: clampVisible collapses any choice
        // above the panel count onto the count, so with 2 subpanels the raw 4 and 6 would
        // both read "2" and both be ticked.
        std::vector<int> shown;
        for (const int raw : kViewportChoices) {
            const int n = clampVisible(raw, total);
            bool dup = false;
            for (const int s : shown) if (s == n) { dup = true; break; }
            if (dup) continue;
            shown.push_back(n);
            menu->addChild(rack::createCheckMenuItem(
                rack::string::f("%d", n), "",
                [m, n]() { return m->viewVisible == n; },
                [this, n]() { setVisible(n); }));
        }

        if (total > m->viewVisible) {
            const int first = clampScroll(m->viewScroll, total, m->viewVisible) + 1;
            menu->addChild(new rack::ui::MenuSeparator);
            menu->addChild(rack::createMenuLabel(
                rack::string::f("Showing %d-%d of %d", first,
                                std::min(first + m->viewVisible - 1, total), total)));
            menu->addChild(rack::createMenuItem("Scroll left", "", [this]() { scrollBy(-1); },
                                                !m->canLeft()));
            menu->addChild(rack::createMenuItem("Scroll right", "", [this]() { scrollBy(1); },
                                                !m->canRight()));
            menu->addChild(rack::createMenuItem("Home", "", [this]() {
                if (ViewportContainerModule* mm = viewportModule()) { mm->setViewScroll(0); rebuildLayout(); }
            }, !m->canLeft()));
        }
    }
};

}  // namespace fold
}  // namespace redDot
