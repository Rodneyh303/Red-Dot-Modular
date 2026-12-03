#pragma once
// DexpFocusButton — the Distribution panel's lane-focus dot (which lane the curve editor shows).
//
// MOVED OUT OF SandsDistributionExpander.cpp, unchanged. It had to become a header because
// SandsDistributionBand needs it too: a band re-hosts this control into a fold container, and a
// type defined in a .cpp is reachable only from that .cpp. Nothing about the widget changed, so
// the standalone expander and the band draw the same dot.

#include <rack.hpp>
#include <algorithm>
#include <functional>

struct DexpFocusButton : rack::widget::Widget {
    int lane = 0;
    int* selected = nullptr;
    std::function<bool()> isLight;
    bool hovered = false;

    void onButton(const rack::event::Button& e) override {
        if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT) {
            if (selected) *selected = lane;
            e.consume(this);
        }
    }
    void onHover(const rack::event::Hover& e) override {
        hovered = true;
        e.consume(this);
    }
    void onLeave(const rack::event::Leave& e) override {
        hovered = false;
        Widget::onLeave(e);
    }
    void draw(const DrawArgs& args) override {
        const bool lit = isLight && isLight();
        NVGcontext* vg = args.vg;
        const float cx = box.size.x * 0.5f, cy = box.size.y * 0.5f;
        const float r  = std::min(box.size.x, box.size.y) * 0.42f;
        const bool sel = selected && (*selected == lane);
        nvgBeginPath(vg);
        nvgCircle(vg, cx, cy, r);
        nvgFillColor(vg, sel ? nvgRGB(0xd4, 0x00, 0x1a)
                             : (lit ? nvgRGB(0x9a, 0x9a, 0x9a) : nvgRGB(0x5a, 0x64, 0x70)));
        nvgFill(vg);
        if (sel) {
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, r * 0.45f);
            nvgFillColor(vg, lit ? nvgRGB(0xff, 0xff, 0xff) : nvgRGB(0xff, 0xf2, 0xe0));
            nvgFill(vg);
        } else if (hovered) {
            nvgBeginPath(vg);
            nvgCircle(vg, cx, cy, r);
            nvgStrokeColor(vg, lit ? nvgRGB(0x60, 0x60, 0x60) : nvgRGB(0x9a, 0xa4, 0xb0));
            nvgStrokeWidth(vg, 1.0f);
            nvgStroke(vg);
        }
        Widget::draw(args);
    }
};
