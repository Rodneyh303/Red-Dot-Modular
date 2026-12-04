# dot.modular tuning presets

`.dmtune` files: a tuning (per-degree cents) plus a scale mask (which degrees are in), in one
JSON file. Format and loader: `src/tuning/TuningPreset.hpp`.

Six families. The split that matters is **where the numbers came from**, because that decides
how much you should trust them and who deserves credit.

| Family | Files | Numbers | Degrees |
|---|---|---|---|
| [`edo/`](edo/) | 20 | computed: *i* × 1200 / *n* | 5–24 |
| [`historical/`](historical/) | 5 | computed from a chain of twelve fifths | 12 |
| [`just/`](just/) | 6 | computed from frequency ratios | 7–22 |
| [`gamelan/`](gamelan/) | 14 | **measured instruments**, via the Scala archive | 5, 7 |
| [`radif/`](radif/) | 5 | **one published table** (Abdoli, citing Karimi and Farhat) | 7 |
| [`maqam/`](maqam/) | 23 | **one practitioner's ear** (Sami Abu Shumays) | 15, 24 |

The three computed families owe nobody anything and are checked against arithmetic or against
an independent published source. The three borrowed families credit their source in **every
file's own `notes` field**, so the credit travels with the file. Each family's README states
what it leaves out and why; none of them claims to be the authoritative version of a living
tradition.

## Which module takes what

| Module | Degrees | Reads the cents? | Reads `transposable`? |
|---|---|---|---|
| Colonnades | 12 | yes | no |
| Colonnades Duo | 24 | yes | no |
| Monsoon | 12 only | no — mask only, 12-TET | yes |
| Shophouse | 12 only | no — mask only, 12-TET | yes |

So a tuning with more than 12 degrees is Duo-only, and the 12-degree ones work everywhere —
though Monsoon and Shophouse take only the mask, since both are 12-TET.

## Regenerating

`edo/`, `historical/`, `just/`, `gamelan/` and `radif/` are written by
`panel_src/gen_tuning_presets.py`. Edit the generator, not the files:

```sh
python3 panel_src/gen_tuning_presets.py            # write
python3 panel_src/gen_tuning_presets.py --check     # compare, write nothing
```

`maqam/` was authored by hand and the generator does not touch it.

## The gate

`test/test_tuning_presets.py`, in `run_all.sh` as `tunepresets`. It checks every file in the
tree, the maqam set included:

- **Structure** — what the loader accepts: format tag, version 2, degree count within
  `TuningPreset::MAXN` (read off the header, not hardcoded), array lengths matching `n`,
  degree 0 at exactly 0 cents, degrees strictly ascending and inside the octave, a non-empty
  scale, a name, and notes saying where the numbers came from.
- **An independent oracle** for the computed families: EDO against the arithmetic;
  historical and just against the Scala archive's published cents and ratios, which the
  generator never reads.
- **A transcription pin** for gamelan and radif. Those cents are copied data, so this only
  catches a file drifting from its source — it says nothing about whether the source is
  right, and the test says so rather than implying more.
- **Pinned findings** — `KNOWN_NO_OP` and `KNOWN_SAME_STATE`. A new no-op or a new duplicate
  fails; the eleven existing ones stay listed with their reasons.
- **Generator agreement** — re-runs the generator and compares.

## Two open questions in the maqam set

Both found by the gate, both verified against the code, neither changed here — resolving
either changes how shipped presets load in Rack, so they need a feel-test.

**1. Three of the twelve jins masks lose their root exclusion.** `Jins_Saba_G`,
`Jins_Sikah_Ehf` and `Jins_Hijazkar_G` sit over the shared Rast 15-pitch tuning with a tonic
that is not that tuning's 1/1, so they correctly set `enabled[0] = false` — C is not in those
ajnas. But `MicroTuning.cpp:668` is

```cpp
mod->enabledState[i] = (i == 0) ? true : p.enabled[i];
```

so Colonnades puts C back in. Since a 15-degree file can only load into Colonnades or Duo
(Monsoon and Shophouse accept `n == 12` only), the exclusion is discarded everywhere. This one
is audible: switching jins to perform intiqal is what the maqam set is for. Either that force
should not apply to a loaded mask, or the format needs a way to name the tonic degree.

**2. `transposable` does nothing on a 24-degree file.** The flag is read in exactly two
places — `MonsoonWidget.cpp:1465` and `MonsoonShophouseExpander.cpp:359` — and both accept
`n == 12` only. The Colonnades/Duo load path never reads it. So the eight 24-EDO maqam masks
set a flag nothing acts on. A mask over an *equal* division really does rotate cleanly, so the
flag is not musically wrong; `TuningPreset.hpp`'s reasoning that "arbitrary tunings don't
scale-transpose" just does not apply to an equal division. Either teach the Micro path to
honour it for equal divisions, or drop the flag from those files.

Related: `Maqam_Sikah_24EDO` loads identically to `Maqam_Rast_24EDO`, and not by mistake —
Sikah on E½♭ draws on exactly Rast on C's pitches from its third degree, and an absolute mask
has no way to say which degree is the tonic. Fixing question 2 would also separate those two.
`Rast_24EDO.dmtune` is a third copy of the same scale and looks simply redundant.
