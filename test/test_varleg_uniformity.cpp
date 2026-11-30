// test_varleg_uniformity — VAR and LEG get no special treatment.
//
// "To be clear var and legato should not be getting special treatment" (Rodney, 2026-11-30).
//
// WHAT WAS SPECIAL. Every lane's per-voice reading position comes from
// polyLaneStep(lane, voice): the voice's own window (effectiveLaneLor) advanced on the
// voice's own tick (laneTickV_), with no delegation check. VAR and LEG ALSO had a second
// accessor — getVariationStepForVoice / getLegatoStepForVoice — which consulted
// varlegLocalEast_[voice][lane] and, by default, returned V1's position instead. So a V2..V16
// VAR or LEG lane mirrored V1 unless the East panel opted out, while a MELODY lane in the same
// state read its own position. Two read paths for two lanes, one for the other five — and the
// gate code used the privileged path.
//
// Both accessors and the flag are deleted. This suite pins the uniformity so it cannot come
// back one `if` at a time:
//
//   1. ONE FORMULA, SEVEN LANES. For every lane, polyLaneStep(lane, voice) equals
//      getStrandIdx(laneTickV_[voice][strand], L, O, R) over the voice's own window. The SAME
//      expression, evaluated in a loop over allLanes() with no per-lane branch — so a future
//      special case for any lane fails here.
//   2. A DIALED WINDOW DIVERGES FROM V1, for VAR and LEG exactly as for MELODY, and identical
//      window + tick gives identical reads on all seven.
//   2c. THE DISCRIMINATING LEG. Legs 1 and 2 would have passed BEFORE the retirement too:
//      polyLaneStep was always uniform — the privileged path was the separate accessor, not
//      this one. So 2c goes to the consumer: nvIdxForVoice used to read V1's cell by default,
//      so with V1's VAR tick frozen it could return only ONE note length however far the
//      voice's own tick walked. It now tracks the voice's own cell.
//   3. NO SECOND ACCESSOR EXISTS. A source-text pin (the test_warp_voice_isolation B3
//      precedent) that the deleted names are gone from the engine, so reintroducing a
//      VAR/LEG-only read path is caught at test time rather than in a feel-test months later.
//
// Compile: engine. Registered in test/run_all.sh.
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using dotModular::VoiceResolver;
using dotModular::LaneId;

static int failures = 0;
static int checks   = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { std::printf("  FAIL: %s\n", msg); ++failures; } } while (0)

// Editor lane == engine strand (identity since the lane-index unification), so the LaneId
// doubles as the strand index for laneTickV_.
static int strandOf(LaneId l) { return l.l; }

static std::string slurp(const char* path) {
    std::ifstream f(path);
    std::ostringstream ss; ss << f.rdbuf();
    return ss.str();
}

