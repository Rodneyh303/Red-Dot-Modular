#!/usr/bin/env python3
"""
lint_deparam_store_law.py — the invariant the fold container rests on, with a gate on it.

WHY (FOLD_CONTAINER_ARCHITECTURE.md, "the de-param store law"): a fold container re-hosts an
existing panel's controls by drawing them at a new x-origin. That works only because the controls
are STORE-BACKED — a knob reads and writes the host Monsoon's EditorState via
bindStoreKnob (by SVG anchor) or placeStoreKnob (by explicit mm) — so the DATA lives in Monsoon and
any widget pointing at the same store can draw it. A Rack param belongs to exactly one Module and
patch restore keys it by module and index, so a param on a BAND's own Module cannot move into the
container without breaking saved patches.

That invariant had no gate. It is the shape of every defect dug out on 2026-12-01: a lint failing
on master unwired, a lint clean and unwired, a compile gate silently skipping, a stale stride, a
stale ceiling, seven write-only arrays, a persisted format nothing read. Each was held together by
a comment.

WHAT THIS IS NOT. It is NOT "no Rack params anywhere". Rodney's ruling (2026-12-02): a deliberately
chosen SUBSET of controls IS exposed to DAW automation as real params, and a container — being a
Module — may declare its own params up front, exactly as it already must for ports. What cannot
happen is MIGRATING a band's existing params into a container. So:

  - HOSTS keep their params. The host Module survives the fold; its params are the performance
    surface. Monsoon has 39.
  - BANDS must be param-free to be re-hostable, or their controls must become container-owned
    params declared up front (a decision per band, per the ruling).

THE BASELINE IS HONEST. The law is NOT true yet: ten bands still declare their own params, and
StraitsLaneExpander's two call sites expand to sixteen params in a loop. Asserting a false
invariant would just paint master red — the thing this file exists to prevent. So UNCONVERTED
records the exact current state, and the gate gives three guarantees:

  1. A band that IS compliant cannot regress (gain params).
  2. An unconverted band cannot drift UPWARD (more params than recorded).
  3. A band that gets converted must be REMOVED from UNCONVERTED, so the debt list shrinks
     visibly instead of going stale.

Run:  python3 test/lint_deparam_store_law.py     (exit 0 = clean, 1 = a violation)
"""
import os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PARAM_DECL = re.compile(r"\bconfig(?:Param|Button|Switch)\s*[<(]")
# Any store-bound placement helper StoreBound.hpp exports: bindStoreKnob (by SVG anchor),
# placeStoreKnob (by explicit mm), bindStoreThemedKnob (the themed pair). Matched by SHAPE rather
# than by an enumerated list - the first version of this regex named only two of the three and
# reported five bands as having no controls at all, including panels with 17 bound anchors each.
STORE_KNOB = re.compile(r"\b(?:bind|place)Store[A-Za-z]*Knob\s*[<(]")
# A param whose value lives in the store: configParam<StoreParamQuantity<...>>(...). Rack's
# configParam takes the quantity type as a template argument, which is what makes this
# checkable by shape rather than by convention.
STORE_PARAM = re.compile(r"\bconfig(?:Param|Button|Switch)\s*<[^>]*StoreParamQuantity")

# ── The fold groups, from GROUP_PANEL_INVENTORY.md (Rodney 2026-11-22) ────────────────
# role "host": the Module that survives a fold — params are its performance surface.
# role "band": re-hosted into the container — must be param-free (or container-owned).
# role "container": the fold container itself. The law's "(or container-owned)" clause
#   lives here. Rodney 2026-12-03 ruled every Straits knob should be DAW-automatable, and
#   automation needs a real paramId (engine::ParamHandle is {moduleId, paramId}, and Rack
#   Pro publishes declared params to the host). So a container MAY declare params --
#   but only ones whose VALUE still lives in the store, i.e. configParam<StoreParamQuantity>.
#   A plain configParam on a container would put the value on the container, which is the
#   thing de-paramming avoided: the value belongs to Monsoon, not to the panel that edits
#   it, so removing the container would take the setting with it.
# Islands (Change Alley, Cantonment, Lantern, Keppel, Woodlands, MicroTuning, the dev hosts) are
# NOT folded and are deliberately absent: the 1:many criterion makes them standalone, so their
# params are nobody's problem.
MEMBERS = [
    # (stem, role, group)
    ("Monsoon",                     "host", "Monsoon"),
    ("Sikit",                       "band", "Monsoon"),
    ("Colonnades",                  "band", "Monsoon"),
    ("ColonnadesDuo",               "band", "Monsoon"),
    ("MonsoonJunctionExpander",     "band", "Monsoon"),
    ("MonsoonRafflesExpander",      "band", "Monsoon"),
    ("MonsoonInterchangeExpander",  "band", "Monsoon"),
    ("MonsoonShophouseExpander",    "band", "Monsoon"),
    ("MonsoonShophouseMicro",       "band", "Monsoon"),

    ("StraitsSandsMacroVisual",     "host", "Sands Macro"),
    ("SandsMacroSendSubpanel",      "band", "Sands Macro"),
    # The two fold CONTAINERS (SandsFold "Sands Macro" container, SandsEastFold "Sands East"
    # container) were listed here until CC_PROMPT_SANDS_ONE_COORDINATE_SOURCE step 0 deleted
    # both models — they are rebuilt on ControlSite in steps 1-4 and their MEMBERS entries
    # (role "container", every param store-backed) return with them.

    ("StraitsEastSandsVisual",      "host", "Sands East"),
    ("SandsDistributionExpander",   "band", "Sands East"),
    # MonsoonSandsVisualExpander REMOVED 2026-12-09: the Mono visual editor was retired by
    # sands-consolidation Step 6 (subsumed by Macro, 7 lanes + mono mode), its model set to
    # nullptr and its slug dropped. Its source nonetheless sat in src/ and was still compiled
    # by the Makefile's src/*.cpp wildcard until it was moved to src/deprecated/. Its params
    # left the de-param budget with it -- they were never going to be converted, because the
    # module is gone.

    ("StraitsBase",                 "host", "Straits"),
    ("MonsoonStraitsExpander",      "band", "Straits"),
    ("StraitsLaneExpander",         "band", "Straits"),
    ("StraitsSubgatePanel",         "band", "Straits"),
    ("StraitsQmixOctPanel",         "band", "Straits"),
    ("Intertropical",               "band", "Straits"),
    ("MonsoonCausewayPolyExpander", "band", "Straits"),
]

