#!/usr/bin/env python3
"""
lint_store_axis_width.py — every editor store on the lane axis must be as wide as that axis.

WHY (CONCEPT_ODR_AUDIT.md CA13, fixed 2026-12-01): the lane axis went from 6 to 7 lanes with
the sands consolidation (STRAND_LEGATO = 6, NUM_STRANDS = 7, "was 6"). The loops that read and
write these stores were widened to 7 — correctly, and one of them even documents deleting its
old `l < POLY_LANES` arm as dead code. But Monsoon::editor.laneDir kept the 6-wide declaration
AND the `v*6 + lane` stride, and neither accessor bounds-checks the lane. So lane 6 (LEGATO)
resolved to `laneDir[(v+1)*6 + 0]` — the NEXT voice's lane-0 cell — and at v = 15 to
`laneDir[96]`, one element past a 96-float array.

Its neighbour in the same struct, eastOwns[112], IS 16 x 7. One array in the pair got the
migration and the other did not, which is why nothing caught it: every loop looked right and the
aliased read returned a plausible value.

WHAT THIS CHECKS. Two things, for every store in STORES below.

  1. WIDTH, from the declaration. A store declared per (voice, lane) must be
     kVoiceSlots * NUM_STRANDS * items long; a per-lane global must be NUM_STRANDS * items.
     This is the check that would have caught laneDir, and it does not depend on how any
     accessor spells its arithmetic.

  2. STRIDE, where an accessor spells it inline as `editor.ARRAY[v*N + lane]`. N must be
     NUM_STRANDS * items. An accessor that instead delegates to a named index function is
     resolved through INDIRECT below, so extracting the arithmetic into one place does not
     silently turn this check off — which is exactly what happened when laneDir's accessors
     moved to redDot::laneDir::index() and this lint stopped matching them.

The row CONVENTION is not checked and cannot be: whether row 0 means V1 or the poly bank is a
design decision, not an arithmetic one. CA13 settled it at row 0 = V1 for laneDir.

Run:  python3 test/lint_store_axis_width.py     (exit 0 = clean, 1 = a mismatch)
"""
import os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(*parts):
    return open(os.path.join(REPO, *parts), encoding="utf-8", errors="replace").read()


def const_from(path, name, default=None, seed=None):
    """Read an integer constant out of the source so this lint cannot drift from what it
    enforces. Resolves a constant defined in terms of others in the same file (kSize =
    kVoiceRows * kLanes), since insisting on a literal would push the headers back toward
    spelling the same number twice — the habit this lint exists to catch."""
    text = read(*path)
    # strip namespace qualifiers so dotModular::NUM_STRANDS resolves against `seed`
    text = re.sub(r"\b[A-Za-z_]\w*::", "", text)
    defs = dict(re.findall(r"constexpr\s+int\s+([A-Za-z_]\w*)\s*=\s*([^;]+);", text))
    env = dict(seed or {})   # constants defined in OTHER headers (NUM_STRANDS, kVoiceSlots)

    def resolve(n, seen=()):
        if n in env:
            return env[n]
        if n not in defs or n in seen:
            return None
        expr = re.sub(r"//.*|/\*.*?\*/", "", defs[n]).strip()
        # strip a trailing cast-ish qualifier and any identifier we can resolve
        for ident in sorted(set(re.findall(r"[A-Za-z_]\w*", expr)), key=len, reverse=True):
            if ident in ("int", "constexpr"):
                expr = re.sub(r"\b" + ident + r"\b", "", expr)
                continue
            sub = resolve(ident, seen + (n,))
            if sub is None:
                return None
            expr = re.sub(r"\b" + ident + r"\b", str(sub), expr)
        if not re.fullmatch(r"[\d\s()+\-*/]+", expr):
            return None
        try:
            env[n] = int(eval(expr, {"__builtins__": {}}, {}))  # digits and + - * / ( ) only
        except Exception:
            return None
        return env[n]

    got = resolve(name)
    if got is None:
        m = re.search(re.escape(name) + r"\s*=\s*(\d+)", text)
        got = int(m.group(1)) if m else None
    if got is None:
        if default is not None:
            return default
        print(f"lint_store_axis_width: cannot read {name} from {os.path.join(*path)}")
        sys.exit(1)
    return got


# ── The stores. (array, has_voice_axis, items_per_lane) ──────────────────────────────
# items_per_lane > 1 means the lane cell holds a small tuple (LOR banks, atten columns, taps).
# ADD AN ENTRY whenever a new per-lane editor store appears — an unlisted store is unchecked,
# which is how laneDir survived a lint that only knew about two arrays.
STORES = [
    # per (voice, lane)
    ("laneDir",                 True,  1),
    ("eastOwns",                True,  1),
    ("spread",                  True,  1),
    ("macroTap",                True,  2),
    ("lorBase",                 True,  3),
    ("macroSend",               True,  4),
    ("macroAtten",              True,  4),
    # per lane only (the global / mono row)
    ("globalDir",               False, 1),
    ("globalSpread",            False, 1),
    ("monoOwner",               False, 1),
    ("spreadApplyOnModeChange", False, 1),
    ("spreadDefault",           False, 2),
    ("globalTap",               False, 2),
    ("globalLor",               False, 3),
    ("globalAtten",             False, 4),
    ("monoAtten",               False, 4),
]

