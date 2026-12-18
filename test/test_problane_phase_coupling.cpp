// test_problane_phase_coupling.cpp — UPDATE 4 (2026-12-17, THE UAS ANCHOR RULING).
// THE PROPERTY: the transport step at which the prob-lane playhead sits on its
// rotation ENTRY coincides with the step at which the VOICE is at its RANGE EDGE —
// and direction decides which SIDE of each boundary is read (forward crosses into
// range step 1, reverse into range step L). Rodney, 2026-12-17, on the previous
// version of this property: it pinned "the 'step' sync interpretation instead of the
// 'playhead position' interpretation which caused so much misunderstanding".
//
// UPDATE 3 (2026-11-30) read: the lane's rotation cell coincides with the VOICE's own
// rotation cell (O_v + R_v), with direction dropping out of the property entirely.
// That is the step/cell reading. It is superseded.
//
// This REPLACED the entry-extreme law the file was written for — the hit sitting
// on the voice's directional first step, LEFT forward and RIGHT reverse. Rodney
// confirmed the rotation anchoring in Rack on 2026-11-30 ("I have worked with the
// new way of anchoring via rotation instead of via edge and confirm it is the way
// forward"), and the reverse +1 that law carried went with the edge term.
//
// THE RIG (the faithful V1 config, diag_problane_phase_coupling's): the
// WINDOWED voice row (O_v=3 L_v=6 → cells 3..8, the `8 7 6 5 4 3` walk at
// R_v=5) REVERSED via voiceLorDir_[0] (the range-menu gesture), the lane cells
// LEFT AT FORWARD — the lanes reverse THROUGH the voice (the multiplicative
// direction rule). The ANTI-LYING GUARD asserts the lane walk actually follows
// the voice's direction — a rig whose lanes still walk forward proves nothing
// (the doc's config trap).
//
// THE LAW UNDER TEST (deriveHolders): the mapped row's lanes hang off the
// ROTATION-ANCHORED frame value, wrapMod(wnow − R_v, L_v) — wrapped into
// [0, L_v) because a negative seed folds onto the wrong cell (fixed 2026-11-30,
// caught by test_macro_lane_seed 5b). The retired form was (wnow − walkEdge(vd, L)),
// so the lane's rotation-hit phase tracks the voice's directional first step.
// REPRODUCE-FIRST (the pre-fix table, recorded in the commit): the un-anchored
// tie (lanes off raw wnow) put the rotation-hit on the voice's LEFT-extreme
// steps in BOTH directions — the bug — for every R_v and lane R; the anchored
// candidate sat on the RIGHT-extreme steps. The OLD-law mirror is pinned BELOW
// as still violating (its rotation-hit reconstructed on the LEFT-extreme steps).
//
// THE STRIP-UNCHANGED GUARD: the voice's entry read stays O_v+R_v (the UAS
// anchor) and the read never leaves the window — the strip draw / voiceRead_
// law is untouched by the lane-phase fix.
//
// Compile: see test/run_all.sh ("test_problane_phase_coupling").
#include <cstdio>
#include <vector>
#include "engines/SequencerEngine.hpp"
#include "ui/SandsRangeGestureCore.hpp"
#include "VoiceResolver.hpp"

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

static constexpr int RING = dotModular::kMaskRing;
static const int STRAND = dotModular::STRAND_RHYTHM;   // the REST probability lane
static constexpr int LV = 6, OV = 3;                    // the WINDOWED voice: cells 3..8
static constexpr int LL = 6, OL = 0;                    // the lane's window (the primary)
static constexpr int LEFT = OV, RIGHT = OV + LV - 1;    // the voice's extremes (3 and 8)
static constexpr int STEPS = 18;                        // three lane periods at L=6

struct Rec { int vr, tick, ph, wnow; };