# ── The conversion debt, measured 2026-12-02 ──────────────────────────────────────────
# stem -> param DECLARATION SITES (not params: StraitsLaneExpander's 2 sites expand to 16 in a
# loop, and a lint cannot count loop expansions honestly). Each entry is a band whose controls
# still need the per-band decision from the ruling: container-owned param, or store-backed.
# REMOVE an entry when its band reaches zero — the gate insists on that, so this list cannot rot.
UNCONVERTED = {
    "Sikit":                        1,
    # Colonnades and its Duo are 23-line subclasses of MicroTuningModule and declare nothing
    # themselves - these 2 sites are INHERITED from MicroTuning.hpp. Converting the base converts
    # all three at once (Sikit shares it), which is why they carry the same count.
    "Colonnades":                   2,
    "ColonnadesDuo":                2,
    # 5 -> 6 on 2026-12-08: Rodney authorised a q-mix row, so Junction covers all six of
    # Monsoon's big knobs rather than five. The gate's rule 2 (an unconverted band must not
    # drift upward) is deliberately overridden for this one entry, with his ruling recorded
    # here rather than the number quietly edited. It does not change Junction's conversion
    # job in kind — five attenuverters become six, one decision either way.
    # His reasoning: adding the row is the SMALLER change now, and these six sites come back
    # to the budget by DEPRECATING Junction rather than converting it. Causeway already does
    # REST/ACCENT/QMIX including mono (ch0 + the MONO_*_ATT trims); once it also carries
    # VARIATION, LEGATO and a mono NOTE VALUE, Junction is redundant. That is sequenced
    # macro -> east -> straits -> causeway, so it is some way off (ROADMAP_SEQUENCING.md §8).
    # Do NOT read this entry as a precedent that the list may grow: it is a deferral with a
    # named end state, not a conversion that was skipped.
    "MonsoonJunctionExpander":      6,
    "MonsoonRafflesExpander":       6,
    "MonsoonInterchangeExpander":   3,
    "MonsoonShophouseExpander":     4,
    "MonsoonShophouseMicro":        2,
    "StraitsLaneExpander":          2,    # 2 sites -> 16 params (MONO_MIRROR + 15 POLY in a loop)
    "MonsoonStraitsExpander":      11,
    "MonsoonCausewayPolyExpander":  9,
    "Intertropical":                1,
}


BASE_DECL = re.compile(r"\b(?:struct|class)\s+(\w+)\s*:\s*([^{;]+)\{", re.S)


def _strip(text):
    text = re.sub(r"//[^\n]*", "", text)
    return re.sub(r"/\*.*?\*/", "", text, flags=re.S)


def _find_base_file(base):
    """Where is `base` declared? Needed because a thin subclass inherits its params.

    Colonnades is 23 lines and declares no params; it is a subclass of MicroTuningModule, which
    declares them. Scanning only src/Colonnades.{hpp,cpp} reported it compliant while it inherits
    12 faders' worth of params - the same defect as a filter that only looks where it expects.
    """
    decl = re.compile(r"\b(?:struct|class)\s+" + re.escape(base) + r"\b\s*(?::|\{)")
    for root, _dirs, files in os.walk(os.path.join(REPO, "src")):
        for fn in files:
            if not fn.endswith((".hpp", ".cpp")):
                continue
            fp = os.path.join(root, fn)
            if decl.search(_strip(open(fp, encoding="utf-8", errors="replace").read())):
                return fp
    return None


