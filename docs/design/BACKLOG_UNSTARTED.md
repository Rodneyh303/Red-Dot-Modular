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

## Column groups: show/hide attenuverters, sends, distribution — SHAPE SETTLED, NOT BUILT
Rodney, 2026-12-04: "options to show/hide attenuverter columns and distribution related columns. Eg edit
action like edit attenuverters, sends, distributions. Optimisations to do at some point."

The point is width. Sands Fold with all three bands is 120 HP of content, and most of it is columns the
user is not editing right now. Hiding a group should RECLAIM its width, not just blank it.

What makes this cheap: **it is the band model at a finer grain.** A band already declares a width, can be
enabled or disabled, and the container relayouts and resizes to the new min-content floor when the set
changes. Column groups want exactly that, one level down. Two ways in:
- Split a host band into column-group bands (jacks / attenuverters / spread+wlevel / editor / right
  columns). Costs nothing new: ordering, width recovery, persistence and the menu all already work at band
  granularity. Costs a longer pop-in/out menu.
- Give IFoldBand a notion of sections, each with its own width and enabled flag. Keeps the menu grouped by
  band, duplicates the width arithmetic one level down.

The first is the fold model as written. Prefer it unless the menu gets unusable.

### What this depends on, in order
1. **Nothing calls toggleBand yet.** The band set, the width recovery and the undo all exist; no pop-in/out
   menu is wired to them. That menu is the prerequisite for any of this, at either granularity.
2. **The cabled-port guard** — fixed 2026-12-04. It asked isJackPanel (an EDGE-PINNING flag) and so would
   have let SandsDistributionBand's 56 cables vanish unasked. It takes a port count now. A caller still
   owes it the "is any of this band's ports actually cabled" reading.
3. **Knob groups and jack groups are not the same risk.** Hiding attenuverters (knobs) loses nothing — the
   store holds the values and the widgets come back. Hiding a JACK column removes port widgets, and a port
   with no widget cannot hold a cable. So jack groups need the guard and knob groups do not. Worth keeping
   the two kinds of group separate in whatever shape this takes, rather than discovering it later.

### Build the columns group-aware now
The Macro host band's jack/atten/spread columns are unbuilt (PR #450 placed the editor and tabs only).
Building them as NAMED GROUPS from the start — rather than one flat place() — is what makes this land
cheaply later. Doing it afterwards means unpicking a flat placement.
