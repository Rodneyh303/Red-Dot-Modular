#pragma once
// FoldContainer — the two reusable bases from FOLD_CONTAINER_ARCHITECTURE.md, plus the band
// adapter they compose. A new fold container (Monsoon group, Sands Macro, Sands East, Straits)
// is then: a concrete Module listing its bands, a concrete Widget, and one IFoldBand per panel.
//
// GENERALISED FROM SandsFold (2026-12-02), not written fresh. Every number still comes from the
// four Rack-free cores, each with its own suite:
//   FoldPanelWidthCore  clamp/snap, min-content, neighbour shift+order, exact-restore gate
//   FoldBandSetCore     width from the ENABLED band set, edge-pinned order, removal guard
//   FoldBandLayoutCore  band tiling across the width, dividers, title fit
//   FoldViewportCore    the Straits show-N-and-scroll viewport (a ContainerWidget subclass)
// This header adds NO new arithmetic. Anything it decides that is not a Rack call belongs in a
// core where a test can reach it - that is why the resize plan, the width law and the band
// tiling are all calls out, not logic here.
//
// POLYMORPHISM (Rodney 2026-11-22): a VIRTUAL IFoldBand, not a CRTP/type-list container.
// Pop-in/out makes the band collection runtime-mutable and heterogeneous - the container iterates
// a vector<IFoldBand*> that changes as the user toggles bands - and different template
// instantiations cannot share a vector without type erasure, which is virtual dispatch anyway.
// Rack already forces runtime dispatch (draw/step/onButton are virtual overrides, children live
// in vector<Widget*>), none of this is a hot path, and the band OPERATIONS are settled while
// implementations multiply. Templates stay at the LEAF helpers, where the concrete type is known
// at the call site: each band's place() calls the variadic SvgPanelKit/StoreBound helpers.

#include <rack.hpp>
#include <osdialog.h>
#include <atomic>
#include <vector>
#include <string>
#include "FoldPanelWidthCore.hpp"
#include "FoldBandSetCore.hpp"
#include "FoldColumnGroupCore.hpp"
#include "FoldBandLayoutCore.hpp"
#include "FoldPlacementCore.hpp"   // placeBands: the composition, now a tested core
#include "FoldPortPlanCore.hpp"    // planPorts: the union port arithmetic, now a tested core
#include "FoldVisibilityCore.hpp"  // FoldVisibility, shouldPushLayoutAction — the undo predicate

namespace redDot {
namespace fold {

// ── The band adapter — the one small per-panel surface ─────────────────────────────────
// One existing panel, re-hostable at an x-origin. The container never knows what a band
// contains; it knows how wide it is, where it may sit, and how to ask it to place and draw.
struct IFoldBand {
    virtual ~IFoldBand() = default;

    // IDENTITY + LAYOUT INPUTS (pure data; the container passes these straight to the cores)
    virtual int         bandId()          const = 0;   // stable; the FoldState set stores these
    // The band's caption, AND what the pop-in/out menu calls it. Until the menu existed
    // nothing read this -- it was a contract every band honoured and no code consumed.
    // Keep it to something a person can match to the panel in front of them.
    virtual const char* title()           const = 0;
    virtual float       contentExtentPx() const = 0;   // feeds FoldBandSetCore::widthHpForBands
    virtual bool        isJackPanel()     const { return false; }   // edge-pin + removal guard
    // Does this band absorb slack when the module is wider than its minimum? Default NO:
    // a knob or jack band has fixed stations, so stretching it only leaves dead space at
    // its right edge. A VIEWPORT band says yes — extra width there shows another subpanel.
    //
    // Without this, layoutBands' "no flexible band -> the LAST one absorbs" fallback handed
    // the slack to whichever band sorts last, and in an edge-pinned group that is always a
    // right-edge jack panel. Measured on a Sands-shaped set: 20 HP of extra width went to a
    // 6 HP jack panel while the viewport beside it stayed fixed.
    virtual bool        flexible()        const { return false; }
    virtual BandEdge    edge()            const { return BandEdge::Interior; }
    virtual int         rank()            const { return 0; }       // order within an edge class

    // PORTS. A port is owned by exactly ONE Module, so unlike knobs it cannot be re-hosted by
    // drawing it elsewhere - the container declares EVERY band's ports up front (Rack runs
    // config() once) and popping a band out merely reveals already-declared port widgets. That
    // keeps cables valid across open and close by construction, which is where we deliberately
    // diverge from Tessera's fixed breakout modules (EXPANDER_INVENTORY_TESSERA_FOLD §3).
    // A band with no ports leaves these at zero and does nothing in declarePorts.
    virtual int  inCount()  const { return 0; }
    virtual int  outCount() const { return 0; }

    // ── COLUMN GROUPS: show/hide WITHIN this band (ui/FoldColumnGroupCore.hpp) ──
    // A band that has no column table answers 0 and the column menu skips it. A band that has
    // one owns its own visibility: the container persists the hidden set by walking these, and
    // asks the band to recompute rather than keeping a second copy of the truth.
    //
    // contentExtentPx() MUST follow this visibility. That is what makes hiding a group give
    // width back: minContentHp() reads the enabled bands' extents, so a narrower band narrows
    // the container with no further plumbing.
    virtual int  columnGroupCount()        const { return 0; }
    virtual const char* columnGroupName(int /*g*/) const { return ""; }
    virtual bool columnGroupVisible(int /*g*/)  const { return true; }
    virtual bool columnGroupAlwaysOn(int /*g*/) const { return false; }
    virtual void setColumnGroupVisible(int /*g*/, bool /*on*/) {}

    // Which of the band's ports live in this group, as BAND-LOCAL ids. The container maps them
    // through the port plan and counts the cabled ones, so hiding a column of jacks asks the
    // same question hiding a whole band does -- one guard, one answer about the same cable.
    virtual void columnGroupPorts(int /*g*/, std::vector<int>& /*localIn*/,
                                  std::vector<int>& /*localOut*/) const {}

