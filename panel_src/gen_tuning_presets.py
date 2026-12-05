#!/usr/bin/env python3
"""Generate the .dmtune tuning preset families under presets/.

Four families, split by where their numbers come from:

  COMPUTED FROM A DEFINITION — nothing borrowed, nothing to credit.
    presets/edo/          EDO 5..24, cents[i] = i * 1200 / n.
    presets/historical/   European historical temperaments, each one a vector of
                          twelve fifth sizes around the circle of fifths. The cents
                          fall out of the chain; no table is copied.
    presets/just/         Just intonation, each degree a frequency ratio.

  MEASURED OR PUBLISHED — the numbers are someone else's work and are credited
  in the file's own notes field, the way the maqam set credits Abu Shumays.
    presets/gamelan/      Instrument measurements, via the Scala scale archive.
    presets/radif/        Dastgah scale steps from one published table.

Run from the repo root:   python3 panel_src/gen_tuning_presets.py
Add --check to compare what would be written against what is on disk and write
nothing (what CI wants: the files and the generator cannot drift apart).

The degree ceiling is TuningPreset::MAXN in src/tuning/TuningPreset.hpp, read off
that header rather than hardcoded here, so raising it there raises it here.
"""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
from fractions import Fraction
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PRESETS = REPO / "presets"
HEADER = REPO / "src" / "tuning" / "TuningPreset.hpp"


# ── the degree ceiling, read off the C++ header ───────────────────────────────
def read_maxn(header: Path = HEADER) -> int:
    """MAXN from TuningPreset.hpp. Raising the ceiling there raises it here."""
    text = header.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"static\s+constexpr\s+int\s+MAXN\s*=\s*(\d+)\s*;", text)
    if not m:
        raise RuntimeError(f"could not read MAXN from {header}")
    return int(m.group(1))


# ── cents helpers ─────────────────────────────────────────────────────────────
def cents_of(ratio) -> float:
    """Cents of a frequency ratio. Accepts a Fraction, an int, or a float."""
    return 1200.0 * math.log2(float(ratio))


PURE_FIFTH = cents_of(Fraction(3, 2))                 # 701.955
PYTH_COMMA = 12.0 * PURE_FIFTH - 8400.0               #  23.460
SYNT_COMMA = cents_of(Fraction(81, 80))               #  21.506
SCHISMA = PYTH_COMMA - SYNT_COMMA                     #   1.954

# One chain of twelve fifths, the usual 12-note cut: Eb at one end, G# at the
# other, so the unusable fifth (the "wolf") falls on G#->Eb. Every temperament
# below is a vector of twelve fifth sizes in THIS order.
FIFTH_CHAIN = ["Eb", "Bb", "F", "C", "G", "D", "A", "E", "B", "F#", "C#", "G#"]
SEMITONE = {"C": 0, "C#": 1, "D": 2, "Eb": 3, "E": 4, "F": 5,
            "F#": 6, "G": 7, "G#": 8, "A": 9, "Bb": 10, "B": 11}


def from_fifth_chain(sizes: list[float]) -> list[float]:
    """Twelve fifth sizes in FIFTH_CHAIN order -> twelve cents relative to C.

    The twelve fifths span seven octaves, so they must sum to 8400 cents; a
    vector that does not is a definition error, not a tuning.
    """
    if len(sizes) != 12:
        raise ValueError(f"need 12 fifth sizes, got {len(sizes)}")
    off = sum(sizes) - 8400.0
    if abs(off) > 1e-6:
        raise ValueError(f"the circle of fifths does not close: off by {off:+.6f} cents")
    walk, pos = {}, 0.0
    for i, note in enumerate(FIFTH_CHAIN):
        walk[note] = pos
        pos += sizes[i]
    base = walk["C"]
    pitches = sorted(((walk[n] - base) % 1200.0, n) for n in FIFTH_CHAIN)
    pitches.sort(key=lambda t: SEMITONE[t[1]])
    cents = [c for c, _ in pitches]
    if abs(cents[0]) > 1e-9:
        raise ValueError(f"degree 0 must be the 1/1: got {cents[0]}")
    return cents


