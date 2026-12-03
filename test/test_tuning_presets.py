#!/usr/bin/env python3
"""Gate on every shipped .dmtune under presets/.

Four kinds of check, and they are not equally strong -- worth being clear
about, because a check that cannot fail for the reason it claims is worse than
no check.

1. STRUCTURE, every file in the tree, the maqam set included. What the loader in
   src/tuning/TuningPreset.hpp will accept: the format tag, version 2, a degree
   count within MAXN (read off that header, not hardcoded here), cents and
   enabled arrays the right length, degree 0 at exactly 0 cents, degrees strictly
   ascending and all inside the octave. A file that fails this would load wrong
   or be rejected in Rack.

2. AN INDEPENDENT ORACLE, for the computed families. The generator builds the
   historical temperaments from a vector of twelve fifth sizes and the just
   scales from frequency ratios. The cents pinned below come from the Scala
   scale archive's published files instead -- a different route to the same
   numbers, by people who are not us. The generator never reads them. So if
   someone changes which fifths carry the comma, or mistypes a ratio, this
   fails. EDO is checked against the arithmetic directly.

3. A TRANSCRIPTION CHECK, for gamelan and radif. Those cents ARE copied data
   (instrument measurements, and one published table), so pinning the same
   numbers here proves only that nobody has edited the preset files since --
   NOT that the source is right. It is a guard against drift, not an oracle.
   Said plainly so a later reader does not mistake it for more than it is.

4. PINNED FINDINGS. Some shipped files say things no load path acts on, and two
   pairs load to the same state. Rather than drop those checks to keep the suite
   green, or edit someone's curated maqam set on a guess, the known cases are
   listed in KNOWN_NO_OP and KNOWN_SAME_STATE with the code evidence for each.
   The gate is that the findings match that list exactly -- so a NEW no-op or a
   new duplicate fails, and the existing ones stay visible with their reasons
   instead of being quietly normal. Same shape as KNOWN_UNANCHORED in
   test_band_content_measure.py. Resolving them changes how shipped presets load
   in Rack, so they are Rodney's call, not this test's.

Run: python3 test/test_tuning_presets.py
"""
from __future__ import annotations

import json
import math
import re
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PRESETS = REPO / "presets"
HEADER = REPO / "src" / "tuning" / "TuningPreset.hpp"
GENERATOR = REPO / "panel_src" / "gen_tuning_presets.py"

CENT_TOL = 0.002        # the archive's files round to 3-5 decimals
fails: list[str] = []


def fail(msg: str) -> None:
    fails.append(msg)


# ── MAXN comes from the C++ header, so raising it there raises it here ────────
def read_maxn() -> int:
    m = re.search(r"static\s+constexpr\s+int\s+MAXN\s*=\s*(\d+)\s*;",
                  HEADER.read_text(encoding="utf-8", errors="replace"))
    if not m:
        raise SystemExit(f"could not read TuningPreset::MAXN from {HEADER}")
    return int(m.group(1))


MAXN = read_maxn()