# Stores whose accessors delegate their index math to a named constexpr instead of spelling
# `v*N + lane` inline: array -> (header, lanes-constant, size-constant).
INDIRECT = {
    "laneDir": (("src", "dsp", "LaneDirIndex.hpp"), "kLanes", "kSize"),
}


def main():
    LANES = const_from(("src", "dsp", "LaneMapping.hpp"), "NUM_STRANDS")
    SLOTS = const_from(("src", "dsp", "VoiceResolver.hpp"), "kVoiceSlots", default=16)
    src = read("src", "Monsoon.hpp")
    # Comments mention retired arrays by name ("the old float macroOwn[112]"). Strip them, or a
    # store that no longer exists reads as declared — and a live one could read as the wrong
    # width off a sentence describing its history.
    src = re.sub(r"//[^\n]*", "", src)
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    bad, checked = [], 0

    for array, has_voice, items in STORES:
        want_len = (SLOTS if has_voice else 1) * LANES * items

        # ── 1. width, from the declaration ──────────────────────────────────────────
        decl = re.search(r"\b(?:float|bool|int)\s+" + array + r"\s*\[\s*([^\]]+?)\s*\]", src)
        if not decl:
            bad.append(f"{array}: no declaration found in src/Monsoon.hpp — "
                       f"update this lint if the store moved or was retired")
            continue
        raw = decl.group(1).strip()

        if raw.isdigit():
            length = int(raw)
        elif array in INDIRECT:
            path, lanes_name, size_name = INDIRECT[array]
            seed = {"NUM_STRANDS": LANES, "kVoiceSlots": SLOTS}
            length = const_from(path, size_name, seed=seed)
            dlanes = const_from(path, lanes_name, seed=seed)
            if dlanes != LANES:
                bad.append(f"{array}: {os.path.join(*path)} says {lanes_name} = {dlanes}, "
                           f"but NUM_STRANDS is {LANES} — the store's own axis has drifted")
        else:
            bad.append(f"{array}: declared length '{raw}' is not a literal and the store is not "
                       f"listed in INDIRECT — add it so the width stays checked")
            continue

        if length != want_len:
            shape = (f"{SLOTS} x {LANES}" if has_voice else f"{LANES}")
            if items > 1:
                shape += f" x {items}"
            bad.append(f"{array}: declared [{length}] but the lane axis implies "
                       f"{shape} = {want_len}")

        # ── 2. stride, where an accessor spells it inline ───────────────────────────
        # Accept both index spellings in use. Matching only the first is how this lint stopped
        # checking three of these stores without saying so.
        V = r"(?:v|slot|voiceSlot)"
        # form A: editor.ARRAY[v*N + <anything>]       -> N must be LANES * items
        # Covers [v*7 + lane], [slot*21 + bank*3 + c] and [v*28 + laneCol] alike: whatever the
        # inner terms are called, the PER-VOICE stride is the lane axis times the items per lane.
        flat = set((int(n), 1) for n in re.findall(
            r"editor\." + array + r"\s*\[\s*" + V + r"\s*\*\s*(\d+)\s*\+", src))
        # form B: editor.ARRAY[(v*N + lane)*M + item]  -> N must be LANES, M must be items
        nest = set((int(n), int(mm)) for n, mm in re.findall(
            r"editor\." + array + r"\s*\[\s*\(\s*" + V + r"\s*\*\s*(\d+)\s*\+\s*lane\s*\)"
            r"\s*\*\s*(\d+)", src))
        for n, mm in nest:
            if mm != items:
                bad.append(f"{array}: indexed with {mm} items per lane, but this lint expects "
                           f"{items}. Update STORES or the accessor")
        strides = set(n * mm for n, mm in (flat | nest))
        if len(strides) > 1:
            bad.append(f"{array}: more than one stride in use {sorted(strides)} — "
                       f"the index math must live in one place")
        elif strides:
            stride = strides.pop()
            if stride != LANES * items:
                bad.append(
                    f"{array}: stride is v*{stride} but its lane argument ranges over "
                    f"{LANES} lanes (NUM_STRANDS) x {items} per lane. lane {LANES - 1} resolves "
                    f"to [(v+1)*{stride}], the NEXT voice's lane-0 cell, and at v={SLOTS - 1} "
                    f"to [{(SLOTS - 1) * stride + LANES * items - 1}] — past the array. "
                    f"Widen the store to {SLOTS} x {LANES} and migrate the persisted copy.")
        elif array not in INDIRECT and has_voice:
            bad.append(f"{array}: no `editor.{array}[v*N + ...]` accessor found and it is not "
                       f"listed in INDIRECT — the stride is unchecked")
        checked += 1

    if bad:
        print("lint_store_axis_width: FAIL")
        for b in bad:
            print("  - " + b)
        return 1
    print(f"  \033[32m✓\033[0m  lint_store_axis_width: {checked} lane-axis editor stores "
          f"are {LANES}-wide ({SLOTS} x {LANES} where per-voice)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
