# Persian radif — dastgah scale steps

Five 7-degree tunings. Like `presets/gamelan/`, **these numbers are someone else's work**, not
computed here.

## Attribution

Scale steps as printed in Table 1 of M. Abdoli, *Iranian Traditional Music Dastgah
Classification*, ISMIR 2011 (ismir2011.ismir.net/papers/PS2-18.pdf). That table credits its
values to **Karimi's radif** and to **Hormoz Farhat**, *The Dastgah Concept in Persian Music*
(Cambridge University Press, 1990). Each `.dmtune` repeats that credit in its own `notes`.

Please support the sources: Farhat's book, and Ableton's Persian radif guide
(tuning.ableton.com/persian-radif).

## Honest scope — read this before trusting a number

**Farhat's own position is that Persian intervals are flexible.** He gives the small neutral
second as roaming 125 to 145 cents and the large one 150 to 170, and suggests 135 and 160 as
means. So a fixed cents table is a convenience, and Farhat says as much: no single number is
the right one. Values below are one analysis frozen into one table.

**Sources disagree, substantially.** For Shur, Abdoli's table gives 149 / 300 / 500 / 702 /
783 / 985. Other published models give 150 / 300 / 500 / 700 / 800 / 1000. Talai's *dâng*
analysis gives Shur's tetrachord as 140 / 140 / 220, which does not quite agree with either.
Vaziri's 24-quarter-tone model and Barkeshli's 22-tone just gamut each give different numbers
again. Nobody here is wrong; the tradition does not have a cents table.

**A dastgah is a repertoire, not a scale.** It is a body of melodies (the radif), a hierarchy
of emphasised degrees, and a conventional path through them. These files give the pitch
material of one analysis. The same caution the maqam set states about sayr applies here.

**The octave is not significant** in Farhat's account, and in his 17-tone palette the
intervals do not add up to exactly 1200. A `.dmtune` repeats at the octave, so these presets
impose a closure the theory does not.

**24-EDO is the wrong grid for this.** The Persian *koron* sits about 60 to 70 cents below the
natural, not 50, which is why there is no quarter-tone radif family here the way
`presets/maqam/` has a 24-EDO set. Representing radif on `presets/edo/EDO_24` would flatten
it the way `presets/gamelan/README.md` says 5-EDO flattens slendro.

## The five

| File | Degrees (cents) | Note |
|---|---|---|
| `Radif_Shur_Nava` | 0 149 300 500 702 783 985 | Shur is the most used of the dastgah-ha. Abdoli's table gives Nava the same degrees |
| `Radif_Segah` | 0 198 352 495 707 826 1013 | starts on the third degree of Shur's pitch region |
| `Radif_Chahargah` | 0 134 397 497 634 888 994 | two near-identical tetrachords stacked at the fourth — about 134/263/100 below and 137/254/106 above. The wide second in each is Chahargah's signature |
| `Radif_Homayun` | 0 100 398 502 715 800 990 | low second and wide third, the augmented-second colour it is known for |
| `Radif_Mahur_RastPanjgah` | 0 208 397 497 702 891 994 | near the Western major scale but with a low seventh at 994, not 1100. Abdoli's table gives Rast-Panjgah the same degrees |

Chahargah's table was the one worth checking. Degrees 4 to 6 (634, 888, 994) do not look like
the C-D♭+-E-F-**G**-A♭-B that Chahargah is usually described as, and the first instinct was
that 634 was a typo for 704. It is not: the row's intervals are 134/263/100 then 137/254/106,
which is the same tetrachord twice, conjunct at the fourth, and that matches Talai's dâng
figure of 140/240/120 for Chahargah. The table is internally consistent. Left as printed.

## Missing

Abdoli's table covers 5 tunings; the classical system has seven dastgah and five âvâz. Not
covered: Esfahan, Afshari, Abu-Ata, Bayat-e Tork, Dashti, Rast-Panjgah as distinct from Mahur.

Two routes to more:

1. **Ableton's own radif presets** — thirteen dastgah on tuning.ableton.com/persian-radif,
   with their cents in interactive embeds that need Live 12 to read. Same wall as the
   Sundanese tables and the non-EDO maqam ones.
2. **Farhat's 17-tone palette**, which would make a single 17-degree tuning with the dastgah
   as masks over it — the shape `presets/maqam/` uses, and better suited to modulation than
   five separate tunings. It is derivable from his interval statements, but doing it from a
   secondary summary gave two candidate answers that differ by whether the fifth is 700 or
   702, so it needs the book rather than a reconstruction. Not shipped on a guess.
