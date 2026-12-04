# European historical temperaments

Five 12-degree tunings from the period when keyboards were not equal-tempered. Each one is
defined in `panel_src/gen_tuning_presets.py` as a vector of twelve fifth sizes around the
circle of fifths; the cents come out of that chain. No cents table is copied.

## How they are built

One chain of twelve fifths, cut at the usual place: Eb at one end, G# at the other, so the
unusable fifth — the wolf — falls on G#-Eb.

```
Eb - Bb - F - C - G - D - A - E - B - F# - C# - G#  (and back to Eb)
```

The twelve fifths span seven octaves, so they must sum to 8400 cents. The generator asserts
that, which is why two of the mutation tests never reach the cents check at all: narrowing the
wrong fifth, or one fifth too few, leaves the circle short and the generator refuses to write
anything.

A pure fifth is 701.955 cents. Two commas do the work:

- **Pythagorean comma**, 23.460 cents — what twelve pure fifths overshoot seven octaves by.
- **Syntonic comma**, 21.506 cents — the gap between four pure fifths and a pure 5/4 third.
- Their difference, 1.954 cents, is the **schisma**, and Kirnberger III has to put it
  somewhere.

## The five

| File | Fifths | What it buys |
|---|---|---|
| `Hist_Pythagorean` | eleven pure; the wolf takes all 23.46 cents and is 678.49 | perfect fifths, wide 408-cent thirds, one unusable key |
| `Hist_Meantone_Quarter` | eleven at 696.578 (a quarter of the syntonic comma off each) | every third in the chain a pure 5/4; the wolf is 737.64 |
| `Hist_Werckmeister_III` | a quarter of the Pythagorean comma off C-G, G-D, D-A, B-F#; eight pure | no wolf at all — every key usable, the common ones sweeter |
| `Hist_Kirnberger_III` | a quarter of the syntonic comma off C-G, G-D, D-A, A-E; the schisma on G#-Eb | C-E is a pure 5/4, and C major is the best-tuned key |
| `Hist_Vallotti` | a sixth of the Pythagorean comma off each of F-C-G-D-A-E-B; six pure | gentler than Werckmeister, no key badly out |

Meantone's fifth is 696.578 cents whichever way you get there: a quarter of the syntonic comma
off a pure fifth, or 1200 × log₂(5) / 4 directly. The generator uses the first; the test
compares against the archive's published decimals, so the two routes have to agree.

## How this is checked

`test/test_tuning_presets.py` compares all five against the cents published in the Scala
scale archive (Manuel Op de Coul, Huygens-Fokker Foundation — files `pyth_12.scl`,
`meanquar.scl`, `werck3.scl`, `kirnberger3.scl`, `vallotti.scl`), to within 0.002 cents. The
generator never reads those values, so this is a second route to the same numbers rather
than the implementation restating its own constant. Change which fifths carry the comma and
the test fails.

Getting Kirnberger III right needed that check. The schisma lands on **G#-Eb**, not on F#-C#
as several descriptions of the temperament imply; the first attempt put it on F#-C# and came
out 1.954 cents wrong at Eb and Bb. Comparing against the published cents is what caught it.

## Not here, and why

- **Thomas Young's second temperament** is usually described as the same idea as Vallotti on
  a different six fifths, and the archive's own file is titled "Vallotti & Young scale". But
  the archive's `young2.scl` cents do not come from the standard six-fifths definition: read
  the fifth sizes back off that file and four of them are a sixth of the Pythagorean comma
  narrow while four more are exactly 1.954 cents narrow, which is not a definition anyone
  states. Rather than ship numbers whose construction cannot be named, Vallotti stands for
  the family. Worth revisiting with a source for Young's own figures.
- **Helmholtz** is on Ableton's list of European historical tunings, but the Scala archive's
  `helmholtz.scl` is a 7-tone just scale, not a 12-note temperament — so it is unclear which
  tuning the name points at. Left out until that is settled rather than guessed.

Nearby: `presets/just/JI_Duodene_5limit` is what these temperaments are all approximating,
and `presets/edo/EDO_12` is where the argument ended up.