    // A band that must always be shown says so. The host band carrying a group's editor is the
    // case: hiding it leaves the other bands' controls with nothing to read against, and the
    // container would still reserve its ports. Nothing stops a patch from disabling it, so this
    // governs the MENU, not the state.
    virtual bool alwaysOn() const { return false; }
    virtual void declarePorts(rack::engine::Module* /*m*/, int /*inBase*/, int /*outBase*/) const {}

    // THE TWO POSITIONED CALLS. x0Px is the band's left edge in the container's own pixel space.
    //
    // place() takes NO store pointer, unlike the sketch in FOLD_CONTAINER_ARCHITECTURE. The
    // store-bound helpers take a RESOLVER (a callable run at each knob access) rather than a
    // pointer, because the topology-epoch lookup must re-resolve when modules move - so a band
    // builds its own resolver from `host->module` and a pointer resolved once at layout time
    // would be the stale thing the resolver exists to avoid. It also keeps this header free of
    // Monsoon.hpp, so the bases stay as Monsoon-agnostic as the cores they sit on.
    virtual void place(rack::app::ModuleWidget* host, float x0Px) = 0;
    virtual void draw(const rack::widget::Widget::DrawArgs& args, float x0Px) const = 0;

    // Bands own their placed children's lifetime only through the host widget (addChild), so
    // re-layout must be able to drop them. The container calls this before re-placing.
    virtual void releasePlaced() {}

    // Per-frame, for a band whose widgets must follow store state that something OTHER than
    // those widgets can change -- a patch load, a second panel, a CV input. A band that only
    // writes on interaction needs nothing here, which is why it defaults to empty.
    //
    // Why it exists at all: the standalone panels do this work in their own ModuleWidget::step,
    // and a band has no step of its own. Without it a re-hosted widget either goes stale or
    // has to poll from draw(), which is const and runs only when visible.
    virtual void step(rack::app::ModuleWidget* /*host*/) {}
};

// ── Plugin side — the container's Module ───────────────────────────────────────────────
// Holds CONTAINER state only. No band data (that stays in Monsoon's EditorState, the de-param
// store law) and no params of its own by default - though per Rodney's 2026-12-02 ruling a
// concrete container MAY declare its own params for the performance surface it chooses to expose
// to DAW automation. What it must never do is migrate a band's existing params: patch restore
// keys params by module and index.
struct ContainerModule : rack::engine::Module {
    // The ORDERED enabled-band set. Serialized as the SET; the width is RECOMPUTED from it on
    // load rather than trusted, the same law FoldPanelWidthCore::decodeSavedHp applies to the
    // width itself. A saved width that disagrees with the saved set is the set's problem to win.
    std::vector<int> enabledBands;
    int panelHp = 0;                 // ALWAYS an allowed width: every write goes through the clamp

    // NO macroRole HERE. A Distribution band's global-vs-per-voice role lives in its
    // FoldBandDescriptor, because global-on-Macro and per-voice-on-East IS the distinction
    // between the two groups — so the role is the identity of the hosting group, not an
    // independent setting a container stores. This briefly was an atomic<bool> defaulting to
    // true: a cached copy of what the container already is, and wrong by default for East,
    // which would have silently written the global warp row.

    // A concrete container returns its band list here, in declaration order. Called by config()
    // time for the port union and by the widget for layout, so it must be stable and cheap.
    virtual const std::vector<IFoldBand*>& allBands() const = 0;

    // ── width, derived from the enabled set ──
    std::vector<FoldBand> enabledSpecs() const {
        std::vector<FoldBand> out;
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            bool on = false;
            for (int id : enabledBands) if (id == b->bandId()) { on = true; break; }
            if (!on) continue;
            FoldBand fb;
            fb.id          = b->bandId();
            fb.extentPx    = b->contentExtentPx();
            fb.edge        = b->edge();
            fb.rank        = b->rank();
            fb.isJackPanel = b->isJackPanel();
            fb.flexible    = b->flexible();
            out.push_back(fb);
        }
        return out;
    }
    // basePx is the container's own chrome (title, footer, lane labels) - the width that remains
    // when every band is popped in. A concrete container overrides it; the default is one screw
    // pair's worth each side, which is what SandsFold's own margin came to.
    virtual float basePx() const { return hpToPx(kMinHp); }

    int minContentHp() const { return widthHpForBands(basePx(), enabledSpecs()); }
    virtual int defaultHp() const { return clampHp(minContentHp(), minContentHp()); }
    void setPanelHp(int hp) { panelHp = clampHp(hp, minContentHp()); }

    // Force every always-on band into the enabled set. Stated once here so onReset and the
    // JSON load cannot disagree about it.
    void ensureAlwaysOnBands() {
        for (IFoldBand* b : allBands()) {
            if (!b || !b->alwaysOn()) continue;
            if (!bandEnabled(b->bandId())) enabledBands.push_back(b->bandId());
        }
    }

    bool bandEnabled(int id) const {
        for (int e : enabledBands) if (e == id) return true;
        return false;
    }

    // ── what this fold SHOWS, as a value the undo action can carry ────────────────────────
    // Mirrors foldStateToJson's two visible-state fields, and for the same reason: those are
    // the things a user can change that outlive the gesture. alwaysOn groups are skipped --
    // they cannot be hidden, so recording them would only add noise that never differs.
    FoldVisibility captureVisibility() const {
        FoldVisibility v;
        v.enabledBands = enabledBands;
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            for (int g = 0; g < b->columnGroupCount(); ++g)
                if (!b->columnGroupVisible(g) && !b->columnGroupAlwaysOn(g))
                    v.hiddenGroups.push_back(HiddenGroup{b->bandId(), g});
        }
        return normalisedVisibility(std::move(v));
    }

