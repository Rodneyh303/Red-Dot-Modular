# Gamelan — measured instruments

Fourteen tunings, five or seven degrees each. Unlike the EDO, historical and just families,
**these numbers are not computed — they are measurements of particular instruments**, and
they belong to the people who made them.

## Attribution

Cent values via the **Scala scale archive** (Manuel Op de Coul, Huygens-Fokker Foundation),
one preset per archive file. Each `.dmtune` names its source file in its own `notes` field, so
the credit travels with the file and not only with this README.

Where the archive credits a measurer, so do we:

- `Gamelan_Slendro_Ellis` — Helmholtz/Ellis, *On the Sensations of Tone*, p.518 no.94.
- `Gamelan_Slendro_Kuta`, `Gamelan_Slendro_Singaraja` — Colin McPhee, *Music in Bali*, 1966.

For the rest the archive gives the instrument and its 1/1 frequency but no measurer, so
neither do we. If you know who took those measurements, that belongs here.

Please support the sources: the Huygens-Fokker Foundation's archive, and
Ableton's Sundanese gamelan guide by Iwan Gunowan (tuning.ableton.com/sundanese-gamelan),
which is where this family started.

## Honest scope

**No two gamelans are tuned alike, and the spread across these files is the point.** Compare
the five Degung sets: the second degree sits at 75.5, 96.9, 135.0, 143.5 and 146.0 cents
depending on which gamelan you measured. That is not measurement noise — a Sundanese gamelan
is tuned as one instrument, and each set has its own voice. Picking one of these is picking
one gamelan, not loading "the gamelan scale".

**A laras is not its pitch list.** Pelog in Sundanese practice is seven tones that are always
played five at a time (jawar, liwung, sorog), and which five is a musical decision, not a
tuning one. These files give you the pitch material; the mask that selects a pentatonic subset
is yours to set, and switching between those masks is what the music does.

**5-EDO and 7-EDO are not slendro and pelog.** `presets/edo/EDO_05` is five equal 240-cent
steps; the measured slendros here run 205-279 cents for their first step. Equal divisions are
a convenient approximation and a real sound of their own, not these instruments.

**Naming.** Sundanese **salendro** and Javanese **slendro** are the same laras; the files use
slendro throughout with the region in the name, since that is how the archive labels them.

## What is here

### Degung (Sunda, 5 degrees)
Gamelan Degung is specific to Sunda in West Java — a small set with its own tuning.

`Gamelan_Degung_Bandung`, `_Sumedang`, `_Kasepuhan`, `_Kanoman`, `_Kacherbonan`.

### Slendro (Java and Bali, 5 degrees)
Near-equipentatonic but never equal.

`Gamelan_Slendro_Ellis` (observed Javanese), `_Tanggerang`, `_KodokNgorek`, `_Kuta` (Bali),
`_Singaraja` (Bali), and `Gamelan_Miring_Bajanegara` — a gamelan *miring*, deliberately
"leaning", with steps around 260 cents, wider than slendro's.

### Pelog (Bali, 5 and 7 degrees)
`Gamelan_Pelog_SaihPitu_Ksatria` (7, saih pitu), `Gamelan_Pelog_Gambang_BatuLulan` (7, bamboo
gambang), `Gamelan_Pelog_Padangtegal` (5).

## Stretched octaves

Gamelan octaves are often not exactly 1200 cents. `Gamelan_Slendro_KodokNgorek` is measured at
1196.79. A `.dmtune` has no period field — the octave is degree 0 again — so the period is
dropped on import, exactly as the Colonnades `.scl` import already does
(`MicroTuning.cpp`). The five degrees keep their measured spacing; the octave becomes a true
1200. Noted in that file's own `notes` too. Supporting stretched octaves means a period field
in the format and an engine that honours it, the same change Carlos alpha/beta/gamma and
Bohlen-Pierce would need.

## Left out

- **Multi-octave instrument tunings.** The archive's `angklung.scl` (8 tones spanning about
  1.5 octaves) and `chalung.scl` (11 tones over more than two) are tunings of a whole
  instrument, not octave-repeating scales. Folding them into one octave would invent a scale
  the instrument does not have, so they are not here.
- **Ableton's own Sundanese cent tables**, from Iwan Gunowan's measurements of Gamelan Pelog
  Salendro TBN (Tugu = 472 Hz) and Gamelan Kyai Kangjeng Fatahillah, Bandung (Tugu = 451 Hz).
  Those sit in interactive embeds on tuning.ableton.com and are not readable without Live 12 —
  the same wall `presets/maqam/README.md` hit for the non-EDO Bayati, Saba and Hijaz tables.
  With Live 12 open, transcribing them would add the Sundanese theoretical set this family is
  missing: Pelog 7 Tones, Salendro, the three pentatonic subsets (Jawar, Liwung, Sorog),
  Degung Surupan 57, Madenda, Degung Dwi Suara, Wisaya, Mataraman.
