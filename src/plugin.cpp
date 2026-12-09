// src/plugin.cpp — plugin entry point (Rack convention: a dedicated plugin.cpp beside the module
// sources, matching the Rack plugin template). Holds the Plugin* definition + init(Plugin*), the
// plugin's single entry point: registers every model and warms the Phi LUT on the load thread.
//
// Moved verbatim from src/Monsoon.cpp (where init() and Plugin* pluginInstance previously lived)
// so the plugin's entry point no longer depends on one module's translation unit, and touching a
// registration no longer rebuilds the large Monsoon.cpp. SOURCES += $(wildcard src/*.cpp) in the
// Makefile picks this up with no Makefile change.
//
// Registration vs plugin.json (reconciled 2026-09): 21 active addModel calls <-> 21 createModel
// slugs <-> 21 plugin.json module slugs — a perfect 1:1, no mismatch either way. The 7 deprecated
// models (ChangeAlleyExpander V1, Temasek, SandsExpander, StraitsSands, DeepStraitsSands East/West,
// StraitWest) are already fully retired: commented out below, absent from plugin.json, and
// src/deprecated/ is not compiled (the wildcard is non-recursive). Raffles ships (registered + slug).
// No deletions made in this move — the commented lines and the src/deprecated/ tree are retained.

#include <rack.hpp>
#include "Monsoon.hpp"               // extern Plugin* pluginInstance; + all extern Model* declarations
#include "DmcurveDevHost.hpp"        // modelDmcurveDevHost (dev-only .dmcurve widget host)
#include "dsp/GaussianCopula.hpp"    // redDot::copula::warmPhiLut()

using namespace rack;

Plugin* pluginInstance = nullptr;