# ── 1. structure, every file ──────────────────────────────────────────────────
def check_structure(path: Path) -> dict | None:
    rel = path.relative_to(REPO)
    try:
        body = json.loads(path.read_text(encoding="utf-8"))
    except Exception as exc:                       # noqa: BLE001 - report, don't raise
        fail(f"{rel}: does not parse as JSON: {exc}")
        return None

    if body.get("format") != "dotmodular.tuning":
        fail(f"{rel}: format tag is {body.get('format')!r}, not 'dotmodular.tuning' "
             "-- the loader rejects this")
        return None
    if body.get("version") != 2:
        fail(f"{rel}: version is {body.get('version')!r}; every shipped preset is v2")

    n = body.get("n")
    if not isinstance(n, int) or not 1 <= n <= MAXN:
        fail(f"{rel}: n is {n!r}; the loader accepts 1..{MAXN} (TuningPreset::MAXN)")
        return None

    cents = body.get("cents")
    if not isinstance(cents, list) or len(cents) != n:
        fail(f"{rel}: cents has {len(cents) if isinstance(cents, list) else '?'} "
             f"entries, n says {n}")
        return None
    enabled = body.get("enabled")
    if not isinstance(enabled, list) or len(enabled) != n:
        fail(f"{rel}: enabled has {len(enabled) if isinstance(enabled, list) else '?'} "
             f"entries, n says {n}")
        return None

    if abs(float(cents[0])) > 1e-9:
        fail(f"{rel}: degree 0 is {cents[0]} cents; the root is locked at 0 "
             "(the Scalar rule in MicroTuning.hpp)")
    for i in range(1, n):
        if float(cents[i]) <= float(cents[i - 1]):
            fail(f"{rel}: degree {i} ({cents[i]}) does not rise above degree "
                 f"{i-1} ({cents[i-1]})")
            break
    if float(cents[-1]) >= 1200.0:
        fail(f"{rel}: top degree is {cents[-1]} cents, at or past the octave; "
             "the cents params run 0..1200 and the octave is degree 0 again")
    for i, c in enumerate(cents):
        if not isinstance(c, (int, float)) or c < 0.0:
            fail(f"{rel}: degree {i} is {c!r}; cents must be a number >= 0")
            break

    if not any(bool(e) for e in enabled):
        fail(f"{rel}: every degree is disabled, so the scale is empty")

    if not str(body.get("name", "")).strip():
        fail(f"{rel}: no name, so it loads into Colonnades with a blank label")
    if not str(body.get("notes", "")).strip():
        fail(f"{rel}: no notes. Every preset says where its numbers came from")

    return body


# ── pinned findings: claims in a file that no load path acts on ──────────────
# Checked against the code, not guessed:
#   * transposable is read in exactly two places, MonsoonWidget.cpp:1465 and
#     MonsoonShophouseExpander.cpp:359, and BOTH accept only n == 12. The
#     Colonnades/Duo path (MicroTuning.cpp:655-671) never reads it. So on a file
#     with n != 12 the flag changes nothing anywhere.
#   * enabled[0] is honoured by those same two n == 12 paths, but the
#     Colonnades/Duo path forces it: MicroTuning.cpp:668 is
#     `mod->enabledState[i] = (i == 0) ? true : p.enabled[i];`. So a file with
#     n != 12 that excludes degree 0 gets degree 0 put back in.
def find_no_ops(bodies: dict[str, dict]) -> dict[str, str]:
    found: dict[str, str] = {}
    for rel, body in sorted(bodies.items()):
        n = body["n"]
        if body.get("transposable") and n != 12:
            found[f"{rel}:transposable"] = (
                f"transposable on an n={n} file; only the two n==12 load paths "
                "read that flag")
        if n != 12 and not bool(body["enabled"][0]):
            found[f"{rel}:enabled[0]"] = (
                f"degree 0 excluded on an n={n} file; MicroTuning.cpp:668 forces "
                "it back in, so the exclusion is discarded")
    return found


KNOWN_NO_OP = {
    # The eight 24-EDO maqam masks. A mask over an EQUAL division really does
    # rotate cleanly, so the flag is not musically wrong -- Colonnades/Duo just
    # does not read it. Either teach that path to honour it for equal divisions,
    # or drop the flag from these files.
    "maqam/Maqam_Ajam_24EDO.dmtune:transposable",
    "maqam/Maqam_Bayati_24EDO.dmtune:transposable",
    "maqam/Maqam_Hijaz_24EDO.dmtune:transposable",
    "maqam/Maqam_Kurd_24EDO.dmtune:transposable",
    "maqam/Maqam_Nahawand_24EDO.dmtune:transposable",
    "maqam/Maqam_Rast_24EDO.dmtune:transposable",
    "maqam/Maqam_Saba_24EDO.dmtune:transposable",
    "maqam/Maqam_Sikah_24EDO.dmtune:transposable",
    # Three of the twelve jins masks sit over the shared Rast 15-pitch tuning
    # with a tonic that is not that tuning's 1/1, so they correctly exclude
    # degree 0 (C). Loading them into Colonnades adds C to the jins anyway.
    # This one has an audible consequence: switching jins to perform intiqal is
    # what the maqam set is for.
    "maqam/Jins_Hijazkar_G.dmtune:enabled[0]",
    "maqam/Jins_Saba_G.dmtune:enabled[0]",
    "maqam/Jins_Sikah_Ehf.dmtune:enabled[0]",
}