def narrowed(by: dict[str, float], wolf: str | None = None) -> list[float]:
    """Pure fifths except the ones named in `by`, each narrowed by that many cents.

    `by` is keyed by the note the fifth STARTS on. When `wolf` is given, that
    fifth takes whatever the circle still needs to close -- that is what a wolf
    fifth is. Without it, the sizes must already close on their own.
    """
    sizes = [PURE_FIFTH] * 12
    for note, amount in by.items():
        sizes[FIFTH_CHAIN.index(note)] = PURE_FIFTH - amount
    if wolf is not None:
        w = FIFTH_CHAIN.index(wolf)
        sizes[w] = 0.0
        sizes[w] = 8400.0 - sum(sizes)
    return sizes


def all_fifths(size: float, wolf: str) -> list[float]:
    """Every fifth the same size, with one wolf closing the circle."""
    sizes = [size] * 12
    w = FIFTH_CHAIN.index(wolf)
    sizes[w] = 0.0
    sizes[w] = 8400.0 - sum(sizes)
    return sizes


def from_ratios(ratios: list[Fraction]) -> list[float]:
    """Frequency ratios (1/1 first, no 2/1 at the end) -> cents."""
    if ratios[0] != 1:
        raise ValueError(f"the first ratio must be 1/1, got {ratios[0]}")
    return [cents_of(x) for x in ratios]


def edo(n: int) -> list[float]:
    """n equal divisions of the octave."""
    return [i * 1200.0 / n for i in range(n)]


# ── the .dmtune writer ────────────────────────────────────────────────────────
ATTRIB_NONE = ""   # a computed family has nothing to credit


def dmtune(cents: list[float], name: str, notes: str) -> dict:
    """A v2 .dmtune body. These are TUNINGS, so every degree is in the scale and
    neither scaleOnly nor transposable applies (a cents-carrying file never
    transposes -- see TuningPreset.hpp)."""
    maxn = read_maxn()
    n = len(cents)
    if not 1 <= n <= maxn:
        raise ValueError(f"{name}: {n} degrees, but TuningPreset::MAXN is {maxn}")
    if abs(cents[0]) > 1e-9:
        raise ValueError(f"{name}: degree 0 must be 0 cents, got {cents[0]}")
    for i in range(1, n):
        if cents[i] <= cents[i - 1]:
            raise ValueError(f"{name}: degrees must ascend; {cents[i-1]} then {cents[i]}")
    if cents[-1] >= 1200.0:
        raise ValueError(f"{name}: degree {n-1} is {cents[-1]}, at or past the octave")
    return {
        "format": "dotmodular.tuning",
        "version": 2,
        "n": n,
        "cents": [round(c, 4) for c in cents],
        "enabled": [True] * n,
        "name": name,
        "notes": notes,
    }


def write(rel: str, body: dict, out: dict[str, str]) -> None:
    out[rel] = json.dumps(body, indent=2, ensure_ascii=True) + "\n"


# ── family 1: EDO ─────────────────────────────────────────────────────────────
EDO_NICKNAME = {
    5: "equipentatonic; slendro-adjacent but not slendro",
    6: "whole-tone",
    7: "equiheptatonic",
    10: "two interleaved 5-EDOs",
    12: "12-TET, the Western standard",
    15: "three interleaved 5-EDOs",
    17: "Arabic/Turkish theory's near-Pythagorean grid",
    19: "a historical rival to 12; minor thirds near-just",
    22: "Indian sruti-sized steps",
    24: "equal quarter-tones",
}


def family_edo(out: dict[str, str], maxn: int) -> None:
    for n in range(5, maxn + 1):
        nick = EDO_NICKNAME.get(n)
        label = f"{n}-EDO" + (f" ({nick})" if nick else "")
        step = 1200.0 / n
        write(
            f"edo/EDO_{n:02d}.dmtune",
            dmtune(
                edo(n),
                label,
                f"{n} equal divisions of the octave: every step {step:.4f} cents. "
                f"Computed, not measured -- degree i is exactly i*1200/{n}.",
            ),
            out,
        )


