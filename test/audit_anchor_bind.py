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
        "widget": ["src/StraitsEastSandsVisual.cpp"],
        "panel": "res/panels/StraitsEastSandsVisual_48HP.svg",
        # Migrated to DESCRIPTIVE anchors (matches Mono) — the old numeric param_/input_
        # convention collided (param_4 = SPREAD_Q AND an atten slot via a base-4-vs-5
        # off-by-one). Per-family counts now pin every control.
        "counts": {
            "input_cv_": 28,          # 7 poly lanes × 4 (LEN/OFF/ROT/SPR) — VAR/LEG migrated
            "param_atten_": 28,
            "param_spr_": 7,          # 7 poly spread bases (editor-lane indexed; VAR/LEG added)
            "param_wlevel_": 7,       # CC_PROMPT_04 STEP 1: warp depth knobs (every lane incl booleans)
            "param_warpedit_": 7,     # CC_PROMPT_04 STEP 2: curve-editor trigger buttons ("CRV" column)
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
        "widget": ["src/StraitsSandsMacroVisual.cpp"],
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
            "param_warpedit_": 7,     # CC_PROMPT_04 STEP 2: curve-editor trigger buttons ("CRV" column)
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
        "widget": ["src/SandsDistributionExpander.cpp"],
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
        "widget": ["src/SandsMacroSendSubpanel.cpp"],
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


def main(argv):
    if len(argv) > 2 and argv[1] == "--emit-port-gate":
        n = emit_port_gate(argv[2])
        print("port gate: %d module(s) written to %s" % (n, argv[2]))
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