static std::vector<Rec> march(SequencerEngine::LaneDir vdir, int RV, int RL, int laneLen) {
    SequencerEngine eng;
    eng.reset();
    eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);   // the pass-through global 16@0
    eng.setVoiceLorLocalEast(dotModular::kMonoVoiceSlot, true);
    eng.voiceLorRef(dotModular::kMonoVoiceSlot, SequencerEngine::LOR_LEN) = LV;
    eng.voiceLorRef(dotModular::kMonoVoiceSlot, SequencerEngine::LOR_OFF) = OV;
    eng.voiceLorRef(dotModular::kMonoVoiceSlot, SequencerEngine::LOR_ROT) = RV;
    eng.voiceLorDir_[0] = vdir;                            // the range-menu gesture
    eng.lorRef(STRAND, SequencerEngine::LOR_LEN) = laneLen;   // the lane row (cells stay Forward)
    eng.lorRef(STRAND, SequencerEngine::LOR_OFF) = OL;
    eng.lorRef(STRAND, SequencerEngine::LOR_ROT) = RL;
    std::vector<Rec> out;
    out.reserve(STEPS);
    for (int t = 0; t < STEPS; ++t) {
        eng.advancePlayhead(1, nullptr);
        const int tick = eng.laneTick_[STRAND];
        int l_, o_, r_; SequencerEngine::LaneDir d_;
        eng.effectiveMonoLaneLor(STRAND, l_, o_, r_, d_);
        out.push_back({ eng.voiceRead_[0], tick,
                        redDot::SandsRangeGestureCore::lanePlayheadBar(tick, l_, o_, r_, RING),
                        (int)((((int64_t)eng.voiceDriver_[0] - 1) % LV + LV) % LV) });
    }
    return out;
}

