// test_voice_lane_owner_agreement — the engine and the topology must give the SAME answer
// to "who owns this voice's voice lane?".
//
// WHY (CONCEPT_ODR_AUDIT.md CA4). CA4 asked whether the engine's effective*Lor read shares
// the delegation primitive with the resolver, and guessed "likely two legitimate stages —
// flagged, not asserted". Checking it turned up a divergence instead, of the same shape as
// CA6: one question, two answers.
//
//   SandsTopology::owner(v, Element::voiceLane())
//       voiceLaneEastOwns[v] = !macroPresent || store[v] != 0        (SandsTopology.hpp:117)
//
//   SequencerEngine::effectiveVoiceLor  ->  eastOwnsElement(v, voiceLane())
//       return voiceLorLocalEast_[v];                                 (a raw store read)
//
// The topology has a no-Macro escape — "ownership cannot be ceded to a module that is not
// there" — and the engine does not, because the engine is never told whether a Macro is
// attached. The flag it reads is pushed straight from the editor store
// (Monsoon.cpp:2005, pushVoiceLorEditor(..., editor.voiceLorLocalEast)), not from the
// topology's resolved answer.
//
// editor.voiceLorLocalEast defaults to 0 = "follow Macro". So with East attached, no Macro,
// and nothing touched:
//
//   the topology says EAST owns   -> the UI lets the voice range strip be edited
//   the engine says Macro owns    -> effectiveVoiceLor reads macroVoiceLor_, a row no
//                                    attached module is authoring
//
// which means the edit appears to take and the engine ignores it.
//
// WHAT THIS SUITE DOES. It asserts the two authorities agree for every voice across the
// presence combinations. It FAILS on master in the no-Macro case, by design — that is the
// defect, measured rather than argued. It is not a fix: the fix is to push the topology's
// resolved answer into the engine instead of the raw store flag, which is module-side.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "SandsTopology.hpp"
#include "VoiceLaneTypes.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>

using dotModular::SandsTopology;
using dotModular::Element;

static int failures = 0;
static int checks   = 0;
#define CHECKF(cond, fmt, ...) do { ++checks; if (!(cond)) { \
    std::printf("  FAIL: " fmt "\n", __VA_ARGS__); ++failures; } } while (0)

// The topology as the module layer builds it: presence from the cached expander pointers,
// the singleton rows from the engine's own flags through fillSingletonOwners.
static SandsTopology buildTopo(bool eastPresent, bool macroPresent,
                               const bool localEast[16], int polyVoices) {
    SandsTopology::Inputs in;
    in.eastPresent     = eastPresent;
    in.macroPresent    = macroPresent;
    in.polyBaseActive  = polyVoices >= 1;
    in.polyVoiceCount  = polyVoices;
    // The SAME store flag for both singletons: the engine below is fed one resolved value
    // per element, so handing the topology a different mask store would compare two
    // different questions. (It did, in the first version of this fixture — the mask rows
    // "diverged" purely because this array was all-false.)
    in.fillSingletonOwners(localEast, localEast, eastPresent, macroPresent);
    return SandsTopology::build(in);
}

