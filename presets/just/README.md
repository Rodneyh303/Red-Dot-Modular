# Just intonation

Six tunings where every degree is a whole-number frequency ratio. Defined as ratios in
`panel_src/gen_tuning_presets.py`; the cents are computed from them, so nothing is copied.

| File | Degrees | What it is |
|---|---|---|
| `JI_Duodene_5limit` | 12 | Ellis's Duodene, genus 33355: a 3×4 block of the 5-limit lattice. The standard 12-tone just keyboard — pure 3/2 fifths and pure 5/4 thirds in the home keys, drifting as you move away |
| `JI_Fokker_7limit` | 12 | Adriaan Fokker's 7-limit twelve: the Duodene's frame with 7/6, 7/4, 15/14 and 45/28 in place of four notes. The 7/4 is the barbershop seventh |
| `JI_Sruti_22` | 22 | The 22-sruti gamut of Indian theory — each of the seven swaras with its Pythagorean and 5-limit variants. A palette to draw ragas from, not a scale to play through. Needs Colonnades Duo |
| `JI_Ptolemy_Diatonic` | 7 | Ptolemy's intense diatonic syntonon, also Zarlino's scale: the just major scale, steps 9/8 10/9 16/15 |
| `JI_Harmonic_8_16` | 8 | Harmonics 8 to 15 folded into one octave — the overtones of one fundamental, in order. The 11th and 13th sit between the piano's keys |
| `JI_Subharmonic_8_16` | 8 | The same series read downward, 16/i for i = 16 to 9. Partch's utonality against the harmonic set's otonality; it leans minor where that one leans major |

The harmonic pair is the most immediately useful of these with the sequencer: the degrees are
just the overtone numbers, so a melody walking up the degrees walks up the harmonic series,
and the engine's probability weights become a spectral emphasis.

## How this is checked

`test/test_tuning_presets.py` compares the first four against the ratios published in the
Scala scale archive (Manuel Op de Coul, Huygens-Fokker Foundation — `duodene.scl`,
`fokker_12.scl`, `indian.scl`, `ptolemy.scl`). The harmonic pair has no archive counterpart,
so those two are checked against the series itself: i/8 up, 16/i down.

Comparing against ratios rather than decimals matters — a mistyped denominator (45/32 as
45/31) is a 5-cent error that reads as plausible in a cents list and is obvious in a ratio.

## Not here, and why

- **Partch's 43-tone scale** — 43 degrees, past `TuningPreset::MAXN` (24). The 11-limit
  sound it is known for is partly reachable through `JI_Harmonic_8_16`, which has the same
  11th and 13th harmonics.
- **Bohlen-Pierce** — its period is the tritave, 3/1, not the octave. The `.dmtune` format
  lists degrees inside one 1200-cent octave and the Micro's cents knobs run 0 to 1200, so a
  1902-cent period has nowhere to live. Same limit that keeps Carlos alpha/beta/gamma out of
  `presets/edo/`.
- **53-tone tertial and the larger Fokker blocks** — past MAXN.
- **Pythagorean 12** — it is 3-limit just intonation and would belong here, but it ships once,
  in `presets/historical/Hist_Pythagorean`, where it sits next to the temperaments that exist
  to fix its thirds.

What raising MAXN would take: the degree count in `src/tuning/TuningPreset.hpp` and
`TuningTable`, and panel room for the extra degree rows on a Micro. Not attempted here.
