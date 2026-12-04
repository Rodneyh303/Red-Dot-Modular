# BACKLOG — designed-but-unbuilt items (Rodney)

These are NOT started in CODE, but all three are already DESIGNED and DOCUMENTED. The design work is done;
what remains is implementation. Not urgent; captured so they're not lost. No crisis.

## Unified addressing system — FULLY DESIGNED (docs/design/UNIFIED_ADDRESSING_SYSTEM.md, 489 lines)
Status in that doc: design direction, POST-RELEASE, "major but conceptually clean — the next natural
consolidation" (like copula unified seq/quant, correlation unified per-voice value; pattern ADDRESSING is
the subsystem not yet unified). Has AUTHORITATIVE LOR definitions (L=length/#steps, O=offset/which step it
starts from = the window, R=rotation/phase-into-window-at-phrase-start) and the full global/voice/lane
NESTING semantics resolved (lane R referenced to voice step 1, voice R to global step 1). Worked through so
it isn't re-derived. NOT a "needs scoping session" item — it's specced; it needs BUILDING.

## Crab canon — FULLY DESIGNED (docs/design/CRAB_CANON_RECIPE.md, 260 lines)
Two Monsoons, shared Philox seed + shared CA, one forward one backward through the SAME material, crossing
at the midpoint = canon cancrizans from one stochastic source. Doc has BOTH:
- BUILDABLE TODAY: crab via dice-scrub crossfade (complementary scrub B=1-A, shared seed+CA). No new code.
- THE IDEAL (the feature gap): a user-facing COUNTER-ADDRESS primitive ("set counter=N") — the Philox
  counter is addressable internally but no control SETS it (only dice/dice-scrub MOVE it). The
  "Philox offset" feature = exposing counter-address so "fwd 0->N while back N->0" can be dialled directly.
That counter-address primitive is the real unbuilt feature; the dice-scrub recipe is the workaround today.

## Dotted notes — FULLY DESIGNED (docs/design/DOTTED_NOTES_IDEA.md, 42 lines)
Add dotted note values (dotted 1/2,1/4,1/8,1/16) to the NOTE VALUE set, gated in VARIATION like triplets
(noteVariationMask bits, base note always active). Table grows 8->12, ~4 new positions, low crowding.
Mirrors the triplet decision (added explicitly + gated rather than left emergent). Emergent dotted (1/8
legato-tied into 1/16) already exists as a bonus; this adds DETERMINISTIC dotted. Low-risk, fits
PatternEngine::varyNoteIndex exactly. "Try on a branch one day."

## Context
Surfaced at the end of the dynamic-MO / subpanel / Cantonment weekend. The big uncertainties (atom purpose
= dynamic-MO tail dependence; panel pattern = base+subpanels proven) are resolved. These three are
designed features awaiting build — the path is implementation, not design.

## Column groups — BUILT 2026-12-04 (and the backlog recommended the wrong one of the two)
Rodney, 2026-12-04: "options to show/hide attenuverter columns and distribution related columns. Eg edit
action like edit attenuverters, sends, distributions." Then: "Being able to hide/show just what you need
is a key point of this experiment."

Built as `src/ui/FoldColumnGroupCore.hpp` plus the `IFoldBand` column contract — **the SECOND option this
entry listed, not the first it recommended.** Recording why, because the recommendation was wrong for a
reason the entry did not see.

The entry said splitting the host band into column-group bands (jacks / attenuverters / spread+wlevel /
editor / right columns) "costs nothing new: ordering, width recovery, persistence and the menu all already
work at band granularity". It costs the frozen port enum. `SandsMacroIds` declares the Macro host as ONE
slice of 39 inputs and 7 outputs at base 0, and the slices are planned over the DECLARED band list. Split
the host into five bands and there are five slices where there was one, which is a different declared list
and so a different port map — the exact renumbering the union exists to prevent. Two more reasons:

- The editor is one widget spanning 111 mm of panel. It cannot be a band whose neighbours are re-ordered
  around it, and band ordering is a feature of the band model.
- Edge-pinning and rank would let someone order the attenuverters away from the jacks they attenuate.
  Meaningless for columns inside one panel.

The claimed cost of the option actually taken — "duplicates the width arithmetic one level down" — is real
and came to about 40 lines in its own tested core. Cheap next to touching the port enum.

What it does: a group is a run of columns that shows and hides together, its width DEFINED as the gap to
the next group's left edge, which is what makes the all-shown layout reproduce the panel generator's
authored x exactly. `contentExtentPx()` reads the layout, so `minContentHp()` narrows the container with no
further plumbing. Hidden set persists as `hiddenColumns` (hidden, not shown, so a group added later
defaults to visible on an old patch). Hiding a column of jacks asks the same `removalNeedsGuard` the band
menu asks.

Done for the Macro host band's nine groups and the Distribution band's four (lane focus, parameter knobs,
mod jacks, and the curve editor's reserved span, which is always on). Hiding Distribution's 56 mod jacks
gives back 64 mm, about 12.6 HP.

Done for all four bands as of 2026-12-04. The Sends band's three groups (4 mix-in sends, 2 PRE/POST taps,
8 distribution-parameter sends) carry 98 knobs and no ports, so no cable guard applies to any of them — and
it is the only band with NO always-on group, since nothing on it is needed by another band. That makes it
the one band that can show nothing while still enabled, which is pinned in test_fold_column_groups §15.