void init(rack::Plugin* p) {
        pluginInstance = p;
        // ── DIAGNOSTIC (bug hunt; REVERT after fix) ────────────────────────────
        // Build marker: ONE line at plugin load. Compile __DATE__/__TIME__ of this TU +
        // the diagnostic round tag — proves WHICH binary the running Rack actually has.
        // Two retest cycles were burned on build-freshness ambiguity (794cde6d vs
        // 54c4b030 print identical runtime diagnostics); any rack.log excerpt now
        // self-identifies. Same diagnostic class as WARPDIAG.
        INFO("[MONSOON DIAG] build marker: compiled %s %s | round 3 (post 54c4b030 macro prob-out /32)",
             __DATE__, __TIME__);
        // Lane expander: registered + hidden. Registered so Rack's native save/load
        // works (no "Cannot find Module" warning). Hidden so it doesn't appear in the
        // browser — only the base spawns it via context menu.
        p->addModel(modelStraitsLaneQMIX);
        modelStraitsLaneQMIX->hidden = true;
        p->addModel(modelStraitsLaneREST);
        modelStraitsLaneREST->hidden = true;
        p->addModel(modelStraitsLaneACCENT);
        modelStraitsLaneACCENT->hidden = true;
        p->addModel(modelStraitsLaneVARIATION);
        modelStraitsLaneVARIATION->hidden = true;
        p->addModel(modelStraitsLaneLEGATO);
        modelStraitsLaneLEGATO->hidden = true;
        // Subgate consumer-group surfaces (CC_PROMPT_STRAITS_SUBGATE_KNOBS_SPEC):
        // the GLOBAL tier lives on StraitsBase now (CC_PROMPT_SUBGATE_MERGE_ONTO_
        // STRAITS_BASE — the separate subgate base module is RETIRED/deleted);
        // the per-voice panels are registered + HIDDEN — StraitsBase-spawned only
        // (the lane law; Rack still restores them natively and the base adopts
        // the run).
        // CC_PROMPT_FIX_SUBGATE_PANELS option (a): ONE per-voice panel per
        // (level x decision) — eight registered + HIDDEN modules (base-spawned
        // only, the lane law; Rack still restores them natively).
        p->addModel(modelStraitsSubgatePanelRatchetRest);
        modelStraitsSubgatePanelRatchetRest->hidden = true;
        p->addModel(modelStraitsSubgatePanelRatchetLegato);
        modelStraitsSubgatePanelRatchetLegato->hidden = true;
        p->addModel(modelStraitsSubgatePanelRatchetAccent);
        modelStraitsSubgatePanelRatchetAccent->hidden = true;
        p->addModel(modelStraitsSubgatePanelRatchetAdvance);
        modelStraitsSubgatePanelRatchetAdvance->hidden = true;
        p->addModel(modelStraitsSubgatePanelGhostRest);
        modelStraitsSubgatePanelGhostRest->hidden = true;
        p->addModel(modelStraitsSubgatePanelGhostLegato);
        modelStraitsSubgatePanelGhostLegato->hidden = true;
        p->addModel(modelStraitsSubgatePanelGhostAccent);
        modelStraitsSubgatePanelGhostAccent->hidden = true;
        p->addModel(modelStraitsSubgatePanelGhostAdvance);
        modelStraitsSubgatePanelGhostAdvance->hidden = true;
        // QMIX_OCTAVE Stage 3 (CC_PROMPT_QMIX_OCTAVE): the qmix-octave
        // per-voice panel — registered + HIDDEN, the lane law (StraitsBase-
        // spawned only via its context menu; Rack still restores it natively
        // and the base adopts the run). Docked AFTER the subgate panels — the
        // run's last tier.
        p->addModel(modelStraitsQmixOctPanel);
        modelStraitsQmixOctPanel->hidden = true;
        // Warm the Phi + PhiInv LUTs on the load thread (~1 ms total, once) so their one-time
        // builds never land mid-block on the audio thread at first spread/slew use. NOT in a
        // module constructor — multiple modules (Sands visuals, CA correlation) consume Phi.
        // See SLEW_COPULA_PLAN.md and SPREAD_PERFORMANCE_PLAN.md.
        redDot::copula::warmPhiLut();
        redDot::copula::warmPhiInvLut();
        p->addModel(modelMonsoon);
        p->addModel(modelMonsoonInterchangeExpander);
        p->addModel(modelMonsoonRafflesExpander);
        // DEPRECATED (§#7): superseded by Change Alley V2 (single module). Code retained.
        // p->addModel(modelMonsoonChangeAlleyExpander);
        p->addModel(modelMonsoonChangeAlleyV2);
        p->addModel(modelCantonment);
        // DEPRECATED (§#7): folded into Change Alley V2. Code retained.
        // p->addModel(modelMonsoonTemasekExpander);
        p->addModel(modelMonsoonJunctionExpander);
        //p->addModel(modelMonsoonSandsExpander);
        p->addModel(modelMonsoonStraitsExpander);
        p->addModel(modelStraitsBase);             // lane-extension base (frame + IO + docking) — spawns lane expanders
        // StraitsLaneQMIX is UNREGISTERED — base-spawned only (not browser-draggable).
        // The Model* is kept for the base to instantiate via context menu.
        p->addModel(modelMonsoonCausewayPolyExpander);
        p->addModel(modelMonsoonChangiExpander);
        p->addModel(modelMonsoonChangiT2Expander);
        p->addModel(modelMonsoonChangiT3Expander);
        p->addModel(modelMonsoonShophouseExpander);
        p->addModel(modelSikit);                         // tuning expander (microtonal Phase 1)
        p->addModel(modelColonnades);                    // tuning+scale authoring (microtonal Phase 2)
        p->addModel(modelColonnadesDuo);                 // tuning+scale authoring, 24-tone (microtonal Phase 3)
        p->addModel(modelMonsoonShophouseMicro);         // tuning+scale scene modulator for Colonnades/Duo (.dmtune fronts)
        p->addModel(modelKeppel);                        // poly microtonal CV → MPE MIDI out (standalone utility)
        p->addModel(modelWoodlands);                     // MPE MIDI in → poly CV (mirror of Keppel) [working name]
        p->addModel(modelLantern);                       // Lantern note-output visualiser
        // West retired (Straits redesign): p->addModel(modelMonsoonStraitWestExpander);
        //p->addModel(modelMonsoonStraitsSands);          // Macro: global DNA
        //p->addModel(modelMonsoonDeepStraitsSandsEast);  // Deep: voices 2-8
        //p->addModel(modelMonsoonDeepStraitsSandsWest);  // Deep: voices 9-16
        // Visual editor expanders
        // Mono visual RETIRED (sands-consolidation Step 6): subsumed by Macro (7 lanes + mono mode).
        // Source moved to src/deprecated/ (2026-12-09 -- the comment said so from 2026-11-30 while
        // the files sat in src/ and the stub .cpp was still compiled into the plugin by the
        // Makefile's src/*.cpp wildcard; the four live #includes of its header used nothing from
        // it). modelMonsoonSandsVisualExpander is gone with it,
        // so cachedSandsVisualExpander detection is an inert no-op. Slug removed from plugin.json.
        //p->addModel(modelMonsoonSandsVisualExpander);   // Mono visual DNA editor
        p->addModel(modelStraitsEastSandsVisual);       // East visual DNA editor (tabbed)
        // RETIRED: West visual editor merged into East (15-voice). Source kept, not registered.
        p->addModel(modelStraitsSandsMacroVisual);      // Macro visual DNA editor
        p->addModel(modelSandsDistributionExpander);    // the distribution sub-expander (dual role: cross-voice on Macro / per-voice on East)
        p->addModel(modelSandsMacroSendSubpanel);       // the Macro send subpanel (every Macro→East send: mix-ins + taps + dist-param amounts)
        p->addModel(modelSandsPhaseDistSubpanel);       // the phase-distortion sets subpanel (CC_PROMPT_PHASE_DISTORTION_PANEL TASK 1: 8 store rows + the effective plot; edits the expander's store)
        p->addModel(modelSandsFold);                     // the Sands fold container (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 1b: hosts the Distribution band in the Macro role, runtime-resizable, width saved in the patch)
        p->addModel(modelPhaseDistortion);              // the standalone phase-distortion module (§13 B comparison build: 8 phase in/out, per-channel sets, the ONE shared primitive; the one-sample hop is the design)
        p->addModel(modelIntertropical);                // Intertropical scene sequencer
        // DEV-ONLY: the .dmcurve editor widget host (Phase 2 scaffolding — browser-visible so
        // Rodney can drag it in isolation; no engine wiring, no integration).
        p->addModel(modelDmcurveDevHost);
}