# ── 2. the independent oracle, for the computed families ─────────────────────
def cents_of(num: float, den: float = 1.0) -> float:
    return 1200.0 * math.log2(num / den)


# Scala scale archive (Manuel Op de Coul, Huygens-Fokker Foundation), files
# pyth_12.scl, meanquar.scl, werck3.scl, kirnberger3.scl and vallotti.scl. Where
# that archive gives a ratio we keep the ratio here, so the comparison is against
# the published definition rather than against a rounded decimal.
R = cents_of
ORACLE_HISTORICAL = {
    "historical/Hist_Pythagorean.dmtune": [
        0.0, R(2187, 2048), R(9, 8), R(32, 27), R(81, 64), R(4, 3),
        R(729, 512), R(3, 2), R(6561, 4096), R(27, 16), R(16, 9), R(243, 128)],
    "historical/Hist_Meantone_Quarter.dmtune": [
        0.0, 76.04900, 193.15686, 310.26471, 386.31371, 503.42157,
        579.47057, 696.57843, 772.62743, 889.73529, 1006.84314, 1082.89214],
    "historical/Hist_Werckmeister_III.dmtune": [
        0.0, R(256, 243), 192.18000, R(32, 27), 390.22500, R(4, 3),
        R(1024, 729), 696.09000, R(128, 81), 888.26999, R(16, 9), 1092.18000],
    "historical/Hist_Kirnberger_III.dmtune": [
        0.0, R(135, 128), 193.15686, R(32, 27), R(5, 4), R(4, 3),
        R(45, 32), 696.57843, R(405, 256), 889.73529, R(16, 9), R(15, 8)],
    "historical/Hist_Vallotti.dmtune": [
        0.0, 94.135, 196.090, 298.045, 392.180, 501.955,
        592.180, 698.045, 796.090, 894.135, 1000.000, 1090.225],
}

# Same archive: duodene.scl, fokker_12.scl, indian.scl, ptolemy.scl. The two
# harmonic-series files have no archive counterpart; they are checked against
# their own definition below instead.
ORACLE_JUST = {
    "just/JI_Duodene_5limit.dmtune": [
        (1, 1), (16, 15), (9, 8), (6, 5), (5, 4), (4, 3),
        (45, 32), (3, 2), (8, 5), (5, 3), (9, 5), (15, 8)],
    "just/JI_Fokker_7limit.dmtune": [
        (1, 1), (15, 14), (9, 8), (7, 6), (5, 4), (4, 3),
        (45, 32), (3, 2), (45, 28), (5, 3), (7, 4), (15, 8)],
    "just/JI_Sruti_22.dmtune": [
        (1, 1), (256, 243), (16, 15), (10, 9), (9, 8), (32, 27), (6, 5),
        (5, 4), (81, 64), (4, 3), (27, 20), (45, 32), (729, 512),
        (3, 2), (128, 81), (8, 5), (5, 3), (27, 16), (16, 9), (9, 5),
        (15, 8), (243, 128)],
    "just/JI_Ptolemy_Diatonic.dmtune": [
        (1, 1), (9, 8), (5, 4), (4, 3), (3, 2), (5, 3), (15, 8)],
}


def compare(rel: str, got: list[float], want: list[float], why: str) -> None:
    if len(got) != len(want):
        fail(f"{rel}: {len(got)} degrees, {why} says {len(want)}")
        return
    worst_i, worst = -1, 0.0
    for i, (a, b) in enumerate(zip(got, want)):
        d = abs(float(a) - b)
        if d > worst:
            worst_i, worst = i, d
    if worst > CENT_TOL:
        fail(f"{rel}: degree {worst_i} is {got[worst_i]} cents, {why} says "
             f"{want[worst_i]:.5f} -- off by {worst:.5f} cents "
             f"(tolerance {CENT_TOL})")


