// test_ui_to_resolver.cpp — CC_PROMPT_UI_TO_RESOLVER_SPEC: the ONE-PRODUCER contract
// suite. The spec's five contract invariants, at the layer the unit rig can see (the
// engine + the resolver); the rig-invisible halves (the module's step cache, the
// widget routing) are pinned STRUCTURALLY here — the B3 "grep in test" precedent from
// test_warp_voice_isolation — because no Rack host exists in this rig.
//
// THE SPEC (docs/design/CC_PROMPT_UI_TO_RESOLVER_SPEC.md): SequencerEngine::
// effectiveProbability is the SINGLE producer of each per-(voice,lane) effective
// probability — the engine draw, the bars, and the prob-outs ALL read it; no second
// computation anywhere. This file pins:
//
//   T1 ONE-PRODUCER:
//     (a) the accessor's Owner lens IS the engine draw's value — bit-exact against
//         warpRow after the same spread stores the audio path consumes are applied
//         (the display twin reads the SAME resolver-resolved spread + the SAME warp
//         composition the engine consumed; only the published-snapshot basis differs,
//         and settled pubs are bit-equal copies). Engine draw == bars == out, one
//         source, modulo the latch.
//     (b) the bars' source == the out's source: VoiceResolver::laneProbabilityAtStep
//         (the prob-out seam) IS the accessor (MacroOwn lens) — bit-exact, every
//         voice × step. One function, not two resolutions.
//     (c) STRUCTURAL: no independent bar-composition path may exist in the visual
//         files (no SpreadInterp/warpDisplayMix hand-rolls in the bar fills).
//   T2 OWNERSHIP (one-way): East-delegated lane → an East spread edit (the Owner
//     stores combineSpread writes) moves the Owner lens (East's bars/out) and NOT the
//     MacroOwn lens (Macro's bars/out). Macro-delegated → macroOwnSpread drives the
//     MacroOwn lens (Macro drives); a raw East own-slot write to the Owner store is
//     inert on the MacroOwn lens. Kills the East↔Macro leak by construction.
//   T3 VOICE: the accessor takes an EXPLICIT voiceSlot — distinct per-voice rows come
//     back distinct, and the prob-out's channel mapping (ch v → voiceSlot v) lands on
//     the SAME row the bars would draw for that voice. No hardcoded 0 anywhere.
//   T4 DIRECTION (lands with the monoDirAuthority fix): all 7 lanes resolve through
//     resolveDirValue; VAR/LEG follow Macro like 0-4. STRUCTURAL.
//   T5 RATE (REVERSED by CC_PROMPT_restore_sweepsig_gate_START — Rodney's bisect: the
//     step-cache's step-edge trigger could not skip idle ticks, Macro-only ~3%): the
//     heavy resolve runs at INPUT-CHANGE rate inside the RESTORED SweepSig gate at
//     the /32 tick. STRUCTURAL (+ the gate's own contract suite: test_sweepsig_gate).
//   T6 THE OUT ENTRY (CC_PROMPT_UI_TO_RESOLVER_FINISH_START — the CC_PROMPT_05 lesson,
//     made structural): a green suite at the ACCESSOR is worthless if the OUT still
//     reads the old path — this suite was green while masterLaneProbability (the
//     master prob-out entry: VoiceResolver::laneProbability's V1 branch, East's ch0
//     out channel) still called finalRandomByStrand → warpRow(0), the hardcoded
//     voice-0 residue. T6 drives the REAL entry: the one-producer identity (T6a:
//     masterLaneProbability IS effectiveProbability(kMonoSlot, ·, MacroOwn) at the
//     master's own step), the one-way no-leak rule (T6b: the East spread write never
//     moves it), the explicit-voice rule (T6c: it does NOT follow warpRow(0)) — all
//     THROUGH the entry, never the accessor in isolation. RED on the pre-FINISH tree;
//     the structural half pins the wiring in source.
//
// SUBSUMPTION (the C3(d) regression guard, carried from test_macro_own_output): the
// MacroOwn lens reproduces the OLD macroOwnLaneProbability formula bit-exactly — the
// bars' values do not change; only the producer is unified.
//
// Companion sources: PatternEngine.cpp + SequencerEngine.cpp + GateState.cpp
// (the test_warp_voice_isolation pattern).
#include "test_stubs.hpp"
#include "PatternEngine.hpp"
#include "SequencerEngine.hpp"
#include "SpreadInterp.hpp"
#include "VoiceResolver.hpp"
#include "WarpF.hpp"   // T7: author an East own-slot curve + Macro's global cell (bank-wired warp)
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

static int s_pass = 0, s_fail = 0;
#define TEST(desc, ...) do { \
    bool _ok = true; std::string _msg; \
    try { __VA_ARGS__; } catch (const std::exception& _e) { _ok = false; _msg = _e.what(); } \
    if (_ok) { ++s_pass; std::cout << "  \033[32m✓\033[0m " << (desc) << "\n"; } \
    else { ++s_fail; std::cout << "  \033[31m✗\033[0m " << (desc); \
           if (!_msg.empty()) std::cout << " — " << _msg; std::cout << "\n"; } \
} while (0)
#define EXPECT(e) do { if (!(e)) throw std::runtime_error("EXPECT(" #e ") failed"); } while (0)
#define EXPECTF(e, ...) do { if (!(e)) { char _b[256]; std::snprintf(_b, sizeof _b, __VA_ARGS__); \
    throw std::runtime_error(std::string("EXPECT(" #e ") failed: ") + _b); } } while (0)

// Deterministic, well-spread [0,1) values (golden-ratio scramble — the same basis as
// the warp suites), applied to the PRE-spread slewed buffers and published. pubSlewed*
// is the accessor's base; random_ starts as the spread-0 shared final (== the base).
// Distinct per (voice,lane,step) so any spread/cross-voice mixture is maximally
// distinguishable. (The test_macro_own_output basis, reused verbatim.)
static void fillSlewedGolden(PatternEngine& pe) {
    for (int v = 0; v < 16; ++v)
        for (int l = 0; l < 7; ++l)
            for (int s = 0; s < 16; ++s) {
                const long idx = (long)v * 7 * 16 + l * 16 + s;
                const float u = (float)std::fmod(0.125 + idx * 0.6180339887498949, 1.0);
                switch (l) {
                    case PatternEngine::PL_MELODY:    pe.slewedMelody[v][s] = u; break;
                    case PatternEngine::PL_OCTAVE:    pe.slewedOctave[v][s] = u; break;
                    case PatternEngine::PL_QMIX:      pe.slewedQmix[v][s] = u; break;
                    case PatternEngine::PL_REST:      pe.slewedRhythm[v][s] = u; break;
                    case PatternEngine::PL_ACCENT:    pe.slewedAccent[v][s] = u; break;
                    case PatternEngine::PL_VARIATION: pe.slewedVariation[v][s] = u; break;
                    default:                          pe.slewedLegato[v][s] = u; break;
                }
                pe.random_[v][l][s] = u;   // spread-0 shared final == the base
            }
    pe.publishSlewedRhythm();   // rhythm + accent + variation + legato
    pe.publishSlewedMelody();   // melody + octave
    pe.publishSlewedQmix();
}

// Simulate the manager's East-spread pass on `lane` (the test_macro_own_output basis,
// reused verbatim — the manager is rig-invisible; these are the exact writes it
// performs, at the engine's own seams): the control-rate mono write (polyRandom(0,·) =
// applyMono with the OWNER's spread) + the step-rate poly writes (cachedPolySpread +
// refreshPolyRandomCell, which also refreshes the warp mirror cells). NEGATIVE spread
// so the mono row actually moves (positive self-target spread is the anchor no-op).
// These writes touch random_/warpRow ONLY — never the pubSlewed* published base nor
// macroOwnSpread — the exact seam the master out entry must not read.
static void eastSpreadWrite(SequencerEngine& se, int lane, float eastSpread) {
    PatternEngine& pe = se.pe;
    pe.cachedSpreadInitialized = true;   // refreshPolyRandomCell's gate (set in sync())
    se.spreadERef(0, lane) = eastSpread; // the store holds the OWNER's spread on this lane
    for (int i = 0; i < 16; ++i)
        pe.polyRandom(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{lane})[i] = redDot::SpreadInterp::applyPoly(pe, lane, 0, i, eastSpread);
    for (int v = 1; v < 16; ++v) {
        pe.cachedPolySpread[v][lane] = eastSpread;
        for (int i = 0; i < 16; ++i) se.refreshPolyRandomCell(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{lane}, i);
    }
}

// ── Structural-pin helpers (the B3 precedent) ─────────────────────────────────
static std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::ostringstream ss; ss << f.rdbuf();
    return ss.str();
}
static bool contains(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}
// T9: the FINISH2 literal-acceptance counts — occurrences of a substring, and LINES
// containing any of a set of substrings (the acceptance greps are raw line counts:
// comment tombstones count exactly like live refs).
static int countOccurrences(const std::string& hay, const std::string& needle) {
    int n = 0;
    for (size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + needle.size()))
        ++n;
    return n;
}
static int countLinesWith(const std::string& hay, const char* const subs[], int nSubs) {
    int lines = 0;
    size_t pos = 0;
    while (pos != std::string::npos) {
        const size_t eol = hay.find('\n', pos);
        const std::string line = hay.substr(pos, (eol == std::string::npos ? hay.size() : eol) - pos);
        for (int i = 0; i < nSubs; ++i)
            if (line.find(subs[i]) != std::string::npos) { ++lines; break; }
        pos = (eol == std::string::npos) ? std::string::npos : eol + 1;
    }
    return lines;
}
static std::string repoRoot() {
    static const char* candidates[] = { ".", "..", "../.." };
    for (const char* m : candidates) {
        std::ifstream f(std::string(m) + "/src/dsp/engines/SequencerEngine.cpp", std::ios::binary);
        if (f) return m;
    }
    throw std::runtime_error("repo root not found — run via test/run_all.sh from the repo");
}

