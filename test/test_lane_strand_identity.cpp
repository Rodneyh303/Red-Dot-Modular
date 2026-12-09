// test_lane_strand_identity.cpp — the law LaneMapping.hpp states and nothing checked.
//
// "editor lane == strand index (identity)" (LaneMapping.hpp). The strand renumber
// (RHYTHM 2->3, ACCENT 3->4, VARIATION 4->5, LEGATO 5->6) exists precisely to make that
// true, and the comments there still carry the "(was N)" receipts.
//
// WHAT WENT WRONG WITHOUT IT: MonsoonExpanderManager carried a STRND[7] lookup holding the
// PRE-renumber order {RHYTHM, MELODY, OCTAVE, ACCENT, QMIX, VARIATION, LEGATO} = {3,0,1,4,2,5,6},
// indexed by a PL_* lane, to write Macro's authored LOR into the mono strands. Five of the
// seven entries were wrong, so a window dragged on MELODY landed on REST, OCTAVE's landed on
// MELODY, and so on. VARIATION and LEGATO were the only fixed points of that permutation —
// they had been appended in the NEW order when the table was widened 5->7, while the first
// five kept the old one. In Rack it presented as "only variation reverses on macro", and it
// survived a renumber and a widening because the comment above it described the stale order
// as if it were deliberate.
//
// This test pins the law itself, both directions, so a lane/strand mix-up fails here rather
// than as a lane that plays someone else's window. lint_no_lane_strand_table.py forbids the
// lookup table from coming back; this is the value side of the same rule.
//
// Rack-free: pure index algebra over SequencerEngine's converters and the enums.
// Build: test/run_all.sh entry "test_lane_strand_identity|$SE $GS $PE $CE".
#include <cstdio>

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

static int checks = 0, failures = 0;
static void CHECK(bool ok, const char* what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what); }
}

int main() {
    std::printf("== lane/strand identity: the mapping LaneMapping.hpp states is the identity ==\n");

    char msg[224];

    // 1. strandLaneId is the identity over every strand. This is the converter the feeds and
    //    the engine already route through; anything writing a lane must agree with it.
    for (int s = 0; s < dotModular::NUM_STRANDS; ++s) {
        const int lane = SequencerEngine::strandLaneId(s).l;
        std::snprintf(msg, sizeof msg, "strandLaneId(strand %d) == lane %d (got %d)", s, s, lane);
        CHECK(lane == s, msg);
    }

    // 2. The named constants line up pairwise. If a future renumber moves one side only,
    //    this is the check that names which pair broke.
    struct Pair { const char* name; int lane; int strand; };
    const Pair pairs[] = {
        { "MELODY",    SequencerEngine::PL_MELODY,    dotModular::STRAND_MELODY    },
        { "OCTAVE",    SequencerEngine::PL_OCTAVE,    dotModular::STRAND_OCTAVE    },
        { "QMIX",      SequencerEngine::PL_QMIX,      dotModular::STRAND_QMIX      },
        { "REST",      SequencerEngine::PL_REST,      dotModular::STRAND_RHYTHM    },
        { "ACCENT",    SequencerEngine::PL_ACCENT,    dotModular::STRAND_ACCENT    },
        { "VARIATION", SequencerEngine::PL_VARIATION, dotModular::STRAND_VARIATION },
        { "LEGATO",    SequencerEngine::PL_LEGATO,    dotModular::STRAND_LEGATO    },
    };
    for (const Pair& p : pairs) {
        std::snprintf(msg, sizeof msg, "%s: lane %d == strand %d", p.name, p.lane, p.strand);
        CHECK(p.lane == p.strand, msg);
    }

    // 3. The two counts are the same, so "7 lanes" and "7 strands" cannot drift apart.
    std::snprintf(msg, sizeof msg, "PL_LANES (%d) == NUM_STRANDS (%d)",
                  (int)SequencerEngine::PL_LANES, (int)dotModular::NUM_STRANDS);
    CHECK((int)SequencerEngine::PL_LANES == (int)dotModular::NUM_STRANDS, msg);

    // 4. The permutation that shipped must now be detectable as wrong. This is the exact
    //    table that was in MonsoonExpanderManager, kept here as data: if the identity ever
    //    stops holding, this is what the mistake looks like.
    // LITERALS, DELIBERATELY. This section records what shipped on 2026-12-07, and a
    // historical record must not be written in today's constants: the first version of
    // this test built the table from STRAND_* names, so the 2026-12-09 lane reorder
    // silently re-interpreted the history and the counts below became 7 wrong / 0 fixed.
    // The table that shipped was these seven numbers, whatever the names mean now.
    const int shipped[7] = { 3, 0, 1, 4, 2, 5, 6 };   // the STRND[7] in MonsoonExpanderManager
    int wrong = 0, fixedPoints = 0;
    for (int lane = 0; lane < 7; ++lane) (shipped[lane] == lane) ? ++fixedPoints : ++wrong;
    std::snprintf(msg, sizeof msg,
                  "the shipped table was a real permutation: 5 wrong, 2 fixed points (got %d wrong, %d fixed)",
                  wrong, fixedPoints);
    CHECK(wrong == 5 && fixedPoints == 2, msg);

    // Its fixed points were indices 5 and 6, which under the numbering IN FORCE THEN were
    // VARIATION and LEGATO -- which is why only variation reversed on Macro. (Under the
    // 2026-12-09 order those indices are REST and ACCENT; the history is about the numbers.)
    std::snprintf(msg, sizeof msg,
                  "its fixed points were indices 5 and 6 (VARIATION/LEGATO as numbered then), "
                  "so only those two lanes behaved -- the reported symptom");
    CHECK(shipped[5] == 5 && shipped[6] == 6 && shipped[0] != 0, msg);

    if (failures) { std::printf("%d FAILURE(S) of %d checks\n", failures, checks); return 1; }
    std::printf("ALL PASS (%d checks)\n", checks);
    return 0;
}