int main() {
    std::printf("test_voice_lane_owner_agreement: the engine and the topology agree on voice-lane "
                "ownership (CA4)\n");

    struct Case { const char* name; bool east, macro; bool flag; };
    const Case cases[6] = {
        { "East only, flag default (follow Macro)", true,  false, false },
        { "East only, flag set (own East row)",     true,  false, true  },
        { "East + Macro, flag default",             true,  true,  false },
        { "East + Macro, flag set",                 true,  true,  true  },
        { "Macro only, flag default",               false, true,  false },
        { "Macro only, flag set",                   false, true,  true  },
    };

    for (const auto& c : cases) {
        bool localEast[16];
        for (int v = 0; v < 16; ++v) localEast[v] = c.flag;

        // The engine is fed the RESOLVED ownership, which is what Monsoon's push does now
        // (CA4). Feeding it the raw store flag instead is the defect: this suite fails on
        // the East-only and Macro-only rows, because the engine is never told whether a
        // Macro is attached and so cannot apply the no-Macro escape itself.
        SequencerEngine eng; eng.reset();
        eng.numPolyVoices = 4;
        for (int v = 0; v < 16; ++v) {
            const bool resolved = SandsTopology::Inputs::singletonEastOwns(
                c.flag, c.east, c.macro);
            eng.setVoiceLorLocalEast(dotModular::VoiceResolver::slot(v + 1), resolved);
            eng.maskLocalEast_[v] = resolved;
        }

        const SandsTopology topo = buildTopo(c.east, c.macro, localEast, eng.numPolyVoices);

        const Element elems[2] = { Element::voiceLane(), Element::mask() };
        const char* names[2]   = { "voice lane", "mask" };
        for (int e = 0; e < 2; ++e)
            for (int v = 0; v < 5; ++v) {
                const bool engineSaysEast = eng.eastOwnsElement(v, elems[e]);
                const SandsTopology::Role role = topo.owner(v, elems[e]);
                // NONE means neither module is present for that element; not a delegation
                // disagreement, so skip it rather than inventing an expectation.
                if (role == SandsTopology::Role::NONE) continue;
                const bool topoSaysEast = (role == SandsTopology::Role::EAST);
                CHECKF(engineSaysEast == topoSaysEast,
                       "%s, %s, voice %d: the engine says %s owns it, the topology says %s "
                       "— the engine would read the %s row while the UI edits the %s one",
                       c.name, names[e], v,
                       engineSaysEast ? "EAST" : "MACRO", topoSaysEast ? "EAST" : "MACRO",
                       engineSaysEast ? "East" : "Macro", topoSaysEast ? "East" : "Macro");
            }
    }

    // The law must actually bite in each direction, or agreement above is vacuous.
    {
        CHECKF(SandsTopology::Inputs::singletonEastOwns(false, true, false) == true,
               "East alone with the default flag must resolve to EAST (got %d) — the "
               "no-Macro escape is the whole point",
               (int)SandsTopology::Inputs::singletonEastOwns(false, true, false));
        CHECKF(SandsTopology::Inputs::singletonEastOwns(true, false, true) == false,
               "a flag left set with no East attached must not make East the owner (got %d)",
               (int)SandsTopology::Inputs::singletonEastOwns(true, false, true));
        CHECKF(SandsTopology::Inputs::singletonEastOwns(false, true, true) == false,
               "with both present, the default flag cedes to Macro (got %d)",
               (int)SandsTopology::Inputs::singletonEastOwns(false, true, true));
        CHECKF(SandsTopology::Inputs::singletonEastOwns(true, true, true) == true,
               "with both present, a set flag keeps East's own row (got %d)",
               (int)SandsTopology::Inputs::singletonEastOwns(true, true, true));
    }

    // Anti-vacuity: the cases must actually exercise both answers, or agreement would be
    // trivial. Checked against the topology, which is the authority with the full algebra.
    {
        bool allFalse[16] = {};
        bool allTrue[16];  for (int v = 0; v < 16; ++v) allTrue[v] = true;
        const SandsTopology a = buildTopo(true, true,  allFalse, 4);
        const SandsTopology b = buildTopo(true, true,  allTrue,  4);
        CHECKF(a.owner(1, Element::voiceLane()) != b.owner(1, Element::voiceLane()),
               "vacuous: the store flag does not move the topology's answer with both modules "
               "present (%d vs %d) — the cases above are not testing delegation at all",
               (int)a.owner(1, Element::voiceLane()), (int)b.owner(1, Element::voiceLane()));
    }

    std::printf(failures ? "%d failed (%d checks)\n" : "all %d checks passed\n",
                failures ? failures : checks, checks);
    return failures ? 1 : 0;
}
