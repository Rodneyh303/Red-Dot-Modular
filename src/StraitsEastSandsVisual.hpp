#pragma once
#include <rack.hpp>
#include <array>   // P-B: std::array member state (ARRAY_CONTAINER_AUDIT)
#include "ui/SandsGrid.hpp"
#include "dsp/LaneMapping.hpp"     // lane order + canonical lane names (Phase 3b-3 merge)
#include "ui/ModuleLookupCore.hpp"   // THE lookup authority: the topology epoch (onExpanderChange bump — CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START)
#include "ui/SandsSnap.hpp"      // the Sands subpanel snap cluster (the Straits resnap pattern, family-parameterised)
#include "ui/RateManager.hpp"        // THE compute-rate authority (CC_PROMPT_RATE_MANAGER_START, S5): the detector + prob-out tiers
#include "Monsoon.hpp"
#include "SandsTierIds.hpp"   // the ONE copy of the tier id formulas (shared with Macro; CC_PROMPT_SHARED_TIER_IDS)

using namespace rack;
using namespace MonsoonIds;

namespace StraitsEastVisualIds {

    // ── Panel geometry (48HP + 9mm w-level column + 9mm warp-edit column — CC_PROMPT_04) ──
    static constexpr float W_MM        = 264.16f;  // 52HP exactly (was 261.84 = "48HP + 9mm (w-level) + 9mm (warp-edit)"; re-widened so the drawn art fills the whole-HP box Rack's setPanel rounds to — the Distribution expander seats against this edge)
    static constexpr float WLEVEL_X    = 88.f;     // w-level knob column (the OLD ED_X slot)
    // ED_X/ED_W ALIAS dotModular::SandsGrid, the authority -- see the note in
    // StraitsSandsMacroVisual.hpp. The old five copies (here, Macro, SandsGrid, and the two
    // panel generators) are kept in step now: the C++ three by the alias, the two generators
    // by test/lint_editor_width_authority.py.
    static constexpr float ED_X        = dotModular::SandsGrid::ED_X;   // +9mm: w-level col left of grid
    static constexpr float ED_W        = dotModular::SandsGrid::ED_W;
    static constexpr float OWNER_X     = 214.f;
    static constexpr float DIR_X       = 221.f;
    static constexpr float WARPEDIT_X  = 229.f;    // CC_PROMPT_04 STEP 2: "CRV" button column
    // Column order matches the TOGGLE order left->right (delegation cell, then direction
    // cell), so the jacks line up with the controls they modulate instead of crossing over.
    static constexpr float DELEG_MOD_X = 238.f;    // delegation gate-mod jack column (+9 for CRV)
    static constexpr float DIR_MOD_X   = 246.f;    // direction gate-mod jack column
    static constexpr float PROB_OUT_X  = 254.f;    // prob-out jack column (shifted right)
// P-B (ARRAY_CONTAINER_AUDIT): 2-D member alias — byte-identical to T[Rows][Cols] (Finding D).
template <class T, size_t Rows, size_t Cols> using Matrix2 = std::array<std::array<T, Cols>, Rows>;
    static constexpr int   N_ROWS      = dotModular::SandsGrid::POLY_LANES;  // 5 — 1 row per spread lane
    // Bound to the grid so Mono/East/Macro cannot drift. Option B: LANE_H=13.
    static constexpr float ROW_TOP = dotModular::SandsGrid::LANE_TOP;      // 14
    static constexpr float ROW_BOT = dotModular::SandsGrid::polyBottom();  // 79 (5×13)
    // Mono-style: 4 CV jacks (LEN/OFF/ROT/SPR-cv) + 4 attens + 1 spread-base trimpot per lane.
    // Column layout and ED_X=88 match SandsMonoVisual exactly.
    static constexpr float COL_J1 = 6.f;    // LEN CV in
    static constexpr float COL_J2 = 15.f;   // OFF CV in
    static constexpr float COL_J3 = 24.f;   // ROT CV in
    static constexpr float COL_J4 = 33.f;   // SPR CV in
    static constexpr float COL_A1 = 43.f;   // LEN depth
    static constexpr float COL_A2 = 52.f;   // OFF depth
    static constexpr float COL_A3 = 61.f;   // ROT depth
    static constexpr float COL_A4 = 70.f;   // SPR depth
    static constexpr float SPREAD_X = 80.f; // per-lane spread base trimpot
    // Mirror TAB_TOP_OFFSET_MM in panel_src/gen_east_clean.py (extra top margin so
    // the tab row clears the panel top edge; 0.5cm = 5mm).
    static constexpr float TAB_TOP_OFFSET_MM = 5.f;   // (retained; tabs now sit ABOVE the grid)
    // Voice tabs moved into 3..13mm (above the grid) so lane 0 starts at LANE_TOP like Mono.
    static constexpr float ED_Y   = dotModular::SandsGrid::LANE_TOP;   // 14
    // East shows 7 editor lanes (MEL/OCT/QMIX/REST/ACC + VAR/LEG), spanning the SAME band as Mono
    // (14..105). ED_LANE_H (13mm) drives prob-out/control-row placement; matches the gen script.
    // Lanes 5/6 (VAR/LEG) are locked/display-only for now.
    // UNIFIED ADDRESSING Stage 3: the editor BOX grows DOWN by the voice-range strip
    // (RANGE_LANE_H) — the lanes keep their full 13mm and start one strip lower; the
    // painted recess + every rowY()-anchored control shift with it (the gen scripts'
    // RANGE_MM/rowY in lockstep).
    static constexpr float ED_H      = dotModular::SandsGrid::monoBoxHeight();  // 96 (5mm range strip + 7×13)
    static constexpr int   N_EDITOR_LANES = dotModular::SandsGrid::EAST_LANES;  // 7
    // P-A (ARRAY_CONTAINER_AUDIT Finding A): the ONE spelling of the voice/channel capacity
    // (mono + 15 poly — the jacks' 16-channel convention, ch0 = master), aliased from the
    // VoiceResolver authority (Monsoon.hpp includes it complete).
    static constexpr int kVoiceSlots = dotModular::VoiceResolver::kVoiceSlots;
    static constexpr float ED_LANE_H = dotModular::SandsGrid::LANE_H;        // 13