int main() {
    std::printf("test_varleg_uniformity: VAR and LEG read their own position like every other lane\n");
    char msg[220];

    const auto V3 = VoiceResolver::slot(3);   // voiceSlot 2
    const int  L = 6, O = 4, R = 2;           // a dialed window, deliberately non-identity

    // ── 1 + 2. One formula over all seven lanes, and divergence from V1 ──────────────────
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        // Dial the SAME non-identity window on every lane of V3, so no lane can pass by
        // accident of being left at identity.
        for (const LaneId& lane : dotModular::allLanes()) {
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_LEN) = L;
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_OFF) = O;
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_ROT) = R;
        }
        eng.refreshLaneLatchesForVoice(V3.v);   // (C1) accept at the voice's frame edge

        int divergedLanes = 0;
        for (const LaneId& lane : dotModular::allLanes()) {
            const int strand = strandOf(lane);
            bool formulaOK = true, inWindow = true;
            int diverged = 0;
            for (int tick = 0; tick < 40; ++tick) {
                // The voice walks its OWN tick; V1 stays on the global lane tick.
                eng.laneTickV_[V3.v][strand] = tick;
                eng.laneTick_[strand]        = tick;

                int el, eo, er; SequencerEngine::LaneDir ed;
                eng.effectiveLaneLor(V3, lane, el, eo, er, ed);
                const int want = eng.getStrandIdx(eng.laneTickV_[V3.v][strand], el, eo, er);
                const int got  = eng.polyLaneStep(lane, V3);
                if (got != want) formulaOK = false;
                // The dialed window means the read lands inside [O, O+L) on the ring.
                if (got < O || got >= O + L) inWindow = false;
                // V1 reads the SAME tick through the GLOBAL window (identity at reset), so a
                // dialed per-voice window has to pull the voice off V1's cell somewhere.
                if (got != eng.getStrandIdx(eng.laneTick_[strand], 16, 0, 0)) ++diverged;
            }
            std::snprintf(msg, sizeof msg,
                "lane %d: polyLaneStep == getStrandIdx(own tick, own L/O/R) — the same formula as every other lane",
                lane.l);
            CHECK(formulaOK, msg);
            std::snprintf(msg, sizeof msg, "lane %d: the dialed window (L%d O%d R%d) confines the read to [%d,%d)",
                          lane.l, L, O, R, O, O + L);
            CHECK(inWindow, msg);
            std::snprintf(msg, sizeof msg,
                "lane %d: a dialed per-voice window DIVERGES from V1's cell (got %d divergent ticks of 40)",
                lane.l, diverged);
            CHECK(diverged > 0, msg);
            if (diverged > 0) ++divergedLanes;
        }
        std::snprintf(msg, sizeof msg,
            "ALL SEVEN lanes diverge from V1 on a dialed window (got %d of %d) — VAR and LEG included",
            divergedLanes, (int)dotModular::allLanes().size());
        CHECK(divergedLanes == (int)dotModular::allLanes().size(), msg);
    }

    // ── 2b. VAR and LEG are not distinguishable from MELODY by behaviour ─────────────────
    // Same window, same tick, every lane: the read must be the SAME NUMBER for all seven.
    // If any lane kept a private read path, it would answer differently here.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        for (const LaneId& lane : dotModular::allLanes()) {
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_LEN) = L;
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_OFF) = O;
            eng.polyLORRef(V3, lane, SequencerEngine::LOR_ROT) = R;
        }
        eng.refreshLaneLatchesForVoice(V3.v);
        bool allAgree = true;
        for (int tick = 0; tick < 40; ++tick) {
            for (const LaneId& lane : dotModular::allLanes())
                eng.laneTickV_[V3.v][strandOf(lane)] = tick;
            const int ref = eng.polyLaneStep(dotModular::allLanes()[0], V3);
            for (const LaneId& lane : dotModular::allLanes())
                if (eng.polyLaneStep(lane, V3) != ref) allAgree = false;
        }
        CHECK(allAgree, "identical window + identical tick => identical read on all seven lanes "
                        "(VAR/LEG answer exactly as MELODY does)");
    }

    // ── 2c. THE DISCRIMINATING LEG: the CONSUMER follows the voice's own VAR cell ───────
    // Legs 1 and 2 pin polyLaneStep, which was ALWAYS uniform — they would have passed before
    // the retirement too, because the privileged path was the separate accessor, not this one.
    // What actually changed is which accessor the gate code calls. nvIdxForVoice used to read
    // getVariationStepForVoice, i.e. V1's cell by default; it now reads polyLaneStep. So: hold
    // V1's VAR tick FIXED, walk only V3's own tick, and the note-length index must move. Under
    // the old law it could not — it was sampling one frozen V1 cell.
    {
        SequencerEngine eng; eng.reset(); eng.numPolyVoices = 4;
        const LaneId VAR{SequencerEngine::PL_VARIATION};
        eng.polyLORRef(V3, VAR, SequencerEngine::LOR_LEN) = L;
        eng.polyLORRef(V3, VAR, SequencerEngine::LOR_OFF) = O;
        eng.polyLORRef(V3, VAR, SequencerEngine::LOR_ROT) = R;
        eng.refreshLaneLatchesForVoice(V3.v);
        eng.laneTick_[dotModular::STRAND_VARIATION] = 0;   // V1 FROZEN on cell 0 for the whole sweep
        // Seed V3's own VAR draw row with a VARIED shape (a fresh engine's row is uniform, so
        // every cell would yield the same note length and the leg could not discriminate).
        // Same seeding approach test_per_voice_articulation uses.
        for (int i = 0; i < 32; ++i)
            eng.pe.polyRandom(V3, VAR)[i] = (float)(i % 8) / 8.0f;

        PatternInput in{};
        in.variationAmount   = 0.85f;   // without this getNoteLenIdx ignores the draw entirely
        in.noteVariationMask = 0b111;   // all triplet/1-32 values legal
        eng.lastStepResult.nvIdx = 0;   // no clamp pressure: mono claims the slowest note, so
                                        // the max() clamp always yields the voice's own index
        int distinctCells = 0, distinctNv = 0;
        int seenCell[64] = {0}, seenNv[64] = {0};
        for (int tick = 0; tick < 64; ++tick) {
            eng.laneTickV_[V3.v][dotModular::STRAND_VARIATION] = tick;
            const int cell = eng.polyLaneStep(VAR, V3);
            // Warp the seeded draw into the row nvIdxForVoice reads — the same call the gate
            // code makes right before it (executeModeB's refreshPolyRandomCell for PL_VARIATION).
            eng.refreshPolyRandomCell(V3, VAR, cell);
            const int nv   = eng.nvIdxForVoice(V3, in);
            if (cell >= 0 && cell < 64 && !seenCell[cell]) { seenCell[cell] = 1; ++distinctCells; }
            if (nv   >= 0 && nv   < 64 && !seenNv[nv])     { seenNv[nv]   = 1; ++distinctNv;   }
        }
        std::snprintf(msg, sizeof msg,
            "V3's own VAR tick visits %d distinct cells while V1 is frozen (want the window's %d)",
            distinctCells, L);
        CHECK(distinctCells == L, msg);
        std::snprintf(msg, sizeof msg,
            "nvIdxForVoice MOVES with V3's own cell (%d distinct note lengths) — under the old law it "
            "sampled V1's single frozen cell and could only ever return one value",
            distinctNv);
        CHECK(distinctNv > 1, msg);
    }

    // ── 2d. The mono-slot accessor equivalence the scan's collapsed branch rests on ─────
    // stepAdvanceStrandIdx used to branch: effectiveMonoLaneLor(strand) for the mono slot,
    // effectiveLaneLor(bank, lane) for everyone else, justified as "the two stores are NOT
    // interchangeable". For the LENGTH they are, and the call site reads only the length. This
    // pins that: for EVERY lane, the two accessors agree on L/O/R at the mono slot, and differ
    // only in the direction they report. If anyone later makes the mono strand store diverge
    // from lorStore_[0], this fires instead of the scan silently changing its bound.
    {
        SequencerEngine eng; eng.reset();
        // Dial a distinct window per lane so agreement cannot be an artefact of identity rows.
        for (const LaneId& lane : dotModular::allLanes()) {
            eng.lorRef(lane.l, SequencerEngine::LOR_LEN) = 3 + lane.l;
            eng.lorRef(lane.l, SequencerEngine::LOR_OFF) = 1 + (lane.l % 4);
            eng.lorRef(lane.l, SequencerEngine::LOR_ROT) = lane.l % 3;
        }
        const auto M = VoiceResolver::mono();
        bool lorAgrees = true, dirStoresExist = true;
        for (const LaneId& lane : dotModular::allLanes()) {
            int ml, mo, mr; SequencerEngine::LaneDir md;
            int pl, po, pr; SequencerEngine::LaneDir pd;
            eng.effectiveMonoLaneLor(lane.l, ml, mo, mr, md);
            eng.effectiveLaneLor(M, lane, pl, po, pr, pd);
            if (ml != pl || mo != po || mr != pr) lorAgrees = false;
            (void)md; (void)pd;   // the ONE field that may differ: laneDir_ vs laneDirV_[0]
            dirStoresExist = dirStoresExist && (lane.l >= 0 && lane.l < dotModular::NUM_STRANDS);
        }
        CHECK(lorAgrees, "mono slot: effectiveMonoLaneLor and effectiveLaneLor agree on L/O/R for all "
                         "seven lanes (so the scan's bound is the same through either accessor)");
        CHECK(dirStoresExist, "every lane indexes a real direction row (the one field the two accessors "
                              "may legitimately disagree on)");
    }

    // ── 3. The deleted names must stay deleted ──────────────────────────────────────────
    {
        const std::string hpp = slurp("src/dsp/engines/SequencerEngine.hpp");
        const std::string cpp = slurp("src/dsp/engines/SequencerEngine.cpp");
        CHECK(!hpp.empty() && !cpp.empty(), "the engine sources were readable (run from the repo root)");
        // Declarations/definitions, not the comments that record the retirement — so look for
        // the call/declaration shapes rather than the bare names.
        for (const char* pat : { "varlegLocalEast_[", "bool varlegDelegated(", "setVarlegLocalEast(VoiceSlot",
                                 "int getVariationStepForVoice(VoiceSlot", "int getLegatoStepForVoice(VoiceSlot" }) {
            std::snprintf(msg, sizeof msg,
                "the engine header no longer declares/uses `%s` — a VAR/LEG-only read path must not come back", pat);
            CHECK(hpp.find(pat) == std::string::npos, msg);
        }
        for (const char* pat : { "SequencerEngine::getVariationStepForVoice",
                                 "SequencerEngine::getLegatoStepForVoice",
                                 "varlegDelegated(" }) {
            std::snprintf(msg, sizeof msg, "the engine .cpp no longer defines/calls `%s`", pat);
            CHECK(cpp.find(pat) == std::string::npos, msg);
        }
    }

    if (failures == 0) { std::printf("%d passed, 0 failed\n", checks); return 0; }
    std::printf("%d failed\n", failures);
    return 1;
}
