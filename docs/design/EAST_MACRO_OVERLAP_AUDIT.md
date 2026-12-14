# East vs Macro — what actually overlaps, measured

Audit of 2026-12-14, against master at #522. Rodney: *"Its just macro but per voice
controls/mods and sends receiver"* and *"Working out overlap and redundancy should make it
easier to move to one merged sands module later."*

He is right. This records the measurement so nobody re-derives it, and names the three things
that genuinely differ.

Everything here was read out of the tree with file and line. Where I state a conclusion I was
wrong about on the way, I have left the correction in, because the wrong version is the one a
reader is likely to re-invent.

---

## East's control families are a strict SUPERSET of Macro's

Anchor literals actually bound by each side:

| family | `ui/SandsMacroVisualBuild.hpp` | `StraitsEastSandsVisual.cpp` |
|---|---|---|
| `input_cv_` | yes | yes |
| `input_dir_mod_` | yes | yes |
| `input_vlor_cv_` | yes | yes |
| `input_vlor_dir_mod` | yes | yes |
| `output_prob_` | yes | yes |
| `param_atten_` | yes | yes |
| `param_dir_` | yes | yes |
| `param_spr_` | yes | yes |
| `param_vlor_atten_` | yes | yes |
| `param_vlor_dir` | yes | yes |
| `param_wlevel_` | yes | yes |
| `input_deleg_mod_` | — | yes |
| `input_vlor_deleg_mod` | — | yes |
| `param_owner_` | — | yes |
| `param_vlor_owner` | — | yes |
| `light_connect` | — | yes |

**All eleven of Macro's families, plus five East-only ones**, and the five are exactly the
delegation and ownership set. The anchor names were already chosen to match.

Sizes: `StraitsEastSandsVisual.cpp` is 2009 lines; `ui/SandsMacroVisualBuild.hpp`, the shared
builder, is 251. The eleven common families are implemented twice.

## The loops match on ELEVEN of eleven

| family | Macro | East |
|---|---|---|
| `output_prob_` | `el < POLY_LANES` | `l < POLY_LANES` |
| `input_cv_`, `param_atten_` | `c < 4` inside `el < POLY_LANES` | identical |
| `param_spr_`, `param_wlevel_` | `el < POLY_LANES` | identical |
| `input_vlor_cv_`, `param_vlor_atten_`, `param_vlor_dir` | `item < 3` | identical |
| `input_vlor_dir_mod` | no loop | no loop |
| `input_dir_mod_`, `param_dir_` | `POLY_LANES` | `EAST_LANES` |

**CORRECTION, and the one worth reading.** I first called the last row a semantic difference —
"East runs the direction families over more rows". It is not. `POLY_LANES` and `EAST_LANES` were
both 7. Two names, one number. The tree already carried the scars: a loop over
`[POLY_LANES, EAST_LANES)` that could never run an iteration, and a lane guard that was always
true (`StraitsEastSandsVisual.cpp:1029` and `:1421` record both being deleted).

`EAST_LANES` is now DEFINED as `POLY_LANES` (`ui/SandsGrid.hpp`), so the two cannot drift. Before
that, nothing held them equal: `POLY_LANES` was asserted against `POLY_LANE_COUNT` and
`EAST_LANES` against `EDITOR_LANE_COUNT` — two routes that both happened to reach 7. Adding a
poly lane would have moved one and not the other, and a shared builder would have silently been
wrong for one tier.

## Still redundant, not changed here

Five names for the number 7, with 244 uses between them:

| name | uses | home |
|---|---|---|
| `SandsGrid::POLY_LANES` | 147 | `ui/SandsGrid.hpp` |
| `SandsGrid::EAST_LANES` | 43 | now an alias of POLY_LANES |
| `SandsGrid::MONO_LANES` | 25 | `ui/SandsGrid.hpp` |
| `EDITOR_LANE_COUNT` | 17 | `dsp/LaneMapping.hpp` |
| `POLY_LANE_COUNT` | 12 | `dsp/LaneMapping.hpp` |

`SandsGrid.hpp` already says it: "All three families (Mono/East/Macro) carry the full uniform
7-lane set." MONO was left alone because only the poly/east pair was asked for, and because
"mono" may yet come to mean something other than "all seven". The dsp-side pair is tied to the
grid by the existing `static_assert`s.

## What genuinely differs — the whole list

Everything else is plumbing, and it is the same three mechanical differences in every family:

1. **Call form.** Macro is `w->template bindX<>(...)` — the builder is already
   `template <class W>`. East calls its own member with `this`.
2. **Monsoon resolver.** Macro takes a `resolveMon` closure parameter; East captures `this` and
   calls `getMonsoon()`. Same value, different plumbing: East passes its lambda.
3. **One qualified id.** `StraitsMacroVisualIds::PROB_OUT_START` vs
   `StraitsEastVisualIds::PROB_OUT_START`. The other four accessors — `cvId`, `dirModId`,
   `vlCvId`, `vlorDirModId` — are already unqualified and NAME-IDENTICAL on both structs, both
   built over `redDot::sandsTierIds::laneColId`. One `IDS` template parameter covers it.

Then two things that are not plumbing:

4. **Port type on the two CV families.** `input_cv_` and `input_vlor_cv_` are
   `redDot::FlatPJ301MPort` on Macro (the #522 swap, 31 jacks off the framebuffer-owning port)
   and `redDot::GoldPolyPort` plus a theme callback on East. **A decision, not a merge:** either
   East takes the flat port — faster draw, loses the theme hook on those jacks — or the port
   type and its callback become a policy the caller supplies. East has had no flat-port
   treatment at all: 6 `GoldPolyPort` inputs, 0 flat.
5. **The East-only families interleave with the shared ones.** Four of the five sit INSIDE
   shared loops: `input_deleg_mod_` at `:431` within the dir-mod loop, `param_vlor_owner` at
   `:467` within the vlor `item` loop. So the extraction is not one clean cut.

## Where to cut first — Block C

`StraitsEastSandsVisual.cpp:544-640` binds `input_cv_`, `param_atten_`, `param_spr_` and
`param_wlevel_` — 28 CV jacks, 28 attenuverters, 7 spreads, 7 w-levels — in loops identical to
the builder's, with **zero East-only anchors inside**. It extracts as it stands.

Do it first because it is the largest clean region, it proves the `IDS` + resolver + port-policy
mechanism before anything harder, and East inherits #522's draw fix on 28 jacks as a side
effect.

The interleaved blocks (A: `:414-435`, B: `:436-535`) want an extension point — a per-iteration
hook, or East doing two passes over the same range — and that is design rather than mechanics.
`param_owner_` (`:645`) and `light_connect` (`:765`) are in their own loops and stay East-only
either way.

## Why this matters beyond East

Rodney's framing: this is groundwork for one merged Sands module. The measurement says the
merge is closer than the file sizes suggest — East is Macro plus delegation, not a second
instrument. The obstacles are a port-type decision, an extension point, and two files' worth of
duplicated construction, none of which is conceptual.

It also pays off if East is never folded and never merged. The drift class that produced #510,
#521 and #518 is "two bodies that can diverge", and `feedEastEditor` is sitting two strip pushes
short of `feedMacroRangeStrip` right now — `setRangePreview` and `setRangeMask` — which will
cost a folded East its LOR mod arcs and its painted mask on the day it exists, exactly as it
cost a folded Macro.