    // Left-control rows align with the EDITOR lane centres (not the full panel),
    // so each lane's CV jacks + attens sit beside the visual lane they modulate —
    // matching SandsMonoVisual's behaviour. Stage 3: + RANGE_LANE_H — the lanes
    // start below the voice-range strip at the top of the editor box.
    static inline float rowY(int r) {
        return ED_Y + dotModular::SandsGrid::RANGE_LANE_H + (r + 0.5f) * ED_LANE_H;
    }

    // ── Row → lane mapping (mono-style: row == lane) ──────────────────────
    // Each row is one lane. 3 jacks (LEN/OFF/ROT) + 3 attens + 1 spread per row.
    // col: 0=LEN, 1=OFF, 2=ROT
    static inline int rowLane(int r)           { return r; }
    static inline int rowParam(int r, int col) { return col; }
    // param: 0=LEN, 1=OFF, 2=ROT, 3=SPR

    // ── Param IDs ─────────────────────────────────────────────────────────
    enum SpreadParamId {
        // 5 spread display trimpots: REST/MEL/OCT/ACCENT/QMIX (0-4)
        SPREAD_R = 0, SPREAD_M, SPREAD_O, SPREAD_A, SPREAD_Q,
        // 16 attenuverter DISPLAY proxies — lane l, col c → ATTEN_START + l*4 + c
        // (4-19). Selected-voice view; real depth in MonsoonIds::MACRO_ATTEN_START.
        ATTEN_START,
        // 6 VAR/LEG CV-depth DISPLAY proxies (LEN/OFF/ROT only — no SPR): lane 0=VAR,
        // 1=LEG; col 0..2. Selected-voice view; real depth in VARLEG_ATTEN_START.
        VARLEG_ATTEN_DISP_START = ATTEN_START + 16,   // = 20
        // 6 direction display proxies (one per editor lane 0..5). Value 0..3 =
        // Forward/Reverse/Pendulum/PingPong. Selected-voice view; the engine holds the
        // real per-voice state in laneDir_/laneDirV_.
        DIR_DISP_START = VARLEG_ATTEN_DISP_START + 6,  // = 26
        // 2 VAR/LEG delegation display proxies (lane 0=VAR, 1=LEG), re-homed here from
        // MonsoonIds::VARLEG_DELEG_DISP (NUM_PARAMS_MIGRATION.md): they drive a visible
        // OwnerCell so they MUST stay params, but in the EXPANDER's small namespace so they
        // don't inflate the shared MonsoonIds pool.
        VARLEG_DELEG_DISP_START = DIR_DISP_START + 6,   // = 32
        // 4 owner display proxies (lanes 0-3), re-homed from MonsoonIds::MACRO_OWN_DISP
        // (NUM_PARAMS_MIGRATION.md): drive visible owner cells so they stay params, but in
        // the expander namespace so they don't inflate the shared pool.
        OWN_DISP_START = VARLEG_DELEG_DISP_START + 2,    // = 34
        NUM_SPREAD_PARAMS = OWN_DISP_START + 4           // = 38
    };
    // Owner display proxy (selected-voice view). lane 0..3.
    static inline int ownerDispId(int lane) { return redDot::sandsTierIds::laneId(OWN_DISP_START, lane); }
    // VAR/LEG delegation display proxy (selected-voice view). lane 0=VAR, 1=LEG.
    static inline int varlegDelegDispId(int lane) { return redDot::sandsTierIds::laneId(VARLEG_DELEG_DISP_START, lane); }
    // Direction display proxy (selected-voice view). lane = editor lane 0..5.
    static inline int dirDispId(int lane) { return redDot::sandsTierIds::laneId(DIR_DISP_START, lane); }
    // Selected-voice display proxy (physical knob binds here).
    static inline int attenDispId(int lane, int col) { return redDot::sandsTierIds::laneColId(ATTEN_START, lane, col); }
    // Per-voice CV depth (real store) MIGRATED to Monsoon::editor.macroAtten -- use
    // monsoon->getMacroAtten/setMacroAtten(v, lane*4+col). (attenDispId above stays local.)
    // VAR/LEG CV-depth display proxy (selected-voice view). lane 0=VAR, 1=LEG; col 0..2.
    static inline int varlegAttDispId(int lane, int col) { return VARLEG_ATTEN_DISP_START + lane*3 + col; }
    // VAR/LEG per-voice CV depth (the real store) MIGRATED to Monsoon::editor.varlegAtten:
    // use monsoon->getVarlegAtten/setVarlegAtten(v,lane,col). (v=0..15, slot 0 = mono/V1.)