int main() {
    std::printf("test_problane_phase_coupling: the lane's rotation entry coincides with the voice at its RANGE EDGE, direction choosing the side — the UAS anchor ruling\n");
    char msg[256];

    // ── 1. THE COINCIDENCE: both directions x R_v {0,2,5} x lane R 0..5, L_l == L_v ──
    for (int vd = 0; vd < 2; ++vd) {
        const auto vdir = vd ? SequencerEngine::LaneDir::Reverse : SequencerEngine::LaneDir::Forward;
        const bool rev = vd != 0;
        const int edge = (int)SequencerEngine::walkEdge(vdir, LV);   // 0 fwd / LV-1 rev
        for (const int RV : { 0, 2, 5 }) {
            for (int RL = 0; RL < LL; ++RL) {
                const std::vector<Rec> rec = march(vdir, RV, RL, LL);

                // THE PROPERTY: at EVERY directional-extreme step the lane is on its
                // rotation cell — and (L_l == L_v: one hit per window) every
                // on-rotation step sits at the extreme read.
                // (THE UAS ANCHOR RULING, Rodney 2026-12-17 — RE-AIMED) the lane's
                // rotation-hit coincides with the voice at its RANGE EDGE, and direction
                // decides which SIDE of that boundary each row reads: forward crosses into
                // range step 1, reverse into range step L. That is `edge` above, already
                // in scope — 0 forward, L_v-1 reverse.
                //
                // WAS: the voice's own ROTATION cell (O_v + R_v), with direction dropping
                // out of the property entirely. That was the step/cell reading of the
                // anchor; the playhead reading replaces it. Rodney, 2026-12-17: the step
                // interpretation "caused so much misunderstanding", and under the playhead
                // interpretation voice and lanes align in lock step in reverse.
                const int vRangeEdge = (OV + edge) % RING;
                // the lane's own entry side, the same boundary law one tier down
                const int laneEntry  = (OL + ((((RL - (rev ? 1 : 0)) % LL) + LL) % LL)) % RING;
                for (int t = 0; t < STEPS; ++t) {
                    const bool atVRot = (rec[t].vr == vRangeEdge);
                    const bool onRot  = rec[t].ph == laneEntry;
                    if (atVRot) {
                        std::snprintf(msg, sizeof msg, "%s R_v=%d laneR=%d step=%d: the voice is at its RANGE EDGE (read %d) but the lane playhead %d is not on its rotation entry %d",
                                      rev ? "REV" : "FWD", RV, RL, t, rec[t].vr, rec[t].ph, laneEntry);
                        CHECK(onRot, msg);
                    } else if (onRot) {
                        std::snprintf(msg, sizeof msg, "%s R_v=%d laneR=%d step=%d: an on-rotation step at read %d — the hit must sit at the voice's RANGE EDGE %d",
                                      rev ? "REV" : "FWD", RV, RL, t, rec[t].vr, vRangeEdge);
                        CHECK(false, msg);
                    }
                }

                // THE ANTI-LYING GUARD (the doc's config trap): the lane walk FOLLOWS
                // the voice's direction (the multiplicative rule) — the tick steps
                // -1 (mod L) under a reversed voice, +1 under forward. The phrase
                // wrap (the global 16) is a BEAT — the delta crossing it is skipped.
                int walkOk = 0, checked = 0;
                for (size_t t = 1; t < rec.size(); ++t) {
                    if (t == 16) continue;   // the phrase-wrap beat
                    ++checked;
                    const int step = ((rec[t].tick - rec[t - 1].tick) % LL + LL) % LL;
                    if (step == (rev ? LL - 1 : 1)) ++walkOk;
                }
                std::snprintf(msg, sizeof msg, "%s R_v=%d laneR=%d: the lane walk does not follow the voice's direction (%d of %d uniform steps) — the rig is lying",
                              rev ? "REV" : "FWD", RV, RL, walkOk, checked);
                CHECK(checked > 0 && walkOk == checked, msg);

                // THE COUPLING LAW (THE UAS ANCHOR RULING, 2026-12-17): the lane tick hangs
                // off the RANGE-EDGE-anchored frame value — wnow minus the voice's entry
                // edge, which is 0 forward and L_v-1 reverse. The message below says
                // "wnow - edge" and always did; it was left stale when the law moved to
                // the rotation anchor in November and is accurate again now.
                //   WAS: wrapMod(wnow - R_v, L_v), the rotation anchor.
                for (int t = 0; t < STEPS; ++t) {
                    const int anchor = (int)((((int64_t)rec[t].wnow - edge) % LV + LV) % LV);
                    // (GAP 2, 2026-12-17) under a REVERSED driver the lane's coordinate is
                    // not the wrapped anchor: that counts DOWN and jumps by L_v one step
                    // after the anchor, which is what put a non-dividing lane on the wrong
                    // cell either side of the jump. The engine counts steps SINCE the
                    // anchor and negates, so the coordinate runs monotonically through the
                    // lap with its only break at the lap boundary — where the re-anchor
                    // belongs. See laneCoord in SequencerEngine.cpp.
                    const int k    = ((-anchor) % LV + LV) % LV;      // steps since the anchor
                    const int coord = rev ? -(k + 1) : anchor;
                    const int want = ((coord % LL) + LL) % LL;
                    const int got = ((rec[t].tick % LL) + LL) % LL;
                    std::snprintf(msg, sizeof msg, "%s R_v=%d laneR=%d step=%d: the lane tick %d does not hang off the anchored frame (wnow %d - edge %d = %d)",
                                  rev ? "REV" : "FWD", RV, RL, t, got, rec[t].wnow, edge, want);
                    CHECK(got == want, msg);
                }

                // THE STRIP-UNCHANGED GUARD. BOUNDARY LAW (Rodney 2026-12-16): R names a
                // BOUNDARY, so the entry read is O_v+R_v going forward and O_v+(R_v-1) going
                // reverse -- the two directions enter opposite sides of the same boundary.
                // The COUPLING gate above is untouched and still passes: the lane tick keeps
                // hanging off the anchored frame value, so voice and lane still agree. Only
                // which cell the reverse entry lands on moved.
                const int entryWant = OV + (rev ? (((RV - 1) % LV + LV) % LV) : RV);
                std::snprintf(msg, sizeof msg, "%s R_v=%d: the voice's entry read %d is not the boundary entry %d (forward enters R, reverse enters R-1)",
                              rev ? "REV" : "FWD", RV, rec[0].vr, entryWant);
                CHECK(rec[0].vr == entryWant, msg);
                for (int t = 0; t < STEPS; ++t) {
                    std::snprintf(msg, sizeof msg, "%s R_v=%d step=%d: the voice read %d left the window [%d,%d)",
                                  rev ? "REV" : "FWD", RV, t, rec[t].vr, OV, OV + LV);
                    CHECK(rec[t].vr >= OV && rec[t].vr < OV + LV, msg);
                }

                // THE RETIRED-LAW PIN, re-aimed 2026-12-17 — INVERTED. It has now guarded
                // three successive laws in turn, which is itself the finding: the
                // pre-UAS un-anchored tie, then the EDGE anchor, and now the ROTATION
                // anchor. Each was correct when pinned and each was replaced. Reconstruct
                // the ROTATION-anchored tick and show it does NOT land the hit at the
                // voice's range edge.
                //
                // Scoped to R_v != edge, because the two anchors coincide exactly when the
                // rotation IS the entry extreme (R_v=0 forward, R_v=L_v-1 reverse). That
                // coincidence is why a suite run at R == 0 could never have caught any of
                // these differences — and essentially every measurement taken against this
                // engine before 2026-12-17 used R = 0.
                if ((RV % LV) != edge) {
                    int rotLawHitsAtEdge = 0;
                    for (int t = 0; t < STEPS; ++t) {
                        const int rotTick = (((rec[t].tick - RV + edge) % LL) + LL) % LL;
                        const int rotPh = redDot::SandsRangeGestureCore::lanePlayheadBar(rotTick, LL, OL, RL, RING);
                        if (rec[t].vr == vRangeEdge && rotPh == laneEntry) ++rotLawHitsAtEdge;
                    }
                    std::snprintf(msg, sizeof msg, "%s R_v=%d laneR=%d: the retired ROTATION anchor still lands the rotation-hit at the voice's range edge %d times (must be 0 - the two laws must differ here)",
                                  rev ? "REV" : "FWD", RV, RL, rotLawHitsAtEdge);
                    CHECK(rotLawHitsAtEdge == 0, msg);
                }
            }
        }
    }

    // ── 2. A SHORTER LANE (L_l=4 under L_v=6): the lane wraps 1.5x per voice window,
    //    so extra on-rotation steps are correct — the COINCIDENCE at the extreme
    //    step is the law (any lane length, any lane R). ──
    for (int vd = 0; vd < 2; ++vd) {
        const auto vdir = vd ? SequencerEngine::LaneDir::Reverse : SequencerEngine::LaneDir::Forward;
        const bool rev = vd != 0;
        const int edge4 = (int)SequencerEngine::walkEdge(vdir, LV);   // 0 fwd / L_v-1 rev
        for (int RL = 0; RL < 4; ++RL) {
            const std::vector<Rec> rec = march(vdir, 2, RL, 4);
            // (RE-AIMED 2026-12-17) the landmark is the voice's RANGE EDGE, with direction
            // choosing the side — not its rotation cell, which was the step reading.
            const int vRangeEdge4 = (OV + edge4) % RING;
            const int laneEntry4  = (OL + ((((RL - (rev ? 1 : 0)) % 4) + 4) % 4)) % RING;
            for (int t = 0; t < STEPS; ++t) {
                if (rec[t].vr != vRangeEdge4) continue;
                std::snprintf(msg, sizeof msg, "%s laneR=%d (L_l=4) step=%d: the voice is at its RANGE EDGE but the shorter lane is not on its rotation entry",
                              rev ? "REV" : "FWD", RL, t);
                CHECK(rec[t].ph == laneEntry4, msg);
            }
        }
    }

    if (g_fail == 0) std::printf("all green\n");
    else std::printf("%d FAILED\n", g_fail);
    return g_fail ? 1 : 0;
}
