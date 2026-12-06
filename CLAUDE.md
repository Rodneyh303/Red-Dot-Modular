# CLAUDE.md — auto-loaded context for Claude Code

This is dot.modular / Monsoon: a generative polyphonic sequencer for VCV Rack v2 (C++17),
built on a correlational-randomness engine (a reversible Gaussian copula). The repo's docs
ARE the durable memory; the chat is just the reasoning that produced them.

## READ FIRST
- `docs/design/CHAT_HANDOFF.md` — the primer: what the instrument is, the working model,
  current state, the active feature, and the hard-won principles. Read it before doing
  anything. It routes you to the current-focus design docs.
- When given a task prompt in `docs/design/CC_PROMPT_*.md`, that prompt lists its own specs.

## NON-NEGOTIABLE RULES
- VERIFY AGAINST CODE AND TESTS, never a plausible narrative. A lying abstraction plus
  confident-but-wrong "fixed" claims cost this project weeks. If you fix behaviour, prove it
  with a test that FAILS before and PASSES after. When in doubt, read the code.
- You CANNOT verify Rack/behavioural things (no Rack here). Give yourself TESTED, MECHANICAL
  tasks; say "needs Rack feel-test" for anything you can't run. The human feel-tests in Rack.
- NO BACKWARD COMPATIBILITY FOR SAVED PATCHES, and never shape a design around one. When a
  store's width, stride or meaning changes, change it cleanly and let old patches load with
  defaults. Don't write migration paths, legacy index helpers or version branches, and don't
  keep a worse layout because a patch on disk uses it.
- Branch discipline: `master` is the live branch and the DEFAULT target (the old
  `lane-expander-refactor` is fully merged and STALE — do not base work on it). Cut
  feature/fix branches off `master` and open PRs INTO it. Never push straight to master.
  Transport/position work often STACKS (netsteps arc, phase-sync arc): check open PRs'
  base branches before cutting a new one.
- THE ONE EXCEPTION, Rodney 2026-12-02: the fold/panel arc lands on
  `feat/fold-panel-arc`, not master. That means the container and band work
  (`ui/FoldContainer.hpp`, `ui/FoldPortPlanCore.hpp`, `FoldBandSetCore`, the per-group
  union port enum) and the panel rebuilds that follow — branch off the arc and PR into
  it, so the whole arc merges to master as one reviewable change rather than arriving
  panel by panel.
  Everything else still goes straight to master, INCLUDING work that touches `src/`:
  engine and id fixes, port-count or jack-layout corrections, test gates and lints, and
  docs. A fix should not wait behind the arc.
  Keep the arc current — merge `master` into `feat/fold-panel-arc` as fixes land, rather
  than letting it drift and resolving it all at the end.

## ZERO-DELAY EXPANDERS — don't reach for Rack's message passing
Rack's `leftExpander`/`rightExpander` `producerMessage`/`consumerMessage` pair is the documented
way to talk to an expander. This plugin DOES NOT USE IT, anywhere. It is double-buffered and
flipped between `process()` calls, so every hop costs ONE SAMPLE. The chains here run deep —
Monsoon → a Sands host → a Distribution expander → a subpanel — and a per-hop delay would smear
anything phase-locked across them.

Instead: find the module and read its members directly inside `process()`, same sample, zero
delay. `leftExpander.module`/`rightExpander.module` are POINTERS and carry no delay; only the
message buffers do. `MonsoonExpanderManager` walks the chain, the lookup memos cache pointers
behind a topology epoch, and readers take members straight off the resolved module
(`Monsoon.cpp:1885` reading the phase subpanel's store is the pattern). A fold band is more
direct still — it is a widget in the container, so it has no expander relationship at all.

Two consequences before you write an expander: a cached pointer can outlive the module it names
(hence `onRemove` bumping the epoch, and `asModuleOrNull` in `MacroTierSurface.hpp` — a null
surface is the normal case, not an error); and if you find yourself typing `producerMessage`,
stop, because nothing else in the plugin does.

## HOW TO WRITE (chat, commit messages, PR bodies, code comments)
Plain, direct language. No AI clichés, buzzwords or pseudo-profound metaphors.
- Don't use the overused AI vocabulary: "load-bearing", "delve", "tapestry", "testament",
  "crucial", "underscore", "navigate", "landscape", "foster", "game-changer", "pivotal".
- No construction or engineering metaphors for abstract ideas. Instead of calling something
  "load-bearing" or "foundational", say exactly what breaks or changes if it is removed.
- Replace vague importance words ("key", "vital", "essential") with the concrete fact,
  example or consequence.
- No dramatic contrasts: "It's not X — it's Y", "More than just X, it's Y".
- Short, natural sentences. Simple verbs, not inflated corporate or academic phrasing.

## BUILD + TEST
- Unit tests (pure, no Rack): `bash test/run_all.sh` (all) or `bash test/run_all.sh <name>`
  (one). `test/run_all.sh` is the source of truth for compile lines + the TESTS[] registry —
  add new tests there; don't trust per-file "Compile:" header comments.
- ON WINDOWS, RUN IT FROM THE MSYS2 SHELL. That is where it works, and where the toolchain
  on PATH is the MinGW one the script expects. Run it from anywhere else and you get a pile
  of environment failures that look like script bugs and are not: "Cannot create temporary
  file in C:\Windows", `simde/x86/sse4.2.h: No such file`, `UnicodeEncodeError` on the tick
  marks, and `M_PI`/`M_SQRT2` undeclared in the port gate while the plugin build of the same
  headers succeeds. A session lost most of a task to this on 2026-12-06 and nearly "fixed"
  run_all.sh for it. Don't patch the script — change shell.
- Panel geometry: `python3 test/audit_anchor_bind.py` — asserts every generated panel anchor
  has a matching widget bind and the counts match the lane constants. Runs in CI via run_all.
- Full plugin build (needs Rack SDK, usually the human's job): `make RACK_DIR=/path/to/Rack-SDK`.

## NAMING
Modules are named after Singapore geography (Straits, Causeway, Raffles, Colonnades,
Shophouse, Changi, Keppel, Fullerton, Sikit, Monsoon). Lanes: MELODY/OCTAVE/QMIX/REST/
ACCENT/VARIATION/LEGATO.