# ── family 2: European historical temperaments ────────────────────────────────
MEANTONE_FIFTH = PURE_FIFTH - SYNT_COMMA / 4.0      # == 1200*log2(5)/4, 696.578

HISTORICAL = [
    (
        "Hist_Pythagorean.dmtune",
        "Pythagorean (11 pure fifths)",
        all_fifths(PURE_FIFTH, wolf="G#"),
        "Eleven pure 3/2 fifths from Eb to G#; the twelfth (G#-Eb) takes the whole "
        "Pythagorean comma and is 678.49 cents -- the wolf. Thirds are wide (408 "
        "cents), fifths are perfect. Computed from the fifth chain.",
    ),
    (
        "Hist_Meantone_Quarter.dmtune",
        "1/4-comma meantone",
        all_fifths(MEANTONE_FIFTH, wolf="G#"),
        "Eleven fifths each narrowed by a quarter of the syntonic comma (696.578 "
        "cents), which makes every major third in the chain a pure 5/4. The wolf on "
        "G#-Eb is 737.64 cents. Pietro Aaron, 1523. Computed from the fifth chain.",
    ),
    (
        "Hist_Werckmeister_III.dmtune",
        "Werckmeister III",
        narrowed({"C": PYTH_COMMA / 4, "G": PYTH_COMMA / 4,
                  "D": PYTH_COMMA / 4, "B": PYTH_COMMA / 4}),
        "Werckmeister's temperament III, 1681: the Pythagorean comma split four ways "
        "across the fifths C-G, G-D, D-A and B-F#; the other eight fifths pure. No "
        "wolf -- every key is usable, the common ones sweeter. Computed from the "
        "fifth chain.",
    ),
    (
        "Hist_Kirnberger_III.dmtune",
        "Kirnberger III",
        narrowed({"C": SYNT_COMMA / 4, "G": SYNT_COMMA / 4,
                  "D": SYNT_COMMA / 4, "A": SYNT_COMMA / 4,
                  "G#": SCHISMA}),
        "Kirnberger III, 1779: a quarter of the syntonic comma off each of C-G, G-D, "
        "D-A and A-E, which makes C-E a pure 5/4; the leftover schisma (1.95 cents) "
        "goes on G#-Eb. Computed from the fifth chain.",
    ),
    (
        "Hist_Vallotti.dmtune",
        "Vallotti",
        narrowed({n: PYTH_COMMA / 6 for n in ("F", "C", "G", "D", "A", "E")}),
        "Francesco Antonio Vallotti, c.1750: the Pythagorean comma split six ways "
        "across the fifths F-C-G-D-A-E-B; the other six pure. Thomas Young's second "
        "temperament is the same idea on a different six fifths. Computed from the "
        "fifth chain.",
    ),
]


def family_historical(out: dict[str, str]) -> None:
    for fn, name, sizes, notes in HISTORICAL:
        write(f"historical/{fn}", dmtune(from_fifth_chain(sizes), name, notes), out)


# ── family 3: just intonation ─────────────────────────────────────────────────
def F(a: int, b: int = 1) -> Fraction:
    return Fraction(a, b)