    // Puts the recorded state back. Writes enabledBands DIRECTLY rather than through
    // setBandEnabled: the cap check there guards a user's pop-out, and a restore is replaying a
    // state that was already legal when it was captured. Re-clamps the width afterwards the way
    // setBandEnabled does, since the min-content floor moves with the set.
    void restoreVisibility(const FoldVisibility& v) {
        enabledBands = v.enabledBands;
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            for (int g = 0; g < b->columnGroupCount(); ++g) {
                if (b->columnGroupAlwaysOn(g)) continue;
                bool hidden = false;
                for (const HiddenGroup& h : v.hiddenGroups)
                    if (h.bandId == b->bandId() && h.group == g) { hidden = true; break; }
                b->setColumnGroupVisible(g, !hidden);
            }
        }
        setPanelHp(panelHp);
    }
    // Returns false and changes nothing when the band is unknown, already in that state, or the
    // pop-out would exceed the HP cap (FoldBandSetCore::bandWouldExceedCap - the Straits group's
    // answer to that is a viewport, not an unbounded width).
    bool setBandEnabled(int id, bool on) {
        IFoldBand* band = nullptr;
        for (IFoldBand* b : allBands()) if (b && b->bandId() == id) { band = b; break; }
        if (!band || bandEnabled(id) == on) return false;
        if (on) {
            if (bandWouldExceedCap(basePx(), enabledSpecs(), band->contentExtentPx())) return false;
            enabledBands.push_back(id);
        } else {
            for (std::size_t i = 0; i < enabledBands.size(); ++i)
                if (enabledBands[i] == id) { enabledBands.erase(enabledBands.begin() + i); break; }
        }
        setPanelHp(panelHp);   // re-clamp: the min-content floor moved with the set
        return true;
    }

    // ── the frozen union port enum ──
    // All of this is FoldPortPlanCore's arithmetic now. It used to be three separate hand-walks
    // here - declareAllPorts summing bases, unionInCount and unionOutCount summing counts - which
    // is the same sum written three times and no test could reach any of them. Two things the
    // hand-walks got wrong and the core does not:
    //   - a DUPLICATE bandId was accepted, and since FoldState persists band ids, a lookup by id
    //     then decided which band a saved cable belonged to by whichever matched first;
    //   - a negative inCount()/outCount() was ADDED as negative, walking the bases backwards and
    //     overlapping the previous band's run. The core clamps to 0.
    //
    // Computed on demand rather than cached. allBands() is ~6 entries, the plan is only built at
    // config() time and when declaring ports, and a cache would have to be invalidated by
    // something - there is no event for "a band changed its port count", so a stale cache is the
    // more likely bug than the cost of the sum.
    PortPlan portPlan() const {
        std::vector<BandPortSpec> declared;
        declared.reserve(allBands().size());
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            BandPortSpec s;
            s.id       = b->bandId();
            s.inCount  = b->inCount();
            s.outCount = b->outCount();
            declared.push_back(s);
        }
        return planPorts(declared);   // plans over the DECLARED list, never enabledSpecs()
    }

    // Call from a concrete container's constructor AFTER config(): hands each band its slice.
    // Every band's ports for every band, declared up front, whether or not the band is currently
    // popped out.
    //
    // When the plan is not ok (duplicate band ids) it is EMPTY, so no band is given a base and
    // nothing is declared. That matches what unionInCount/unionOutCount then report - 0 - so
    // config() reserves nothing and no band writes past the end of a port vector. A silent group
    // with no jacks is a loud enough bug to find; mis-assigned cables are not.
    void declareAllPorts() {
        const PortPlan plan = portPlan();
        for (const BandPortSlice& sl : plan.slices) {
            IFoldBand* band = nullptr;
            for (IFoldBand* b : allBands()) if (b && b->bandId() == sl.id) { band = b; break; }
            if (band) band->declarePorts(this, sl.inBase, sl.outBase);
        }
    }
    int unionInCount()  const { return portPlan().totalIn;  }
    int unionOutCount() const { return portPlan().totalOut; }

    // A band-local port index as the container's index, or -1 when the band is undeclared or the
    // local id is out of its run. A band that is popped IN still has its slice - that is the
    // point of the union - so these answer the same whether it is showing or not.
    int globalInput(int bandId, int localId)  const {
        return globalInputId(portPlan(), bandId, localId);
    }
    int globalOutput(int bandId, int localId) const {
        return globalOutputId(portPlan(), bandId, localId);
    }

    // ── the patch JSON ──
    // The band SET plus the width. Width saved as a real (the patch's number type) and decoded
    // through the core: MISSING -> the default, garbage (NaN/inf/huge/off-grid) -> snapped, never
    // trusted and never a crash. Band ids that no longer exist are dropped on load rather than
    // kept - a stale id would size a band that cannot be drawn.
    json_t* foldStateToJson() const {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "panelHp", json_real((double)panelHp));
        json_t* arr = json_array();
        for (int id : enabledBands) json_array_append_new(arr, json_integer(id));
        json_object_set_new(rootJ, "enabledBands", arr);

        // HIDDEN columns, not shown ones: a missing key then means everything is shown, and a
        // column group added in a later build defaults to shown on an old patch rather than
        // appearing to have never been built.
        json_t* hid = json_array();
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            for (int g = 0; g < b->columnGroupCount(); ++g) {
                if (b->columnGroupVisible(g) || b->columnGroupAlwaysOn(g)) continue;
                json_t* pair = json_array();
                json_array_append_new(pair, json_integer(b->bandId()));
                json_array_append_new(pair, json_integer(g));
                json_array_append_new(hid, pair);
            }
        }
        json_object_set_new(rootJ, "hiddenColumns", hid);
        return rootJ;
    }
    void foldStateFromJson(json_t* rootJ) {
        if (!rootJ) return;
        enabledBands.clear();
        if (json_t* arr = json_object_get(rootJ, "enabledBands")) {
            if (json_is_array(arr)) {
                for (std::size_t i = 0; i < json_array_size(arr); ++i) {
                    const int id = (int)json_integer_value(json_array_get(arr, i));
                    bool known = false;
                    for (IFoldBand* b : allBands()) if (b && b->bandId() == id) { known = true; break; }
                    if (known && !bandEnabled(id)) enabledBands.push_back(id);
                }
            }
        }
        // COLUMNS BEFORE WIDTH, and the order is not cosmetic: panelHp is decoded against
        // minContentHp(), which reads the enabled bands' extents, which now follow their column
        // visibility. Restore the width first and it is clamped against an all-columns-shown
        // floor, so a patch saved narrow with columns hidden would load wide.
        for (IFoldBand* b : allBands()) {
            if (!b) continue;
            for (int g = 0; g < b->columnGroupCount(); ++g) b->setColumnGroupVisible(g, true);
        }
        if (json_t* hid = json_object_get(rootJ, "hiddenColumns")) {
            if (json_is_array(hid)) {
                for (std::size_t i = 0; i < json_array_size(hid); ++i) {
                    json_t* pair = json_array_get(hid, i);
                    if (!json_is_array(pair) || json_array_size(pair) != 2) continue;
                    const int bid = (int)json_integer_value(json_array_get(pair, 0));
                    const int gid = (int)json_integer_value(json_array_get(pair, 1));
                    for (IFoldBand* b : allBands()) {
                        if (!b || b->bandId() != bid) continue;
                        // Out-of-range and always-on ids are DROPPED, the same way an unknown
                        // band id is: a stale group id would otherwise hide nothing while the
                        // width arithmetic still paid for it, and an always-on group must not
                        // be hideable through a hand-edited patch either.
                        if (gid < 0 || gid >= b->columnGroupCount()) break;
                        if (b->columnGroupAlwaysOn(gid)) break;
                        b->setColumnGroupVisible(gid, false);
                        break;
                    }
                }
            }
        }

        // A band that answers alwaysOn() must be IN the set, because the menu lists it as
        // "always shown" and that claim has to be true. A saved state (or a hand-edited patch)
        // can be missing it, and before this the menu would have said a band was shown while
        // it was absent. Runs before the width is decoded, like the columns: it changes
        // minContentHp().
        ensureAlwaysOnBands();

        json_t* j = json_object_get(rootJ, "panelHp");
        const bool present = (j != nullptr && json_is_number(j));
        const double value = present ? json_number_value(j) : 0.0;
        panelHp = decodeSavedHp(present, value, defaultHp(), minContentHp());
    }
};

