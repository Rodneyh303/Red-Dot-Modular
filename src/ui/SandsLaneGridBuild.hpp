#pragma once
// SandsLaneGridBuild — the lane x column grid that Macro and East both draw, built once.
//
// WHAT THIS IS GROUNDWORK FOR (Rodney, 2026-12-14): "Its just macro but per voice
// controls/mods and sends receiver... Working out overlap and redundancy should make it easier
// to move to one merged sands module later." EAST_MACRO_OVERLAP_AUDIT.md measured that claim and
// it holds: East's control families are a strict superset of Macro's and the loops match on
// eleven of eleven. This is the first cut.
//
// THE ONE REAL AXIS. Macro and East differ in WHICH STORE PLANE a panel edits:
//
//     Macro   editor.globalAtten[lane*4 + col]        28 entries
//     East    editor.macroAtten[slot*28 + lane*4+col] 448 entries, one row per voice
//
// Those are separate arrays, and that is CORRECT, not duplication waiting to be collapsed. They
// are the two ends of delegation: PatternEngine::warpDelegated(slot, lane) already decides
// whether a cell reads the global plane or the voice's own. A merged Sands module would still
// need both -- it would show one or the other per lane, which is exactly the opt-in Rodney
// described. So the plane is a POLICY here, not a workaround.
//
// THE TRAP IN THE POLICY. East evaluates currentSlot() INSIDE each store callback, not when the
// panel is built, because the displayed voice changes under a live panel. A policy that captured
// an int slot would freeze East to whichever voice happened to be selected at construction. The
// voice plane therefore holds a slot PROVIDER that the callbacks call per edit.
//
// WHAT STAYS WITH THE TIER. The builder binds the widget and hands it back; the tier decorates
// it. Macro pushes attenuverters into leftAttenuverters (East has no such list); East sets
// lockWhen and displayValueFn for delegation (Macro has nothing to delegate to). Those are real
// per-tier concerns, not accidents, so they ride in an after-hook rather than being flattened in.
#include <functional>
#include <string>

#include "SandsGrid.hpp"
#include "StoreBound.hpp"

namespace redDot {

// ── which plane a panel edits ────────────────────────────────────────────────────────────────
// Both expose the same two calls, so the builder never asks which tier it is building.

struct GlobalPlane {
    static float get(Monsoon& m, int lane, int col)            { return m.getGlobalAtten(lane, col); }
    static void  set(Monsoon& m, int lane, int col, float v)   { m.setGlobalAtten(lane, col, v); }
};

struct VoicePlane {
    // A PROVIDER, not an int -- see "THE TRAP IN THE POLICY" above. Called per edit.
    std::function<int()> slot;
    float get(Monsoon& m, int lane, int col) const  { return m.getMacroAtten(slot(), lane * 4 + col); }
    void  set(Monsoon& m, int lane, int col, float v) const { m.setMacroAtten(slot(), lane * 4 + col, v); }
};

// ── the grid ─────────────────────────────────────────────────────────────────────────────────
// Binds input_cv_<lane>_<col> and param_atten_<lane>_<col> over POLY_LANES x 4 -- 28 jacks and
// 28 attenuverters. The anchors, the loop bounds and the id arithmetic live HERE and nowhere
// else, which is the point: those are what drifted between the two fronts before, and the four
// whack-a-mole rounds of 2026-12-13 were all one body having less in it than the other.
//
//   BindJack   void(W*, const std::string& anchor, int id)
//              The caller supplies it because the port type is a tier choice, not a shared one:
//              Macro is on FlatPJ301MPort after #522 (31 jacks off the framebuffer-owning port),
//              East is still on GoldPolyPort with a light-theme callback. Rodney, 2026-12-14:
//              "the port type should become a policy the caller supplies yes". Keeping it a
//              policy means East can take the flat port later as its own decision, on the
//              evidence, rather than as a side effect of sharing this loop.
//   AfterAtten void(W*, StoreKnob<Monsoon>*, int lane, int col)   -- may be empty
//   CvId       int(int lane, int col)
//              Passed as a CALLABLE rather than a template type: each tier's ids live in a
//              NAMESPACE (StraitsMacroVisualIds, StraitsEastVisualIds), not a struct, so there
//              is nothing to pass as a type argument. Both spell it cvId and both build it from
//              redDot::sandsTierIds::laneColId, so the two callables are the same arithmetic
//              over each tier's own CV_START.
template <class CvPort, class W, class Plane, class CvId, class ThemePort, class AfterAtten>
inline void buildSandsLaneGrid(W* w,
                               const std::function<Monsoon*()>& resolveMon,
                               const Plane& plane,
                               CvId cvId,
                               const char* const* laneNames,
                               const char* const (&colNames)[4],
                               const char* depthSuffix,
                               ThemePort themePort,
                               AfterAtten afterAtten) {
    if (!w) return;
    for (int lane = 0; lane < dotModular::SandsGrid::POLY_LANES; ++lane) {
        // bindInput<CvPort> is called HERE, beside the anchor literal, and NOT handed to a
        // caller-supplied lambda. That is deliberate and it is the whole reason this signature
        // looks the way it does. audit_anchor_bind.py reads a bind as one textual call site:
        // anchor, bind method, template args, id expression, store fields, all adjacent. Behind
        // a `bindJack(w, anchor, id)` callable the anchor literal and the bindInput call end up
        // in different files, the audit sees 28 anchors with no bind on EACH panel, and
        // re-recording the golden would pin "this panel wires nothing for input_cv_" -- quietly
        // dropping the protection the gate exists for. The port stays a policy (Macro is on
        // FlatPJ301MPort after #522, East on GoldPolyPort), it is just a TEMPLATE argument
        // rather than a lambda, so the call site keeps its shape.
        // The themer rides as bindInput's own third argument -- East themes its ports, Macro
        // passes an empty one. bindInput returns void, so there is nothing to decorate after.
        for (int col = 0; col < 4; ++col)
            w->template bindInput<CvPort>(
                "input_cv_" + std::to_string(lane) + "_" + std::to_string(col),
                cvId(lane, col), std::function<void(CvPort*)>(themePort));

        for (int col = 0; col < 4; ++col) {
            const std::string label =
                std::string(laneNames[lane]) + " " + colNames[col] + " " + depthSuffix;
            auto* k = redDot::bindStoreKnob<Monsoon, redDot::Tag_Grey_Trim_Bar>(
                w, "param_atten_" + std::to_string(lane) + "_" + std::to_string(col), resolveMon,
                -1.f, 1.f, 0.f, label,
                [plane, lane, col](Monsoon& m)          { return plane.get(m, lane, col); },
                [plane, lane, col](Monsoon& m, float v) { plane.set(m, lane, col, v); });
            afterAtten(w, k, lane, col);
        }
    }
}

} // namespace redDot