JUST = [
    (
        "JI_Duodene_5limit.dmtune",
        "Duodene (5-limit, 12 tones)",
        [F(1), F(16, 15), F(9, 8), F(6, 5), F(5, 4), F(4, 3),
         F(45, 32), F(3, 2), F(8, 5), F(5, 3), F(9, 5), F(15, 8)],
        "Ellis's Duodene: a 3x4 block of the 5-limit lattice (genus 33355), the "
        "standard 12-tone just keyboard. Pure 3/2 fifths and pure 5/4 thirds in the "
        "home keys, drifting as you move away. Each degree is a ratio.",
    ),
    (
        "JI_Fokker_7limit.dmtune",
        "Fokker 7-limit (12 tones)",
        [F(1), F(15, 14), F(9, 8), F(7, 6), F(5, 4), F(4, 3),
         F(45, 32), F(3, 2), F(45, 28), F(5, 3), F(7, 4), F(15, 8)],
        "Adriaan Fokker's 7-limit 12-tone just scale: the Duodene's 5-limit frame "
        "with septimal degrees (7/6, 7/4, 15/14, 45/28) in place of four of its "
        "notes. The 7/4 is the barbershop seventh. Each degree is a ratio.",
    ),
    (
        "JI_Sruti_22.dmtune",
        "22 sruti (Indian)",
        [F(1), F(256, 243), F(16, 15), F(10, 9), F(9, 8), F(32, 27), F(6, 5),
         F(5, 4), F(81, 64), F(4, 3), F(27, 20), F(45, 32), F(729, 512),
         F(3, 2), F(128, 81), F(8, 5), F(5, 3), F(27, 16), F(16, 9), F(9, 5),
         F(15, 8), F(243, 128)],
        "The 22-sruti gamut of Indian theory as a ratio set: each of the seven swaras "
        "with its Pythagorean and 5-limit variants. A pitch palette to draw ragas "
        "from, not a scale to play straight through. 22 degrees, so it needs "
        "Colonnades Duo. Each degree is a ratio.",
    ),
    (
        "JI_Ptolemy_Diatonic.dmtune",
        "Ptolemy's intense diatonic (7 tones)",
        [F(1), F(9, 8), F(5, 4), F(4, 3), F(3, 2), F(5, 3), F(15, 8)],
        "Ptolemy's intense diatonic syntonon, also Zarlino's scale: the just major "
        "scale, steps 9/8 10/9 16/15. Pure thirds and fifths on the tonic. Each "
        "degree is a ratio.",
    ),
    (
        "JI_Harmonic_8_16.dmtune",
        "Harmonic series 8:16 (8 tones)",
        [F(8, 8), F(9, 8), F(10, 8), F(11, 8), F(12, 8), F(13, 8), F(14, 8), F(15, 8)],
        "Harmonics 8 through 15 folded into one octave -- the overtones of a single "
        "fundamental, in order. The 11th and 13th sit between the piano's keys. "
        "Computed as i/8 for i = 8..15.",
    ),
    (
        "JI_Subharmonic_8_16.dmtune",
        "Subharmonic series 16:8 (8 tones)",
        [F(16, 16), F(16, 15), F(16, 14), F(16, 13), F(16, 12),
         F(16, 11), F(16, 10), F(16, 9)],
        "The harmonic series read downward: 16/i for i = 16..9, which is the mirror "
        "of JI_Harmonic_8_16 and leans minor where that one leans major. Harry "
        "Partch's utonality against its otonality. Computed, not measured.",
    ),
]


def family_just(out: dict[str, str]) -> None:
    for fn, name, ratios, notes in JUST:
        write(f"just/{fn}", dmtune(from_ratios(ratios), name, notes), out)


# ── family 4: gamelan (measured instruments) ──────────────────────────────────
# Cents copied from the Scala scale archive (Manuel Op de Coul, Huygens-Fokker
# Foundation). Each entry's `source` is that file's OWN comment line, verbatim --
# the archive does not name a measurer for most of these, so neither do we.
# Scala's last pitch is the period and is dropped, as the Colonnades .scl import
# already does (MicroTuning.cpp). Where a gamelan's measured octave is not 1200
# cents, dropping the period rounds it to 1200; that is noted per file.
GAMELAN_CREDIT = (
    "Cents via the Scala scale archive (Manuel Op de Coul, Huygens-Fokker "
    "Foundation), from that archive's file {file}. These are MEASUREMENTS OF ONE "
    "INSTRUMENT, not a theory of the laras: no two gamelans are tuned alike, and "
    "the spread between these files is the point, not noise. Degrees are given "
    "relative to the file's own 1/1."
)