def check_computed(bodies: dict[str, dict]) -> None:
    # EDO: straight arithmetic, no table involved
    seen_edo = 0
    for rel, body in bodies.items():
        if not rel.startswith("edo/"):
            continue
        seen_edo += 1
        n = body["n"]
        m = re.fullmatch(r"edo/EDO_(\d+)\.dmtune", rel)
        if not m:
            fail(f"{rel}: not named EDO_<n>.dmtune")
            continue
        if int(m.group(1)) != n:
            fail(f"{rel}: filename says {int(m.group(1))} divisions, n says {n}")
            continue
        compare(rel, body["cents"], [i * 1200.0 / n for i in range(n)],
                f"{n} equal divisions of the octave")
    if seen_edo == 0:
        fail("no EDO presets found at all under presets/edo/")

    for rel, want in ORACLE_HISTORICAL.items():
        if rel not in bodies:
            fail(f"presets/{rel}: missing")
            continue
        compare(rel, bodies[rel]["cents"], want, "the Scala archive's published cents")

    for rel, ratios in ORACLE_JUST.items():
        if rel not in bodies:
            fail(f"presets/{rel}: missing")
            continue
        compare(rel, bodies[rel]["cents"], [cents_of(a, b) for a, b in ratios],
                "the Scala archive's published ratios")

    # The harmonic-series pair: i/8 up, 16/i down. Their own definition is the check.
    for rel, want in (
        ("just/JI_Harmonic_8_16.dmtune", [cents_of(i, 8) for i in range(8, 16)]),
        ("just/JI_Subharmonic_8_16.dmtune", [cents_of(16, i) for i in range(16, 8, -1)]),
    ):
        if rel not in bodies:
            fail(f"presets/{rel}: missing")
            continue
        compare(rel, bodies[rel]["cents"], want, "the harmonic series itself")


# ── 3. transcription check, gamelan and radif ────────────────────────────────
# NOT an oracle. These numbers are copied data, so this only catches a preset
# file being edited away from its source. See the module docstring.
PINNED_COPIED = {
    "gamelan/Gamelan_Degung_Bandung.dmtune": [0.0, 96.854, 380.809, 692.771, 799.892],
    "gamelan/Gamelan_Degung_Sumedang.dmtune": [0.0, 134.970, 351.656, 705.665, 847.882],
    "gamelan/Gamelan_Degung_Kasepuhan.dmtune": [0.0, 146.014, 344.257, 645.650, 800.653],
    "gamelan/Gamelan_Degung_Kanoman.dmtune": [0.0, 143.544, 337.081, 685.699, 861.558],
    "gamelan/Gamelan_Degung_Kacherbonan.dmtune": [0.0, 75.542, 228.123, 644.104, 773.602],
    "gamelan/Gamelan_Slendro_Ellis.dmtune": [0.0, 228.0, 484.0, 728.0, 960.0],
    "gamelan/Gamelan_Slendro_Tanggerang.dmtune": [0.0, 231.940, 471.802, 717.208, 939.247],
    "gamelan/Gamelan_Slendro_KodokNgorek.dmtune": [0.0, 227.965, 449.275, 697.675, 952.259],
    "gamelan/Gamelan_Slendro_Kuta.dmtune": [0.0, 204.961, 476.627, 736.300, 1004.936],
    "gamelan/Gamelan_Slendro_Singaraja.dmtune": [0.0, 261.110, 465.020, 698.597, 991.681],
    "gamelan/Gamelan_Miring_Bajanegara.dmtune": [0.0, 279.363, 531.624, 777.408, 1039.179],
    "gamelan/Gamelan_Pelog_SaihPitu_Ksatria.dmtune": [0.0, 153.0, 315.0, 552.0, 706.0, 848.0, 1058.0],
    "gamelan/Gamelan_Pelog_Gambang_BatuLulan.dmtune": [0.0, 150.0, 321.0, 483.0, 685.0, 838.0, 1003.0],
    "gamelan/Gamelan_Pelog_Padangtegal.dmtune": [0.0, 152.0, 326.0, 692.0, 825.0],
    "radif/Radif_Shur_Nava.dmtune": [0.0, 149.0, 300.0, 500.0, 702.0, 783.0, 985.0],
    "radif/Radif_Segah.dmtune": [0.0, 198.0, 352.0, 495.0, 707.0, 826.0, 1013.0],
    "radif/Radif_Chahargah.dmtune": [0.0, 134.0, 397.0, 497.0, 634.0, 888.0, 994.0],
    "radif/Radif_Homayun.dmtune": [0.0, 100.0, 398.0, 502.0, 715.0, 800.0, 990.0],
    "radif/Radif_Mahur_RastPanjgah.dmtune": [0.0, 208.0, 397.0, 497.0, 702.0, 891.0, 994.0],
}