    // ── Input IDs ─────────────────────────────────────────────────────────
    enum InputId {
        CV_START = 0,
        // SANDS CONSOLIDATION Step 3: 7 poly lanes (REST/MEL/OCT/ACC/QMIX/VAR/LEG) × 4 cols.
        // VAR/LEG now use cvId(5/6, col) like the 5 core lanes — the separate varlegCvId path
        // is RETIRED (it aliased cvId(5/6) at the same input ids 20+, and its atten store
        // varlegAtten was a dead second store). NUM_LANE_INPUTS 20→28; dir/deleg mod shift +2.
        NUM_LANE_INPUTS = CV_START + 28,              // 7 poly lanes × 4 cols (LEN/OFF/ROT/SPR)
        DIR_MOD_START = NUM_LANE_INPUTS,              // = 28 — direction gate-mod (7 east lanes)
        DELEG_MOD_START = DIR_MOD_START + 7,          // = 35 — delegation gate-mod (7 east lanes, all lanes)
        // (B) VOICE-LOR PARITY: the voice-range row's OWN jacks — the strip's control row,
        // the same complement as a lane minus spread/warp (the voice LOR has neither —
        // the directive's cut). 3 L/O/R CV jacks (poly: channel == voiceSlot, the lanes'
        // cvId law) + the row's dir/deleg gate-mods.
        VLOR_CV_START = DELEG_MOD_START + 7,          // = 42 — the voice LOR's L/O/R CV
        VLOR_DIR_MOD = VLOR_CV_START + 3,             // = 45 — the voice row's direction gate-mod
        VLOR_DELEG_MOD = VLOR_DIR_MOD + 1,            // = 46 — the voice row's delegation gate-mod
        NUM_INPUTS = VLOR_DELEG_MOD + 1               // = 47
    };
    static inline int dirModId(int lane) { return redDot::sandsTierIds::laneId(DIR_MOD_START, lane); }
    static inline int delegModId(int lane) { return redDot::sandsTierIds::laneId(DELEG_MOD_START, lane); }
    static inline int cvId(int lane, int col) { return redDot::sandsTierIds::laneColId(CV_START, lane, col); }
    // The voice-range row's jacks (item 0/1/2 = L/O/R; the gate-mods are singleton ids).
    static inline int vlCvId(int item) { return redDot::sandsTierIds::laneId(VLOR_CV_START, item); }
    static inline int vlorDirModId()   { return VLOR_DIR_MOD; }
    static inline int vlorDelegModId() { return VLOR_DELEG_MOD; }
    // varlegCvId RETIRED: VAR/LEG CV jacks are now cvId(5, col) (VAR) / cvId(6, col) (LEG),
    // sharing the unified input-id range and the macroAtten depth store with the 5 core lanes.

    // ── LOR bank helper ───────────────────────────────────────────────────

    // Unified LOR bank for an EDITOR lane — the SINGLE canonical mapping now lives in
    // dsp/LaneMapping.hpp (dotModular::lorStoreBank), which also covers VAR/LEG (editor
    // 5/6) so the old hand-rolled vl + <literal> bank drift (QMIX→LEGATO coupling) can't
    // recur. Thin forwarder kept for call-site readability.
    static inline int lorBank(int editorLane) {
        return dotModular::lorStoreBank(editorLane);
    }

    // Macro/East base owner per (voice, lane): MonsoonIds::MACRO_OWN_START + v*4 + lane.
    // 0 = Macro owns (default), 1 = East owns. 4 lanes: REST/MEL/OCT/ACCENT.
    // ownerId MIGRATED to Monsoon::editor.macroOwn -- getMacroOwn/setMacroOwn(v,lane).
    // V1 (mono) per-lane Macro-delegation owner. The MACRO_OWN block reserves 64 params
    // but poly only uses v=0..14 (slots 0..59); slots 60..63 (v=15) are spare. Reuse them
    // as the mono owner store so V1 delegation persists in the patch like poly voices do
    // (real configSwitch params → Rack auto-saves them). 1.f = East owns, 0.f = Macro owns.
    // monoOwnerId MIGRATED -- getMonoMacroOwn/setMonoMacroOwn(lane).
    // VAR/LEG per-voice delegation toggle (EAST_EXTRA_LANES §4d). 0 = delegate to mono
    // (default), 1 = Local East (own LOR). 15 poly voices (v=0..14 = V2..V16) × 2 lanes
    // (lane 0 = VAR, 1 = LEG). V1 is mono → always follows, no toggle.
    // VAR/LEG position delegation is RETIRED (2026-11-30): editor.varlegDeleg and the engine
    // flag it fed are deleted, and VAR/LEG read their own position like the other five lanes.
    // VAR/LEG attenuation lives in the unified macroAtten store (lanes 5/6). The
    // VARLEG_DELEG_DISP ids above are kept only so the panel-slot numbering after them does
    // not shift; they reserve no param slots and nothing reads them.
    // East's per-voice LANE DIRECTION bank (plans/lane_direction_homes.md). 4-state per lane:
    // 0=Forward 1=Reverse 2=Pendulum 3=PingPong (SequencerEngine::LaneDir). Poly-bank indexed
    // like ownerId/varlegDelegId (v = 0..14 = V2..V16); lane = STRAND index 0..5. The manager
    // reads this module-side and pushes it to the engine, so direction is expander-homed and
    // engine-derived like every other lane-addressing datum.
    // LANE_DIR migrated to Monsoon::editor.laneDir -- use monsoon->getLaneDir(v,lane) /
    // setLaneDir(v,lane,x) and getMonoLaneDir/setMonoLaneDir(lane) instead of dirId/monoDirId.
    // (v = 0..14 poly bank = V2..V16; mono is the spare slot, via the Mono accessors.)
    // (Macro mix-in send helpers relocated to StraitsMacroVisualIds under the control
    //  inversion — the send is a Macro concern now.)
    // Owner display proxy (selected-voice view; copied to/from per-voice on switch).
    // ownerDispId re-homed to expander namespace (OWN_DISP_START, above).