GAMELAN = [
    ("Gamelan_Degung_Bandung.dmtune", "degung2.scl",
     "Degung, Kabupaten Bandung (Sunda)",
     [0.0, 96.854, 380.809, 692.771, 799.892], None),
    ("Gamelan_Degung_Sumedang.dmtune", "degung3.scl",
     "Degung, Kabupaten Sumedang (Sunda)",
     [0.0, 134.970, 351.656, 705.665, 847.882], None),
    ("Gamelan_Degung_Kasepuhan.dmtune", "degung4.scl",
     "Degung, Kasepuhan Cheribon (Sunda)",
     [0.0, 146.014, 344.257, 645.650, 800.653], None),
    ("Gamelan_Degung_Kanoman.dmtune", "degung5.scl",
     "Degung, Kanoman Cheribon (Sunda)",
     [0.0, 143.544, 337.081, 685.699, 861.558], None),
    ("Gamelan_Degung_Kacherbonan.dmtune", "degung6.scl",
     "Degung, Kacherbonan Cheribon (Sunda)",
     [0.0, 75.542, 228.123, 644.104, 773.602], None),
    ("Gamelan_Slendro_Ellis.dmtune", "slendro.scl",
     "Slendro, observed Javanese (Helmholtz/Ellis)",
     [0.0, 228.0, 484.0, 728.0, 960.0],
     "The archive credits this one: Helmholtz/Ellis, 'On the Sensations of Tone', "
     "p.518 no.94."),
    ("Gamelan_Slendro_Tanggerang.dmtune", "slendro2.scl",
     "Slendro, Ranchaiyuh, distr. Tanggerang (Java)",
     [0.0, 231.940, 471.802, 717.208, 939.247], None),
    ("Gamelan_Slendro_KodokNgorek.dmtune", "slendro3.scl",
     "Slendro, gamelan kodok ngorek (Java)",
     [0.0, 227.965, 449.275, 697.675, 952.259],
     "This gamelan's measured octave is 1196.79 cents, not 1200. The period is "
     "dropped on import, so the octave here is a true 1200 and the five degrees "
     "keep their measured spacing."),
    ("Gamelan_Slendro_Kuta.dmtune", "slendro4.scl",
     "Slendro, low gender in saih lima, Kuta (Bali)",
     [0.0, 204.961, 476.627, 736.300, 1004.936],
     "The archive credits this one: Colin McPhee, 'Music in Bali', 1966."),
    ("Gamelan_Slendro_Singaraja.dmtune", "slendro10.scl",
     "Slendro, low gender, Singaraja banjar Lod Peken (Bali)",
     [0.0, 261.110, 465.020, 698.597, 991.681],
     "The archive credits this one: Colin McPhee, 'Music in Bali', 1966."),
    ("Gamelan_Miring_Bajanegara.dmtune", "slendrob1.scl",
     "Gamelan miring of Musadikrama, desa Katur, Bajanegara (Java)",
     [0.0, 279.363, 531.624, 777.408, 1039.179],
     "A gamelan miring -- deliberately 'leaning' tuning, with steps wider than "
     "slendro's. Nearly equipentatonic at 240 cents a step, but not quite."),
    ("Gamelan_Pelog_SaihPitu_Ksatria.dmtune", "pelog1.scl",
     "Pelog saih pitu, Ksatria, Den Pasar (south Bali)",
     [0.0, 153.0, 315.0, 552.0, 706.0, 848.0, 1058.0], None),
    ("Gamelan_Pelog_Gambang_BatuLulan.dmtune", "pelog2.scl",
     "Pelog, bamboo gambang, Batu lulan (south Bali)",
     [0.0, 150.0, 321.0, 483.0, 685.0, 838.0, 1003.0], None),
    ("Gamelan_Pelog_Padangtegal.dmtune", "pelog3.scl",
     "Pelog, gamelan gong, Padangtegal distr. Ubud (south Bali)",
     [0.0, 152.0, 326.0, 692.0, 825.0], None),
]


def family_gamelan(out: dict[str, str]) -> None:
    for fn, src, name, cents, extra in GAMELAN:
        notes = GAMELAN_CREDIT.format(file=src)
        if extra:
            notes = extra + " || " + notes
        write(f"gamelan/{fn}", dmtune(cents, name, notes), out)


