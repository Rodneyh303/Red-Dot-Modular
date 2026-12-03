# CC prompt — tuning masks: the forced root, and transposable at n != 12

Branch: cut `fix/tuning-mask-root` off `master`. Found by `test/test_tuning_presets.py`
(PR #447) and pinned there in `KNOWN_NO_OP` / `KNOWN_SAME_STATE`, so the gate stays green
until these are resolved and goes red if a NEW case appears. **Both are verified by code
reading. Neither consequence is feel-tested** — Rack cannot run here, and resolving either
changes how shipped presets sound.

## Issue 1 — three of the twelve jins masks lose their root exclusion (audible)

`presets/maqam/Jins_Saba_G.dmtune`, `Jins_Sikah_Ehf.dmtune` and `Jins_Hijazkar_G.dmtune` sit
over the shared Rast 15-pitch tuning with a tonic that is **not** that tuning's 1/1, so they
correctly set `enabled[0] = false`: C is not in those ajnas. `MicroTuning.cpp:668` is

```cpp
mod->enabledState[i] = (i == 0) ? true : p.enabled[i];
```

so Colonnades puts C back in. A 15-degree file can load nowhere else — Monsoon
(`MonsoonWidget.cpp:1457`) and Shophouse (`MonsoonShophouseExpander.cpp:352`) both pass
`[](int n){ return n == 12; }` — so the exclusion is discarded everywhere it could apply.

Why it matters: switching jins to perform intiqal is what that preset set is **for**. Three of
twelve jins currently sound a degree the jins does not contain.

The same force appears in three more places, and in those it looks right rather than wrong:
`MicroTuning.hpp:171` (`onReset`), `:374` (the NOTES knob sweep) and `MicroTuning.cpp:596`
(the `.scl` import). For **authored** state "the scale contains its root" is a sensible
invariant — a module muting its own root would mute the fundamental. The question is whether
a **loaded mask over a shared tuning** is the same thing, because there the file's tonic and
the module's degree 0 are different notes.

### The decision (Rodney's, not CC's)

**A. The force does not apply to a loaded mask.** Drop the `(i == 0) ? true :` at
`MicroTuning.cpp:668` only, leaving the other four sites alone. Smallest change. Risk: a user
can now load a preset whose degree 0 is silent, and if they then edit by hand there is no
invariant pulling it back.

**B. The format names the tonic degree.** Add a `tonic` field (default 0) to `.dmtune` and
`TuningPreset`, keep the force on degree `tonic` instead of degree 0, and have the three jins
files declare theirs. More honest about what a jins is, and it would also separate
`Maqam_Sikah_24EDO` from `Maqam_Rast_24EDO` (see below). More work: format, loader, the Micro's
root handling, and the maqam files.

**C. Leave it, document it.** The three jins stay approximate. Already documented in
`presets/README.md`; the pins keep it visible.

Pick before building. B is the one that makes the Sikah collision go away too.

## Issue 2 — `transposable` does nothing on a 24-degree file

Read in exactly two places, `MonsoonWidget.cpp:1465` and `MonsoonShophouseExpander.cpp:359`,
and both sit behind the `n == 12` predicates above. The Colonnades/Duo load path
(`MicroTuning.cpp:655`-671) never reads it. So the eight `Maqam_*_24EDO.dmtune` masks set a
flag nothing acts on.

`TuningPreset.hpp`'s comment says "Microtonal .dmtune (cents-carrying) never sets this —
arbitrary tunings don't scale-transpose", and that reasoning is sound for an arbitrary tuning.
It does not hold for an **equal** division: a mask over 24-EDO rotates cleanly by 50 cents a
step, exactly as a mask over 12-EDO rotates by 100. So the flag on those eight files is not
musically wrong; the Micro path just does not honour it.

### The decision (Rodney's)

**A. Teach the Micro path to honour it where the tuning is an equal division.** Detect equal
division from the cents (every step within epsilon of 1200/n), and if `transposable` is set,
rotate the mask by the live root the way `setAuthoredMask(mask, /*relative=*/true)` does for
Monsoon. Gives Duo a transposable 24-EDO maqam set, which is what the masks were written for.

**B. Drop the flag from those eight files.** One line each, no code. The flag stops claiming
something.

A is the better instrument; B is the honest hour. Either closes the pin.

### Related, and not a typo

`Maqam_Sikah_24EDO` loads **identically** to `Maqam_Rast_24EDO`: Sikah on E½♭ draws on exactly
Rast on C's pitches starting from its third degree, and an absolute mask has no way to say
which degree is the tonic. `presets/maqam/README.md`'s own rotation-vs-mode section anticipated
this; the gate found the case. Issue 1 option B or issue 2 option A would separate them.

`Rast_24EDO.dmtune` is a third copy of the same scale and looks simply redundant — probably a
delete, but it is a shipped file so it is Rodney's call.

## Not an issue — corrected

An earlier draft of PR #447 claimed a wide tuning loaded into a 12-degree Colonnades is
**silently truncated**, citing the clamp `f.n > nDegrees ? nDegrees : f.n`. That was wrong, and
the EDO README has been corrected. What actually happens:

- The `.dmtune` file load passes a capacity predicate (`MicroTuning.cpp:656`,
  `[n](int cnt){ return cnt >= 1 && cnt <= n; }`) and an over-capacity file is **refused** with
  the dialog "This .dmtune has more degrees than this expander's capacity."
- The clamp at `MicroTuning.cpp:664` is therefore unreachable for an over-capacity file; the
  predicate has already rejected it.
- The clamp at `MicroTuning.cpp:63` is the **Shophouse Micro scene** path, where
  `scene->list.degrees() == nDegrees` is checked upstream, so it is defensive rather than a
  truncation anyone will hit.

Recorded so it is not re-raised as a bug. Loading a 19-EDO preset into a 12-degree Colonnades
tells the user; it does not quietly give them twelve steps of nineteen.

## Test — failing first, both issues

Extend `test/test_tuning_presets.py` (already in `run_all.sh` as `tunepresets`). It currently
PINS both issues, so resolving one must make the gate red until the pin is dropped — that is
the point of `KNOWN_NO_OP`. Expect to delete pin entries as part of the fix, and the test will
tell you if you delete one that is still a no-op.

A C++ test is needed for the behaviour itself, which the Python gate cannot reach:

Add `test/test_tuning_mask_load.cpp`, register in `test/run_all.sh` (the registry is the
source of truth; the file has non-UTF-8 bytes, so edit it with Python in **bytes mode**).

- Write an **independent oracle**: given a tuning's cents, a file mask and a live root, compute
  the degrees that should sound. Derive it from the maqam definitions, not from
  `MicroTuning.cpp` — an oracle that restates the implementation cannot fail. The 96 DPI
  mistake in `FoldPanelWidthCore` was exactly this.
- Issue 1 cases: load each of the three jins over the Rast 15-pitch tuning and assert degree 0
  is **absent**. Must fail before the fix. Then load `Jins_Rast_C` (tonic at 1/1) and assert
  degree 0 is present, so the fix does not simply invert the rule.
- Issue 2 cases: a 24-EDO mask with `transposable` set, at roots 0, 1 and 7, against the
  rotated oracle. Assert `Maqam_Rast_24EDO` and `Maqam_Sikah_24EDO` become **different** once
  the tonic is honoured — that is the user-visible payoff.
- Keep the authored-state invariant: `onReset`, the NOTES sweep and the `.scl` import must
  still force degree 0 on. Assert that directly, so option A cannot regress them by accident.
- **Mutate every assert.** For each: show the mutation, show the failure, and confirm it fails
  for the stated reason. Six checks in PR #447 could not fail for the reason they claimed and
  only mutation caught them. Distinguish "printed nothing" from "did not fail" — a build error
  and a surviving mutant look the same in a bare exit code.
- Run `RACK_DIR=... CPATH=/home/claude/simde bash test/run_all.sh tuning_mask_load`, then the
  full suite.

## Report back

- Which option was taken for each issue, and why.
- Red/green evidence and the mutation results.
- Which pin entries were dropped, and the gate green afterwards.
- Whether any of the other four force sites had to change, with the reason.

## Rodney feel-tests

- Jins Saba on G in Colonnades: does C stop sounding, and does switching jins for intiqal land
  the way it should.
- Jins Rast on C: degree 0 still there.
- If issue 2 option A: a 24-EDO maqam mask in Duo, moving the root, and whether Rast and Sikah
  now sound like different maqamat.
- That nothing changed for a plain 12-TET scale mask in Monsoon or Shophouse.