    // Local lights for this module (East visual has its own light space, separate
    // from Monsoon's). Owner latch lights — lit when the lane is East-owned.
    enum LightIds {
        OWNER_LIGHT_START = 0,          // 4 lights, one per lane (REST/MEL/OCT/ACCENT)
        OWNER_LIGHT_END = OWNER_LIGHT_START + 4,
        NUM_LIGHTS = OWNER_LIGHT_END
    };
    inline int ownerLightId(int lane) { return OWNER_LIGHT_START + lane; }

    // Per-lane POLY probability CV outs (REST/MEL/OCT). Each is a poly cable:
    // channel 1 = master value, channels 2..1+nVoices = the per-voice ensemble.
    // SANDS CONSOLIDATION Step 1: 7 poly outputs (added VAR/LEG).
    enum OutputId {
        // Unified lane order (MEL=0 OCT=1 QMIX=2 VAR=3 LEG=4 REST=5 ACC=6) — matches the
        // panel rows, the resolver writes and the labels. (Was REST-first from the OLD
        // spread order, so every id's NAME was crossed with the data it carries.)
        // PROB_OUT_START used to be a separate enumerator ahead of MEL, which made
        // MEL 1 and LEG 7 while every consumer indexes PROB_OUT_START + lane for
        // lane < POLY_LANES, i.e. 0..6. So the names were one off the convention the
        // code actually used: outputs[PROB_OUT_MEL] was the OCT jack. Nothing read
        // them yet, so nothing sounded wrong; it was a trap, not a fault. START is
        // an alias for MEL now, and the count comes from POLY_LANES.
        // 2026-12-09 REORDER: these names must stay in LANE order, because every consumer
        // indexes PROB_OUT_START + lane -- the id carries whatever lane N holds, so a name
        // left in the old slot would label another lane's data (the trap described above).
        PROB_OUT_MEL = 0, PROB_OUT_OCT, PROB_OUT_QMIX, PROB_OUT_VAR,
        PROB_OUT_LEG, PROB_OUT_REST, PROB_OUT_ACCENT,
        PROB_OUT_START = PROB_OUT_MEL,
        NUM_OUTPUTS = dotModular::SandsGrid::POLY_LANES
    };

    // The named lanes and the looped count are two spellings of one question. Pin
    // them to each other: the last-named lane must be the last jack the loop reaches.
    static_assert(PROB_OUT_ACCENT == NUM_OUTPUTS - 1,
                  "the named prob-out lanes no longer span exactly POLY_LANES jacks");
    static_assert(PROB_OUT_START == 0, "the bind loop starts at 0");
}

struct StraitsEastSandsVisual : Module {
    // (CC_PROMPT_CADENCE_C1B STAGE C) the widget-written LOR gesture snapshot — the
    // manager reads it per control block to suspend the CV commit for the edited
    // scope while a drag is engaged. Written in the widget's step() from
    // visualEditor->lorDrag + currentSlot(); owner 0 none / 1 strip (the voice row)
    // / 2 lane; voice <0 or lane <0 = absent.
    bool lorGestureActive = false;
    int  lorGestureOwner  = 0;
    int  lorGestureVoice  = -1;
    int  lorGestureLane   = -1;
    std::array<bool, 3> lorGestureItems = {};
    // P-A scope fix (ARRAY_CONTAINER_AUDIT): the ONE spelling of the voice/channel
    // capacity must live in THIS class too — StraitsEastVisualIds's copy is a sibling
    // scope, and the P-B std::array members below name it bare (the real-SDK g++
    // sweep rejects the unqualified use; the mock never compiled this header).
    static constexpr int kVoiceSlots = dotModular::VoiceResolver::kVoiceSlots;

    // Per-voice, per-lane EFFECTIVE spread (interp param + per-voice/lane CV·att,
    // clamped, after combineSpread) — published by MonsoonExpanderManager each
    // sync so the East spread trimpot mod-arc can show the viewed voice's value.
    // Indexed by EDITOR lane, identity (StraitsEastSandsVisual.cpp: `const int lane = el`),
    // over the full complement: 0=MEL 1=OCT 2=QMIX 3=REST 4=ACC 5=VAR 6=LEG. Bipolar-ish
    // 0..1 interp domain. The array has always been POLY_LANES wide; the comment here said
    // five lanes in REST-first order, wrong in both the count and the order.
    std::array<std::array<float, dotModular::SandsGrid::POLY_LANES>, kVoiceSlots> polySpreadEffective = {};

    // Probability CV out config (persisted): scale 0=0..1V,1=0..5V,2=0..10V; S&H vs
    // continuous. probHeld/probLastStep per (lane, channel) for S&H (ch0=master, 1..15
    // = voices → index [lane][0..15]). The full complement: the process() prob-out S&H loop
    // writes lane up to POLY_LANES-1, which is 6. (This read "5 poly lanes ... up to
    // POLY_LANES-1=4"; the arrays were already POLY_LANES wide, only the arithmetic in the
    // comment was stale.)
    std::array<std::array<float, kVoiceSlots>, dotModular::SandsGrid::POLY_LANES> probHeld = {};
    std::array<std::array<int, kVoiceSlots>, dotModular::SandsGrid::POLY_LANES> probLastStep{};

