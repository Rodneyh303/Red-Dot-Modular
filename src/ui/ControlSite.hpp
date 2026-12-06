#pragma once
// ControlSite.hpp — the ONE coordinate source for every control placement.
//
// CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE §2. The budget is a hard limit for this
// branch: one new header, one new struct, two factory functions. No interface
// hierarchy, no per-panel class. If a second type seems needed, stop and write
// down why in the PR instead of adding it.
//
// Every bind* in SvgPanelKit does the same three things: findNamed(name) ->
// NSVGshape*, centerOf(shape) -> px, then addParam/addInput/addChild. The first
// two are the only seam. A ControlSite is that seam made pluggable:
//
//   siteFromPanel(kit)            the standalone: findNamed + centerOf verbatim.
//   siteFromBand(panelSite, ...)   the band: §3 — the band's coordinates are a
//                                  TRANSFORM of the panel's, never a second copy.
//
// locate(name, out) -> false means "this panel does not show that control":
// an anchor absent from the panel's SVG (a band hiding a column group places
// nothing there). inBase/outBase are the port-id bases (§6: the Macro host's
// ids ARE the standalone's, 0/0; Distribution is the one that shifts, 39).

#include <functional>
#include <string>

#include "FoldPanelWidthCore.hpp"   // fold::mmToPx — the one mm->px factor (15px == 5.08mm)

namespace redDot {

// A centre in panel PIXELS. Deliberately not rack::math::Vec: this header is the
// coordinate seam and must compile in the rack-free unit test (test/rack.hpp has
// no Vec). The bind sites convert Px -> rack::math::Vec at the Rack boundary,
// which is a two-float copy. x/y are the only fields a placement needs.
struct Px { float x = 0.f, y = 0.f; };

struct ControlSite {
    // name -> centre in px. false = the panel does not show that control.
    std::function<bool(const std::string&, Px&)> locate;
    // The lane editor + voice tabs are placed by hand, not bound to SVG anchors, so they do not
    // go through locate. This resolves an authored (xMm, yMm) that sits in the editor's column
    // group the same way locate resolves a control: identity for the standalone, the §3 group
    // shift for a band. false = the editor column is hidden (a band could, though the editor
    // group is always-on today). CC_PROMPT_SANDS_STEP2_FIXUP §1: ONE editor construction, in the
    // shared builder, its x arriving through the site like every other control's.
    std::function<bool(float xMm, float yMm, Px&)> locateEditor;
    int inBase  = 0;   // 0 for a standalone; the band's slice base for a band
    int outBase = 0;
};

// The standalone: wrap an SvgPanelKit self. The template is the kit (CRTP
// access helpers give it findNamed/centerOf); any object with
// findNamed(const std::string&) -> S* and centerOf(S*) -> {x, y} fits, which is
// what lets a rack-free test drive it with a fake. centerOf returns a
// rack::math::Vec in the real kit; .x/.y read the same off both.
template <class Kit>
ControlSite siteFromPanel(Kit* kit) {
    return ControlSite{
        .locate = [kit](const std::string& name, Px& out) {
            auto* s = kit->findNamed(name);
            if (!s) return false;
            auto c = kit->centerOf(s);
            out = Px{c.x, c.y};
            return true;
        },
        // The standalone places the editor at its authored mm (an SVG shape authored at X mm
        // lands at mm2px(X), and mmToPx == mm2px), so this is the identity in px.
        .locateEditor = [](float xMm, float yMm, Px& out) {
            out = Px{fold::mmToPx(xMm), fold::mmToPx(yMm)};
            return true;
        },
        .inBase  = 0,
        .outBase = 0,
    };
}

// The band: a transform of the panel's coordinates (§3), NOT a second copy.
//
//     px_band(name) = centerOf(svg[name])
//                     + mmToPx( groupShiftMm(group(name)) + originMm )
//
// where groupShiftMm(g) = gx(g) - authoredGroupLeft(g) is how far the group's
// members move when earlier groups are hidden (the group-x arithmetic the
// geometry headers already own — colMemberXRel is its member form), and the y
// is unchanged (both sides sit on SandsGrid's ladder, pinned by
// test_sands_band_ladder). groupOf maps an anchor name to its column group
// (prefix-matched: "input_cv_*" -> jacks, "param_dir_*" -> dir, ...), returning
// -1 for a name the band does not place. groupShown is the current layout's
// on(g): a hidden group's controls return false — the band places nothing
// there, the same nothing the standalone's SVG shows.
inline ControlSite siteFromBand(ControlSite panelSite,
                                std::function<int(const std::string&)> groupOf,
                                std::function<float(int)> groupShiftMm,
                                std::function<bool(int)> groupShown,
                                float originMm, int inBase, int outBase,
                                int editorGroup = -1) {
    return ControlSite{
        .locate = [panelSite, groupOf, groupShiftMm, groupShown, originMm]
                  (const std::string& name, Px& out) {
            if (!panelSite.locate(name, out)) return false;
            const int g = groupOf(name);
            if (g < 0) return false;
            if (groupShown && !groupShown(g)) return false;
            out.x += fold::mmToPx(groupShiftMm(g) + originMm);
            return true;
        },
        // The editor sits in editorGroup and shifts with it exactly as a control there would.
        // Its authored x equals that group's authored left (colGroupX[editorGroup] == ED_X, a
        // static_assert in the geometry header), so the same transform lands it at the laid-out
        // editor column. editorGroup < 0 means no editor group (a band that hosts none); the
        // builder only calls this when it has an editor to place.
        .locateEditor = [groupShiftMm, groupShown, originMm, editorGroup]
                        (float xMm, float yMm, Px& out) {
            if (editorGroup < 0) return false;
            if (groupShown && !groupShown(editorGroup)) return false;
            out = Px{fold::mmToPx(xMm + groupShiftMm(editorGroup) + originMm),
                     fold::mmToPx(yMm)};
            return true;
        },
        .inBase  = inBase,
        .outBase = outBase,
    };
}

}   // namespace redDot