def sources(stem, _depth=0):
    """This member's own files, PLUS the files declaring any base class it inherits from."""
    found = []
    for ext in (".hpp", ".cpp"):
        p = os.path.join(REPO, "src", stem + ext)
        if os.path.exists(p):
            found.append(p)
    if not found or _depth >= 2:
        return found
    # follow one or two levels of inheritance
    for fp in list(found):
        text = _strip(open(fp, encoding="utf-8", errors="replace").read())
        for cls, bases in BASE_DECL.findall(text):
            if cls != stem and not cls.startswith(stem):
                continue
            for base in re.findall(r"\b(?:public|private|protected)?\s*([A-Za-z_]\w*)", bases):
                if base in ("public", "private", "protected", "virtual") or base.startswith("rack"):
                    continue
                bf = _find_base_file(base)
                if bf and bf not in found:
                    found.append(bf)
                    # and the base's own .cpp/.hpp sibling
                    sib = bf[:-4] + (".cpp" if bf.endswith(".hpp") else ".hpp")
                    if os.path.exists(sib) and sib not in found:
                        found.append(sib)
    return found


def scan(paths):
    """Count param declaration sites and store-knob sites, ignoring comments."""
    params = knobs = 0
    for p in paths:
        text = _strip(open(p, encoding="utf-8", errors="replace").read())
        params += len(PARAM_DECL.findall(text))
        knobs += len(STORE_KNOB.findall(text))
    return params, knobs


def main():
    bad, notes, compliant, debt_sites = [], [], 0, 0

    seen = set()
    for stem, role, group in MEMBERS:
        if stem in seen:
            bad.append(f"{stem}: listed twice in MEMBERS")
        seen.add(stem)

        paths = sources(stem)
        if not paths:
            bad.append(f"{stem}: no src/{stem}.hpp or .cpp — MEMBERS has drifted from the tree "
                       f"(renamed? retired? then update this list and GROUP_PANEL_INVENTORY)")
            continue

        params, knobs = scan(paths)

        if role == "host":
            # A host keeps its params by design; nothing to assert. Listed so the table is a
            # complete picture of each group rather than only its problem cases.
            continue

        if role == "container":
            # Params allowed, but every one must be store-backed. Counting both shapes and
            # requiring them equal is what makes this a check rather than an exemption: a plain
            # configParam slipped in alongside store-backed ones shows up as a difference.
            text = "".join(open(x, encoding="utf-8", errors="replace").read() for x in paths)
            store_params = len(STORE_PARAM.findall(text))
            if params and store_params != params:
                bad.append(
                    f"{stem} ({group} container): {params} param site(s) but only {store_params} "
                    f"declared as configParam<StoreParamQuantity<...>>. A container's params are "
                    f"the group's AUTOMATION surface, not its storage — the value must stay in the "
                    f"store, or removing the container takes the setting with it.")
            elif params:
                compliant += 1
                notes.append(f"{stem} ({group}): {params} store-backed param(s) — the group's "
                             f"automation surface, values still in the store")
            continue

        recorded = UNCONVERTED.get(stem)
        if recorded is None:
            # Claimed compliant: must have NO params of its own.
            if params:
                bad.append(
                    f"{stem} ({group} band): declares {params} param site(s) of its own. A band's "
                    f"params cannot move into the container — patch restore keys them by module and "
                    f"index. Make the controls store-backed (bindStoreKnob / placeStoreKnob), or "
                    f"declare them on the CONTAINER up front per the 2026-12-02 ruling and add this "
                    f"band to UNCONVERTED with its count until that is done.")
            else:
                compliant += 1
                if knobs == 0:
                    # Not a fault: a jack-only band has no controls to bind. Worth saying, because
                    # "0 params" alone does not prove a band is store-backed — it may just be empty.
                    notes.append(f"{stem} ({group}): no params and no store knobs — jack-only band, "
                                 f"or its controls live elsewhere")
        else:
            debt_sites += params
            if params > recorded:
                bad.append(
                    f"{stem} ({group} band): {params} param site(s), was {recorded}. The conversion "
                    f"debt is growing — a band on its way OUT of Rack params should not gain more.")
            elif params == 0:
                bad.append(
                    f"{stem} ({group} band): now param-free — REMOVE it from UNCONVERTED so the debt "
                    f"list reflects the tree. (This is the good failure.)")
            elif params < recorded:
                bad.append(
                    f"{stem} ({group} band): {params} param site(s), was {recorded}. Progress — "
                    f"update UNCONVERTED to {params} so the gate keeps holding the new floor.")

    if bad:
        print("lint_deparam_store_law: FAIL")
        for b in bad:
            print("  - " + b)
        return 1

    for n in notes:
        print(f"     \033[2m{n}\033[0m")
    print(f"  \033[32m✓\033[0m  lint_deparam_store_law: {compliant} fold bands are param-free "
          f"(store-backed, re-hostable); {len(UNCONVERTED)} still to convert "
          f"({debt_sites} param sites of debt)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