// ── Widget side — the generic composition engine ───────────────────────────────────────
struct ContainerWidget;

// The resize history action, generic over any ContainerWidget. STATE restore, never a re-run of
// the resize (CC_FIX_FOLD_UNDO_EXACT): the width and every recorded neighbour position, each
// neighbour gated on still being where the action left it.
struct FoldWidthAction : rack::history::Action {
    int64_t moduleId = -1;
    int oldHp = 0, newHp = 0;
    std::vector<NeighbourRecord> moves;   // newX READ BACK after each setModulePosForce
    // What the fold showed either side of the gesture. Hiding a band or a column group changes
    // BOTH the visible set and the width, in one user gesture, so one entry has to carry both
    // or Ctrl+Z leaves a state that was never on screen. See FoldVisibilityCore.hpp.
    FoldVisibility oldVis, newVis;

    FoldWidthAction() { name = "fold layout"; }
    void undo() override;
    void redo() override;

private:
    ContainerWidget* container() const;
    void applyRestore(bool toOld);
    void restoreMoves(bool toOld, float netShiftPx);
};

struct ContainerWidget : rack::app::ModuleWidget {
    rack::widget::Widget* screwTR = nullptr;   // the right-anchored pair, repositioned on
    rack::widget::Widget* screwBR = nullptr;   // every width change (fold::rightAnchoredX)
    // The current ABSOLUTE placements (chrome offset already applied), shared by
    // rebuildLayout, draw and the dividers so the three cannot disagree about where a band
    // is. Was a BandRect list in band-area coordinates, which draw() then had to re-offset.
    std::vector<BandPlacement> placements;

    // Call from a concrete widget's constructor after setModule().
    void initChrome() {
        using rack::componentlibrary::ScrewSilver;
        box.size.y = rack::app::RACK_GRID_HEIGHT;
        box.size.x = hpToPx(containerModule() ? containerModule()->panelHp
                                              : (int)kMinHp);
        addChild(rack::createWidget<ScrewSilver>(rack::math::Vec(rack::app::RACK_GRID_WIDTH, 0)));
        addChild(rack::createWidget<ScrewSilver>(
            rack::math::Vec(rack::app::RACK_GRID_WIDTH, rack::app::RACK_GRID_HEIGHT - rack::app::RACK_GRID_WIDTH)));
        screwTR = rack::createWidget<ScrewSilver>(rack::math::Vec(0, 0));
        screwBR = rack::createWidget<ScrewSilver>(
            rack::math::Vec(0, rack::app::RACK_GRID_HEIGHT - rack::app::RACK_GRID_WIDTH));
        addChild(screwTR);
        addChild(screwBR);
        repositionRightAnchored();
    }

    ContainerModule* containerModule() const {
        return dynamic_cast<ContainerModule*>(module);
    }

    void repositionRightAnchored() {
        const float inset = 2.f * rack::app::RACK_GRID_WIDTH;
        const float x = rightAnchoredX(box.size.x, inset);
        if (screwTR) screwTR->box.pos.x = x;
        if (screwBR) screwBR->box.pos.x = x;
    }