def check_copied(bodies: dict[str, dict]) -> None:
    for rel, want in PINNED_COPIED.items():
        if rel not in bodies:
            fail(f"presets/{rel}: missing")
            continue
        compare(rel, bodies[rel]["cents"], want, "its source (transcription pin)")


# ── the sourced families must say where their numbers came from ──────────────
CREDIT_REQUIRED = {
    "maqam/": "Abu Shumays",
    "gamelan/": "Scala scale archive",
    "radif/": "Farhat",
}


def check_credit(bodies: dict[str, dict]) -> None:
    for rel, body in bodies.items():
        for prefix, needle in CREDIT_REQUIRED.items():
            if rel.startswith(prefix) and needle not in str(body.get("notes", "")):
                fail(f"{rel}: notes do not credit {needle!r}. Borrowed cent values "
                     "name their source in the file itself, not only in a README")


# ── no family may vanish, and no two presets may be the same scale ───────────
MIN_PER_FAMILY = {"edo": 20, "historical": 5, "just": 6,
                  "gamelan": 14, "radif": 5, "maqam": 23}


def check_inventory(bodies: dict[str, dict]) -> None:
    counts: dict[str, int] = {}
    for rel in bodies:
        counts[rel.split("/")[0]] = counts.get(rel.split("/")[0], 0) + 1
    for fam, least in MIN_PER_FAMILY.items():
        got = counts.get(fam, 0)
        if got < least:
            fail(f"presets/{fam}/ has {got} preset(s), expected at least {least}")


# ── pinned findings: files that load to the same state ───────────────────────
# A shared tuning carrying different masks is the maqam set's whole design. Two
# files with the same cents AND the same mask are a different matter: whichever
# one a user picks, Rack ends up in the same state, so one of them is telling
# them something the preset cannot deliver.
KNOWN_SAME_STATE = {
    # Byte-for-byte the same scale; the only differences are the name and a
    # transposable flag nothing reads at n=24. One of the two is redundant.
    ("maqam/Maqam_Rast_24EDO.dmtune", "maqam/Rast_24EDO.dmtune"):
        "Rast_24EDO duplicates Maqam_Rast_24EDO (same cents, same mask)",
    # Not a typo -- Sikah on E-half-flat draws on exactly Rast on C's pitches,
    # starting from its third degree. An ABSOLUTE mask has no way to say which
    # degree is the tonic, so the two load identically. Only a root-relative
    # mask could separate them, and transposable is not read at n=24 (above).
    ("maqam/Maqam_Rast_24EDO.dmtune", "maqam/Maqam_Sikah_24EDO.dmtune"):
        "Sikah on E1/2b is Rast on C's pitch set from its 3rd degree; an "
        "absolute mask cannot name the tonic",
    ("maqam/Maqam_Sikah_24EDO.dmtune", "maqam/Rast_24EDO.dmtune"):
        "same pair as above, via the redundant Rast_24EDO file",
}


