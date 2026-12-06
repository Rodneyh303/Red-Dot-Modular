# CC PROMPT — the EastTierSurface retype

Read `CLAUDE.md`, then `docs/design/CHAT_HANDOFF.md`. This is a **type change, not a band**.
It comes after step 2 and before the East host band, because until it lands a fold-hosted East
tier sets nothing and everything keyed on "is there an East?" answers no for it.

Work branch: `feat/east-tier-surface`, cut from `feat/fold-panel-arc`. PRs target the arc.

```
RACK_DIR=/home/claude/rack-sdk/Rack-SDK CPATH=/home/claude/simde bash test/run_all.sh
```
On Windows run that from the MSYS2 shell (CLAUDE.md says why). `test/run_all.sh` has non-UTF-8
bytes — edit it with Python in **bytes mode** only.

**Commit and push, then stop. Do not try to open the PR.** Your report becomes the PR body.

---

## 1. Why this was tried once and reverted

`src/dsp/MacroTierSurface.hpp` carries the note: the Macro half shipped, the East half was
backed out. The reason is the whole point of this prompt:

> I started it and backed it out: scoping it by grepping three variable names found 2 member
> reads, and the retype then broke five files on port families and three `lorGesture*` members
> my grep had missed.

**The grep found 2 of 7.** The enumeration below was produced by the compiler instead: stub an
`EastTierSurface` with nothing on it but `asModule()`, retype `cachedEastSandsVisual` to it,
compile every TU, and read the errors. 97 errors, and they are the specification.

Do not re-derive this list by searching. It is complete, and it is complete because a compiler
produced it.

## 2. The complete member list — 7, with their exact declarations

All from `src/StraitsEastSandsVisual.hpp`:

```cpp
// :248 — East's per-voice spread. Macro's equivalent is a flat array; East's is per voice.
std::array<std::array<float, dotModular::SandsGrid::POLY_LANES>, kVoiceSlots>
    polySpreadEffective = {};        // 6 read sites, MonsoonExpanderManager.cpp

// :232-:236 — the LOR gesture block. Macro has TWO of these. East has FIVE.
bool lorGestureActive = false;       // 1 site,  Monsoon.cpp
int  lorGestureOwner  = 0;           // 1 site,  Monsoon.cpp
int  lorGestureVoice  = -1;          // 1 site,  Monsoon.cpp
int  lorGestureLane   = -1;          // 2 sites, Monsoon.cpp
std::array<bool, 3> lorGestureItems = {};   // 2 sites, Monsoon.cpp
```

Plus `inputs` — **20 read sites across three files**, which is the "port families" that broke
the first attempt. Those do not become a member; they become accessors (§3).

Read sites by file: `Monsoon.cpp` (all five `lorGesture*`, plus `inputs` via `vlCvId`),
`MonsoonExpanderManager.cpp` (`polySpreadEffective`, `inputs` via `cvId`),
`MonsoonSandsManager.cpp` (`inputs` via `cvId`).

**East is not Macro with the names changed.** It has five gesture members against Macro's two,
and its spread is per-voice where Macro's is flat. Writing it by analogy is how the first
attempt went wrong.

## 3. The port accessors — two id functions, and the access is POLY

Every one of the 20 `inputs` reads goes through one of two id functions
(`StraitsEastSandsVisual.hpp:144`, `:146`):

```cpp
static inline int cvId(int lane, int col) { return CV_START + lane*4 + col; }   // 18 sites
static inline int vlCvId(int item)        { return VLOR_CV_START + item; }      //  2 sites
```

and does one of two things with the port: `.isConnected()`, or **`.getPolyVoltage(v) / 10.f`**.

That `getPolyVoltage(v)` is the difference from Macro that matters. Macro's wrappers
(`macroCvVoltage(lane, param)`) take no voice. East's must, because channel = voice slot is
the whole East model. Some sites pass a live voice `v`; `MonsoonSandsManager.cpp:423` and `:492`
pass `0` with the comment `ch0 = V1`. Keep that explicit — do not add a defaulted voice
argument, because a dropped voice index would silently read voice 1 everywhere and nothing
would fail.

So the surface is Macro's shape with the voice threaded through:

```cpp
virtual rack::engine::Input* eastCvPort(int lane, int col)  = 0;
virtual rack::engine::Input* eastVoiceLorCvPort(int item)   = 0;
virtual rack::engine::Module* asModule()                    = 0;

bool  eastCvConnected(int lane, int col);
float eastCvVoltage(int lane, int col, int voice);     // poly — voice is NOT optional
bool  eastVoiceLorCvConnected(int item);
float eastVoiceLorCvVoltage(int item, int voice);
```

Follow `MacroTierSurface.hpp:46-75` for the wrapper bodies; they are the same null-guarded
shape.

## 4. The other 64 errors are the ripple, and they are mechanical

46 are `cannot convert 'StraitsEastSandsVisual*' to 'redDot::EastTierSurface*' in assignment` —
the cache assignment sites. They resolve when the concrete class inherits the surface. The rest
are pointer comparisons against `rack::engine::Module*`, which go through
`redDot::asModuleOrNull(p)` — **never `p->asModule()`**, which is pure virtual and segfaults on
a null cache. `test/lint_as_module_null.py` fails the suite on the bare form. That crash
happened on 2026-12-05 in this exact file.

## 5. The gate

- **The suite must be green**, and that is a real gate here: the 97 errors are the work, so a
  clean compile means the enumeration is satisfied.
- **The six wiring goldens must be UNCHANGED.** This touches no panel, so a golden that moves
  means something other than a retype happened.
- **`lint_as_module_null.py` must pass** — see §4.
- **Prove the behaviour is unchanged where it was right.** This is a type change: every read
  must return what it returned before. A member that was `-1` by default must still be. If you
  cannot test a path, say so and name it.

## 6. Scope

Only the retype. Do **not** build the East host band, touch `SandsEastFold`, or start Sends —
those come after. If the retype suggests a design change to the East tier, write it in your
report rather than doing it: this step is valuable precisely because it changes nothing but
types.

## 7. Non-negotiables from CLAUDE.md

- Verify against code and tests, never a plausible narrative. Prove a behaviour fix with a test
  that FAILS before and PASSES after. When in doubt, read the code.
- You cannot verify Rack things. Say "needs Rack feel-test" for what you cannot run.
- No backward compatibility for saved patches.
- Plain, direct writing. No "load-bearing", "delve", "crucial", "underscore", "navigate",
  "landscape", "foster", "pivotal". No construction metaphors. No "it's not X — it's Y".

Commits end with:
```
Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01NwkuvtoLbVAZwRhFfNo5t5
```

## 8. What the human will feel-test

A type change should be invisible. Say which of these you could not check:

1. An East chain with the Sands East Visual attached — per-voice spread, LOR gestures, and the
   CV inputs all behaving as before.
2. **No East attached at all** — the null-cache path, which is the 2026-12-05 crash case.
3. A Macro chain, unaffected — the Macro surface is not being touched and should prove it.