int main() {
    std::cout << "\033[1mUI-to-resolver (CC_PROMPT_UI_TO_RESOLVER_SPEC) Contract Tests\033[0m\n"
              << std::string(70, '=') << "\n";
    const int MEL = PatternEngine::PL_MELODY, OCT = PatternEngine::PL_OCTAVE,
              VAR = PatternEngine::PL_VARIATION;
    using Lens = SequencerEngine::ProbLens;

    // ── T1(a): ONE-PRODUCER — the accessor's Owner lens IS the engine draw ──────
    TEST("T1a ONE-PRODUCER: engine draw (warpRow) == effectiveProbability(Owner) bit-exact — same resolver-resolved spread stores, same warp composition (all voices, all steps)", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        se.pe.cachedSpreadInitialized = true;    // refreshPolyRandomCell's gate
        // The OWNER stores — exactly what the manager's resolver calls publish
        // (sprForLane → spreadERef(0,·) for V1; combineSpread → cachedPolySpread for V2+):
        se.spreadERef(0, MEL) = -0.45f;
        for (int v = 1; v < 16; ++v)
            se.pe.cachedPolySpread[v][MEL] = (v % 3) ? 0.35f : -0.7f;
        se.pe.cachedPolySpread[0][MEL] = se.spreadE(0, MEL);   // the V1 refresh reads the same amount
        // Simulate the engine's own refresh (the manager's V1 applyMono pass + the
        // step-rate refreshPolyRandomCell — which also rebuilds the warp mirror cells):
        for (int i = 0; i < 16; ++i)
            se.pe.polyRandom(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL})[i] =
                redDot::SpreadInterp::applyPoly(se.pe, MEL, 0, i, se.spreadE(0, MEL));
        se.pe.rebuildWarpMirrorVoiceLane(0, MEL);
        for (int v = 1; v < 16; ++v)
            for (int i = 0; i < 16; ++i) se.refreshPolyRandomCell(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, i);
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 16; ++s)
                EXPECTF(se.pe.warpRow(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL})[s] == se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::Owner),
                        "engine draw != accessor (v=%d step=%d: %.9g vs %.9g) — two producers",
                        v, s, (double)se.pe.warpRow(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL})[s],
                        (double)se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::Owner));
        // ...and again on a rhythm-family lane beyond the spread core (VAR rides the
        // rhythm axis; the golden fill gives it distinct rows too):
        se.spreadERef(0, VAR) = 0.6f;
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][VAR] = -0.2f;
        se.pe.cachedPolySpread[0][VAR] = se.spreadE(0, VAR);
        for (int i = 0; i < 16; ++i)
            se.pe.polyRandom(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{VAR})[i] =
                redDot::SpreadInterp::applyPoly(se.pe, VAR, 0, i, se.spreadE(0, VAR));
        se.pe.rebuildWarpMirrorVoiceLane(0, VAR);
        for (int v = 1; v < 16; ++v)
            for (int i = 0; i < 16; ++i) se.refreshPolyRandomCell(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{VAR}, i);
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 16; ++s)
                EXPECTF(se.pe.warpRow(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{VAR})[s] == se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{VAR}, s, Lens::Owner),
                        "engine draw != accessor on VAR (v=%d step=%d: %.9g vs %.9g)",
                        v, s, (double)se.pe.warpRow(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{VAR})[s],
                        (double)se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{VAR}, s, Lens::Owner));
    });

    // ── T1(b): the bars' source == the out's source — ONE function ──────────────
    TEST("T1b ONE-PRODUCER: VoiceResolver::laneProbabilityAtStep (the prob-out seam) IS effectiveProbability(MacroOwn) — bit-exact, every voice × step", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        se.macroOwnSpread[MEL] = 0.55f;   // non-zero so the lens actually composes
        se.macroOwnSpread[OCT] = -0.3f;
        dotModular::VoiceResolver resolver(se);
        for (int voice = 1; voice <= 16; ++voice)
            for (int s = 0; s < 16; ++s) {
                const int slot = voice - 1;   // voiceSlot: V1→0 ... V16→15
                const float want = se.effectiveProbability(dotModular::VoiceResolver::slot(slot + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn);
                EXPECTF(resolver.laneProbabilityAtStep(voice, MEL, s) == want,
                        "out != accessor (voice=%d step=%d: %.9g vs %.9g) — two sources",
                        voice, s, (double)resolver.laneProbabilityAtStep(voice, MEL, s),
                        (double)want);
                const float wantO = se.effectiveProbability(dotModular::VoiceResolver::slot(slot + 1), dotModular::LaneId{OCT}, s, Lens::MacroOwn);
                EXPECTF(resolver.laneProbabilityAtStep(voice, OCT, s) == wantO,
                        "out != accessor, OCT (voice=%d step=%d)", voice, s);
            }
    });

    // ── T2: OWNERSHIP one-way ────────────────────────────────────────────────────
    TEST("T2a OWNERSHIP (East-delegated): an East spread edit moves the Owner lens (East's bars/out) and NOT the MacroOwn lens (Macro's bars/out)", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        // East owns the lane: the Owner stores carry EAST's resolved amount
        // (what combineSpread publishes when ownerEast); Macro's own store carries
        // Macro's (what publishGlobal publishes).
        se.spreadERef(0, MEL) = -0.8f;
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][MEL] = -0.8f;
        se.macroOwnSpread[MEL] = 0.5f;
        const float ownerBefore = se.effectiveProbability(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{MEL}, 7, Lens::Owner);
        const float macroBefore = se.effectiveProbability(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{MEL}, 7, Lens::MacroOwn);
        EXPECTF(ownerBefore != macroBefore,
                "vacuous: the lenses agree at East=%.2f Macro=%.2f — pick a step where they differ",
                -0.8, 0.5);
        // East's edit (the Owner stores move — the manager republishes East's amount):
        se.spreadERef(0, MEL) = -0.95f;
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][MEL] = -0.95f;
        EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{MEL}, 7, Lens::Owner) != ownerBefore,
                "East's edit did not move the Owner lens — East's bars would be dead");
        // THE LEAK KILL: Macro's bars/out are UNCHANGED under East's edit.
        EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(3 + 1), dotModular::LaneId{MEL}, 7, Lens::MacroOwn) == macroBefore,
                "LEAK: East's spread edit moved Macro's value (MacroOwn lens) — "
                "the one-way borrowing rule is broken");
    });

    TEST("T2b OWNERSHIP (Macro-delegated): macroOwnSpread drives the MacroOwn lens (Macro drives); a raw East own-slot write to the Owner store is inert on Macro's value", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        // Macro owns the lane: the Owner store carries MACRO's resolved amount
        // (combineSpread's delegated branch); macroOwnSpread carries Macro's own.
        se.macroOwnSpread[OCT] = 0.4f;
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][OCT] = 0.4f;
        const float macroBefore = se.effectiveProbability(dotModular::VoiceResolver::slot(5 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn);
        // Macro's edit moves its own lens (Macro drives):
        se.macroOwnSpread[OCT] = -0.65f;
        EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(5 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn) != macroBefore,
                "Macro's own spread edit did not move the MacroOwn lens — Macro's bars dead");
        // East's own-slot edit (the raw Owner-store write East's pass WOULD land —
        // the manager must not apply it on a Macro-owned lane, and even if it did,
        // Macro's value never reads that store): inert on the MacroOwn lens.
        const float withEdit = se.effectiveProbability(dotModular::VoiceResolver::slot(5 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn);
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][OCT] = 0.9f;   // rogue East value
        EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(5 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn) == withEdit,
                "LEAK: an East own-slot write moved Macro's value — Macro never borrows East");
        // V1 anchor: the MacroOwn lens at voiceSlot 0 is spread-invariant at POSITIVE
        // spread (the anchor self-target no-op — matches the pinned C3(b) contract).
        se.macroOwnSpread[OCT] = 0.75f;
        const float v1Pos = se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn);
        se.macroOwnSpread[OCT] = 0.25f;
        EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{OCT}, 3, Lens::MacroOwn) == v1Pos,
                "V1 (anchor) moved under positive Macro spread — the self-target no-op broke");
    });

    // ── T3: VOICE — explicit, no hardcoded 0 ────────────────────────────────────
    TEST("T3 VOICE: the accessor returns the EXPLICIT voice's row (distinct per voiceSlot), and the prob-out channel mapping (ch v → voiceSlot v) reads the SAME row the bars draw", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        // Distinct sentinel rows per voiceSlot on the published base:
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 16; ++s)
                se.pe.pubSlewedPolyMelody[v][s] = 0.05f + 0.06f * v + 0.003f * s;
        // Both lenses, per voice: the value must depend on the VOICE argument (the
        // displayed voice — not a hardcoded row 0):
        for (int v = 0; v < 16; ++v) {
            const float own = se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, 4, Lens::Owner);
            const float mac = se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, 4, Lens::MacroOwn);
            const float rowV = se.pe.pubSlewedPolyMelody[v][4];   // spread 0 → base bit-exact
            EXPECTF(own == rowV, "Owner lens (v=%d): %.9g != its own row %.9g — wrong voice",
                    v, (double)own, (double)rowV);
            EXPECTF(mac == rowV, "MacroOwn lens (v=%d): %.9g != its own row %.9g — wrong voice",
                    v, (double)mac, (double)rowV);
            if (v > 0)
                EXPECTF(own != se.effectiveProbability(dotModular::VoiceResolver::slot(v - 1 + 1), dotModular::LaneId{MEL}, 4, Lens::Owner) || rowV == se.pe.pubSlewedPolyMelody[v - 1][4],
                        "voices %d and %d returned the same value from distinct rows — a hardcoded voice",
                        v - 1, v);
        }
        // The out's channel mapping: ch ch→voice ch+1 → voiceSlot ch — the SAME
        // accessor call the bars make for that voice (T1b's mapping, pinned directly
        // against the sentinels):
        dotModular::VoiceResolver resolver(se);
        for (int ch = 0; ch < 16; ++ch)
            EXPECTF(resolver.laneProbabilityAtStep(ch + 1, MEL, 4) == se.pe.pubSlewedPolyMelody[ch][4],
                    "channel %d (voice %d) did not read voiceSlot %d's row — voice mismatch",
                    ch, ch + 1, ch);
    });

    // ── T6: THE OUT ENTRY (CC_PROMPT_UI_TO_RESOLVER_FINISH_START) ────────────────
    // The CC_PROMPT_05 lesson, made structural: this suite was GREEN while the real
    // output wiring (masterLaneProbability → finalRandomByStrand → warpRow(0)) never
    // called the accessor — a green test at the accessor ≠ the output using it. Every
    // T6 assertion goes THROUGH masterLaneProbability (the actual prob-out entry —
    // VoiceResolver::laneProbability's V1 branch, East's ch0 out channel), never the
    // accessor in isolation.
    TEST("T6a THE OUT ENTRY: masterLaneProbability IS effectiveProbability(V1=kMonoSlot, Owner) at the master's own step — the one-producer identity at the OUTPUT entry, all 7 lanes, driven playhead steps", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        // Spread NEGATIVE per lane: the V1 anchor self-target no-op holds only at
        // spread >= 0 (negative inverts toward the complement), so the lens actually
        // composes and the value is maximally distinguishable from the OLD path's
        // raw-row read (the RED condition).
        //
        // CA6: the two tiers get DIFFERENT amounts on purpose. East's tier
        // (spreadERef(0, ·) — the owner-resolved V1 amount the manager publishes) is
        // what ch0 must read; Macro's tier (macroOwnSpread, published only by
        // publishGlobal) is seeded too, and differently, so this identity is a live
        // discriminator: putting ch0 back on the MacroOwn lens breaks it instead of
        // passing vacuously.
        for (int l = 0; l < 7; ++l) {
            se.spreadERef(0, l)   = -0.15f - 0.07f * l;
            se.macroOwnSpread[l]  = -0.55f + 0.03f * l;
        }
        // Identity LOR per strand so masterLaneStep follows the driven tick (lorStore_
        // zero-inits: len 0 would pin every step to 0 — set len 16, off/rot 0):
        for (int s = 0; s < 7; ++s) {
            se.strandLenRef(s) = 16; se.strandOffRef(s) = 0; se.strandRotRef(s) = 0;
        }
        dotModular::VoiceResolver resolver(se);
        const int ticks[4] = { 0, 3, 7, 15 };
        int seen[4] = { -1, -1, -1, -1 };
        int lensDiffer = 0;   // CA6 anti-vacuity, counted across all lanes/steps
        for (int l = 0; l < 7; ++l) {
            const int strand = SequencerEngine::polyLaneStrand(l);
            for (int ti = 0; ti < 4; ++ti) {
                se.laneTick_[strand] = ticks[ti];          // drive the master playhead
                const int step = se.masterLaneStep(l);
                if (l == 0) seen[ti] = step;
                const float want = se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{l}, step, Lens::Owner);
                EXPECTF(se.masterLaneProbability(l) == want,
                        "master out != the ONE accessor (lane=%d step=%d: %.9g vs %.9g) — "
                        "the out entry still reads its own path",
                        l, step, (double)se.masterLaneProbability(l), (double)want);
                // CA6: laneProbabilityAtStep is MACRO's prob-out seam and resolves under
                // the MacroOwn lens (pinned by C4 in test_macro_own_output), so it is
                // Macro's V1 value, not East's. The old form of this line asserted the
                // two were one value — true only while ch0 borrowed Macro's lens, which
                // is the defect. ONE PRODUCER means one ACCESSOR (effectiveProbability),
                // not one LENS: two modules showing different V1 values when they own
                // different things is the delegation design working. Asserted here as
                // what each actually owes.
                EXPECTF(resolver.laneProbabilityAtStep(1, l, step) ==
                            se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1),
                                                    dotModular::LaneId{l}, step, Lens::MacroOwn),
                        "Macro's V1 at-step entry left the MacroOwn lens (lane=%d step=%d)",
                        l, step);
                // Anti-vacuity, counted rather than asserted per cell: with the tiers
                // seeded differently the two entries must SOMEWHERE differ, or this
                // identity would also pass under the wrong lens. Per-cell it is the
                // wrong claim — a given (lane, step) may legitimately coincide when the
                // two amounts land on the same resolved value (lane 4 does in this
                // fixture), and pinning that is pinning the fixture.
                if (resolver.laneProbabilityAtStep(1, l, step) != want) ++lensDiffer;
                EXPECTF(resolver.laneProbability(1, l) == want,
                        "VoiceResolver::laneProbability(1,·) diverged (lane=%d step=%d) — "
                        "the V1 branch left the master entry",
                        l, step);
            }
        }
        for (int ti = 0; ti < 4; ++ti)
            for (int tj = ti + 1; tj < 4; ++tj)
                EXPECTF(seen[ti] != seen[tj],
                        "vacuous: the driven ticks did not produce distinct steps "
                        "(%d,%d,%d,%d) — the identity ran at one step only",
                        seen[0], seen[1], seen[2], seen[3]);
        EXPECTF(lensDiffer > 0,
                "vacuous: East's V1 (Owner) and Macro's V1 (MacroOwn) agreed on EVERY "
                "lane and step despite differently seeded tiers — the identity above "
                "would pass under either lens, so it discriminates nothing");
    });

    TEST("T6b THE OWNER LAW AT THE OUT ENTRY (CA6 reconciliation): the East spread write MOVES East's own ch0 (masterLaneProbability) on every lane, and does NOT move the MacroOwn lens at the same (voice, lane, step)", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        float before[7], frBefore[7], macroLensBefore[7];
        for (int l = 0; l < 7; ++l) {
            before[l] = se.masterLaneProbability(l);
            frBefore[l] = se.pe.finalRandomByStrand(SequencerEngine::polyLaneStrand(l),
                                                    se.masterLaneStep(l));
            macroLensBefore[l] = se.effectiveProbability(
                dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{l},
                se.masterLaneStep(l), Lens::MacroOwn);
        }
        for (int l = 0; l < 7; ++l) {
            eastSpreadWrite(se, l, -0.8f);
            // Vacuous guard: the shared voice-0 row (what the OLD out read) really
            // moved on this lane — the write took.
            EXPECTF(se.pe.finalRandomByStrand(SequencerEngine::polyLaneStrand(l),
                                              se.masterLaneStep(l)) != frBefore[l],
                    "vacuous: the East write did not move the shared row (lane %d)", l);
            // CA6: masterLaneProbability is EAST's ch0 out channel — its ONLY production
            // caller is VoiceResolver::laneProbability's V1 branch, and Macro's out does
            // not go through it (C4 pins Macro on laneProbabilityAtStep). So East's own
            // spread moving East's own ch0 is the FEATURE. The pre-CA6 form of this
            // assertion demanded the opposite and was the contract that kept ch0 dead:
            // with East alone the MacroOwn lens's amount (macroOwnSpread, published only
            // by Macro's publishGlobal) is never written, so ch0 showed no spread at all
            // while ch1+ honoured it (Rodney's scope trace, 2026-11-30).
            EXPECTF(se.masterLaneProbability(l) != before[l],
                    "East's ch0 out IGNORED East's own spread write (lane %d: %.9g) — the "
                    "CA6 defect: one channel of one port on a different law",
                    l, (double)before[l]);
            // THE ONE-WAY RULE, on the entry that actually owes it: Macro's lens at the
            // same cell is untouched by the same write. This is the leak the FINISH commit
            // was chasing, asserted where it lives instead of on East's out.
            EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1),
                                            dotModular::LaneId{l}, se.masterLaneStep(l),
                                            Lens::MacroOwn) == macroLensBefore[l],
                    "LEAK into the MacroOwn lens (lane %d: %.9g -> %.9g) — East's spread "
                    "write reached Macro's law",
                    l, (double)macroLensBefore[l],
                    (double)se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1),
                                                    dotModular::LaneId{l},
                                                    se.masterLaneStep(l), Lens::MacroOwn));
        }
    });

    TEST("T6c EXPLICIT VOICE AT THE OUT ENTRY: after the East write, masterLaneProbability does NOT follow finalRandomByStrand → warpRow(0) (the hardcoded voice-0 residue) — it follows the explicit-voice accessor", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        for (int l = 0; l < 7; ++l) {
            const int strand = SequencerEngine::polyLaneStrand(l);
            const int step = se.masterLaneStep(l);
            const float clean = se.pe.finalRandomByStrand(strand, step);
            eastSpreadWrite(se, l, -0.85f);
            const float dirty = se.pe.finalRandomByStrand(strand, step);
            EXPECTF(dirty != clean,
                    "vacuous: the East write did not move the voice-0 row (lane %d)", l);
            // CA6: the old form of this leg asserted the out value DIFFERS from the dirty
            // shared row. That inequality was a proxy for "not on the old path", and it
            // stopped holding once ch0 took the owner's lens: East's out and East's audio
            // row are produced from the same owner-resolved spread, so they coincide here
            // by design — that agreement is the one-producer property, not a residue. The
            // real guard against the old path is structural (T6: the body calls the ONE
            // accessor, never finalRandomByStrand) and it stays green.
            (void)dirty;
            // The wiring, asserted as an identity rather than an inequality: the explicit
            // V1 voiceSlot through the ONE accessor, under the lens ch0 actually reads.
            EXPECTF(se.masterLaneProbability(l) ==
                        se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{l}, step, Lens::Owner),
                    "the master out diverged from the explicit-voice accessor (lane %d)",
                    l);
        }
    });

    // ── T7: THE WARP LAYER (CC_PROMPT_UI_TO_RESOLVER_FINISH2 BUG 1) ────────────────
    // The ONE-LAYER-DOWN leak. The MacroOwn lens's three inputs were audited layer by
    // layer: the BASE (pubSlewedPoly*, via polySlewedPub) is written ONLY by
    // publishSlewed* copying the authored A/B slewed blend — East's spread passes write
    // random_ (applyMono → *Random, cachedPolySpread + refreshPolyRandomCell →
    // polyRandom), never the pubs — and the AMOUNT (macroOwnSpread) is the manager's
    // publishGlobal output. Both clean. The WARP layer was NOT: the lens composed via
    // warpDisplayMix, which resolves (F,w) through warpDelegated_[v][lane] — on an
    // EAST-OWNED lane that selects the per-(voice,lane) OWN-SLOT pair
    // (warpW/warpF/warpTilt/warpAtom*[v*7+lane]), which EAST'S V1/poly tabs author.
    // East's curve/w edit on an East-owned lane therefore modulated Macro's bars and
    // prob-outs — Rodney's "East STILL modulates Macro warp" — while every spread-layer
    // test stayed green. The contract: the MacroOwn lens composes with MACRO'S GLOBAL
    // bank cell (delegated=TRUE semantics) all the way down; the Owner lens keeps the
    // own-slot selection (the engine draw's twin — the audio consumes the own-slot
    // curve on East-owned lanes, and East's bars must show exactly that).
    TEST("T7 THE WARP LAYER: effectiveProbability(MacroOwn) composes with MACRO'S GLOBAL curve — an East-authored own-slot curve (deleg=false, the East-owned topology) never reaches the lens or the master out; the Owner lens (the engine twin) still follows the own slot", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        se.macroOwnSpread[MEL] = 0.f;   // isolate the warp layer: disp == base bit-exact
        // EAST's authorship: strong non-identity curves on the OWN slots (V1 + a poly voice).
        // MACRO's global cell stays neutral (w=0, identity — Macro authored nothing).
        dotModular::WarpBank bank;
        bank.warpW[dotModular::WarpBank::index(0, MEL)] = 0.9f;
        bank.warpF[dotModular::WarpBank::index(0, MEL)] = dotModular::PowerWarp{2.5};
        bank.warpW[dotModular::WarpBank::index(4, MEL)] = 0.85f;
        bank.warpF[dotModular::WarpBank::index(4, MEL)] = dotModular::PowerWarp{0.4};
        se.pe.setWarpBank(&bank);
        se.pe.setWarpDelegated(0, MEL, false);   // East-owned lane: own slot selected pre-fix
        se.pe.setWarpDelegated(4, MEL, false);
        // (a) THE COMPOSITION: the MacroOwn value is the GLOBAL-cell mix over the base
        //     (neutral global ⇒ bit-exact the raw base) — NOT the East-slot mix.
        for (int s = 0; s < 16; ++s) {
            const float base0 = redDot::SpreadInterp::polySlewedPub(se.pe, MEL, 0, s);
            EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn) == base0,
                    "MacroOwn(V1) composes with the EAST own-slot curve (step %d: %.9g != "
                    "base %.9g) — the warp layer is not Macro-own",
                    s, (double)se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn),
                    (double)base0);
            const float base4 = redDot::SpreadInterp::polySlewedPub(se.pe, MEL, 4, s);
            EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(4 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn) == base4,
                    "MacroOwn(v=4) composes with the EAST own-slot curve (step %d: %.9g != "
                    "base %.9g) — the warp layer is not Macro-own",
                    s, (double)se.effectiveProbability(dotModular::VoiceResolver::slot(4 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn),
                    (double)base4);
        }
        // (b) THE PERTURBATION (the one-layer-down catcher): EDIT the East-authored
        //     slot curve + depth → MacroOwn UNCHANGED; the Owner lens DOES move (the
        //     own slot is East's to author — the vacuous guard).
        float macBefore[16], ownBefore[16];
        for (int s = 0; s < 16; ++s) {
            macBefore[s] = se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn);
            ownBefore[s] = se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::Owner);
        }
        bank.warpF[dotModular::WarpBank::index(0, MEL)] = dotModular::PowerWarp{0.3};
        bank.warpW[dotModular::WarpBank::index(0, MEL)] = 1.0f;
        int ownMoved = 0;
        for (int s = 0; s < 16; ++s) {
            EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn) == macBefore[s],
                    "LEAK: an East own-slot CURVE edit moved Macro's value (step %d: %.9g -> "
                    "%.9g) — East still modulates Macro warp",
                    s, (double)macBefore[s],
                    (double)se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn));
            if (se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::Owner) != ownBefore[s]) ++ownMoved;
        }
        EXPECTF(ownMoved == 16,
                "vacuous: the East slot edit did not move the Owner lens (only %d/16) — "
                "the own-slot curve is not being consumed anywhere",
                ownMoved);
        // (c) MACRO'S OWN CURVE DRIVES THE LENS: author the GLOBAL cell → the MacroOwn
        //     value is exactly the global-cell mix over the base (the authoritative
        //     formula), and it MOVED vs (a).
        bank.globalWarpW[MEL] = 0.8f;
        bank.globalWarpF[MEL] = dotModular::PowerWarp{3.0};
        int macMovedVsA = 0;
        for (int s = 0; s < 16; ++s) {
            const float base0 = redDot::SpreadInterp::polySlewedPub(se.pe, MEL, 0, s);
            const float want =
                (float)bank.warpedValue(0, MEL, (double)base0, /*delegated=*/true);
            EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn) == want,
                    "MacroOwn != the GLOBAL-cell mix (step %d: %.9g vs %.9g) — the warp "
                    "composition left Macro's curve",
                    s, (double)se.effectiveProbability(dotModular::VoiceResolver::slot(0 + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn),
                    (double)want);
            if (want != base0) ++macMovedVsA;
        }
        EXPECTF(macMovedVsA == 16,
                "vacuous: Macro's global curve did not move the lens (%d/16) — the "
                "global cell is inert", macMovedVsA);
        // (d) THROUGH THE REAL ENTRY: the master prob-out does not move under the East
        //     slot edit (identity LOR so masterLaneStep is driven, the T6a setup).
        for (int s = 0; s < 7; ++s) {
            se.strandLenRef(s) = 16; se.strandOffRef(s) = 0; se.strandRotRef(s) = 0;
        }
        se.laneTick_[SequencerEngine::polyLaneStrand(MEL)] = 5;
        const float masterBefore = se.masterLaneProbability(MEL);
        bank.warpF[dotModular::WarpBank::index(0, MEL)] = dotModular::PowerWarp{0.7};
        bank.warpW[dotModular::WarpBank::index(0, MEL)] = 1.0f;
        // CA6: MEL is EAST-owned here (deleg=false, set above), so East's own-slot curve
        // SHOULD reach East's own ch0 out. The pre-CA6 assertion was the warp half of the
        // dead channel. Leg (e) below is the other half of the pair and is unchanged: flip
        // the lane to Macro-owned and ch0 goes back to Macro's global cell, because
        // warpDisplayMix selects on warpDelegated_. Ownership decides, not the call site.
        EXPECTF(se.masterLaneProbability(MEL) != masterBefore,
                "East's ch0 out IGNORED an East own-slot curve edit on an EAST-owned lane "
                "(%.9g) — the CA6 defect in the warp layer",
                (double)masterBefore);
        // (e) the delegated (Macro-owned) topology is unchanged by the fix: the global
        //     cell serves the lens there too (the pre-fix behaviour on those lanes).
        se.pe.setWarpDelegated(0, MEL, true);
        const int step = se.masterLaneStep(MEL);
        const float baseNow = redDot::SpreadInterp::polySlewedPub(se.pe, MEL, 0, step);
        const float wantNow = (float)bank.warpedValue(0, MEL, (double)baseNow, true);
        EXPECTF(se.masterLaneProbability(MEL) == wantNow,
                "the delegated (Macro-owned) lane left the global-cell composition "
                "(%.9g vs %.9g)",
                (double)se.masterLaneProbability(MEL), (double)wantNow);
    });

    // ── T8: BASE-INDEPENDENCE — the direct shared-array perturbation ─────────────
    // The prompt's (b): write the arrays East's passes write, DIRECTLY, in the test —
    // every voice × lane × step of random_ (the post-spread finals: the applyMono mono
    // rows + the refreshPolyRandomCell poly rows), the warp mirror rebuilt from them
    // (East's own companion write), cachedPolySpread, and the engine spread store —
    // and the MacroOwn lens must come back bit-identical on every (voice, lane, step).
    TEST("T8 BASE-INDEPENDENCE: clobbering EVERY East-written shared array (random_ all rows, the mirror rebuilt from it, cachedPolySpread, spreadE) leaves effectiveProbability(MacroOwn) bit-identical — the lens reads none of them", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        for (int l = 0; l < 7; ++l) se.macroOwnSpread[l] = ((l & 1) ? -0.4f : 0.55f) - 0.03f * l;
        // A wired bank with BOTH topologies live (some delegated, some not) and a
        // non-neutral global — the warp layer is exercised, not bypassed.
        dotModular::WarpBank bank;
        bank.globalWarpW[OCT] = 0.5f;
        bank.globalWarpF[OCT] = dotModular::PowerWarp{2.0};
        bank.warpW[dotModular::WarpBank::index(3, OCT)] = 0.9f;
        bank.warpF[dotModular::WarpBank::index(3, OCT)] = dotModular::PowerWarp{0.5};
        se.pe.setWarpBank(&bank);
        for (int l = 0; l < 7; ++l)
            for (int v = 0; v < 16; ++v) se.pe.setWarpDelegated(v, l, (v + l) & 1);
        static float snap[16][7][16];
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l)
                for (int s = 0; s < 16; ++s)
                    snap[v][l][s] = se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{l}, s, Lens::MacroOwn);
        // ── THE PERTURBATION: every array an East pass writes, at full field size ──
        for (int l = 0; l < 7; ++l) {
            se.spreadERef(0, l) = 0.77f;                        // the V1 spread store (sprForLane's publish)
            for (int v = 0; v < 16; ++v) se.pe.cachedPolySpread[v][l] = -0.66f;   // combineSpread's cache
            for (int v = 0; v < 16; ++v)
                for (int s = 0; s < 16; ++s)
                    se.pe.random_[v][l][s] = 0.123f + 0.0001f * (v * 7 + l);      // the finals: applyMono + refreshPolyRandomCell
        }
        se.pe.rebuildWarpMirrorAll();   // the mirror rebuilt from the dirty random_ — East's companion write
        int unchanged = 0;
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < 7; ++l)
                for (int s = 0; s < 16; ++s)
                    if (se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{l}, s, Lens::MacroOwn) == snap[v][l][s]) ++unchanged;
        EXPECTF(unchanged == 16 * 7 * 16,
                "LEAK: the East-written arrays moved the MacroOwn lens (%d/1792 cells "
                "unchanged) — the lens reads an East-written shared array",
                unchanged);
        // Vacuous guard: the writes TOOK — the Owner lens (which legitimately reads the
        // spread stores + mirror) moved on a sample of cells.
        int ownerMoved = 0;
        for (int v = 0; v < 16; v += 5)
            for (int l = 0; l < 7; ++l)
                for (int s = 0; s < 16; s += 3)
                    if (se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{l}, s, Lens::Owner) !=
                        redDot::SpreadInterp::polySlewedPub(se.pe, l, v, s)) ++ownerMoved;
        EXPECTF(ownerMoved > 0,
                "vacuous: the perturbation moved nothing the Owner lens reads — the "
                "writes did not land");
    });

    // ── T9: THE LITERAL DELETIONS (the FINISH2 acceptance greps, pinned — the second
    // half REVERSED by CC_PROMPT_restore_sweepsig_gate_START: "/32" and "SweepSig" are
    // back in the Macro module BY DESIGN, so this pin now guards the FINGERPRINT's
    // exactness instead: the fields the MacroOwn lens does NOT read — the
    // East-authorable own-slot stores and the delegation matrix (pure selection,
    // delegated hardcoded TRUE; defended behaviourally by test_sweepsig_gate G2) —
    // must stay OUT of the sig, or East edits re-fire Macro's resolve for zero
    // correctness). Raw counts, comments included — a comment tombstone counts
    // exactly like a live ref. ────────────────────────────────────────────────────
    TEST("T9 THE LITERAL DELETIONS: the deleted accessor's name has ZERO occurrences in SequencerEngine.hpp; the UNREAD fingerprint fields have ZERO lines in the gate header + the Macro hpp (comments count)", {
        const std::string eng = slurp(repoRoot() + "/src/dsp/engines/SequencerEngine.hpp");
        EXPECTF(countOccurrences(eng, "macroOwnLaneProbability") == 0,
                "SequencerEngine.hpp still names the deleted third-computation accessor "
                "(%d occurrences) — the acceptance grep is a raw count; comment "
                "tombstones count",
                countOccurrences(eng, "macroOwnLaneProbability"));
        const std::string hpp  = slurp(repoRoot() + "/src/StraitsSandsMacroVisual.hpp");
        const std::string gate = slurp(repoRoot() + "/src/ui/SweepSigGate.hpp");
        static const char* const unreadSigFields[] = {
            "warpW[112]", "warpF[112]", "warpTilt[112]", "warpAtomLevel[112]",
            "warpAtomMass[112]", "deleg[16][7]"
        };
        const int gateLines = countLinesWith(gate, unreadSigFields, 6);
        const int hppLines  = countLinesWith(hpp, unreadSigFields, 6);
        EXPECTF(gateLines == 0 && hppLines == 0,
                "the sig still carries %d+%d lines naming the UNREAD fingerprint "
                "fields (the own-slot stores / the delegation matrix) — the MacroOwn "
                "lens cannot read them (pure selection, delegated TRUE); "
                "fingerprinting them only re-runs the resolve spuriously",
                gateLines, hppLines);
    });

    // ── SUBSUMPTION: the MacroOwn lens reproduces the a2ccb842 formula, warp layer
    //    reconciled (FINISH2 BUG 1): pubSlewed base + macroOwnSpread via SpreadInterp +
    //    the MACRO-GLOBAL warp composition (warpDisplayMixMacroOwn — was warpDisplayMix,
    //    the East-authorable own-slot selection that leaked East's curve edits into
    //    Macro's bars/outs; the pinned-test reconciliation for the deliberate warp-layer
    //    change — bank-less rigs are bit-identical either way, so the a2ccb842-era
    //    VALUES this pin guarded are unchanged wherever no East-authored curve exists).
    TEST("SUBSUMPTION: effectiveProbability(MacroOwn) == the a2ccb842 formula (pubSlewed base + macroOwnSpread via SpreadInterp + Macro's GLOBAL warp cell) — bit-exact", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        se.macroOwnSpread[MEL] = 0.62f;
        se.macroOwnSpread[VAR] = -0.48f;
        const int lanes[2] = { MEL, VAR };
        for (int li = 0; li < 2; ++li) {
            const int LANE = lanes[li];
            for (int s = 0; s < 16; ++s)
                for (int v = 0; v < 16; ++v) {
                    const float sp = se.macroOwnSpread[LANE];
                    const float base = redDot::SpreadInterp::polySlewedPub(se.pe, LANE, v, s);
                    const float disp = (v == 0)
                        ? redDot::SpreadInterp::interpolate(base, base, sp)
                        : redDot::SpreadInterp::applyAnchorV1Only(se.pe, LANE, s, base, sp);
                    const float want = se.pe.warpDisplayMixMacroOwn(v, LANE, (double)disp);
                    EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{LANE}, s, Lens::MacroOwn) == want,
                            "old-formula mismatch (lane=%d v=%d step=%d: %.9g vs %.9g)",
                            LANE, v, s, (double)se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{LANE}, s, Lens::MacroOwn),
                            (double)want);
                }
        }
    });

    // ── T5 (behavioural half — lands now; the structural half lands with the step
    //    cache): PURITY + STABILITY — the property that makes STEP-caching correct.
    TEST("T5 RATE (purity half): the accessor is PURE (same inputs → same value, no engine mutation) and STABLE across reads — the property that makes the module's step-rate cache correct", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);
        se.spreadERef(0, MEL) = 0.33f;
        se.macroOwnSpread[MEL] = -0.5f;
        for (int v = 1; v < 16; ++v) se.pe.cachedPolySpread[v][MEL] = 0.21f;
        float snap[16][16][2];
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 16; ++s) {
                snap[v][s][0] = se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::Owner);
                snap[v][s][1] = se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn);
            }
        // Re-read after a burst of intervening calls on OTHER cells (a "sample-rate
        // stretch" with unchanged inputs): every value must be bit-identical.
        for (int i = 0; i < 1000; ++i) (void)se.effectiveProbability(dotModular::VoiceResolver::slot(i & 15 + 1), dotModular::LaneId{MEL}, (i * 7) & 15, Lens::Owner);
        for (int v = 0; v < 16; ++v)
            for (int s = 0; s < 16; ++s) {
                EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::Owner) == snap[v][s][0],
                        "Owner lens not stable (v=%d s=%d) — step-caching would show stale/drift",
                        v, s);
                EXPECTF(se.effectiveProbability(dotModular::VoiceResolver::slot(v + 1), dotModular::LaneId{MEL}, s, Lens::MacroOwn) == snap[v][s][1],
                        "MacroOwn lens not stable (v=%d s=%d)", v, s);
            }
    });

    // ── T1(c) + T5 STRUCTURAL: the ONE producer is the only bar path; the deleted
    //    machinery stays deleted (the B3 "grep in test" precedent — rig-invisible
    //    files, pinned by source). ─────────────────────────────────────────────────
    TEST("T1c ONE-PRODUCER (structural): the Macro bars route through the ONE accessor; no independent bar-composition path (SpreadInterp/warpDisplayMix hand-rolls) in the visual bar fills", {
        const std::string macro = slurp(repoRoot() + "/src/StraitsSandsMacroVisual.cpp");
        EXPECTF(contains(macro, "effectiveProbability("),
                "StraitsSandsMacroVisual.cpp: the bars do not call the ONE accessor");
        EXPECTF(!contains(macro, "macroOwnLaneProbability("),
                "StraitsSandsMacroVisual.cpp: still routes through the deleted "
                "macroOwnLaneProbability — a second producer");
        EXPECTF(!contains(macro, "SpreadInterp::") && !contains(macro, "warpDisplayMix("),
                "StraitsSandsMacroVisual.cpp: a SpreadInterp/warpDisplayMix hand-rolled bar "
                "composition survives — the exact third-computation this spec deletes");
        const std::string east = slurp(repoRoot() + "/src/StraitsEastSandsVisual.cpp");
        EXPECTF(contains(east, "effectiveProbability("),
                "StraitsEastSandsVisual.cpp: the East bars do not call the ONE accessor");
        EXPECTF(!contains(east, "SpreadInterp::") && !contains(east, "warpDisplayMix("),
                "StraitsEastSandsVisual.cpp: a SpreadInterp/warpDisplayMix hand-rolled bar "
                "composition survives — the exact third-computation this spec deletes");
        EXPECTF(!contains(east, "finalRandomByStrand("),
                "StraitsEastSandsVisual.cpp: a bar fill still reads finalRandomByStrand "
                "(the mono-row engine funnel) instead of the voice-explicit accessor");
        // The accessor stays the engine-side authority (the signature + lens anchors the
        // consumers' routing pins hang from):
        const std::string eng = slurp(repoRoot() + "/src/dsp/engines/SequencerEngine.hpp");
        EXPECTF(contains(eng, "float effectiveProbability(VoiceSlot voice, LaneId lane, int step, ProbLens lens) const"),
                "SequencerEngine.hpp: the ONE accessor's signature changed — the consumers' "
                "routing pins must follow it");
        EXPECTF(contains(eng, "enum class ProbLens { Owner, MacroOwn }"),
                "SequencerEngine.hpp: the lens enum is gone — the one-way borrowing "
                "contract has no structural anchor");
    });

    // ── T6 STRUCTURAL (the FINISH wiring pin — the aspirational-comment failure
    //    mode): masterLaneProbability's BODY calls the ONE accessor and NOT the old
    //    path. The pre-FINISH tree's accessor comment claimed "the prob-outs ALL read
    //    THIS function" while the master entry still called the old path — comments
    //    are not wiring; this pin is.
    TEST("T6 STRUCTURAL: masterLaneProbability (the master prob-out entry) calls effectiveProbability — NOT finalRandomByStrand (the warpRow(0) voice-0 residue)", {
        const std::string eng = slurp(repoRoot() + "/src/dsp/engines/SequencerEngine.hpp");
        const size_t fn = eng.find("inline float masterLaneProbability");
        EXPECTF(fn != std::string::npos,
                "SequencerEngine.hpp: masterLaneProbability not found");
        const size_t end = eng.find("}", fn);
        EXPECTF(end != std::string::npos,
                "SequencerEngine.hpp: masterLaneProbability body not found");
        const std::string body = eng.substr(fn, end - fn);
        EXPECTF(contains(body, "effectiveProbability("),
                "masterLaneProbability does not call the ONE accessor — the out entry "
                "is off the one-producer route (the aspirational-comment failure mode)");
        EXPECTF(!contains(body, "finalRandomByStrand("),
                "masterLaneProbability still calls finalRandomByStrand — the old path "
                "(warpRow(0), the hardcoded voice-0 residue) is still on the out's route");
    });

    // ── T4 DIRECTION (structural — the manager is rig-invisible): all 7 lanes
    //    resolve through the ONE selection (resolveDirValue/resolveDirItem); the
    //    mono/V1 authority has no lane-range carve-out — VAR/LEG follow Macro
    //    like 0-4. ──────────────────────────────────────────────────────────────
    TEST("T4 DIRECTION: both direction pushes ride resolveDirItem; monoDirAuthority has no lane carve-out — VAR/LEG follow Macro like 0-4", {
        const std::string mgr = slurp(repoRoot() + "/src/dsp/managers/MonsoonExpanderManager.cpp");
        EXPECTF(contains(mgr, "resolveDirItem("),
                "MonsoonExpanderManager.cpp: a direction push left the ONE resolver "
                "selection (DirPolicy) — a second direction path");
        EXPECTF(!contains(mgr, "const bool varleg"),
                "MonsoonExpanderManager.cpp: the stale pre-QMIX `lane >= 4` carve-out is "
                "back — VAR/LEG (and ACC) must follow Macro like 0-4 through the ONE "
                "authority");
        EXPECTF(contains(mgr, "r.macroGlobal = true"),
                "MonsoonExpanderManager.cpp: monoDirAuthority lost its Macro arm");
        // The behavioural twin lives in test_mono_dir_authority (the replica of the
        // authority's precedence, restructured to the same contract).
    });

    // ── T5 RATE (structural — the module is rig-invisible): the heavy resolve runs at
    //    INPUT-CHANGE rate inside the RESTORED SweepSig gate (CC_PROMPT_restore_
    //    sweepsig_gate_START — Rodney's bisect reversed 70dd837's rate decision: the
    //    step-cache's step-edge trigger could not skip idle ticks and Macro-only sat
    //    at ~3%, was 0.4% with the gate). The /32 tick + the fingerprint gate are
    //    BACK; the step-NUMBER trigger and the S&H latch stay gone; the
    //    write-elimination + the out-write epoch stay. ──────────────────────────────
    TEST("T5 RATE (structural): the prob-out resolve is SweepSig-gated — the /32 probOutDiv tick + the input-change fingerprint; the resolve runs only inside the gate's run; the step-NUMBER trigger + the S&H latch stay gone; write-elimination + out-epoch kept", {
        const std::string macro = slurp(repoRoot() + "/src/StraitsSandsMacroVisual.cpp");
        const std::string hpp   = slurp(repoRoot() + "/src/StraitsSandsMacroVisual.hpp");
        EXPECTF(contains(hpp, "probOutDiv.setDivision(32)"),
                "StraitsSandsMacroVisual.hpp: the /32 tick is not restored — the gate "
                "has no cadence");
        EXPECTF(contains(macro, "probOutDiv.process()"),
                "StraitsSandsMacroVisual.cpp: the /32 tick is not consumed");
        EXPECTF(contains(macro, "sweepSigChanged(sweepSig_, eng, stepArr.data(), nV)"),
                "StraitsSandsMacroVisual.cpp: the fingerprint gate decision is missing "
                "— the resolve would run unconditionally again");
        // The seam moved to SandsProbView — the module's ONE view, so no call site names a
        // lens (CA6). The pinned property is unchanged: every channel reads the one
        // accessor at Macro's own step, ch v -> voice v+1.
        EXPECTF(contains(macro, "macroView.at(dotModular::VoiceResolver::slot(ch + 1)"),
                "StraitsSandsMacroVisual.cpp: the out no longer reads the ONE accessor "
                "through the module's SandsProbView (ch v → voice v+1)");
        EXPECTF(contains(macro, "SandsProbView::forMacro(eng)"),
                "StraitsSandsMacroVisual.cpp: the out walk no longer builds Macro's view");
        EXPECTF(!contains(macro, "step != row.step"),
                "the per-row step-NUMBER trigger survives — keyed on the step edge it "
                "cannot skip anything else (Rodney's bisect: the 3% regression)");
        EXPECTF(!contains(hpp, "probHeld") && !contains(hpp, "probLastStep"),
                "the S&H latch state is back — the cache holds between runs by design");
        EXPECTF(contains(macro, "memcmp(&out.voltages[ch], &v"),
                "the output write-elimination was lost — steady-state writes are back");
        EXPECTF(contains(macro, "row.outFresh"),
                "the out-write epoch (FINISH2 CPU fix) was lost");
    });

    // ── T10: follow-CA — the display reads the SAME resolution as the audio ────
    // (CC_PROMPT_east_spread_followCA_display_bug_START, Rodney's final architecture.)
    // The scenario: East, spread target = FOLLOW CA, v2 sourced from v3 (the repro).
    // The convergence is sampled AT THE STEP BOUNDARY (pub == live — the published
    // state): the display accessor's value EQUALS the audio-path resolve for the same
    // inputs, in BOTH modes. The between-step lead (display ahead of the latched
    // engine) is correct and NOT tested against. Anchor mode is pinned to the OLD
    // formula bit-exactly (the regression guard). RED on the current tree: the
    // accessor's applyAnchorV1Only ignores spreadTargetMode → follow-CA diverges.
    TEST("T10 FOLLOW-CA: display==audio AT THE STEP (both modes) — v2←v3: spread 0 = v2's OWN (pre-remap), spread→+1 = the CA SOURCE's material, NEVER V1; anchor mode bit-identical to the old formula", {
        SequencerEngine se;
        fillSlewedGolden(se.pe);              // distinct per-voice rows; pub == slewed
        PatternEngine& pe = se.pe;
        const int S = 5;

        // The CA pin on MEL: v2 (voiceSlot 1) sourced from v3 (voiceSlot 2). The remap
        // puts v3's material into v2's row; preRemap keeps v2's TRUE original. Everyone
        // else's pre-remap == their own (no pin). Then re-publish (pub[1] = v3's).
        float v2own[16], v1val = pe.pubSlewedPolyMelody[0][S];
        for (int s2 = 0; s2 < 16; ++s2) {
            for (int v = 0; v < 16; ++v) pe.preRemapSlewedMelody[v][s2] = pe.slewedMelody[v][s2];
            v2own[s2] = pe.slewedMelody[1][s2];
            pe.slewedMelody[1][s2] = pe.slewedMelody[2][s2];   // the remap (v2's row = v3's)
        }
        pe.publishSlewedMelody();
        const float v3mat = pe.pubSlewedPolyMelody[2][S];      // the CA source's material
        EXPECTF(v2own[S] != v3mat && v3mat != v1val && v2own[S] != v1val,
                "the golden fill must keep the three endpoints distinct (own=%.4g src=%.4g v1=%.4g)",
                (double)v2own[S], (double)v3mat, (double)v1val);

        // ── follow-CA mode ──────────────────────────────────────────────────────
        pe.spreadTargetMode[MEL] = 1;
        const float sp = 0.8f;
        se.pe.cachedPolySpread[1][MEL] = sp;   // the Owner amount for v2 (voiceSlot 1)
        se.spreadERef(0, MEL) = sp;            // the Owner amount for V1

        // CONTRACT: spread 0 → v2's OWN (its pre-remap — NOT v3's, NOT V1's).
        se.pe.cachedPolySpread[1][MEL] = 0.f;
        const float at0 = se.effectiveProbability(dotModular::VoiceResolver::slot(1 + 1), dotModular::LaneId{MEL}, S, Lens::Owner);
        EXPECTF(at0 == v2own[S],
                "spread 0 must show v2's OWN (pre-remap) value — got %.9g, want %.9g (the CA-remapped base collapse)",
                (double)at0, (double)v2own[S]);

        // CONTRACT: spread→+1 → the CA SOURCE's material, and NEVER V1's.
        se.pe.cachedPolySpread[1][MEL] = 0.95f;
        const float at1 = se.effectiveProbability(dotModular::VoiceResolver::slot(1 + 1), dotModular::LaneId{MEL}, S, Lens::Owner);
        EXPECTF(std::fabs(at1 - v3mat) < std::fabs(at1 - v1val),
                "spread→+1 must converge to the CA SOURCE (%.4g), not V1 (%.4g) — got %.4g",
                (double)v3mat, (double)v1val, (double)at1);
        EXPECTF(at1 != v1val, "the follow-CA display must NEVER show V1's value at full spread");

        // CONVERGENCE (at the step boundary, pub == live): the display accessor EQUALS
        // the audio-path resolve for the same inputs — poly (v2) AND mono (V1) — at a
        // mid spread and at 0.
        for (float s2 : {0.f, -0.6f, 0.35f, 0.8f}) {
            se.pe.cachedPolySpread[1][MEL] = s2;
            se.spreadERef(0, MEL) = s2;
            const float dispPoly = se.effectiveProbability(dotModular::VoiceResolver::slot(1 + 1), dotModular::LaneId{MEL}, S, Lens::Owner);
            const float audioPoly = redDot::SpreadInterp::applyPoly(pe, MEL, 1, S, s2);
            EXPECTF(dispPoly == audioPoly,
                    "follow-CA poly divergence (sp=%.2f): display %.9g vs audio %.9g — the accessor is not reading the same resolution",
                    (double)s2, (double)dispPoly, (double)audioPoly);
            const float dispMono = se.effectiveProbability(dotModular::VoiceResolver::mono(), dotModular::LaneId{MEL}, S, Lens::Owner);
            const float audioMono = redDot::SpreadInterp::applyPoly(pe, MEL, 0, S, s2);
            EXPECTF(dispMono == audioMono,
                    "follow-CA mono divergence (sp=%.2f): display %.9g vs audio %.9g",
                    (double)s2, (double)dispMono, (double)audioMono);
        }

        // ── anchor mode: the regression guard — bit-identical to the OLD formula ──
        pe.spreadTargetMode[MEL] = 0;
        for (float s2 : {0.f, -0.45f, 0.7f}) {
            se.pe.cachedPolySpread[1][MEL] = s2;
            const float base = redDot::SpreadInterp::polySlewedPub(pe, MEL, 1, S);
            const float want = redDot::SpreadInterp::applyAnchorV1Only(pe, MEL, S, base, s2);
            const float got  = se.effectiveProbability(dotModular::VoiceResolver::slot(1 + 1), dotModular::LaneId{MEL}, S, Lens::Owner);
            EXPECTF(got == want,
                    "anchor mode drifted (sp=%.2f): %.9g vs the old formula %.9g — must be bit-identical",
                    (double)s2, (double)got, (double)want);
        }
    });

    std::cout << std::string(70, '=') << "\n" << s_pass << " passed, " << s_fail << " failed\n";
    return s_fail == 0 ? 0 : 1;
}