def find_same_state(bodies: dict[str, dict]) -> set[tuple[str, ...]]:
    by_scale: dict[tuple, list[str]] = {}
    for rel, body in bodies.items():
        key = tuple(round(float(c), 3) for c in body["cents"]) + \
              tuple(bool(e) for e in body["enabled"])
        by_scale.setdefault(key, []).append(rel)
    pairs: set[tuple[str, ...]] = set()
    for rels in by_scale.values():
        rels = sorted(rels)
        for i in range(len(rels)):
            for j in range(i + 1, len(rels)):
                # Across families this is deliberate: presets/maqam/ documents
                # _24EDO_full as the grid its masks sit over, and presets/edo/
                # ships the same 24 quarter-tones as a member of the EDO set.
                # The rule is "no two choices in one menu do the same thing".
                if rels[i].split("/")[0] == rels[j].split("/")[0]:
                    pairs.add((rels[i], rels[j]))
    return pairs


def check_findings(bodies: dict[str, dict]) -> dict[str, str]:
    no_ops = find_no_ops(bodies)
    for key in sorted(set(no_ops) - KNOWN_NO_OP):
        fail(f"a preset says something no load path acts on: {key} -- {no_ops[key]}. "
             "Fix the file or the load path; if it is deliberate, add it to "
             "KNOWN_NO_OP with the reason")
    for key in sorted(KNOWN_NO_OP - set(no_ops)):
        fail(f"KNOWN_NO_OP lists {key}, but it is no longer a no-op. "
             "Drop the entry")

    same = find_same_state(bodies)
    for pair in sorted(same - set(KNOWN_SAME_STATE)):
        fail(f"{pair[0]} and {pair[1]} load to the same state (same cents, same "
             "mask), so one of them cannot deliver what its name says. Change "
             "one, delete one, or add the pair to KNOWN_SAME_STATE with the reason")
    for pair in sorted(set(KNOWN_SAME_STATE) - same):
        fail(f"KNOWN_SAME_STATE lists {pair[0]} and {pair[1]}, but they no longer "
             "load to the same state. Drop the entry")
    return no_ops


# ── the generator and the files on disk must agree ───────────────────────────
def check_generator() -> None:
    if not GENERATOR.exists():
        fail(f"{GENERATOR.relative_to(REPO)} is missing, so the generated families "
             "cannot be regenerated")
        return
    r = subprocess.run([sys.executable, "-I", str(GENERATOR), "--check"],
                       cwd=REPO, capture_output=True, text=True)
    if r.returncode != 0:
        fail("the generated presets disagree with panel_src/gen_tuning_presets.py:\n"
             + (r.stdout or r.stderr).strip())


# ── main ─────────────────────────────────────────────────────────────────────
def main() -> int:
    paths = sorted(PRESETS.rglob("*.dmtune"))
    if not paths:
        print(f"FAIL: no .dmtune files under {PRESETS}")
        return 1

    bodies: dict[str, dict] = {}
    for p in paths:
        body = check_structure(p)
        if body is not None:
            bodies[p.relative_to(PRESETS).as_posix()] = body

    check_computed(bodies)
    check_copied(bodies)
    check_credit(bodies)
    check_inventory(bodies)
    no_ops = check_findings(bodies)
    check_generator()

    fams: dict[str, int] = {}
    for rel in bodies:
        fams[rel.split("/")[0]] = fams.get(rel.split("/")[0], 0) + 1

    if fails:
        print(f"FAIL: {len(fails)} problem(s) across {len(paths)} .dmtune file(s)")
        for f in fails:
            print(f"  - {f}")
        return 1

    print(f"PASS: {len(paths)} .dmtune preset(s), MAXN={MAXN} "
          f"({', '.join(f'{k} {v}' for k, v in sorted(fams.items()))})")
    print("  structure checked on every file; EDO against the arithmetic; "
          "historical + just against the Scala archive; gamelan + radif pinned "
          "to their transcriptions; generator re-run and compared")
    print(f"  {len(no_ops)} pinned no-op(s) and {len(KNOWN_SAME_STATE)} pinned "
          "same-state pair(s) -- all in the maqam set, all open questions for "
          "Rodney, none of them regressions:")
    for key in sorted(KNOWN_NO_OP):
        print(f"    no-op       {key}")
    for a, b in sorted(KNOWN_SAME_STATE):
        print(f"    same state  {a} == {b}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
