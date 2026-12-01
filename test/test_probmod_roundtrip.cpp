// test_probmod_roundtrip.cpp ─ Step 0 of the probability-modifier unification
// (docs/design/PROBABILITY_MODIFIER_MODEL.md).
//
// PURPOSE: the REGRESSION ORACLE. Pins the CURRENT observable behaviour of the LOR
// (Length/Offset/Rotation) storage — through the CURRENT accessors — so that when the storage
// is later migrated to the unified len/off/rot[16][6] model (indexed by VoiceResolver::voiceSlot,
// slot 0 = V1 = mono), every set→get round-trip below must STILL hold bit-for-bit. If a later
// step breaks any of these, the migration changed behaviour and must be fixed.
//
// It deliberately tests through the ACTUAL current API surface — the two divergent conventions
// this refactor unifies:
//   MONO LOR : strandLenRef/OffRef/RotRef(strand)  +  strandLen/Off/Rot(strand)   [6 strands]
//   POLY LOR : direct arrays polyLen/Off/Rot[bank][lane]                          [15 banks × 4 lanes]
// and pins the VoiceResolver slot mapping (voiceSlot(V1)==0; poly bank b ↔ slot b+1) that the
// unified storage will index by.
//
// Sentinel strategy: every (which, index-space) cell gets a UNIQUE value, so any cross-strand,
// cross-voice, cross-lane, or mono↔poly leakage produces a mismatch on read-back.
//
// Build (mirrors test_voice_resolver.cpp):
//   g++ -std=c++17 -I. -I../src/dsp -I../src/dsp/engines -I../src/dsp/gates \
//       test_probmod_roundtrip.cpp \
//       ../src/dsp/engines/SequencerEngine.cpp ../src/dsp/engines/PatternEngine.cpp \
//       ../src/dsp/gates/GateState.cpp ../src/dsp/engines/ClockEngine.cpp \
//       -o /tmp/tpm && /tmp/tpm

#include <cstdint>
#include <iostream>
#include <sstream>
#include <string>

#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

static int g_pass = 0, g_fail = 0;
#define SUITE(n) std::cout << "\n\033[1;34m[" << (n) << "]\033[0m\n"
#define TEST(desc, ...) do { try { __VA_ARGS__; \
    std::cout << "  \033[32mok\033[0m  " << desc << "\n"; ++g_pass; } \
    catch (const std::exception& e) { \
    std::cout << "  \033[31mFAIL\033[0m " << desc << "  — " << e.what() << "\n"; ++g_fail; } } while(0)
#define EXPECT_EQ(a,b) do { if((a)!=(b)) { std::ostringstream _s; \
    _s << "EXPECT_EQ(" #a "," #b ") : " << (a) << " != " << (b); \
    throw std::runtime_error(_s.str()); } } while(0)
#define EXPECT_NEAR(a,b) do { double _d=(double)(a)-(double)(b); if(_d<0)_d=-_d; if(_d>1e-6){ \
    std::ostringstream _s; _s << "EXPECT_NEAR(" #a "," #b ") : " << (a) << " != " << (b); \
    throw std::runtime_error(_s.str()); } } while(0)

namespace SR = dotModular;   // STRAND_* enum lives in dotModular

// The 7 mono strands in QMIX-widened enum order (MEL=0,OCT=1,QMIX=2,RHYTHM=3,ACC=4,VAR=5,LEG=6).
// (Was 6 pre-QMIX with RHYTHM=2; QMIX inserted at 2 shifted RHYTHM→3, ACC→4, VAR→5, LEG→6.)
static const int kStrands[7] = {
    SR::STRAND_MELODY, SR::STRAND_OCTAVE, SR::STRAND_QMIX, SR::STRAND_RHYTHM,
    SR::STRAND_ACCENT, SR::STRAND_VARIATION, SR::STRAND_LEGATO
};
static const char* kStrandName[7] = { "MELODY","OCTAVE","QMIX","RHYTHM","ACCENT","VARIATION","LEGATO" };
static constexpr int kNStrands = 7;

// Unique sentinels per (item, strand) so any cross-strand or cross-item leak is caught.
// item: 0=len 1=off 2=rot. Kept in the legal-ish range but distinct.
static int monoSentinel(int item, int strandEnum) { return 100 + item * 10 + strandEnum; }
// Poly: unique per (item, bank, lane).
static int polySentinel(int item, int bank, int lane) { return 1000 + item*300 + bank*7 + lane; }  // *7: 7 poly lanes (SANDS CONSOLIDATION Step 2)

