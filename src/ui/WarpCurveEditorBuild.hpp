#pragma once
// WarpCurveEditorBuild.hpp — the ONE place a module constructs a WarpCurveEditor.
//
// CC_PROMPT_FOLD_STEP4_DIST_EDITOR_AND_SENDS §1. The curve-editor widget (dotModular::
// WarpCurveEditor, ui/WarpCurvePopup.hpp) is reused by THREE features: the distribution-warp
// editor (the Distribution expander and the Distribution fold band), and phase distortion (the
// SandsPhaseDist subpanel and the standalone PhaseDistortion module B). Each `new WarpCurveEditor`
// was its own copy of the construct-place-addChild step; a fourth for the fold band would be the
// kind of duplication CC_PROMPT_SANDS_STEP2 §1 spent a day removing.
//
// So the CONSTRUCTION is shared here and the BEHAVIOUR stays each caller's: this does only the
// `new`, the box placement and the parenting, and returns the editor. Every caller then wires its
// own onKindMenu / onEdit and runs its own per-frame feed — the three features address different
// stores with different kind menus, so only the construction is common. The WarpCurvePopup builds
// its own inline because it IS the editor's home (the popup chrome and the widget are one unit);
// nothing else may `new WarpCurveEditor`, and lint_single_editor_construction.py pins that: the
// construction appears only here and in WarpCurvePopup.hpp.

#include <rack.hpp>
#include "WarpCurvePopup.hpp"   // dotModular::WarpCurveEditor

namespace redDot {

// Construct the shared curve editor at posPx with size sizePx, parented to w. px, not mm: the
// callers already convert (mm2px), and a band places by a container-resolved pixel origin, so a
// pixel box is the one thing all four callers have in common. Returns the editor so the caller
// can keep its pointer and wire its own callbacks.
template <class W>
dotModular::WarpCurveEditor* buildWarpCurveEditor(W* w, rack::math::Vec posPx,
                                                  rack::math::Vec sizePx) {
    auto* ed = new dotModular::WarpCurveEditor();
    ed->box.pos  = posPx;
    ed->box.size = sizePx;
    w->addChild(ed);
    return ed;
}

}  // namespace redDot
