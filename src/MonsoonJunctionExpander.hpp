#pragma once
#include <rack.hpp>
#include "ui/ModuleLookupCore.hpp"   // THE lookup authority: the topology epoch (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "Monsoon.hpp"

using namespace rack;

// Junction: the big-5 pattern-knob modulation expander for Monsoon. Passive — its
// CV (x attenuverter) is summed into NOTE VALUE / VARIATION / LEGATO / REST /
// ACCENT by the ParameterManager via the cached pointer.
struct MonsoonJunctionExpander : Module {
    // THE LOOKUP AUTHORITY: the event bumps the global topology epoch — adjacency
    // (the lookup* memos) re-resolves on the next read.
    // Deletion is the event onExpanderChange cannot see: removing a module with no
    // adjacent neighbour fires no slot-change handler anywhere, so an event-only
    // epoch keeps every memoized pointer to the removed module alive after free
    // (ModuleLookupCore). onRemove is the missing bump (L6 grep-gate pins this).
    void onRemove(const RemoveEvent& e) override {
        rack::Module::onRemove(e);
        redDot::bumpTopologyEpoch();
    }
    void onExpanderChange(const ExpanderChangeEvent& e) override {
        redDot::bumpTopologyEpoch();
    }

    MonsoonJunctionExpander() {
        config(MonsoonIds::NUM_JUNCTION_PARAMS, MonsoonIds::NUM_JUNCTION_INPUTS, 0, 0);
        configParam(MonsoonIds::JUNCTION_NOTEVAL_ATT,   -1.f, 1.f, 0.f, "Note value CV attenuverter");
        configParam(MonsoonIds::JUNCTION_VARIATION_ATT, -1.f, 1.f, 0.f, "Variation CV attenuverter");
        configParam(MonsoonIds::JUNCTION_LEGATO_ATT,    -1.f, 1.f, 0.f, "Legato CV attenuverter");
        configParam(MonsoonIds::JUNCTION_REST_ATT,      -1.f, 1.f, 0.f, "Rest CV attenuverter");
        configParam(MonsoonIds::JUNCTION_ACCENT_ATT,    -1.f, 1.f, 0.f, "Accent CV attenuverter");
        configParam(MonsoonIds::JUNCTION_QMIX_ATT,     -1.f, 1.f, 0.f, "Q-mix CV attenuverter");
        configInput(MonsoonIds::JUNCTION_NOTEVAL_CV,   "Note value CV");
        configInput(MonsoonIds::JUNCTION_VARIATION_CV, "Variation CV");
        configInput(MonsoonIds::JUNCTION_LEGATO_CV,    "Legato CV");
        configInput(MonsoonIds::JUNCTION_REST_CV,      "Rest CV");
        configInput(MonsoonIds::JUNCTION_ACCENT_CV,    "Accent CV");
        configInput(MonsoonIds::JUNCTION_QMIX_CV,      "Q-mix CV");
    }
    void process(const ProcessArgs& args) override {}
};