# ── family 5: Persian radif ───────────────────────────────────────────────────
# Scale steps as printed in Table 1 of: M. Abdoli, "Iranian Traditional Music
# Dastgah Classification", ISMIR 2011. That table's own credit is "according to
# Karimi's Radif and Farhat" -- H. Farhat, "The Dastgah Concept in Persian Music",
# Cambridge University Press, 1990. The table's last value is the octave (1200)
# and is dropped, leaving seven degrees.
RADIF_CREDIT = (
    "Scale steps as printed in Table 1 of M. Abdoli, 'Iranian Traditional Music "
    "Dastgah Classification', ISMIR 2011, which credits them to Karimi's radif and "
    "to Hormoz Farhat, 'The Dastgah Concept in Persian Music' (Cambridge, 1990). "
    "ONE ANALYSIS AMONG SEVERAL: Farhat's own position is that Persian intervals "
    "are FLEXIBLE, with the neutral seconds roaming 125-145 and 150-170 cents, so "
    "no fixed number is the right one; Vaziri, Barkeshli and Talai each give "
    "different values again. A dastgah is also a repertoire and a melodic path, not "
    "a scale: these degrees are the pitch material, not the music."
)

RADIF = [
    ("Radif_Shur_Nava.dmtune", "Dastgah Shur / Nava",
     [0.0, 149.0, 300.0, 500.0, 702.0, 783.0, 985.0],
     "Shur is the most used of the dastgah-ha. Abdoli's table gives Nava the same "
     "degrees."),
    ("Radif_Segah.dmtune", "Dastgah Segah",
     [0.0, 198.0, 352.0, 495.0, 707.0, 826.0, 1013.0],
     "Segah starts on the third degree of Shur's pitch region."),
    ("Radif_Chahargah.dmtune", "Dastgah Chahargah",
     [0.0, 134.0, 397.0, 497.0, 634.0, 888.0, 994.0],
     "Two near-identical tetrachords stacked at the fourth: about 134/263/100 "
     "below, 137/254/106 above. The wide second in each is Chahargah's signature."),
    ("Radif_Homayun.dmtune", "Dastgah Homayun",
     [0.0, 100.0, 398.0, 502.0, 715.0, 800.0, 990.0],
     "Homayun's low second and wide third give it the augmented-second colour it is "
     "known for."),
    ("Radif_Mahur_RastPanjgah.dmtune", "Dastgah Mahur / Rast-Panjgah",
     [0.0, 208.0, 397.0, 497.0, 702.0, 891.0, 994.0],
     "Near the Western major scale but with a low seventh (994 cents, not 1100). "
     "Abdoli's table gives Rast-Panjgah the same degrees."),
]


def family_radif(out: dict[str, str]) -> None:
    for fn, name, cents, extra in RADIF:
        write(f"radif/{fn}", dmtune(cents, name, extra + " || " + RADIF_CREDIT), out)


# ── build / check ─────────────────────────────────────────────────────────────
def build() -> dict[str, str]:
    maxn = read_maxn()
    out: dict[str, str] = {}
    family_edo(out, maxn)
    family_historical(out)
    family_just(out)
    family_gamelan(out)
    family_radif(out)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--check", action="store_true",
                    help="compare against what is on disk; write nothing")
    args = ap.parse_args()

    files = build()
    if args.check:
        bad = []
        for rel, text in sorted(files.items()):
            p = PRESETS / rel
            if not p.exists():
                bad.append(f"missing: presets/{rel}")
            elif p.read_text(encoding="utf-8") != text:
                bad.append(f"stale:   presets/{rel}")
        for rel in bad:
            print(rel)
        if bad:
            print(f"\n{len(bad)} file(s) disagree with the generator. "
                  "Run: python3 panel_src/gen_tuning_presets.py")
            return 1
        print(f"all {len(files)} generated preset(s) match the generator")
        return 0

    for rel, text in sorted(files.items()):
        p = PRESETS / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text, encoding="utf-8")
    by_family: dict[str, int] = {}
    for rel in files:
        by_family[rel.split("/")[0]] = by_family.get(rel.split("/")[0], 0) + 1
    for fam in sorted(by_family):
        print(f"  {fam:12s} {by_family[fam]:3d} file(s)")
    print(f"wrote {len(files)} .dmtune file(s) under presets/")
    return 0


if __name__ == "__main__":
    sys.exit(main())
