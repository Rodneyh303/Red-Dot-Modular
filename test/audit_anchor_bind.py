#!/usr/bin/env python3
"""audit_anchor_bind.py — the anchor-vs-bind guard for SvgPanelKit widgets.

Root-cause guard for the Sands regression class: a generated panel and its widget
are two independent geometry sources. This audit makes them ONE by asserting, at
build/CI time:

  1. every anchor the generator emits has a matching bind in the widget, AND
  2. every bind the widget makes resolves to an anchor in the panel, AND
  3. anchor counts equal the SandsGrid lane constants (where declared).

"A control is missing" thus becomes a build failure, not a hover-discovery.

The audit is CONFIG-DRIVEN (see MODULES below). A module is only checked once it
has been migrated to bind-by-name — unmigrated modules are listed under
UNMIGRATED with a reason, so the file documents the remaining work without
failing the suite prematurely.

Anchor model (from panel_src/dotmod_design.py::kit_shape and the generators):
  <circle id="<kind>_<idx-or-name>" ... fill="none" stroke="none"/>
  inside a <g inkscape:label="components" ...> layer.

Bind model (from src/ui/SvgPanelKit.hpp):
  bindParam / bindInput / bindOutput / bindLight / bindLightParam /
  bindWidget / bindChild  — first string arg is the anchor name.
  Variadic bindParams/bindInputs/... use  prefix + std::to_string(i)  → the
  audit expands prefixed families by matching every anchor with that prefix.

Usage:
  python3 test/audit_anchor_bind.py            # audit all migrated modules
  python3 test/audit_anchor_bind.py sands_mono # filter by config name
Exit non-zero on any mismatch.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, ".."))


def p(*parts):
    return os.path.join(ROOT, *parts)


# ── Config ───────────────────────────────────────────────────────────────────
# Each migrated module: the widget source(s) and the panel SVG(s) it loadPanel()s.
# Only the DARK svg is parsed for anchors (dark + light are generated identically
# for the components layer). 'counts' asserts anchor-family sizes against the
# SandsGrid constants, catching lane-count divergence (the 6→7 q-mix bug class).
MODULES = {
    # sands-consolidation Step 6: sands_mono retired (subsumed by Macro). Widget source
    # moved to src/deprecated/; panel no longer generated. Audit entry removed.
    "sands_east": {
        # The lane x column grid (input_cv_ + param_atten_) moved to the SHARED builder
        # ui/SandsLaneGridBuild.hpp, which Macro calls too — the same split sands_macro
        # already uses below. The shared file is scanned as part of BOTH panels so the
        # wiring golden still sees every control; without it a re-record would quietly
        # pin "this panel wires nothing for input_cv_" and drop the coverage.
        "widget": ["src/StraitsEastSandsVisual.cpp", "src/ui/SandsLaneGridBuild.hpp"],
        "panel": "res/panels/StraitsEastSandsVisual_48HP.svg",
        # Migrated to DESCRIPTIVE anchors (matches Mono) — the old numeric param_/input_
        # convention collided (param_4 = SPREAD_Q AND an atten slot via a base-4-vs-5
        # off-by-one). Per-family counts now pin every control.
        "counts": {
            "input_cv_": 28,          # 7 poly lanes × 4 (LEN/OFF/ROT/SPR) — VAR/LEG migrated
            "param_atten_": 28,
            "param_spr_": 7,          # 7 poly spread bases (editor-lane indexed; VAR/LEG added)
            "param_wlevel_": 7,       # CC_PROMPT_04 STEP 1: warp depth knobs (every lane incl booleans)
            # input_varlegcv_ / param_varlegatten_ RETIRED: VAR/LEG now use input_cv_/param_atten_
            # (sands consolidation Step 3) — the separate varleg CV/atten path is gone.
            "param_owner_": 7,        # 7 poly (incl QMIX/VAR/LEG)
            "param_dir_": 7,
            "input_dir_mod_": 7,
            "input_deleg_mod_": 7,
            "output_prob_": 7,        # 7 poly prob outs (incl QMIX/VAR/LEG)
            # (B) VOICE-LOR PARITY: the voice-row control line at RANGE_ROW_Y — 3 L/O/R
            # CV jacks + 3 per-voice attens + the SRC owner cell + the DIR cell + the
            # row's dir/deleg gate-mods. NO spread/wlevel/CRV (the directive's cut).
            "input_vlor_cv_": 3,
            "param_vlor_atten_": 3,
            "param_vlor_dir": 1,
            "param_vlor_owner": 1,
            "input_vlor_dir_mod": 1,
            "input_vlor_deleg_mod": 1,
        },
    },
    "sands_macro": {
        # The eleven control families moved to the shared builder (CC_PROMPT_SANDS_STEP2_MACRO
        # 2b), the same split SandsDistributionExpander uses below. Both files are scanned so the
        # anchor/bind + wiring + port checks see every control; the .cpp keeps the connect-mark
        # findNamed and the step()/draw reads.
        "widget": ["src/StraitsSandsMacroVisual.cpp", "src/ui/SandsMacroVisualBuild.hpp",
                   "src/ui/SandsLaneGridBuild.hpp"],
        "panel": "res/panels/StraitsSandsMacroVisual_48HP.svg",
        # Descriptive families after Stage 3 migration.
        # SANDS CONSOLIDATION Step 3: 7 poly lanes (was 5). Send knobs moved from below-editor
        # groups to a 6-column × 7-row RHS grid; label_mixin_ group-header anchors removed
        # (rows are now implicit — each == an editor lane; draw() labels column headers only).
        # THE SEND STRIP MOVED OFF (CC_PROMPT_SANDS_DISTRIBUTION_EXPANDER_SPEC §"MACRO
        # PER-VOICE SENDS → their own subpanel"): the param_send_*/param_taplor_*/
        # param_tapspr_* anchors + their StoreKnob binds live on the SandsMacroSendSubpanel
        # (the "sands_macro_send" entry below); the panel is cut back to 258mm.
        "counts": {
            "input_cv_": 28,          # 7 poly lanes × 4 (LEN/OFF/ROT/SPR)
            "param_atten_": 28,
            "param_spr_": 7,          # 7 poly spread bases
            "param_wlevel_": 7,       # CC_PROMPT_04 STEP 1: warp depth knobs (Macro's delegated default)
            "output_prob_": 7,
            "param_dir_": 7,
            "input_dir_mod_": 7,
            # (B) VOICE-LOR PARITY: the GLOBAL voice range's control line at RANGE_ROW_Y —
            # 3 MONO L/O/R CV jacks + 3 global attens + the DIR cell + the row's direction
            # gate-mod. NO owner/deleg (the Macro tier IS the global) and NO spread/warp.
            "input_vlor_cv_": 3,
            "param_vlor_atten_": 3,
            "param_vlor_dir": 1,
            "input_vlor_dir_mod": 1,
        },
    },
    "keppel": {
        "widget": ["src/Keppel.cpp"],
        "panel": "res/panels/Keppel_panel_dark.svg",
        # Tier 2 (two-layer X/Y/Z + within-legato gate). All anchors are explicit (no prefix
        # families), so no `counts` — the 1:1 anchor↔bind check alone covers the 12 inputs + monitor
        # + param + midi_display + light + 3 label anchors.
    },
    "woodlands": {
        "widget": ["src/Woodlands.cpp"],
        "panel": "res/panels/Woodlands_panel_dark.svg",
        # Mirror of Keppel (MPE in → poly CV). All anchors explicit (no prefix families): 7 output
        # jacks + param_bendrange + midi_display + light_active + wordmark + 2 label anchors.
    },
    "causeway": {
        "widget": ["src/MonsoonCausewayPolyExpander.cpp"],
        "panel": "res/panels/Causeway_panel_dark.svg",
        # 3 carriageways (REST/ACC/QMIX), each 16 per-voice attenuators + a global, + 3 CV inputs +
        # light_connect. All bound by literal name (param_restatt_0 etc.) — no %d-format binds, so the
        # audit's prefix-family counts pin the full set.
        "counts": {
            "param_restatt_": 17,   # 0..15 + global
            "param_accatt_":  17,
            "param_qmixatt_": 17,
        },
    },
    "cantonment": {
        # Cantonment step 4 (CC_PROMPT_CANTONMENT_BUILD_PLAN.md): the module opts in —
        # "anchor/bind audit (new panel)" is the step-4 gate. The widget lives in the header
        # (MonsoonCantonment.cpp is the 4-line createModel instantiation, the CA layout).
        # 28 anchors = 8 verb rows x (trig jack + fire button + pending lamp) — rotate/reflect/
        # invert/collapse/collapseall/DECLUTTER/expand/random (the 2026-10-27 RANDOM row;
        # DECLUTTER pulled forward the same day — the reduction gesture, Rodney: "it would be
        # better to pull declutter forward since now it can only be applied to random") — PLUS
        # the TRUE-REV row (same three families; NOT a verb: it arms the true-reverse queue, the
        # global-reverse consumer) and the RANDOM row's back jack (input_back_random, the CA
        # scatter-back shape). All bound by name in the ctor loop + the explicit binds.
        "widget": ["src/MonsoonCantonment.hpp"],
        "panel": "res/panels/Cantonment_panel_dark.svg",
        "counts": {
            "input_trig_": 9,       # 8 verb trig jacks + the TRUE-REV trigger
            "param_btn_": 9,        # 8 fire buttons + the TRUE-REV arm button
            "light_pending_": 9,    # 8 pending lamps + the TRUE-REV queue lamp
            "input_back_": 1,       # the RANDOM row's back-draw jack (the CA scback shape)
        },
    },
    "sands_distribution": {
        # SandsDistributionExpander (CC_PROMPT_SANDS_DISTRIBUTION_EXPANDER_SPEC.md):
        # the module opts into the audit. 91 anchors = 7 lanes x (6 distribution
        # knobs p1/p2/tilt/level/mass/warp + 6 mod jacks — the spec's "each with
        # its own MOD JACK") + 7 lane-focus buttons + the connect mark.
        # The 3 bind families moved into the shared builder (CC_PROMPT_SANDS_ONE_
        # COORDINATE_SOURCE step 1); the .cpp keeps the connect-mark findNamed. Both
        # are parsed so the anchor/bind + wiring + port checks see every control.
        "widget": ["src/SandsDistributionExpander.cpp", "src/ui/SandsDistributionBuild.hpp"],
        "panel": "res/panels/SandsDistribution_dark.svg",
        "counts": {
            "param_dexp_": 56,      # 7 lanes x 8 distribution knobs (store-backed; the gap pair appended, PHASE_DISTRIBUTION_SPEC)
            "input_dexpmod_": 56,   # 7 lanes x 8 mod jacks (the dynamic-MO surface; ids 0..41 frozen, gap jacks 42..55 appended)
            "param_dfocus_": 7,     # the lane-focus buttons (which lane the editor shows)
            "light_connect": 1,
        },
    },
    "phase_distortion": {
        # PhaseDistortion (PHASE_DISTRIBUTION_SPEC §13 — the STANDALONE module-only
        # comparison build, B, alongside the expander model A). 88 anchors = 8
        # channels x (8 distribution knobs p1/p2/tilt/level/mass/warp/gaploc/gapsize
        # — the expander's param axis verbatim, store-backed) + 8 phase-in jacks +
        # 8 phase-out jacks (the channel IS the jack) + 8 channel-focus buttons.
        "widget": ["src/PhaseDistortion.cpp"],
        "panel": "res/panels/PhaseDistortion_dark.svg",
        "counts": {
            "param_pd_": 64,        # 8 channels x 8 distribution knobs (store-backed)
            "input_pdin_": 8,       # 8 phase inputs (the channel IS the jack)
            "output_pdout_": 8,     # 8 phase outputs (Monsoons patch from here)
            "param_pdfocus_": 8,    # the channel-focus buttons (which set the plot shows)
        },
    },
    "sands_phase_dist": {
        # SandsPhaseDistSubpanel (CC_PROMPT_PHASE_DISTORTION_PANEL.md TASK 1 — the
        # §14 store's authoring panel). 80 anchors = 8 set rows x (8 distribution
        # knobs — the expander's param axis verbatim, store-backed) + 8 row-focus
        # buttons + the connect mark. No MOD jacks: no phase-set parameter is
        # modulated in the landed engine (flagged in the commit).
        "widget": ["src/SandsPhaseDistSubpanel.cpp"],
        "panel": "res/panels/SandsPhaseDist_dark.svg",
        "counts": {
            "param_pds_": 64,       # 8 sets x 8 distribution knobs (store-backed)
            "param_pdsfocus_": 8,   # the row-focus buttons (which set the plot shows)
            "light_pd_connect": 1,
        },
    },
    "sands_macro_send": {
        # SandsMacroSendSubpanel (the spec's §"MACRO PER-VOICE SENDS → their own
        # subpanel" — the module opts in). 85 anchors = 7 lanes x (4 mix-in send
        # knobs + 2 PRE/POST tap trimpots + 6 distribution-param send amounts)
        # + the connect mark. All store-backed (the de-param law — no Rack params).
        # The three knob loops moved into ui/SandsSendsBuild.hpp (the ONE shared
        # builder the fold Sends band also runs); both files are scanned so the binds
        # recorded are the same lines, and the wiring golden is unchanged by the move.
        "widget": ["src/SandsMacroSendSubpanel.cpp", "src/ui/SandsSendsBuild.hpp"],
        "panel": "res/panels/SandsMacroSend_dark.svg",
        "counts": {
            "param_msend_": 28,     # 7 lanes x 4 mix-in items (editor.macroSend)
            "param_mtap_": 14,      # 7 lanes x 2 tap kinds (editor.macroTap)
            "param_mdist_": 56,     # 7 lanes x 8 distribution params (editor.warp.distSend; the gap pair appended)
            "light_connect": 1,
        },
    },
    "straits_base": {
        # StraitsBase (CC_PROMPT_SUBGATE_MERGE_ONTO_STRAITS_BASE): the ONE base
        # surface — frame + IO + voice count + the subgate GLOBAL grid (the
        # separate StraitsSubgateBase module is retired; its 16HP panel artwork
        # merged into this one). 24 anchors = the voice-count knob + 2 levels x
        # 4 decisions x (global knob + mod jack — the Causeway law, born
        # together) + 5 poly-cable outputs + the quantiser CV in + the connect
        # mark. All bound by name.
        "widget": ["src/StraitsBase.cpp"],
        "panel": "res/panels/StraitsBase_panel_dark.svg",
        "counts": {
            "param_voicecount": 1,
            "param_sbg_": 8,        # 2 levels x 4 decisions (global thresholds)
            "mod_sbg_": 8,          # one mod jack per knob
            "output_": 5,           # the poly-cable outs
            "input_quantcv": 1,
            "light_connect": 1,
        },
    },
    "straits_subgate_panel": {
        # StraitsSubgatePanel (CC_PROMPT_FIX_SUBGATE_PANELS, Rodney DECIDED option
        # (a)): the per-voice tier opts in — ONE 6/6/4 165-wide panel per (level x
        # decision), 8 modules sharing ONE widget cpp + the tint-neutral anchor set.
        # 17 anchors = 16 per-voice knobs (param_sgv_0..15, col-major v0=mono) + the
        # connect mark. NO mod jack (CC_PROMPT_SUBGATE_MERGE_ONTO_STRAITS_BASE
        # WRONG 2: per-panel modulation removed — modulation is Causeway; the
        # panels are artwork-identical to the lane subpanels except tint). All
        # eight SVGs carry the IDENTICAL components layer (same generator call,
        # tint-only difference), so auditing the ratchet_rest SVG guards the
        # family's anchor/bind contract; the other seven differ only in tint
        # colours (no geometry, no anchors).
        "widget": ["src/StraitsSubgatePanel.cpp"],
        "panel": "res/panels/StraitsSubgatePanel_ratchet_rest_dark.svg",
        "counts": {
            "param_sgv_": 16,       # 16 voices x ONE decision (the lane bank)
            "light_connect": 1,
        },
    },
    "straits_qmix_oct_panel": {
        # StraitsQmixOctPanel (QMIX_OCTAVE Stage 3, CC_PROMPT_QMIX_OCTAVE): the
        # qmix-octave per-voice panel — the subgate build reused (ONE panel; the
        # qmix violet family hue, no lightness stepping; the SAME tint-neutral
        # param_sgv_ anchor family, one binding idiom). 17 anchors = 16 per-voice
        # knobs (param_sgv_0..15, col-major v0=mono) + the connect mark. NO mod
        # jack (modulation is Causeway — the subgate panels' law carried over).
        "widget": ["src/StraitsQmixOctPanel.cpp"],
        "panel": "res/panels/StraitsQmixOctPanel_dark.svg",
        "counts": {
            "param_sgv_": 16,       # 16 voices x ONE threshold (the octave axis)
            "light_connect": 1,
        },
    },
    "intertropical": {
        # Was excluded while read_binds took "output_%d" as a literal anchor name. Now
        # that a printf format resolves to its prefix, the module audits normally.
        # The exclusion was not free: it is why a declared, configured PHASE_IN with no
        # jack on the panel and no reader in the .cpp went unnoticed.
        "widget": ["src/Intertropical.cpp"],
        "panel": "res/panels/Intertropical_panel_dark.svg",
        "counts": {
            "output_": 13,          # 5 note outs (GATE/CV/ACCENT/LEGATO/SLEG) + 8 correlated expr outs
            "param_": 8,            # the 8 per-output TRANSPOSE knobs
            "light_connect": 1,
        },
    },
}

# Modules known NOT yet migrated — documented, not audited (no false green either).
UNMIGRATED = {
}


# ── SVG anchor parsing ───────────────────────────────────────────────────────
_COMPONENTS_RE = re.compile(
    r'<g[^>]*inkscape:label="components"[^>]*>(.*?)</g>', re.DOTALL)
_ID_RE = re.compile(r'id="([^"]+)"')


def read_anchors(svg_path):
    """Return the set of anchor ids inside the components layer of an SVG."""
    with open(svg_path, encoding="utf-8") as f:
        text = f.read()
    m = _COMPONENTS_RE.search(text)
    if not m:
        raise RuntimeError(
            f"{os.path.relpath(svg_path, ROOT)}: no <g inkscape:label=\"components\"> "
            f"layer found (generator must emit a kit anchor layer)")
    layer = m.group(1)
    return set(_ID_RE.findall(layer))


# ── Widget bind parsing ──────────────────────────────────────────────────────
# A bind's anchor name is the FIRST STRING ARGUMENT of a bind*() call — either a
# LITERAL ("param_dir_3") or a PREFIX built by concatenation ("param_dir_" + i).
# Only that first string arg is an anchor name; every other quoted string in the
# call (labels, undo-action names) must be IGNORED. This is why we parse each call
# site's argument list and take only its leading string token, rather than
# scanning all quoted strings.
#
#   bindParam/Input/Output/Light/LightParam/Widget/Child/StoreKnob → 1st str = name
#   bindParams/Inputs/Outputs/Lights/ParamsN/InputsN/OutputsN      → 1st str = prefix
# bindStoreKnob's 1st arg is `this`, its FIRST STRING arg is the shape name — the
# "first string token" rule handles that uniformly. bindStoreThemedKnob (the
# dark/light artwork pair variant) follows the same shape.
# Capture the bind METHOD NAME so we can tell single-name binders from prefix ones.
_BIND_SITE_RE = re.compile(
    r'\b(bind(?:Param|Input|Output|Light|LightParam|Widget|Child|StoreKnob|StoreThemedKnob'
    r'|Params|Inputs|Outputs|Lights|ParamsN|InputsN|OutputsN))\s*'
    # Template args, allowing ONE level of nesting (e.g. bindLight<SmallLight<GreenLight>>).
    # The old <[^>]*> stopped at the first '>' and silently missed nested-template binds, so a
    # bindLight<SmallLight<GreenLight>>("light_active") was invisible to the audit (false "anchor
    # with no bind"). <[^<>]*(?:<[^<>]*>[^<>]*)*> matches <X> and <X<Y>> (and <X<Y>Z>).
    r'(?:<[^<>]*(?:<[^<>]*>[^<>]*)*>)?\s*\(', re.DOTALL)
# Direct anchor consumption (not a widget bind) — labels + editor recess. Covers
# (replaces the old literal-only findNamed matcher)
# findNamed(...) and any thin wrapper (e.g. draw()'s anchorMM(...)) that forwards a
# name to findNamed. Two forms: a LITERAL name, or a "prefix_" + index concatenation.
# Literal: a quoted name NOT followed by (optional ws then '+'). The lookahead must
# sit RIGHT AFTER the closing quote — a leading \s* would backtrack to zero and defeat
# the negative lookahead, mis-classifying a prefix ("x_" + i) as a literal.
_CONSUME_LITERAL_RE = re.compile(r'\b(?:findNamed|anchorMM)\s*\(\s*"([^"]+)"(?!\s*\+)')
_CONSUME_PREFIX_RE  = re.compile(r'\b(?:findNamed|anchorMM)\s*\(\s*"([^"]+)"\s*\+')
# Explicit prefix binders: their leading string is ALWAYS a prefix (count/pack forms).
_PREFIX_FAMILIES = ("bindParams", "bindInputs", "bindOutputs", "bindLights",
                    "bindParamsN", "bindInputsN", "bindOutputsN")
# Which binders create a PORT, and of which kind. The audit's name checks do not care
# — a bind is a bind — but the port-count gate does: it has to total inputs and
# outputs separately, and anchor NAME is no guide (StraitsBase's subgate mod jacks are
# anchored mod_sbg_{l}_{d} and bound with bindInput, matching no "input_" prefix).
_PORT_KIND = {
    "bindInput": "in", "bindInputs": "in", "bindInputsN": "in",
    "bindOutput": "out", "bindOutputs": "out", "bindOutputsN": "out",
}
# Leading-string token of a call's argument text: first "..." possibly followed by +.
_FIRST_STR_RE = re.compile(r'"([^"]*)"\s*(\+?)')


def _args_after(text, open_paren_idx):
    """Return the substring of the balanced (...) beginning at open_paren_idx."""
    depth = 0
    for i in range(open_paren_idx, len(text)):
        c = text[i]
        if c == '(':
            depth += 1
        elif c == ')':
            depth -= 1
            if depth == 0:
                return text[open_paren_idx + 1:i]
    return text[open_paren_idx + 1:]


def read_binds(widget_paths):
    """Return (exact, prefixes, ports) — ports maps "in"/"out" to (exact, prefixes)
    for the PORT binders only, so a caller can total jacks per kind."""
    exact, prefixes = set(), set()
    ports = {"in": (set(), set()), "out": (set(), set())}
    for wp in widget_paths:
        with open(p(wp), encoding="utf-8") as f:
            text = f.read()
        # findNamed/anchorMM direct consumption (labels, editor recess, etc.) —
        # literal names and "prefix_" + index concatenations both count.
        exact.update(_CONSUME_LITERAL_RE.findall(text))
        prefixes.update(_CONSUME_PREFIX_RE.findall(text))
        for m in _BIND_SITE_RE.finditer(text):
            method = m.group(1)                  # e.g. "bindInput", "bindInputsN"
            family_is_prefix = method in _PREFIX_FAMILIES
            args = _args_after(text, m.end() - 1)
            fm = _FIRST_STR_RE.search(args)
            if not fm:
                continue                         # no string name → nothing to bind
            name, plus = fm.group(1), fm.group(2)
            # A printf-format name — rack::string::f("output_%d", o) — is a PREFIX up
            # to the conversion, not a literal. Before this, "output_%d" was taken as
            # an exact anchor name, matched nothing, and the module had to be left out
            # of the audit entirely (the old NOTE where intertropical used to sit). It
            # was that exclusion, not a widget bug, that let intertropical keep a
            # declared-and-configured PHASE_IN with no jack anywhere on its panel.
            #
            # A format with nothing before the conversion ("%d_thing") would truncate
            # to an empty prefix and match EVERY anchor, turning the audit green by
            # matching everything, so it stays exact and fails loudly instead.
            if "%" in name and name.index("%") > 0:
                name = name[:name.index("%")]
                is_prefix = True
            else:
                is_prefix = (plus == "+" or family_is_prefix)
            if is_prefix:                        # concat prefix OR explicit prefix binder
                prefixes.add(name)
            else:
                exact.add(name)
            kind = _PORT_KIND.get(method)
            if kind:
                ports[kind][1 if is_prefix else 0].add(name)
    return exact, prefixes, ports


# ── Audit one module ─────────────────────────────────────────────────────────
def audit(name, cfg):
    errs = []
    svg_path = p(cfg["panel"])
    if not os.path.isfile(svg_path):
        return [f"{name}: panel not found: {cfg['panel']} (run the generator first)"]
    anchors = read_anchors(svg_path)
    exact, prefixes, ports = read_binds(cfg["widget"])

    # Resolve each bind (exact or prefix-family) against the anchor set.
    bound_anchors = set()
    for nm in exact:
        if nm in anchors:
            bound_anchors.add(nm)
        else:
            errs.append(f"{name}: BIND with no anchor — bind(\"{nm}\") "
                        f"resolves to nothing in {cfg['panel']}")
    for pref in prefixes:
        fam = {a for a in anchors if a.startswith(pref)}
        if not fam:
            errs.append(f"{name}: PREFIX bind with no anchors — "
                        f"bind*(\"{pref}\") matched 0 anchors in {cfg['panel']}")
        bound_anchors |= fam

    # Every anchor must be bound (a control the generator drew but the widget
    # never places = the "missing control" bug).
    for a in sorted(anchors):
        if a not in bound_anchors:
            errs.append(f"{name}: ANCHOR with no bind — anchor \"{a}\" in "
                        f"{cfg['panel']} is never bound by the widget")

    # Count assertions (lane-divergence guard).
    for pref, expect in cfg.get("counts", {}).items():
        got = len([a for a in anchors if a.startswith(pref)])
        want = expect if isinstance(expect, int) else resolve_grid_const(expect)
        if got != want:
            errs.append(f"{name}: COUNT mismatch — {got} anchors with prefix "
                        f"\"{pref}\", expected {want}"
                        + (f" ({expect})" if isinstance(expect, str) else ""))
    return errs


# SandsGrid constant lookup (kept minimal; extend as configs reference symbols).
_GRID_VALUES = {
    "MONO_LANES": 7,
    "POLY_LANES": 7,   # SANDS CONSOLIDATION Step 1: 7 (was 5)
    "EAST_LANES": 7,
}


def resolve_grid_const(sym):
    if sym not in _GRID_VALUES:
        raise RuntimeError(f"unknown SandsGrid symbol in config: {sym}")
    return _GRID_VALUES[sym]


# ── Main ─────────────────────────────────────────────────────────────────────
# ── The declared-vs-bound port gate ──────────────────────────────────────────
# audit() above proves the panel's anchors and the widget's binds agree with each
# other. Nothing proved either agrees with the module's DECLARED port count — the
# number Rack reserves in config(). That hole is how StraitsEastSandsVisual and
# StraitsSandsMacroVisual came to declare 8 outputs against 7 anchors: the audit
# checked 7 against 7 and passed, the enum said 8, and no check spanned the two.
# One output jack was reserved, never bound, never labelled, for as long as it
# took someone to count the ports by hand.
#
# It cannot be checked here. The counts are enum arithmetic over constants in
# several headers (StraitsEastVisualIds::NUM_INPUTS = VLOR_DELEG_MOD + 1, and so
# on up a chain), and a Python re-implementation of that arithmetic would be one
# more place the same number is spelled. So this emits a C++ TU holding the BOUND
# totals, and lets the compiler compare them with the declared ones.
#
# 'in_base' is why a naive gate fails. StraitsIds' input enum opens at
# QUANT_CV_INPUT = MonsoonIds::NUM_INPUTS, because Rack's config() may be called
# only once per module and the expander reuses the host's input namespace. So
# StraitsIds::NUM_INPUTS is an absolute end-index (95), not a jack count (9).
PORT_DECLS = {
    "sands_east": {
        "headers": ["StraitsEastSandsVisual.hpp"],
        "in": "StraitsEastVisualIds::NUM_INPUTS",
        "out": "StraitsEastVisualIds::NUM_OUTPUTS",
    },
    "sands_macro": {
        "headers": ["StraitsSandsMacroVisual.hpp"],
        "in": "StraitsMacroVisualIds::NUM_INPUTS",
        "out": "StraitsMacroVisualIds::NUM_OUTPUTS",
    },
    "sands_distribution": {
        "headers": ["SandsDistributionExpander.hpp"],
        "in": "SandsDistributionIds::NUM_MOD_INPUTS",
        # config(0, NUM_MOD_INPUTS, 0, 0) — the module declares no outputs at all.
        "out": "0",
    },
    "straits_base": {
        "headers": ["MonsoonStraitsExpander.hpp"],
        "in": "StraitsIds::NUM_INPUTS",
        "in_base": "MonsoonIds::NUM_INPUTS",   # see the note above: 95 - 86 = 9
        "out": "StraitsIds::NUM_OUTPUTS",
    },
    "causeway": {
        "headers": ["MonsoonCausewayPolyExpander.hpp"],
        "in": "CausewayIds::NUM_INPUTS",
        "out": "0",
    },
    "intertropical": {
        "headers": ["Intertropical.hpp"],
        "in": "IntertropicalIds::NUM_INPUTS",
        "out": "IntertropicalIds::NUM_OUTPUTS",
    },
    "cantonment": {
        "headers": ["MonsoonCantonment.hpp"],
        # ids live in the struct, not a namespace
        "in": "MonsoonCantonment::NUM_INPUTS",
        "out": "MonsoonCantonment::NUM_OUTPUTS",
    },
}

# Audited modules the gate cannot reach, with the reason — same convention as
# UNMIGRATED above, so the file records the remaining work instead of pretending
# coverage it does not have.
PORT_DECLS_UNAVAILABLE = {
    "keppel": "port ids declared inside src/Keppel.cpp — no header to include",
    "woodlands": "port ids declared inside src/Woodlands.cpp — no header to include",
    "phase_distortion": "port ids declared inside src/PhaseDistortion.cpp — no header",
    "sands_phase_dist": "config(0,0,0,0) and no port binds — nothing to compare",
    "sands_macro_send": "config(0,0,0,0) and no port binds — nothing to compare",
    "straits_subgate_panel": "config(0,0,0,0) and no port binds — nothing to compare",
    "straits_qmix_oct_panel": "config(0,0,0,0) and no port binds — nothing to compare",
}


def bound_port_counts(cfg):
    """Return {"in": n, "out": n} — the PHYSICAL jacks the widget binds, by kind.

    Prefix binders are expanded against the panel's anchor set, so a bind loop
    counts once per jack rather than once per call site. Classified by the BIND
    METHOD (_PORT_KIND), never by anchor name: StraitsBase's subgate mod jacks are
    anchored mod_sbg_{l}_{d} and bound with bindInput, so an "input_" prefix test
    would miss all eight.
    """
    anchors = read_anchors(p(cfg["panel"]))
    _, _, ports = read_binds(cfg["widget"])
    out = {}
    for kind in ("in", "out"):
        exact, prefixes = ports[kind]
        bound = {a for a in exact if a in anchors}
        for pref in prefixes:
            bound |= {a for a in anchors if a.startswith(pref)}
        out[kind] = len(bound)
    return out


def emit_port_gate(dest):
    """Write a C++ TU that static_asserts declared port counts == bound jacks."""
    lines = [
        "// GENERATED by test/audit_anchor_bind.py --emit-port-gate. Do not edit, do",
        "// not commit: run_all.sh regenerates it into a temp dir on every run, so it",
        "// cannot drift from the panels it was derived from.",
        "//",
        "// Each assert compares the count Rack RESERVES in config() against the number",
        "// of jacks the widget actually BINDS, counted from the panel's anchors with the",
        "// bind loops expanded. A mismatch is one of two real faults:",
        "//   declared > bound : a reserved jack nothing binds — invisible, unlabelled,",
        "//                      and it silently widens any container union built from",
        "//                      the declared count.",
        "//   declared < bound : a bind past the end of the declaration — a Rack port",
        "//                      index out of range at construction.",
        "",
    ]
    headers = []
    for name in sorted(PORT_DECLS):
        for h in PORT_DECLS[name]["headers"]:
            if h not in headers:
                headers.append(h)
    lines += ['#include "%s"' % h for h in headers]
    lines.append("")

    for name in sorted(PORT_DECLS):
        cfg = MODULES.get(name)
        if cfg is None:
            continue
        decl = PORT_DECLS[name]
        got = bound_port_counts(cfg)
        lines.append("// ---- %s (panel: %s) ----" % (name, cfg["panel"].split("/")[-1]))
        for kind, word in (("in", "inputs"), ("out", "outputs")):
            expr = decl.get(kind)
            if expr is None:
                continue
            base = decl.get("%s_base" % kind)
            # (int) casts, not bare enumerators: subtracting one enum from another
            # is deprecated in C++20 and the warn sweep treats it as an error.
            full = ("(int)(%s) - (int)(%s)" % (expr, base)) if base else "(int)(%s)" % expr
            lines.append(
                'static_assert(%s == %d,\n'
                '    "%s: declared %s != the %d jack(s) the widget binds — '
                'either a reserved jack nothing binds, or a bind past the declaration");'
                % (full, got[kind], name, word, got[kind]))
        lines.append("")

    lines.append("// Modules this gate does not cover, and why:")
    for name, why in sorted(PORT_DECLS_UNAVAILABLE.items()):
        lines.append("//   %-24s %s" % (name, why))
    lines.append("")

    with open(dest, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    return len([k for k in PORT_DECLS if k in MODULES])


# ── The no-impact wiring recorder (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE §RULE) ─
# audit() proves the panel's anchors and the widget's binds agree. It says nothing
# about WHAT each control is or what data it touches — so a refactor that keeps the
# anchor set but repoints a knob's accessor, or swaps its widget type, passes the
# audit unchanged. That is exactly the no-impact gate this records: one line per
# bound control, so a before/after diff shows a wiring change the audit cannot.
#
# Per control, the line carries (§RULE "what the golden records"):
#   anchor-name  kind  widget-type  id-expr  | store-fields
# where
#   anchor-name  the first string token (a literal, or the prefix of a "x_"+i /
#                "x_%d" family — the SAME normalisation read_binds uses, so one
#                family is ONE line, not one per index).
#   kind         the bind method (bindParam/bindInput/.../bindStoreKnob/...).
#   widget-type  the template argument text, { } if none (StoreKnob's <M, Tag>).
#   id-expr      for a PORT/param bind, the id argument's source text, normalised
#                (whitespace collapsed); "-" where there is no id (StoreKnob,
#                Widget). This is what moves when a jack is repointed.
#   store-fields the SORTED SET of get*/set* accessor names reachable in the call's
#                argument text (m.getWarpTilt, m.setGlobalWarpW, ...), joined by
#                ",". §RULE: record the FIELD, not the whole lambda — the field is
#                the behaviour, the variable name around it is not, which is what
#                lets the phase pair's ch->set rename pass. A switch-based bind that
#                touches eight fields lists all eight (honest: the bind does).
#                "-" when the accessor cannot be pinned (a port bind has no store
#                field; a widget config that writes through no get*/set*).
#
# NOT full coverage, stated so nobody claims it (the §13 flag to settle before
# step 1): the store field is extracted where a get*/set* call appears in the
# argument text. A bind whose accessor goes through a free function or a member
# that is not get*/set* records "-" for the field — the line still pins anchor +
# kind + widget + id, which is most of a no-impact change's surface. Across the
# six step-0 modules every store-backed knob uses get*/set*, so the field column
# is populated for all of them; the recorder prints a one-line coverage summary.

# The store field a bind's accessor touches, two shapes:
#   1. a get*/set* call on a Monsoon-like ref — m.getWarpTilt( , mm.setWarpW( .
#      The Sands host/send panels and Distribution go through these.
#   2. a DIRECT member read of a store aggregate indexed by a set/lane — the phase
#      pair reads o.phaseDistStore.sets_[set].tilt / .atomLevel / .w / .gapLoc,
#      no getter. Capture the trailing ".<field>" after a "]" (the subscript),
#      recorded as "sets_.<field>" so it is comparable and names the field, which
#      is the point: a .tilt -> .atomLevel repoint moves the line.
# Both are get*/set*-equivalent for the no-impact gate: they name the datum, and
# the variable/index spelling around them does not appear.
_STORE_FIELD_RE   = re.compile(r'\b(get[A-Z][A-Za-z0-9]*|set[A-Z][A-Za-z0-9]*)\s*\(')
_STORE_MEMBER_RE  = re.compile(r'\]\s*\.\s*([A-Za-z_][A-Za-z0-9_]*)\b')
# A template-argument blob after a bind method, one level of nesting allowed.
_TEMPLATE_RE = re.compile(r'^<([^<>]*(?:<[^<>]*>[^<>]*)*)>')
_WS_RE = re.compile(r'\s+')


def _norm_name(name, plus):
    """The anchor name as the audit counts it: a "x_"+i or "x_%d" family -> prefix."""
    if "%" in name and name.index("%") > 0:
        return name[:name.index("%")]
    return name   # a literal, or a concat prefix (the caller knows from `plus`)


def _first_arg_after_name(args):
    """The source text of the SECOND top-level argument (the first after the name),
    for a port/param bind that is name, id, ... — whitespace-collapsed. The name
    itself may be a concat ("x_" + a + b), so skip past it by finding the first
    top-level comma AFTER the opening name string."""
    # find the end of the leading string-started expression: scan to the first
    # top-level comma.
    depth = 0
    start = None
    for i, c in enumerate(args):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == ',' and depth == 0:
            start = i + 1
            break
    if start is None:
        return "-"
    # the id arg runs to the next top-level comma (or the end).
    depth = 0
    end = len(args)
    for i in range(start, len(args)):
        c = args[i]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == ',' and depth == 0:
            end = i
            break
    expr = args[start:end].strip()
    expr = _WS_RE.sub(" ", expr)
    return expr if expr else "-"


# Which binds carry an id argument (port/param) vs none (widget/store/light-widget).
_ID_BEARING = {"bindParam", "bindInput", "bindOutput", "bindLight", "bindLightParam",
               "bindInputs", "bindOutputs", "bindParams", "bindLights",
               "bindInputsN", "bindOutputsN", "bindParamsN"}


# Strip // line comments and /* */ block comments, keeping newlines so line-based
# reasoning elsewhere is unaffected. read_binds tolerates a bind-name in a comment
# (a spurious prefix still resolves to real anchors), but the wiring recorder
# cannot: a "// ... bindStoreKnob (the de-param law)" comment matched as a call
# site and captured "the de-param law" as the args. Comments are not code.
_LINE_COMMENT_RE  = re.compile(r'//[^\n]*')
_BLOCK_COMMENT_RE = re.compile(r'/\*.*?\*/', re.DOTALL)


def _strip_comments(text):
    text = _BLOCK_COMMENT_RE.sub(lambda m: "\n" * m.group(0).count("\n"), text)
    text = _LINE_COMMENT_RE.sub("", text)
    return text


# ── shared builders ──────────────────────────────────────────────────────────────────────────
# A panel that hands part of its wiring to a shared builder still has to be pinned, and the
# per-call-site record above cannot do it: once the port is a template argument and the store is
# a policy object, the bind inside the shared body reads `bindInput<CvPort>` and `plane.get`,
# which name no concrete type at all. Both panels then record the IDENTICAL row, so pointing
# East at the global plane -- a per-voice panel silently editing Macro's store -- would not move
# the golden. That is the one axis the sharing parameterises, so it is the one the golden most
# needs.
#
# The concrete arguments DO exist, at the TIER's call site. This records them as their own row.
# Add a builder here when a new one is extracted; the definition is skipped, only calls count.
_SHARED_BUILDERS = ("buildSandsLaneGrid",)
_SHARED_BUILDER_RE = re.compile(
    r'\b(' + "|".join(_SHARED_BUILDERS) + r')\s*'
    r'(<[^<>]*(?:<[^<>]*>[^<>]*)*>)?\s*\(')
# A policy object passed by value: redDot::GlobalPlane{}, VoicePlane{...}. Named by convention
# so a new plane is picked up without touching this file.
_POLICY_RE = re.compile(r'\b(?:[A-Za-z_]\w*::)*([A-Z]\w*Plane)\b')


def _shared_builder_rows(text):
    """(builder, template-args, policies) for each CALL to a shared builder in `text`."""
    out = []
    for m in _SHARED_BUILDER_RE.finditer(text):
        before = text[max(0, m.start() - 60):m.start()]
        if re.search(r'(?:inline\s+)?void\s+$', before):
            continue        # the definition, not a call
        targs = _WS_RE.sub(" ", m.group(2)[1:-1]).strip() if m.group(2) else "{}"
        args = _args_after(text, m.end() - 1)
        policies = sorted(set(_POLICY_RE.findall(args)))
        out.append((m.group(1), targs, ",".join(policies) if policies else "-"))
    return out


def read_wiring(widget_paths):
    """Return a sorted list of wiring lines (one per bound control family)."""
    rows = {}   # anchor-name -> (kind, widget, id_expr, store_fields)
    field_hits = 0
    field_misses = 0
    for wp in widget_paths:
        with open(p(wp), encoding="utf-8") as f:
            text = _strip_comments(f.read())
        for m in _BIND_SITE_RE.finditer(text):
            method = m.group(1)
            # the template args sit between the method and the '(' — re-read them
            # from the matched span (the regex consumed them up to the paren).
            span = text[m.start():m.end()]
            tm = _TEMPLATE_RE.search(span[len(method):].lstrip())
            widget = _WS_RE.sub(" ", tm.group(1)).strip() if tm else "{}"
            args = _args_after(text, m.end() - 1)
            fm = _FIRST_STR_RE.search(args)
            if not fm:
                continue
            name, plus = fm.group(1), fm.group(2)
            family_is_prefix = method in _PREFIX_FAMILIES
            if "%" in name and name.index("%") > 0:
                anchor = name[:name.index("%")]
            elif plus == "+" or family_is_prefix:
                anchor = name
            else:
                anchor = name
            id_expr = _first_arg_after_name(args) if method in _ID_BEARING else "-"
            fields = set(_STORE_FIELD_RE.findall(args))
            # the direct ".field" after a "]" subscript (the phase pair's
            # sets_[set].tilt shape) — prefixed so it reads as a field, not a
            # method, and does not collide with a same-named getter.
            fields |= {"." + f for f in _STORE_MEMBER_RE.findall(args)}
            fields = sorted(fields)
            if fields:
                field_hits += 1
            else:
                field_misses += 1
            store = ",".join(fields) if fields else "-"
            rows[anchor] = (method, widget, id_expr, store)
        for builder, targs, policies in _shared_builder_rows(text):
            rows["@" + builder] = ("call", targs, policies, "-")
    lines = []
    for anchor in sorted(rows):
        method, widget, id_expr, store = rows[anchor]
        lines.append(f"{anchor}\t{method}\t{widget}\t{id_expr}\t{store}")
    return lines, field_hits, field_misses


def wiring_golden_path(name):
    return p("test", "goldens", f"wiring_{name}.txt")


def emit_wiring(name):
    """Write (record) the wiring golden for one module. Returns the line count."""
    cfg = MODULES[name]
    lines, hits, misses = read_wiring(cfg["widget"])
    dest = wiring_golden_path(name)
    header = [
        f"# wiring golden for {name} — GENERATED by audit_anchor_bind.py --emit-wiring.",
        "# One line per BIND-CALL-SITE FAMILY — not per control: anchor-prefix  kind",
        "#   widget-type  id-expr  store-fields. A family covers every control its loop",
        "#   places, so 3 lines here can stand for 120 controls.",
        "# The no-impact gate (CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE): a refactor must",
        "# leave this UNCHANGED, or its commit names every line that moved and why.",
        "# WHAT THIS DOES NOT PIN: the mapping WITHIN a family. 7 lanes x 8 params behind",
        "#   one switch is one line, so transposing two params leaves the accessor set",
        "#   identical and this file unchanged. The audit's per-family counts pin counts,",
        "#   not mapping, and PAIRS compares control sets between two panels. Moving such",
        "#   a switch is safe only as a verbatim relocation; MERGING two of them (step 5)",
        "#   needs a unit test over every (index, param) pair.",
        f"# store-field coverage at record time: {hits} bound family lines with a field, "
        f"{misses} without.",
    ]
    with open(dest, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(header + lines) + "\n")
    return len(lines), hits, misses


def check_wiring(name):
    """Compare the live wiring against the committed golden. Returns an error list."""
    gp = wiring_golden_path(name)
    if not os.path.isfile(gp):
        return [f"{name}: no wiring golden at {os.path.relpath(gp, ROOT)} — record it "
                f"with: python3 test/audit_anchor_bind.py --emit-wiring {name}"]
    cfg = MODULES[name]
    live, _, _ = read_wiring(cfg["widget"])
    with open(gp, encoding="utf-8") as f:
        golden = [ln.rstrip("\n") for ln in f if not ln.startswith("#")]
    golden = [ln for ln in golden if ln]
    if live == golden:
        return []
    errs = [f"{name}: WIRING CHANGED vs the committed golden (no-impact gate)."]
    gset, lset = set(golden), set(live)
    for ln in sorted(gset - lset):
        errs.append(f"  - gone:    {ln}")
    for ln in sorted(lset - gset):
        errs.append(f"  + new:     {ln}")
    errs.append(f"  If this change is intended, re-record ({name}) in its own commit "
                f"naming every moved line.")
    return errs


# ── PAIRS: two fronts over one store must carry the same controls (§7 item 4) ──
# MODULES checks each module against its OWN panel, so a control missing from BOTH
# a front and its SVG passes. A declared wrapper pair (two modules over one store)
# must carry the same control FAMILIES outside an explicit allowed-difference list.
# The Sands bands need no entry once they read their standalone's SVG (one panel =
# parity by construction); a pair that keeps two SVGs gets one here.
PAIRS = {
    # The phase-distortion pair (the prompt's §"phase-distortion pair"): the
    # standalone signal processor and the authoring subpanel are two fronts over
    # one PhaseDistStore. Their control families must match except: the standalone
    # adds 16 jacks (8 phase-in + 8 phase-out), the subpanel adds light_pd_connect.
    # Anchor prefixes compared family-wise (the index tail dropped).
    "phase_distortion <-> sands_phase_dist": {
        "a": "phase_distortion",
        "b": "sands_phase_dist",
        # families allowed on A but not B, and vice-versa (prefix form).
        "a_only": ["input_pdin_", "output_pdout_"],
        "b_only": ["light_pd_connect"],
        # the param axis differs only in prefix (param_pd_ vs param_pds_, focus
        # likewise) — mapped so the comparison is over the shared store axis.
        "prefix_map": {"param_pd_": "param_pds_", "param_pdfocus_": "param_pdsfocus_"},
    },
}


def _anchor_families(anchors):
    """Collapse an anchor set to its family prefixes (strip a trailing _<digits>
    run, repeatedly: param_pd_3_7 -> param_pd_). A name with no digit tail is its
    own family."""
    fams = set()
    for a in anchors:
        f = re.sub(r'(_\d+)+$', '_', a)
        fams.add(f if f.endswith("_") else a)
    return fams


def check_pairs():
    errs = []
    for label, spec in PAIRS.items():
        ca, cb = MODULES[spec["a"]], MODULES[spec["b"]]
        fa = _anchor_families(read_anchors(p(ca["panel"])))
        fb = _anchor_families(read_anchors(p(cb["panel"])))
        # apply A->B prefix map so the shared store axis lines up.
        pm = spec.get("prefix_map", {})
        fa_mapped = {pm.get(f, f) for f in fa}
        a_only = set(spec.get("a_only", []))
        b_only = set(spec.get("b_only", []))
        # families on A (mapped) but not B, minus the allowed A-only set.
        extra_a = {f for f in (fa_mapped - fb) if f not in a_only}
        extra_b = {f for f in (fb - fa_mapped) if f not in b_only}
        for f in sorted(extra_a):
            errs.append(f"PAIR {label}: {spec['a']} has family \"{f}\" that {spec['b']} "
                        f"lacks and it is not in the allowed-difference list")
        for f in sorted(extra_b):
            errs.append(f"PAIR {label}: {spec['b']} has family \"{f}\" that {spec['a']} "
                        f"lacks and it is not in the allowed-difference list")
    return errs


def main(argv):
    if len(argv) > 2 and argv[1] == "--emit-port-gate":
        n = emit_port_gate(argv[2])
        print("port gate: %d module(s) written to %s" % (n, argv[2]))
        return 0
    if len(argv) > 2 and argv[1] == "--emit-wiring":
        total_misses = 0
        for name in argv[2:]:
            if name not in MODULES:
                print(f"--emit-wiring: unknown module {name}")
                return 1
            n, hits, misses = emit_wiring(name)
            total_misses += misses
            print("wiring golden: %s — %d control line(s), store-field on %d, absent on %d"
                  % (name, n, hits, misses))
        return 0
    if len(argv) > 1 and argv[1] == "--check-wiring":
        names = argv[2:] if len(argv) > 2 else sorted(
            n for n in MODULES if os.path.isfile(wiring_golden_path(n)))
        errs = []
        for name in names:
            errs += check_wiring(name)
        errs += check_pairs()
        for e in errs:
            print(e)
        if errs:
            print(f"wiring/pairs: {len(errs)} problem(s)")
            return 1
        print(f"wiring/pairs: {len(names)} golden(s) unchanged, {len(PAIRS)} pair(s) consistent")
        return 0
    flt = argv[1] if len(argv) > 1 else ""
    all_errs = []
    ran = 0
    for name, cfg in MODULES.items():
        if flt and flt not in name:
            continue
        ran += 1
        errs = audit(name, cfg)
        if errs:
            all_errs.extend(errs)
            print(f"  \033[31m✗\033[0m  {name}")
            for e in errs:
                print(f"       {e}")
        else:
            n = len(read_anchors(p(cfg["panel"])))
            print(f"  \033[32m✓\033[0m  {name}  ({n} anchors, all bound)")

    if not flt:
        for name, why in UNMIGRATED.items():
            print(f"  \033[33m…\033[0m  {name} (not yet migrated) — {why}")

    print("-----")
    if all_errs:
        print(f"anchor/bind audit: {len(all_errs)} problem(s) across {ran} module(s)")
        return 1
    print(f"anchor/bind audit: all {ran} migrated module(s) consistent")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