    StraitsEastSandsVisual() {
        using namespace StraitsEastVisualIds;
        // RIGHT-SIZED to the LOCAL param count (38). Verified by census: all 9 configured
        // param ids resolve to StraitsEastVisualIds, none to the shared MonsoonIds pool,
        // and nothing reads this module's params[] by a MonsoonIds index. Claiming
        // MonsoonIds::NUM_PARAMS (152) was pure over-allocation.
        // MVC step 1d DONE: all 38 East params are store-backed (spread/atten/varlegAtten/dir/
        // owner/varlegDeleg). config() reserves ZERO host param slots — East has left the host/DAW
        // param list. The id enums (SPREAD_R…NUM_SPREAD_PARAMS) stay declared (name panel slots).
        config(0, StraitsEastVisualIds::NUM_INPUTS,
               StraitsEastVisualIds::NUM_OUTPUTS, StraitsEastVisualIds::NUM_LIGHTS);
        for (auto& a : probLastStep) for (auto& x : a) x = -1;
        // SANDS CONSOLIDATION Step 1: 7 poly outputs (VAR/LEG added). Labels from the
        // canonical table — the old local literal was in the OLD spread order, so every
        // jack tooltip named the wrong lane (id 0 carries MEL, was labelled "REST").
        for (int l = 0; l < dotModular::SandsGrid::POLY_LANES; ++l)
            configOutput(StraitsEastVisualIds::PROB_OUT_START + l,
                std::string("Probability ") + dotModular::SandsLaneNames::EDITOR[l] + " (poly: ch1 master, ch2+ voices)");

        // Spread base (4): STORE-BACKED (MVC step 1d). SPREAD_R/M/O/A ids KEPT (name panel slots)
        // but reserve NO param slots — StoreKnob reads/writes editor.spread[currentSlot(), lane]
        // (V1 → slot 0; poly → polySlot). The widget syncs editor.spread → SpreadManager per frame.

        // Display proxies for the selected-voice owner/send controls (copied
        // to/from the per-voice MACRO_OWN/SEND params on voice switch). Owner is
        // an on/off switch (off=Macro owns base, on=East owns). Sends -1..1
        // default unity (Macro CV reaches the voice; turn down to localise).
        // V1 ownership (poly lanes 0..3): STORE-BACKED (MVC step 1d). ownerDispId ids KEPT (name
        // panel slots) but reserve NO param slots — OwnerCell reads/writes editor.macroOwn via
        // get/setMacroOwn (poly) / get/setMonoMacroOwn (V1) live per tab. No configSwitch.

        // cvId(lane,c) is indexed by the unified lane; label from the canonical table.
        // paramNames are the 4 COLUMNS (Len/Off/Rot/Spr).
        static const char* const* laneNames = dotModular::SandsLaneNames::EDITOR;   // [POLY_LANES]
        static const char* paramNames[4] = {"Len","Off","Rot","Spr"};
        for (int lane=0; lane<dotModular::SandsGrid::POLY_LANES; ++lane)
            // CV-depth attens: STORE-BACKED (MVC step 1d). attenDispId ids KEPT (name panel slots)
            // but reserve NO param slots — StoreKnob reads/writes editor.macroAtten[currentSlot()]
            // live per tab. Only the CV jack (input) is configured here.
            for (int c=0; c<4; ++c) {
                std::string nm = std::string(laneNames[lane])+" "+paramNames[c];
                configInput(cvId(lane,c), nm+" CV (poly, per-voice depth)");
            }

        // VARIATION / LEGATO poly CV is now configured by the main cvId loop above (lanes 5/6,
        // 4 cols incl SPR) — the separate varlegCvId/configInput block is RETIRED. VAR/LEG CV
        // depth lives in the unified macroAtten store (getMacroAtten(slot, lane*4+col)).

        for (int v=0; v<15; ++v) {   // poly voices 2..16: owner/send/atten banks are 15-wide
            std::string vl = "V"+std::to_string(v+2)+" ";
            // (LOR base + spread migrated to Monsoon::editor.lorBase / .spread — no params here.)

            // Base owner (0=Macro default, 1=East) + Macro-CV blend sends (unity
            // default) per lane. Switch/snap so owner reads as discrete 0/1.
            // owner base MIGRATED to Monsoon::editor.macroOwn -- no configSwitch here.
            // VAR/LEG delegation (§4d): the only target is mono (no Macro), so this is a
            // clean binary — follow mono (default, silent) or Local East (own LOR). lane
            // 0 = VAR, 1 = LEG. Rendered as the lane-end toggle for editor lanes 4/5.
            // (VAR/LEG position delegation retired 2026-11-30 — no store, no cell, no
            //  configSwitch. VAR/LEG delegate their VALUES through the same owner store as
            //  every other lane.)
        }
        // V1 (mono) per-lane owner store (spare MACRO_OWN slot v=15). Default 0.f =
        // inherit Macro, matching the poly ownerId and ownerDispId defaults (consistent
        // delegation convention; toggle per lane via the V1 owner cell).
        gateModDiv.setDivision(GATE_MOD_DIV);   // gate-mod scan runs at /8, not per sample
        probOutDiv.setDivision(32);             // prob CV outs = CONTROL rate (~1.5 kHz @48k, matches controlDivider)
        // RATE MANAGER (CC_PROMPT_RATE_MANAGER_START, S5): the dir/deleg CV-edge scan is
        // a DETECTOR-PRODUCER on the Sample tier (fed by the /8 gateModDiv edge — the
        // detector cadence; /8 preserved EXACTLY). Its input image is the raw CV state
        // (all dir/deleg jack voltages + channel counts): bit-identical voltages ⇒ no
        // edge is possible ⇒ the skip is semantically exact. The edge counters/prev
        // states are the produce's own I/O, so a skip is a no-op by construction.
        // D17 compare-in-place: the compare walks the LIVE jacks field-by-field against
        // dirDelegSig_ (early-out — the channel count of a jack gates its voltage walk),
        // no image build, no copy; the capture stores the post-run image only after a
        // run. This is the hottest fingerprint in the plane (Sample tier, /8 ≈ 6 kHz) —
        // the scratch copy + Img build it drops is the largest single saving of D17.
        rateManager.declareProducer(
            redDot::Rate::Sample,
            [this]() -> bool {
                for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
                    auto& din = inputs[dirModId(lane)];
                    const uint8_t ch = din.isConnected() ? (uint8_t)std::min(din.getChannels(), 16) : 0;
                    if (ch != dirDelegSig_.dirCh[lane]) return true;
                    for (int c = 0; c < ch; ++c) {
                        const float v = din.getVoltage(c);
                        if (std::memcmp(&v, &dirDelegSig_.dir[lane][c], sizeof v) != 0) return true;
                    }
                    auto& gin = inputs[delegModId(lane)];
                    const uint8_t gch = gin.isConnected() ? (uint8_t)std::min(gin.getChannels(), 16) : 0;
                    if (gch != dirDelegSig_.delegCh[lane]) return true;
                    for (int c = 0; c < gch; ++c) {
                        const float v = gin.getVoltage(c);
                        if (std::memcmp(&v, &dirDelegSig_.deleg[lane][c], sizeof v) != 0) return true;
                    }
                }
                {
                    auto& vin = inputs[vlorDirModId()];
                    const uint8_t ch = vin.isConnected() ? (uint8_t)std::min(vin.getChannels(), 16) : 0;
                    if (ch != dirDelegSig_.vlorDirCh) return true;
                    for (int c = 0; c < ch; ++c) {
                        const float v = vin.getVoltage(c);
                        if (std::memcmp(&v, &dirDelegSig_.vlorDir[c], sizeof v) != 0) return true;
                    }
                    auto& vgin = inputs[vlorDelegModId()];
                    const uint8_t gch = vgin.isConnected() ? (uint8_t)std::min(vgin.getChannels(), 16) : 0;
                    if (gch != dirDelegSig_.vlorDelegCh) return true;
                    for (int c = 0; c < gch; ++c) {
                        const float v = vgin.getVoltage(c);
                        if (std::memcmp(&v, &dirDelegSig_.vlorDeleg[c], sizeof v) != 0) return true;
                    }
                }
                return false;
            },
            // The capture: the old fingerprint body verbatim, landing in dirDelegSig_
            // (the value-assign re-zero keeps the byte-image semantics — voltages
            // beyond a dropped channel count read as ZERO, exactly as the old img{}
            // zero-init had them).
            [this] {
                dirDelegSig_ = DirDelegSig{};
                for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
                    auto& din = inputs[dirModId(lane)];
                    dirDelegSig_.dirCh[lane] = din.isConnected() ? (uint8_t)std::min(din.getChannels(), 16) : 0;
                    for (int ch = 0; ch < dirDelegSig_.dirCh[lane]; ++ch) dirDelegSig_.dir[lane][ch] = din.getVoltage(ch);
                    auto& gin = inputs[delegModId(lane)];
                    dirDelegSig_.delegCh[lane] = gin.isConnected() ? (uint8_t)std::min(gin.getChannels(), 16) : 0;
                    for (int ch = 0; ch < dirDelegSig_.delegCh[lane]; ++ch) dirDelegSig_.deleg[lane][ch] = gin.getVoltage(ch);
                }
                {
                    auto& vin = inputs[vlorDirModId()];
                    dirDelegSig_.vlorDirCh = vin.isConnected() ? (uint8_t)std::min(vin.getChannels(), 16) : 0;
                    for (int ch = 0; ch < dirDelegSig_.vlorDirCh; ++ch) dirDelegSig_.vlorDir[ch] = vin.getVoltage(ch);
                    auto& vgin = inputs[vlorDelegModId()];
                    dirDelegSig_.vlorDelegCh = vgin.isConnected() ? (uint8_t)std::min(vgin.getChannels(), 16) : 0;
                    for (int ch = 0; ch < dirDelegSig_.vlorDelegCh; ++ch) dirDelegSig_.vlorDeleg[ch] = vgin.getVoltage(ch);
                }
            },
            [this] {
                for (int lane = 0; lane < dotModular::SandsGrid::EAST_LANES; ++lane) {
                    auto& din = inputs[dirModId(lane)];
                    dirModChans[lane] = din.isConnected() ? (uint8_t)din.getChannels() : 0;
                    if (din.isConnected()) {
                        int nch = std::min(din.getChannels(), 16);
                        for (int ch = 0; ch < nch; ++ch) {
                            bool high = din.getVoltage(ch) > 1.f;
                            if (high && !dirModPrev[lane][ch]) ++dirModEdges[lane][ch];
                            dirModPrev[lane][ch] = high;
                        }
                    }
                    auto& gin = inputs[delegModId(lane)];
                    delegModChans[lane] = gin.isConnected() ? (uint8_t)gin.getChannels() : 0;
                    if (gin.isConnected()) {
                        int nch = std::min(gin.getChannels(), 16);
                        for (int ch = 0; ch < nch; ++ch) {
                            bool high = gin.getVoltage(ch) > 1.f;
                            if (high && !delegModPrev[lane][ch]) ++delegModEdges[lane][ch];
                            delegModPrev[lane][ch] = high;
                        }
                    }
                }
                // (B) VOICE-LOR PARITY: the voice row's gate-mod edges — the same law,
                // ch == voiceSlot directly (ch0 = V1 … ch15 = V16, the poly-CV convention).
                {
                    auto& vin = inputs[vlorDirModId()];
                    vlorDirModChans = vin.isConnected() ? (uint8_t)vin.getChannels() : 0;
                    if (vin.isConnected()) {
                        int nch = std::min(vin.getChannels(), 16);
                        for (int ch = 0; ch < nch; ++ch) {
                            bool high = vin.getVoltage(ch) > 1.f;
                            if (high && !vlorDirModPrev[ch]) ++vlorDirModEdges[ch];
                            vlorDirModPrev[ch] = high;
                        }
                    }
                    auto& vgin = inputs[vlorDelegModId()];
                    vlorDelegModChans = vgin.isConnected() ? (uint8_t)vgin.getChannels() : 0;
                    if (vgin.isConnected()) {
                        int nch = std::min(vgin.getChannels(), 16);
                        for (int ch = 0; ch < nch; ++ch) {
                            bool high = vgin.getVoltage(ch) > 1.f;
                            if (high && !vlorDelegModPrev[ch]) ++vlorDelegModEdges[ch];
                            vlorDelegModPrev[ch] = high;
                        }
                    }
                }
            });
        // East LANE DIRECTION bank: 16 slots (0..14 = poly V2..V16, 15 = V1/mono spare slot,
        // the monoOwnerId trick) x 6 strands. Real params, so Rack persists them and the
        // LANE_DIR migrated out of params[] to Monsoon::editor.laneDir (NUM_PARAMS_MIGRATION.md).
        // No configSwitch here anymore -- the direction state is plain fields on Monsoon,
        // reached via getLaneDir/setLaneDir. (Default Forward = 0 = field default.)
        // V1 owner base MIGRATED to Monsoon::editor.macroOwn (mono slot) -- no configSwitch.
        // VAR/LEG delegation: RETIRED 2026-11-30. The varlegDelegDispId ids are kept so the
        // panel-slot numbering after them does not shift; they reserve no param slots and no
        // OwnerCell reads them (the store they read is deleted).
        // Per-voice CV depth for each of the 12 jacks — its own bank is 16-wide now
        // (slot 0 = voice 1/mono, slot v = voice v+1), so the mono mix-in's depth no longer
        // aliases poly voice 2's. The panel's 12 attenuverters are display proxies copied to
        // the selected voice's slice on voice switch.
        for (int v=0; v<kVoiceSlots; ++v) {
            std::string vl = "V"+std::to_string(v+1)+" ";   // slot v = voice v+1
            // atten store MIGRATED to Monsoon::editor.macroAtten (getMacroAtten/setMacroAtten);
            // the per-voice depth params no longer live in params[]. The 12 visible attenuverters
            // are the display proxies (attenDispId), configured above.
            (void)vl;
        }
        // Direction display proxies (selected-voice view). lane = editor lane 0..5.
        // Value 0=Forward, 1=Reverse, 2=Pendulum, 3=PingPong. Default 0 (Forward).
        // Direction gate-mod inputs (poly: ch1=mono, ch2+=voices). Gate cycles Fwd→Rev→Pend→PingPong.
        // Delegation gate-mod inputs (poly: ch1=mono, ch2+=voices). Gate flips local/delegated.
        {
            // dir/deleg gate-mod jacks are per EDITOR lane (0..6 = MEL/OCT/QMIX/REST/ACC/VAR/LEG),
            // so label from the canonical EDITOR table (q-mix at index 2), bound by EAST_LANES.
            const char* const* laneNm = dotModular::SandsLaneNames::EDITOR;   // [EAST_LANES], editor order
            // Direction (7 lanes): STORE-BACKED (MVC step 1d). dirDispId ids KEPT (name panel
            // slots) but reserve NO param slots — DirCell reads/writes editor.laneDir via
            // get/setLaneDir (poly) or get/setMonoLaneDir (V1), live per tab. Only the gate-mod jack here.
            for (int lane=0; lane<dotModular::SandsGrid::EAST_LANES; ++lane) {
                configInput(dirModId(lane), std::string(laneNm[lane])+" direction gate-mod (poly)");
            }
            for (int lane=0; lane<dotModular::SandsGrid::EAST_LANES; ++lane)
                configInput(delegModId(lane), std::string(laneNm[lane])+" delegation gate-mod (poly)");
            // (B) VOICE-LOR PARITY: the voice-range row's jacks — the strip's control row.
            // CV is poly (channel == voiceSlot: ch0 = V1 … ch15 = V16) with per-voice
            // depth (editor.voiceLorAttenEast — the macroAtten law, one axis over); the
            // gate-mods follow the lane jacks' edge law (audio-thread counters, the
            // widget's applyGateMods applies).
            {
                static const char* vlorCN[3] = {"Length", "Offset", "Rotation"};
                for (int item = 0; item < 3; ++item)
                    configInput(vlCvId(item), std::string("Voice range ") + vlorCN[item]
                                + " CV (poly, per-voice depth)");
                configInput(vlorDirModId(),   "Voice range direction gate-mod (poly)");
                configInput(vlorDelegModId(), "Voice range delegation gate-mod (poly)");
            }
        }
   }

    void process(const ProcessArgs&) override;   // defined in .cpp (adjacency via redDot::lookupMonsoon)
    // THE LOOKUP AUTHORITY (CC_PROMPT_MODULE_LOOKUP_AUTHORITY_START): the event bumps
    // the global topology epoch — this module's adjacency (the lookupMonsoon memo)
    // re-resolves on the next read, engine + widget threads. cachedMon_ and its
    // divider refresh are DELETED.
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
        snap.topologyDirty.store(true, std::memory_order_relaxed);   // the subpanel fast path
    }

    // ── the Sands subpanel snap state (ui/SandsSnap.hpp): this module is a SNAP
    // HOST — the Distribution expander chains RIGHT of it (the per-voice role's
    // host side); the widget's step() runs the Straits resnap cluster on it.
    redDot::SandsSnapHostState snap;

    // Gate edge detection state for dir_mod and deleg_mod inputs.
    // dirModPrev[lane][channel] — 7 lanes × 16 channels (ch0=mono, ch1..15=voices 2..16)
    // delegModPrev[lane][channel] — 7 lanes × 16 channels
    // ── Gate-mod inputs (dir_mod / deleg_mod) ───────────────────────────────────
    // Deliberately split across threads. The AUDIO thread does one job: spot rising edges
    // and bump a counter. The UI thread (widget step()) interprets them — it already owns
    // the display-proxy <-> per-voice-store sync and it alone knows which tab is shown, so
    // nothing has to read the selected voice at audio rate.
    //
    // Counters are monotonic uint8 and the audio thread is their ONLY writer; the widget
    // keeps its own "seen" copy and applies the unsigned difference, so wrap is harmless and
    // no edge is lost or double-applied (a burst between frames applies as N cycles).
    //
    // The scan runs on a divider rather than every sample: a gate is milliseconds long
    // (hundreds of samples), so /8 still catches every edge at an eighth of the cost.
    static constexpr int GATE_MOD_DIV = 8;
    // RATE MANAGER (S5): the module's OWN manager — the dir/deleg CV-edge detector
    // (Sample tier, fed by the /8 gateModDiv edge — the cadence preserved exactly) and
    // the prob-out recompute (Control tier, fed by the /32 probOutDiv edge). The raw
    // gateModScan_ flag is DELETED (the tier's tick is the flag).
    redDot::RateManager rateManager;
    rack::dsp::ClockDivider gateModDiv;   // the /8 DETECTOR cadence (feeds the Sample tier)
    rack::dsp::ClockDivider probOutDiv;   // prob CV outs: /32 = control rate (feeds the Control tier)
    std::array<std::array<bool, kVoiceSlots>, dotModular::SandsGrid::EAST_LANES> dirModPrev = {};
    std::array<std::array<bool, kVoiceSlots>, dotModular::SandsGrid::EAST_LANES> delegModPrev = {};
    std::array<std::array<uint8_t, kVoiceSlots>, dotModular::SandsGrid::EAST_LANES> dirModEdges = {};   // audio thread is the sole writer
    std::array<std::array<uint8_t, kVoiceSlots>, dotModular::SandsGrid::EAST_LANES> delegModEdges = {};
    // Channel count of each connected mod cable. A 1-channel cable into a poly input is
    // BROADCAST to every target (the VCV norm), rather than hitting only ch0 = V1 — a mono
    // gate means "apply this everywhere", not "apply it to voice 1".
    uint8_t dirModChans[dotModular::SandsGrid::EAST_LANES]   = {};
    uint8_t delegModChans[dotModular::SandsGrid::EAST_LANES] = {};
    // (B) VOICE-LOR PARITY: the voice row's OWN gate-mod state (the same split-thread
    // law, the same broadcast rule; ch == voiceSlot directly — ch0 = V1 … ch15 = V16).
    std::array<bool, kVoiceSlots> vlorDirModPrev = {};
    std::array<bool, kVoiceSlots> vlorDelegModPrev = {};
    std::array<uint8_t, kVoiceSlots> vlorDirModEdges = {};   // audio thread is the sole writer
    std::array<uint8_t, kVoiceSlots> vlorDelegModEdges = {};
    uint8_t vlorDirModChans       = 0;
    uint8_t vlorDelegModChans     = 0;
    // D17: the gate-mod scan's typed shadow (the old fingerprint's byte image, per-
    // instance and testable at the declaring site — never in the manager). The compare
    // walks the LIVE jacks against it field-by-field (early-out); the capture
    // value-assigns it after a run (the zero-init semantics preserved).
    struct DirDelegSig {
        std::array<std::array<float, kVoiceSlots>, dotModular::SandsGrid::EAST_LANES> dir, deleg;
        std::array<uint8_t, dotModular::SandsGrid::EAST_LANES> dirCh, delegCh;
        // (B) VOICE-LOR PARITY: the voice row's own gate-mod image (the
        // same fingerprint discipline — ch == voiceSlot, 16 channels).
        std::array<float, kVoiceSlots> vlorDir, vlorDeleg;
        uint8_t vlorDirCh, vlorDelegCh;
    } dirDelegSig_{};

    json_t* dataToJson() override {
        json_t* r = json_object();
        return r;
    }
    void dataFromJson(json_t* root) override {
    }
};