    // ── THE LAYOUT — the whole reason the bases pay for themselves ──
    // One core call. FoldPlacementCore composes the three it used to compose here — order
    // from FoldBandSetCore, tiling from FoldBandLayoutCore, the chrome offset — and returns
    // absolute placements. No geometry is decided in this widget.
    void rebuildLayout() {
        ContainerModule* m = containerModule();
        if (!m) return;
        // ONE call into FoldPlacementCore. This loop used to order, tile and offset inline,
        // and it was the only fold decision with no core and no test — which is where the
        // bug landed: it read layoutOrder's band IDS as indices into the spec vector, so a
        // one-band container indexed specs[1], past the end, and placed nothing at all.
        placements = placeBands(box.size.x, m->basePx(), m->enabledSpecs());

        for (IFoldBand* b : m->allBands()) if (b) b->releasePlaced();
        for (const BandPlacement& p : placements) {
            IFoldBand* b = bandById(p.id);
            if (b) b->place(this, p.x0Px);     // x0Px is absolute: the chrome is in it
        }
    }

    // Only the PLACED bands get stepped. An enabled band that has not been placed yet has no
    // widgets to sync, and a disabled one has none at all -- stepping either would be asking a
    // band to follow state it is not showing.
    // THE FOLD'S THEME, one flag for the whole container and everything it hosts. Generic on
    // purpose: a fold is a container, so light/dark is a container-level property, not something
    // each band re-derives. Bands read it (the Distribution curve editor's isLight, the direction
    // buttons) and FoldBand picks its clipped art from it.
    //
    // It was declared on SandsBandHostWidget and READ in two places but NEVER ASSIGNED, so it sat
    // false for the life of every patch: light theme did nothing in a fold while every standalone
    // panel set its own copy in its own step(). Found 2026-12-15.
    //
    // The value comes from the host, because WHERE the theme lives is plugin business, not fold
    // business -- a Sands fold reads Monsoon::lightTheme, and a Straits fold overrides the same
    // hook. The default is dark, so a container that never overrides it is simply not themed.
    bool themeLight_ = false;

    virtual bool hostLightTheme() const { return false; }

    void step() override {
        rack::app::ModuleWidget::step();
        ContainerModule* m = containerModule();
        if (!m) return;
        // Before the bands step, so a band that caches the flag this frame sees this frame's
        // value rather than last frame's.
        themeLight_ = hostLightTheme();
        for (const BandPlacement& p : placements) {
            IFoldBand* b = bandById(p.id);
            if (b) b->step(this);
        }
    }

    IFoldBand* bandById(int id) const {
        ContainerModule* m = containerModule();
        if (!m) return nullptr;
        for (IFoldBand* b : m->allBands()) if (b && b->bandId() == id) return b;
        return nullptr;
    }

    // our own size ONLY — model + box + right-anchored children, then re-place the bands at the
    // new tiling. No rack walk and no records: the history action's STATE restore path.
    void setOwnWidth(int hp) {
        ContainerModule* m = containerModule();
        if (!m) return;
        m->setPanelHp(hp);
        box.size.x = hpToPx(m->panelHp);
        repositionRightAnchored();
        rebuildLayout();
    }

    // Commit our footprint AND refresh Rack's leftExpander/rightExpander pointers. setOwnWidth
    // writes box.size.x raw, which Rack never sees, so the adjacency the engine walks stays stale
    // until the next module move. setModulePosForce runs updateExpanders() internally (private,
    // not callable directly) and forcing ourself to our OWN position is a no-op move - widths and
    // positions are exact HP multiples, so flush, never an overlap to shove - which triggers the
    // global refresh. This is why the first spike reconnected on SHRINK (its last op was a
    // neighbour force) but hung on GROW (its last op was setOwnWidth). CANNOT be unit-tested.
    void commitFootprint() {
        if (APP && APP->scene && APP->scene->rack)
            APP->scene->rack->setModulePosForce(this, box.pos);
    }

    // ── THE RESIZE ──
    // Returns one record per moved neighbour, newX READ BACK after the force (Rack rounds and
    // snaps; a push it refuses records newX == oldX).
    //
    // setModulePosForce places a module AT the target and SHOVES whatever it overlaps, so a clean
    // rigid translation needs every push to land on EMPTY space (CC_FIX_FOLD_RESIZE_ADJACENCY -
    // grow broke the expander chain, shrink left a gap). The plan, proved flush in
    // test_fold_resize_adjacency: GROW pushes farthest-first and resizes self LAST; SHRINK
    // resizes self FIRST and pulls nearest-first. Both come from the core, not from here.
    std::vector<NeighbourRecord> applyWidth(int newHp) {
        std::vector<NeighbourRecord> moves;
        ContainerModule* m = containerModule();
        if (!m) return moves;
        newHp = clampHp(newHp, m->minContentHp());
        const int oldHp = m->panelHp;
        if (newHp == oldHp) return moves;

        const float oldRight = box.pos.x + box.size.x;
        const float shift = neighbourShiftPx(oldHp, newHp);

        std::vector<rack::app::ModuleWidget*> block;
        std::vector<float> xs;
        for (int64_t id : APP->engine->getModuleIds()) {
            rack::app::ModuleWidget* nw = APP->scene->rack->getModule(id);
            if (!nw || nw == this) continue;
            if (nw->box.pos.x < oldRight - 1.f) continue;                               // left of us
            if (std::fabs(nw->box.pos.y - box.pos.y) >= rack::app::RACK_GRID_HEIGHT) continue;     // not our row
            block.push_back(nw);
            xs.push_back(nw->box.pos.x);
        }
        const std::vector<int> order = resizeNeighbourOrder(xs, shift);
        const bool selfFirst = resizeSelfFirst(shift);

        if (selfFirst) setOwnWidth(newHp);
        moves.reserve(order.size());
        for (int k : order) {
            rack::app::ModuleWidget* nw = block[k];
            const int64_t id = nw->module ? nw->module->id : -1;
            const float oldX = nw->box.pos.x;
            APP->scene->rack->setModulePosForce(nw, nw->box.pos + rack::math::Vec(shift, 0.f));
            moves.push_back({ id, oldX, nw->box.pos.x });
        }
        if (!selfFirst) setOwnWidth(newHp);
        commitFootprint();
        return moves;
    }

