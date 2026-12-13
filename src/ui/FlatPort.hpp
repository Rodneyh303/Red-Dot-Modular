#pragma once
#include <rack.hpp>

// FlatPJ301MPort — a standard PJ301M jack that draws STRAIGHT TO THE SCENE instead of
// through its own FramebufferWidget.
//
// WHY (Rodney in Rack, 2026-12-11). On a fold opening with Distribution + Sends, the
// Distribution jacks appeared progressively, "filling up empty space row by row", and
// the distribution curve drew only after they finished. The knobs in the same band
// appeared instantly.
//
// That split is the whole diagnosis. The band's knobs go through bindStoreKnob, and
// StoreBound.hpp says outright that StoreKnob draws its SVG directly with NO
// framebuffer. The jacks are rack::componentlibrary::PJ301MPort -> app::SvgPort, and
// SvgPort owns a widget::FramebufferWidget (SvgPort.hpp: `FramebufferWidget* fb`).
// buildSandsDistributionControls places 56 of them (7 lanes x 8 params), so placing the
// band asks for 56 separate GL framebuffers, each allocated and rendered the first time
// it is drawn. Rack carries a per-window framebuffer counter (Window.hpp declares
// `PRIVATE int& fbCount()`), consistent with it capping that work per frame and letting
// the remainder land on later frames — which is what a row-by-row fill looks like.
//
// A jack face is static art. There is nothing worth caching in a framebuffer, so the
// framebuffer buys no redraw saving and costs a GL object plus that first-paint render.
// Setting fb->bypassed asks FramebufferWidget to draw its children directly.
//
// THE ONE INFERENCE HERE, flagged deliberately: FramebufferWidget::bypassed carries no
// doc comment in the SDK, so "bypass the framebuffer" is read from the field name and
// from its being a member of FramebufferWidget itself. (The other `bypassed` in the SDK
// headers are module bypass — history.hpp, ModuleWidget::bypassAction — and unrelated.)
// If it turns out to mean something else, the fallback is the route StoreKnob already
// took for knobs: derive from PortWidget and draw the SVG in draw() directly, which this
// plugin already proves is affordable at this scale.
//
// Inheriting PJ301MPort keeps all cable, drag and shadow plumbing correct, exactly as
// GoldPolyPort does, rather than reimplementing a bare PortWidget.
//
// SCOPE: deliberately applied to the Distribution band's mod jacks ONLY, not to every
// jack in the plugin. That leaves every other module's jacks on the stock port, so a
// patch holding both is its own A/B comparison.
namespace redDot {

struct FlatPJ301MPort : rack::componentlibrary::PJ301MPort {
    FlatPJ301MPort() {
        // fb is constructed by app::SvgPort's ctor, which has already run here, so it is
        // non-null in practice. Tested anyway: a null fb would mean Rack changed SvgPort's
        // shape, and a crash on every jack is a bad way to find that out.
        if (fb) fb->bypassed = true;
    }
};

}  // namespace redDot