int main() {
    using VR = dotModular::VoiceResolver;

    // ── 0. Pin the addressing the unified storage will use ────────────────────
    SUITE("VoiceResolver slot mapping (the unified-storage index)");
    TEST("voiceSlot(V1) == 0  (mono is slot 0, not a bolted-on special case)", {
        EXPECT_EQ(VR::voiceSlot(VR::kMonoVoice), 0);
        EXPECT_EQ(VR::kMonoSlot, 0);
    });
    TEST("poly bank b  ↔  voiceSlot == b + 1  (V2->slot1 … V16->slot15)", {
        for (int v = VR::kFirstPoly; v <= VR::kLastVoice; ++v)
            EXPECT_EQ(VR::voiceSlot(v), VR::polyVoiceSlot(v));
    });
    TEST("16 slots total, slotToVoice inverts voiceSlot", {
        EXPECT_EQ(VR::kVoiceSlots, 16);
        for (int v = 1; v <= 16; ++v) EXPECT_EQ(VR::slotToVoice(VR::voiceSlot(v)), v);
    });

    SequencerEngine eng;

    // ── 1. MONO LOR round-trips through strand*Ref / strand* ───────────────────
    SUITE("Mono LOR: set via strand*Ref, read via strand* — all 7 strands, no leak");
    // Write every strand/item to a unique sentinel.
    for (int i = 0; i < kNStrands; ++i) {
        eng.strandLenRef(kStrands[i]) = monoSentinel(0, kStrands[i]);
        eng.strandOffRef(kStrands[i]) = monoSentinel(1, kStrands[i]);
        eng.strandRotRef(kStrands[i]) = monoSentinel(2, kStrands[i]);
    }
    for (int i = 0; i < kNStrands; ++i) {
        TEST(std::string("mono LEN round-trips for ") + kStrandName[i], {
            EXPECT_EQ(eng.strandLen(kStrands[i]), monoSentinel(0, kStrands[i]));
        });
        TEST(std::string("mono OFF round-trips for ") + kStrandName[i], {
            EXPECT_EQ(eng.strandOff(kStrands[i]), monoSentinel(1, kStrands[i]));
        });
        TEST(std::string("mono ROT round-trips for ") + kStrandName[i], {
            EXPECT_EQ(eng.strandRot(kStrands[i]), monoSentinel(2, kStrands[i]));
        });
    }
    TEST("mono strands do not alias each other (all 18 cells distinct on read-back)", {
        for (int i = 0; i < 6; ++i) {
            EXPECT_EQ(eng.strandLen(kStrands[i]), monoSentinel(0, kStrands[i]));
            EXPECT_EQ(eng.strandOff(kStrands[i]), monoSentinel(1, kStrands[i]));
            EXPECT_EQ(eng.strandRot(kStrands[i]), monoSentinel(2, kStrands[i]));
        }
    });

    // ── 2. POLY LOR round-trips through the direct arrays ──────────────────────
    SUITE("Poly LOR: set/read polyLen/Off/Rot[bank][lane] — 15 banks × 4 lanes, no leak");
    for (int b = 1; b < 16; ++b)
        for (int l = 0; l < SequencerEngine::PL_LANES; ++l) {
            eng.polyLenERef(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}) = polySentinel(0, b, l);
            eng.polyOffERef(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}) = polySentinel(1, b, l);
            eng.polyRotERef(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}) = polySentinel(2, b, l);
        }
    TEST("every poly (bank,lane) reads its OWN sentinel (no cross-bank / cross-lane leak)", {
        for (int b = 1; b < 16; ++b)
            for (int l = 0; l < SequencerEngine::PL_LANES; ++l) {
                EXPECT_EQ(eng.polyLenE(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}), polySentinel(0, b, l));
                EXPECT_EQ(eng.polyOffE(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}), polySentinel(1, b, l));
                EXPECT_EQ(eng.polyRotE(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}), polySentinel(2, b, l));
            }
    });

    // ── 2a. Editor-order poly accessor: pins the editor==engine lane identity ──
    // The unified [16][7] storage is EDITOR-ordered. polyLOR/polyLORRef present the
    // poly storage in editor order; the editor→engine mapping is IDENTITY (lane-index
    // unification — the old EDITOR_TO_ENGINE_LANE_QMIX table is deleted), so editor
    // lane ed and engine lane ed address the SAME cell. A lane-swap in the physical
    // merge is still caught here.
    SUITE("Poly LOR editor-order accessor: editorLane==PL_ engine lane (identity, 5 lanes)");
    TEST("polyLOR(bank, editorLane, item) reads the identity-mapped engine cell", {
        for (int b = 1; b < 16; ++b)
            for (int ed = 0; ed < SequencerEngine::PL_LANES; ++ed) {   // 5 poly editor lanes (PL_LANES incl QMIX)
                int engLane = ed;   // identity (editor == engine since lane-index unification)
                // reading via editor lane `ed` must return the sentinel stored at engine lane `engLane`
                EXPECT_EQ(eng.polyLOR(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{ed}, SequencerEngine::LOR_LEN), polySentinel(0, b, engLane));
                EXPECT_EQ(eng.polyLOR(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{ed}, SequencerEngine::LOR_OFF), polySentinel(1, b, engLane));
                EXPECT_EQ(eng.polyLOR(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{ed}, SequencerEngine::LOR_ROT), polySentinel(2, b, engLane));
            }
    });
    TEST("polyLORRef(editorLane) and polyLenE(engineLane) address the SAME unified cell", {
        // write via the editor-order ref at editor lane ed; the engine-order accessor at the
        // same index (identity) must read the same value, and the editor-order reader must
        // round-trip. Proves the two accessor families agree post-merge.
        for (int b = 1; b < 16; ++b)
            for (int ed = 0; ed < SequencerEngine::PL_LANES; ++ed) {
                int engLane = ed;   // identity (editor == engine since lane-index unification)
                int val = 7000 + b*5 + ed;
                eng.polyLORRef(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{ed}, SequencerEngine::LOR_LEN) = val;
                EXPECT_EQ(eng.polyLOR(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{ed}, SequencerEngine::LOR_LEN), val);   // editor round-trip
                EXPECT_EQ(eng.polyLenE(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{engLane}), val);                       // engine accessor agrees
            }
        // restore the sentinels (engine-order) for later suites
        for (int b = 1; b < 16; ++b)
            for (int l = 0; l < SequencerEngine::PL_LANES; ++l)
                eng.polyLenERef(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}) = polySentinel(0, b, l);
    });

    // ── 3. Mono ↔ poly independence (separate storage today; must still hold as
    //       distinct SLOTS after unification: slot 0 vs slots 1..15) ────────────
    SUITE("Mono and poly storage are independent (writing one never disturbs the other)");
    TEST("mono values intact after all poly writes", {
        for (int i = 0; i < kNStrands; ++i) {
            EXPECT_EQ(eng.strandLen(kStrands[i]), monoSentinel(0, kStrands[i]));
            EXPECT_EQ(eng.strandOff(kStrands[i]), monoSentinel(1, kStrands[i]));
            EXPECT_EQ(eng.strandRot(kStrands[i]), monoSentinel(2, kStrands[i]));
        }
    });
    TEST("re-writing mono does not perturb any poly cell", {
        for (int i = 0; i < kNStrands; ++i) eng.strandLenRef(kStrands[i]) = monoSentinel(0, kStrands[i]) + 1;
        for (int b = 1; b < 16; ++b)
            for (int l = 0; l < SequencerEngine::PL_LANES; ++l)
                EXPECT_EQ(eng.polyLenE(dotModular::VoiceResolver::slot(b + 1), dotModular::LaneId{l}), polySentinel(0, b, l));
    });

    // ── 4. Spread storage on the engine: ONE store, pe.cachedPolySpread[voiceSlot][lane],
    //       row 0 = V1. CA7 (2026-12-01) deleted SequencerEngine::spread[16][7] and its
    //       spreadE/spreadERef accessors — it held V1 in row 0 and nothing in rows 1..15 while
    //       cachedPolySpread held rows 1..nPoly and nothing in row 0, two arrays of identical
    //       dimensions each using the rows the other did not. The engine→editor permutation the
    //       old accessors "absorbed" had become the identity (editorLane() clamps and returns),
    //       which is why the conversion this suite used to pin no longer exists to pin. What is
    //       still worth pinning is that the surviving store covers EVERY voice row including V1,
    //       and that the publish path records coverage for V1 the same as for the poly voices. ──
    SUITE("Spread engine storage: ONE store covers every voiceSlot incl. V1, no aliasing, coverage recorded");
    TEST("setPolySpread round-trips at every (voiceSlot, lane), V1's row included", {
        for (int slot = 0; slot < SequencerEngine::kVoiceSlots; ++slot)
            for (int engLane = 0; engLane < SequencerEngine::PL_LANES; ++engLane) {
                float val = 0.01f * slot + 0.001f * engLane - 0.5f;   // distinct bipolar sentinel
                eng.pe.setPolySpread(slot, engLane, val);
                EXPECT_NEAR(eng.pe.cachedPolySpread[slot][engLane], val);
                // the coverage bitmask now records V1 too — before CA7 row 0 had no publisher,
                // so the read-before-publish check that caught the VAR/LEG gap skipped V1
                EXPECT_EQ(eng.pe.polySpreadWritten(slot, engLane), true);
            }
    });
    TEST("distinct slots/lanes never alias (no cross-voice / cross-lane spread leak)", {
        for (int slot = 0; slot < SequencerEngine::kVoiceSlots; ++slot)
            for (int engLane = 0; engLane < SequencerEngine::PL_LANES; ++engLane)
                EXPECT_NEAR(eng.pe.cachedPolySpread[slot][engLane], 0.01f * slot + 0.001f * engLane - 0.5f);
    });
    TEST("spread storage is independent of lorStore_ (writing spread leaves LOR intact)", {
        // LOR mono slot-0 sentinels from suite 1 must survive spread writes above.
        for (int i = 0; i < kNStrands; ++i)
            EXPECT_EQ(eng.strandLen(kStrands[i]), monoSentinel(0, kStrands[i]) + 1); // +1 from suite-3 rewrite
    });

    // ── 5. Probability *Random storage (item 4 prep): pin mono + poly probability arrays through
    //       their current access so the [16][6][16] unification is provably behaviour-preserving. ──
    SUITE("Probability *Random storage round-trips (regression net for the [16][6][16] unification)");
    {
        PatternEngine pe;
        // Seed each mono strand array with a distinct per-(strand,step) value.
        auto seedMono = [&](std::array<float, dotModular::kStepStorage>& arr, float base) {   // the STORAGE width (Stage 2a)
            for (int s = 0; s < 16; ++s) arr[s] = base + 0.001f * s; };
        seedMono(pe.melodyRandom,    0.10f);
        seedMono(pe.octaveRandom,    0.20f);
        seedMono(pe.rhythmRandom,    0.30f);
        seedMono(pe.accentRandom,    0.40f);
        seedMono(pe.variationRandom, 0.50f);
        seedMono(pe.legatoRandom,    0.60f);
        // finalRandomByStrand (the mono accessor) must map each strand to its own array.
        struct { int strand; float base; } mc[] = {
            {dotModular::STRAND_MELODY,0.10f},{dotModular::STRAND_OCTAVE,0.20f},
            {dotModular::STRAND_RHYTHM,0.30f},{dotModular::STRAND_ACCENT,0.40f},
            {dotModular::STRAND_VARIATION,0.50f},{dotModular::STRAND_LEGATO,0.60f},
        };
        TEST("mono finalRandomByStrand maps each strand to its own *Random array (all steps)", {
            for (auto& c : mc)
                for (int s = 0; s < 16; ++s)
                    EXPECT_NEAR(pe.finalRandomByStrand(c.strand, s), c.base + 0.001f * s);
        });
        // Poly rows via polyRandom(bank, engLane): distinct per (voice, lane, step).
        for (int v = 0; v < 15; ++v)
            for (int s = 0; s < 16; ++s) {
                pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_REST})[s]   = 1.0f + v * 0.1f + s * 0.001f;
                pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_MELODY})[s] = 2.0f + v * 0.1f + s * 0.001f;
                pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_OCTAVE})[s] = 3.0f + v * 0.1f + s * 0.001f;
                pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_ACCENT})[s] = 4.0f + v * 0.1f + s * 0.001f;
            }
        TEST("poly rows hold distinct per-(voice,lane,step) values, no aliasing", {
            for (int v = 0; v < 15; ++v)
                for (int s = 0; s < 16; ++s) {
                    EXPECT_NEAR(pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_REST})[s],   1.0f + v * 0.1f + s * 0.001f);
                    EXPECT_NEAR(pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_MELODY})[s], 2.0f + v * 0.1f + s * 0.001f);
                    EXPECT_NEAR(pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_OCTAVE})[s], 3.0f + v * 0.1f + s * 0.001f);
                    EXPECT_NEAR(pe.polyRandom(dotModular::VoiceResolver::slot(v + 1 + 1), dotModular::LaneId{SequencerEngine::PL_ACCENT})[s], 4.0f + v * 0.1f + s * 0.001f);
                }
        });
        TEST("mono and poly probability storage are independent (no cross-write)", {
            // mono still intact after all poly writes
            for (auto& c : mc)
                EXPECT_NEAR(pe.finalRandomByStrand(c.strand, 7), c.base + 0.001f * 7);
        });
    }

    std::cout << "\n\033[1m" << g_pass << " passed, " << g_fail << " failed\033[0m\n";
    return g_fail ? 1 : 0;
}