    // A layout change the user can undo. Returns false when nothing changed.
    //
    // visBefore is the visible state captured BEFORE the caller's mutation, or null for a pure
    // width gesture (the width handle, the HP menu) where nothing else moved. It must be
    // captured before, not here: by the time toggleBand calls this, the band is already out of
    // the set, so a capture taken now would record the AFTER state as both ends.
    //
    // The early return used to be `m->panelHp == before`, which asked only about width. That was
    // right while this only ever resized, and wrong once a gesture could also change what is
    // shown: hiding a band whose extent did not move the min-content floor pushed nothing at
    // all. shouldPushLayoutAction asks about both.
    bool resizeWithHistory(int hp, const FoldVisibility* visBefore = nullptr) {
        ContainerModule* m = containerModule();
        if (!m) return false;
        const int before = m->panelHp;
        const FoldVisibility visOld = visBefore ? *visBefore : m->captureVisibility();
        std::vector<NeighbourRecord> moves = applyWidth(hp);
        const FoldVisibility visNew = m->captureVisibility();
        if (!shouldPushLayoutAction(before, m->panelHp, visOld, visNew)) return false;
        FoldWidthAction* a = new FoldWidthAction;
        a->moduleId = m->id;
        a->oldHp = before;
        a->newHp = m->panelHp;
        a->moves = std::move(moves);
        a->oldVis = visOld;
        a->newVis = visNew;
        APP->history->push(a);
        return true;
    }

    // Pop a band in or out: toggle the set, then resize to the new min-content floor so the
    // container is exactly as wide as the bands it now shows. The cabled-jack guard is the
    // caller's (FoldBandSetCore::removalNeedsGuard) - a jack panel with a patched cable should
    // ask before vanishing, and that is a UI decision, not this function's.
    //
    // The caller is requestToggleBand, which reads the cabling and runs the osdialog warning.
    // Call THAT from UI, not this: this one asks nothing and pops the band regardless.
    //
    // The guard asks a port count, not isJackPanel. isJackPanel drives edge-pinning, and
    // SandsDistributionBand is a 48.75 HP interior band with 56 mod jacks that answers it
    // FALSE -- keyed on that flag, the guard would have let 56 cables vanish unasked.
    bool toggleBand(int id, bool on) {
        ContainerModule* m = containerModule();
        if (!m) return false;
        // Captured BEFORE the mutation: one gesture changes the set and the width, and one
        // Ctrl+Z has to put both back.
        const FoldVisibility visBefore = m->captureVisibility();
        if (!m->setBandEnabled(id, on)) return false;
        resizeWithHistory(m->minContentHp(), &visBefore);
        rebuildLayout();
        return true;
    }

    // ── the procedural background (no setPanel, no per-width asset) ──
    // One fill plus the header/footer rules, then each band draws its own caption and art at its
    // rect, then the dividers between them. Everything scales with box.size.x.
    void draw(const DrawArgs& args) override {
        NVGcontext* vg = args.vg;
        nvgBeginPath(vg);
        nvgRect(vg, 0.f, 0.f, box.size.x, box.size.y);
        nvgFillColor(vg, nvgRGB(0x16, 0x18, 0x1c));          // the family dark
        nvgFill(vg);

        nvgStrokeColor(vg, nvgRGB(0x2a, 0x2d, 0x33));
        nvgStrokeWidth(vg, 1.f);
        nvgBeginPath(vg);
        nvgMoveTo(vg, 0.f, headerPx());        nvgLineTo(vg, box.size.x, headerPx());
        nvgMoveTo(vg, 0.f, box.size.y - footerPx());
        nvgLineTo(vg, box.size.x, box.size.y - footerPx());
        nvgStroke(vg);

        drawChrome(args);

        // The same absolute placements place() used, so a band's labels cannot end up a
        // chrome-width from its own knobs.
        for (const BandPlacement& p : placements) {
            if (IFoldBand* b = bandById(p.id)) b->draw(args, p.x0Px);
        }
        // the band dividers, on integer x so they land on a pixel
        nvgStrokeColor(vg, nvgRGB(0x2a, 0x2d, 0x33));
        nvgBeginPath(vg);
        for (int x : placementDividerX(placements)) {
            nvgMoveTo(vg, (float)x, headerPx());
            nvgLineTo(vg, (float)x, box.size.y - footerPx());
        }
        nvgStroke(vg);

        ModuleWidget::draw(args);
    }

    // The container's own title/footer text. A concrete container overrides it; the base draws
    // nothing so a subclass that forgets is blank rather than mislabelled.
    virtual void drawChrome(const DrawArgs& /*args*/) {}

