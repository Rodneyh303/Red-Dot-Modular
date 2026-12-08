# CC prompt — one set of tier id formulas, before East's band lands

Prerequisite for the East host band and `EastTierSurface`. Small, mechanical, no behaviour
change. Goes to `master`: CLAUDE.md sends "port-count or jack-layout corrections" there even
while the arc is open.

Rodney, 2026-12-07, on the risk this closes:

> "The one place folds is about to duplicate something: `SandsFold` maps its jacks as
> `kMacroHostInBase + macroCvId(...)`. East's band will need `kEastHostInBase + East's
> cvId(...)` — the same `START + lane*4 + col`, written separately in each header. Share the
> formulas before East's band or surface lands, or the container ends up mapping two tiers
> through two sets of arithmetic."

This was noted in `CC_PROMPT_MACRO_LANE_LOR_AUTHORITY.md` §5 and given no task. It gets one
here. There turned out to be three instances of the same class, not one.

```
git checkout master
git pull --ff-only
git checkout -b feat/shared-tier-ids
```

## The governing constraint — read this before designing anything

**No call site changes.** `cvId` alone has 45 call sites; `dirModId` 14, `vlorDirModId` 10,
`vlCvId` 9. Each module keeps its own named functions with their current signatures; only
the *bodies* change, to delegate to one shared formula.

```cpp
// shared
constexpr int tierCvId(int base, int lane, int col) { return base + lane*4 + col; }

// StraitsMacroVisualIds, unchanged signature, same callers
static inline int cvId(int lane, int col) { return tierCvId(CV_START, lane, col); }
```

If a call site has to change, the design is wrong — stop and say so. The six wiring goldens
staying unchanged is the proof that nothing moved.

## §1 The panel id formulas

`StraitsMacroVisualIds` (`StraitsSandsMacroVisual.hpp:18`) and `StraitsEastVisualIds`
(`StraitsEastSandsVisual.hpp:14`) each spell out the same arithmetic over their own enums:

```
dirDispId(lane)     -> DIR_DISP_START + lane
dirModId(lane)      -> DIR_MOD_START  + lane
cvId(lane, col)     -> CV_START + lane*4 + col
vlCvId(item)        -> VLOR_CV_START + item
vlorDirModId()      -> VLOR_DIR_MOD
```

plus Macro's `attenId(lane, c)` and East's `attenDispId(lane, col)` — the same
`ATTEN_START + lane*4 + col` under two names.

One shared header holds the formulas, parameterised by base. Both namespaces keep their
functions as one-line delegations. Where the two differ only in the name (`attenId` vs
`attenDispId`), keep both names — renaming is call-site churn and this task does not do that.

## §2 The fold band id headers

`SandsMacroIds.hpp` (namespace `sandsMacro`) and `SandsEastIds.hpp` already carry the same
shape before East's band exists:

| | Macro | East |
|---|---|---|
| host base | `kMacroHostInBase = 0` (`:54`) | `kEastHostInBase = 0` (`:45`) |
| next band | `kSendsInBase = kMacroHostInBase + kMacroHostIn` (`:55`) | `kDistInBase = kEastHostInBase + kEastHostIn` (`:46`) |
| mapper | `globalInput(bandId, local)` (`:81`) | `globalInput(bandId, local)` (`:64`) |

`globalInput` is the function the container uses to map a band's local jack to a module port,
and it is written twice. That is the duplication Rodney's note names, and it is already here.

Share the mapper. The band id enums and the per-tier bases stay where they are — those are
the tier's own data and are persisted in `FoldState` (`SandsMacroIds.hpp:33` says never
renumber, never reuse). It is the *arithmetic over them* that must be single-source.

**Check this first and report it before changing anything:** `kMacroHostInBase` and
`kEastHostInBase` are both 0 today, so a mistake between them is currently invisible. Say
whether any test would catch the two being swapped. If none would, that is a gate worth
having and it belongs in §4.

## §3 ED_X / ED_W — five copies of one number

`StraitsEastSandsVisual.hpp:19` says it plainly:

> ED_X/ED_W ALIAS dotModular::SandsGrid, the authority -- see the note in
> StraitsSandsMacroVisual.hpp. Five copies of one number, nothing checking them.

Both headers already alias `dotModular::SandsGrid`, so the authority exists and is used. Find
the other copies the comment refers to, report where they are, and either alias them to the
same authority or say why one cannot be. Do not change a panel dimension in this task — if
any copy turns out to disagree with the authority, **stop and report it**, because that is a
geometry bug and not an id cleanup.

## §4 Gates

1. **The six wiring goldens unchanged.** State it explicitly. They are the proof that no call
   site moved.
2. `test/audit_anchor_bind.py` passes — it already asserts every panel anchor has a matching
   bind.
3. **A new lint, `lint_tier_id_formulas.py`:** the `base + lane*4 + col` and
   `START + lane` arithmetic may appear only in the shared header. A second copy anywhere in
   `src/` fails the gate. Report the mutations it catches, including re-inlining the formula
   into one module's header, which is the exact shape that exists today.
4. Whatever §2's swap question turns up, if a gate is warranted.

Register the lint in `test/run_all.sh` (`TESTS[]` is the source of truth; edit `run_all.sh`
with Python in bytes mode only).

## Why the ordering matters

The arc's next task after step 3 is the East host band, which will call
`kEastHostInBase + East's cvId(...)`. If that lands first, the fold has institutionalised two
copies of one formula and the container maps its two tiers through two sets of arithmetic.
This task is cheap now and expensive later.

It is independent of `CC_PROMPT_MACRO_LANE_LOR_AUTHORITY.md` and can be done in parallel —
they share no files.

Commit, push, write your report, stop — don't open the PR.