    // The width menu from the core's allowed set, then the show/hide list (appendBandMenu).
    void appendContextMenu(rack::ui::Menu* menu) override {
        ContainerModule* m = containerModule();
        if (!m) return;
        ModuleWidget::appendContextMenu(menu);
        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel("Panel width"));
        const int minC = m->minContentHp();
        const int choices[5] = { minC, m->defaultHp(), 60, 90, (int)kMaxHp };
        // DEDUPED. Every raw choice is clamped up to minC, so any choice at or below the
        // content floor collapses onto minC — with minC 42 and the default 40 the menu
        // listed "42 HP" twice, both ticked. Clamping is right (an unreachable width must
        // not be offered); offering the same width twice is not.
        std::vector<int> shown;
        for (int raw : choices) {
            const int hp = clampHp(raw, minC);
            bool dup = false;
            for (int s : shown) if (s == hp) { dup = true; break; }
            if (dup) continue;
            shown.push_back(hp);
            menu->addChild(rack::createCheckMenuItem(std::to_string(hp) + " HP", "",
                [m, hp]() { return m->panelHp == hp; },
                [this, hp]() { resizeWithHistory(hp); }));
        }
        appendBandMenu(menu, m);
        appendColumnMenu(menu, m);
    }

    // ── show/hide, which is what the fold is for ──────────────────────────────────────────
    // The band set, the width recovery and the undo have all existed since the arc landed with
    // nothing in front of them. This is that front: tick a band off and the container gives
    // back its width; tick it on and the container grows to fit it.
    void appendBandMenu(rack::ui::Menu* menu, ContainerModule* m) {
        std::vector<IFoldBand*> bands = m->allBands();
        int toggleable = 0;
        for (IFoldBand* b : bands) if (b && !b->alwaysOn()) ++toggleable;
        if (toggleable == 0) return;

        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel("Show"));
        for (IFoldBand* b : bands) {
            if (!b) continue;
            const int id = b->bandId();
            std::string label = b->title();
            if (b->alwaysOn()) {
                // Listed, not offered: a person looking for it should see it is there and on,
                // rather than wonder why the panel has a part the menu does not mention.
                menu->addChild(rack::createMenuLabel(label + "  (always shown)"));
                continue;
            }
            const int cabled = bandPorts(id).cabled;
            if (cabled > 0) label += "  (" + std::to_string(cabled) +
                                     (cabled == 1 ? " cable)" : " cables)");
            menu->addChild(rack::createCheckMenuItem(label, "",
                [m, id]() { return m->bandEnabled(id); },
                [this, m, id]() { requestToggleBand(id, !m->bandEnabled(id)); }));
        }
    }

    // How many of a band's ports have a cable in them. This is the reading
    // FoldBandSetCore::removalNeedsGuard is owed and could not take itself -- the core states
    // the condition, the widget knows the patch.
    // A port set's size and how much of it is patched. Used for a whole band and for a single
    // column group: the same question one level apart, so the same type and the same guard.
    struct BandPorts { int total = 0, cabled = 0; };
    using ColumnPorts = BandPorts;

    // ── show/hide one level down: the column groups within each band ──────────────────────
    // Bands are a coarse unit on a panel like Macro's: 28 CV jacks, 28 attenuverters, 7 spread
    // trimpots, 7 warp knobs, 7 direction cells, 7 dir-mod jacks, 7 prob-outs. One submenu per
    // band that has a column table; bands without one are skipped, so a group with no tables
    // shows no "Columns" section at all.
    void appendColumnMenu(rack::ui::Menu* menu, ContainerModule* m) {
        std::vector<IFoldBand*> withColumns;
        for (IFoldBand* b : m->allBands())
            if (b && b->columnGroupCount() > 0) withColumns.push_back(b);
        if (withColumns.empty()) return;

        menu->addChild(new rack::ui::MenuSeparator);
        menu->addChild(rack::createMenuLabel("Columns"));
        for (IFoldBand* b : withColumns) {
            const int bid = b->bandId();
            menu->addChild(rack::createSubmenuItem(b->title(), "",
                [this, m, b, bid](rack::ui::Menu* sub) {
                    for (int g = 0; g < b->columnGroupCount(); ++g) {
                        std::string label = b->columnGroupName(g);
                        if (b->columnGroupAlwaysOn(g)) {
                            sub->addChild(rack::createMenuLabel(label + "  (always shown)"));
                            continue;
                        }
                        const int cabled = cabledColumnPorts(bid, g);
                        if (cabled > 0) label += "  (" + std::to_string(cabled) +
                                                 (cabled == 1 ? " cable)" : " cables)");
                        sub->addChild(rack::createCheckMenuItem(label, "",
                            [b, g]() { return b->columnGroupVisible(g); },
                            [this, m, b, bid, g]() {
                                requestToggleColumn(bid, g, !b->columnGroupVisible(g));
                            }));
                    }
                }));
        }
    }

    // The group's ports, band-local ids mapped through the SAME port plan the band menu uses.
    ColumnPorts columnPorts(int bandId, int group) const {
        ColumnPorts r;
        ContainerModule* m = const_cast<ContainerWidget*>(this)->containerModule();
        if (!m || !module) return r;
        IFoldBand* band = nullptr;
        for (IFoldBand* b : m->allBands()) if (b && b->bandId() == bandId) { band = b; break; }
        if (!band) return r;

        std::vector<int> localIn, localOut;
        band->columnGroupPorts(group, localIn, localOut);
        const fold::PortPlan plan = m->portPlan();
        for (const fold::BandPortSlice& s : plan.slices) {
            if (s.id != bandId) continue;
            for (int li : localIn) {
                if (li < 0 || li >= s.inCount) continue;
                const int id = s.inBase + li;
                if (id < 0 || id >= (int)module->inputs.size()) continue;
                ++r.total;
                if (module->inputs[id].isConnected()) ++r.cabled;
            }
            for (int lo : localOut) {
                if (lo < 0 || lo >= s.outCount) continue;
                const int id = s.outBase + lo;
                if (id < 0 || id >= (int)module->outputs.size()) continue;
                ++r.total;
                if (module->outputs[id].isConnected()) ++r.cabled;
            }
        }
        return r;
    }
    int cabledColumnPorts(int bandId, int group) const { return columnPorts(bandId, group).cabled; }

    // Hiding a column of jacks drops their cables exactly as hiding a band does, so it asks
    // fold::removalNeedsGuard -- the same function, so the two menus cannot come to different
    // answers about the same cable. The knob columns own no ports and are never guarded.
    void requestToggleColumn(int bandId, int group, bool on) {
        ContainerModule* m = containerModule();
        if (!m) return;
        IFoldBand* band = nullptr;
        for (IFoldBand* b : m->allBands()) if (b && b->bandId() == bandId) { band = b; break; }
        if (!band || group < 0 || group >= band->columnGroupCount()) return;
        if (band->columnGroupAlwaysOn(group)) return;
        if (band->columnGroupVisible(group) == on) return;

        if (!on) {
            const ColumnPorts cp = columnPorts(bandId, group);
            if (fold::removalNeedsGuard(cp.total, cp.cabled > 0)) {
                std::string msg = "Hiding this column removes " + std::to_string(cp.cabled) +
                    (cp.cabled == 1 ? " patched cable." : " patched cables.") +
                    "\n\nShow the column again to patch it back.";
                if (!osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK_CANCEL, msg.c_str())) return;
            }
        }
        const FoldVisibility visBefore = m->captureVisibility();   // BEFORE the mutation
        band->setColumnGroupVisible(group, on);
        // Same two steps a band toggle takes: the content floor moved, so resize to it (with
        // undo) and lay the bands out again. contentExtentPx() already follows the visibility,
        // so nothing here has to know what the band's new width is. The captured state rides
        // along so one Ctrl+Z puts the column back as well as the width -- hiding a column at
        // an unchanged width used to push no history at all.
        resizeWithHistory(m->minContentHp(), &visBefore);
        rebuildLayout();
    }

    // What a band's ports are, and how many of them hold a cable. BOTH numbers come off the
    // SAME walk of portPlan(), on purpose. Asking the band for its count (inCount+outCount)
    // and the plan for the cabling would be two sources for one question: a band whose
    // declared counts and planned slice disagreed would be guarded on one number and counted
    // on the other, and in the direction that matters -- declared 0, planned 6, six cables --
    // the guard would say "no ports, nothing to lose" and drop them unasked. The plan is what
    // the port widgets were built from, so the plan is what gets asked.
    BandPorts bandPorts(int bandId) const {
        BandPorts r;
        ContainerModule* m = const_cast<ContainerWidget*>(this)->containerModule();
        if (!m || !module) return r;
        const fold::PortPlan plan = m->portPlan();
        for (const fold::BandPortSlice& s : plan.slices) {
            if (s.id != bandId) continue;
            for (int i = 0; i < s.inCount; ++i) {
                const int id = s.inBase + i;
                if (id < 0 || id >= (int)module->inputs.size()) continue;
                ++r.total;
                if (module->inputs[id].isConnected()) ++r.cabled;
            }
            for (int o = 0; o < s.outCount; ++o) {
                const int id = s.outBase + o;
                if (id < 0 || id >= (int)module->outputs.size()) continue;
                ++r.total;
                if (module->outputs[id].isConnected()) ++r.cabled;
            }
        }
        return r;
    }

    // Popping a band out hides its port widgets, and a port with no widget cannot hold a
    // cable. So ask first, rather than dropping someone's patching silently. Warn, not block:
    // the person may well mean it, and blocking would make a cabled band unhideable.
    void requestToggleBand(int id, bool on) {
        if (!on) {
            const BandPorts bp = bandPorts(id);
            if (fold::removalNeedsGuard(bp.total, bp.cabled > 0)) {
                std::string msg = "Hiding this section removes " + std::to_string(bp.cabled) +
                    (bp.cabled == 1 ? " patched cable." : " patched cables.") +
                    "\n\nShow the section again to patch it back.";
                if (!osdialog_message(OSDIALOG_WARNING, OSDIALOG_OK_CANCEL, msg.c_str())) return;
            }
        }
        toggleBand(id, on);
    }

};

// ── the history action's bodies (ContainerWidget is complete now) ──────────────────────
// Restore STATE, never re-run the resize, using the SAME adjacency plan as the forward resize:
// the net self-change direction in THIS restore sets the self-resize timing and the neighbour
// order, so every restore push lands on empty space - on grow and shrink, undo and redo.
inline void FoldWidthAction::undo() { applyRestore(/*toOld=*/true); }
inline void FoldWidthAction::redo() { applyRestore(/*toOld=*/false); }

inline ContainerWidget* FoldWidthAction::container() const {
    if (auto* mw = APP->scene->rack->getModule(moduleId))
        return dynamic_cast<ContainerWidget*>(mw);
    return nullptr;
}

inline void FoldWidthAction::applyRestore(bool toOld) {
    ContainerWidget* cw = container();
    if (!cw) return;
    // Visibility FIRST, then the width. setOwnWidth takes an explicit HP so it does not
    // recompute from the visible set, but restoreVisibility re-clamps against the min-content
    // floor, which moves with that set -- so restoring the set after the width would clamp the
    // width we just restored. Then rebuildLayout, because a band that came back has to be
    // placed again; without it the state is right and the panel still shows the old bands.
    if (ContainerModule* m = cw->containerModule()) m->restoreVisibility(toOld ? oldVis : newVis);
    const int targetHp = toOld ? oldHp : newHp;
    const float recorded = neighbourShiftPx(oldHp, newHp);
    const float netShift = toOld ? -recorded : recorded;
    const bool selfFirst = resizeSelfFirst(netShift);

    if (selfFirst) cw->setOwnWidth(targetHp);
    restoreMoves(toOld, netShift);
    if (!selfFirst) cw->setOwnWidth(targetHp);
    cw->commitFootprint();
    cw->rebuildLayout();
}

// Restore each recorded neighbour ONLY if it is still where the action left it (the 1 px gate: a
// user-moved module stays put, a deleted one is skipped). Ordered by netShift so each restore
// lands on empty space.
inline void FoldWidthAction::restoreMoves(bool toOld, float netShiftPx) {
    std::vector<float> xs;
    std::vector<int> present;
    for (int i = 0; i < (int)moves.size(); ++i) {
        rack::app::ModuleWidget* nw = APP->scene->rack->getModule(moves[i].id);
        if (!nw) continue;
        xs.push_back(nw->box.pos.x);
        present.push_back(i);
    }
    for (int k : resizeNeighbourOrder(xs, netShiftPx)) {
        const NeighbourRecord& r = moves[present[k]];
        rack::app::ModuleWidget* nw = APP->scene->rack->getModule(r.id);
        if (!nw) continue;
        const float fromX = toOld ? r.newX : r.oldX;
        const float toX   = toOld ? r.oldX : r.newX;
        if (!shouldRestoreNeighbour(nw->box.pos.x, fromX)) continue;
        APP->scene->rack->setModulePosForce(nw, rack::math::Vec(toX, nw->box.pos.y));
    }
}

}} // namespace redDot::fold
