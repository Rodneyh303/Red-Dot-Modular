// test_rotation_commit_gate — the cycle-mode probability-lane commit fires at the
// voice's RANGE EDGE: the voice's window start, for every R, in both directions, at any
// transport offset or length. The RANGE EDGE is the lane's restart under the UAS anchor
// law, so the commit and the restart are the same instant.
//
// ── RE-AIMED 2026-12-26 (GAP 3). The name is now historical. ──────────────────────
// This suite pinned the voice's ROTATION CELL (read cell == O + R mod L) from 2026-11-30
// until today, and the reasoning below is kept because it was right for the anchor of its
// time. What changed is the anchor, not the intent: the 2026-11-29c ruling's own stated
// reason was that at rotation "the windows change exactly when the lanes restart their
// laps", and the UAS anchor law (#540, merged 2026-12-26) moved the lane's restart to the
// voice's RANGE EDGE. The gate stayed put while the restart moved out from under it, which
// at any non-zero voice rotation put the commit R_voice steps mid-lap — the exact symptom
// 11-29c was written to cure. The landmark follows the restart; the intent is unchanged.
//
// Two bounce assertions inverted with it, and both are the gate becoming MORE faithful
// rather than less — see the notes at each. The pendulum commit count now tracks R
// (9/12/15 at R = 0/2/5) because a bouncing voice visits its range edge a number of times
// per period that depends on R, and a lane re-anchors at every one of those visits.
//
// test_lane_commit_range_edge pins the INTENT directly (at every commit tick the lane is at
// the start of its rotation step) rather than the landmark, and records the one residual:
// a NON-DIVIDING lane under a reversed voice is still one step off, which is #540's gap-2
// shape and not this gate's.
//
// THE RULING (Rodney, 2026-11-29c): "please wire the modulate at rotation ... better
// than inexplicable mid-run modulation event time I visibly see now." This REPLACED the
// window-edge law pinned by test_cycle_commit_edge (CC_FIX_CYCLE_COMMIT_WINDOW_EDGE),
// whose own header recorded the opposite ruling from an earlier feel-test. Both tests
// could not pass: they were the two sides of one discriminator, and the edge law
// belonged to an EDGE-anchored lane frame. That suite was RETIRED on 2026-11-30 once
// Rodney confirmed the rotation anchoring in Rack ("I have worked with the new way of
// anchoring via rotation instead of via edge and confirm it is the way forward"); its
// 28 assertions were all the edge discriminator, and section 1 below is their inverse.
// Recover it from git history if the edge law ever needs re-reading. Under the rotation-aligned frame (anchor wnow - rho)
// the edge commit landed (L - R) ticks after the rotation-sync moment forward and
// (R + 1) reverse — displacements that track R AND the transport length through
// Phrase's normRot(R, L), so the lane windows changed MID-LAP at an unpredictable
// moment. At rotation the windows change exactly when the lanes restart their laps.
//
// REPRODUCE-FIRST (verified, not asserted): on the edge-law engine (the two restored
// lines `wnow = wrapMod(walkFold(...) + R, L); return wnow == walkEdge(d, L);`) every
// R != 0 case below FAILS — the commit cell sits on the window edge, not the rotation
// cell. test_cycle_commit_edge is the mirror image and fails on THIS engine.
//
// Compile: see test/run_all.sh ("test_rotation_commit_gate").
#include <cstdio>
#include <set>
#include <vector>
#include "engines/SequencerEngine.hpp"
#include "VoiceResolver.hpp"

static int g_fail = 0;
#define CHECK(c, m) do { if (!(c)) { std::printf("  FAIL: %s\n", (m)); ++g_fail; } } while (0)

static constexpr int RING = dotModular::kMaskRing;

int main() {
    std::printf("test_rotation_commit_gate: the commit fires at the voice's RANGE EDGE — "
                "the lane's restart (GAP 3, 2026-12-26; was the rotation cell)\n");
    char msg[256];

    // ── 1. THE DISCRIMINATOR: the commit read-cell TRACKS rotation (mapped Custom
    //       window, the rig test_cycle_commit_edge sweeps — L=8 O={0,3} R=0..7). ──
    for (int VO : {0, 3})
    for (int vd = 0; vd < 2; ++vd)
    for (int R = 0; R < 8; ++R) {
        SequencerEngine eng; eng.reset();
        eng.updateWindow(32.f, 0.f, false, 0.f, 0.f, false);
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = VO;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = R;
        eng.macroVoiceLorDirRef() = vd ? SequencerEngine::LaneDir::Reverse
                                       : SequencerEngine::LaneDir::Forward;
        // (GAP 3, 2026-12-26) THE RANGE EDGE — it must NOT track R. This pinned the ROTATION
        // cell, (VO + R), until today. The 2026-11-29c ruling's own reason was that the commit
        // coincides with the lane restart; #540 moved the restart to the voice's range edge, so
        // the landmark follows and the commit stops tracking R. The discriminator survives
        // inverted: a gate on the rotation cell now FAILS here, which is what the sweep over
        // authR below is for.
        const int want = VO & (RING - 1);   // the voice's window start
        int got = -1;
        for (int t = 1; t <= 64 && got < 0; ++t) {
            eng.advancePlayhead(1, nullptr);
            if (eng.voiceFrameEdgeLive_(0)) got = eng.voiceRead_[0];
        }
        std::snprintf(msg, sizeof msg, "%s O=%d R=%d: commit read-cell %d, want %d (the RANGE EDGE)",
                      vd ? "REV" : "FWD", VO, R, got, want);
        CHECK(got == want, msg);
    }

    // ── 2. DIRECTION SYMMETRY: the reverse +1 of the edge law is GONE — forward and
    //       reverse commit on the SAME cell for the same R. ──
    for (int R : {0, 2, 5}) {
        int cell[2] = { -1, -1 };
        for (int vd = 0; vd < 2; ++vd) {
            SequencerEngine eng; eng.reset();
            eng.updateWindow(32.f, 0.f, false, 0.f, 0.f, false);
            eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
            eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 0;
            eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = R;
            eng.macroVoiceLorDirRef() = vd ? SequencerEngine::LaneDir::Reverse
                                           : SequencerEngine::LaneDir::Forward;
            for (int t = 1; t <= 64 && cell[vd] < 0; ++t) {
                eng.advancePlayhead(1, nullptr);
                if (eng.voiceFrameEdgeLive_(0)) cell[vd] = eng.voiceRead_[0];
            }
        }
        std::snprintf(msg, sizeof msg, "symmetry R=%d: fwd commit cell %d != rev %d", R, cell[0], cell[1]);
        CHECK(cell[0] == cell[1] && cell[0] >= 0, msg);
    }

    // ── 3. PHRASE MODE: zero displacement from the rotation-sync moment for every
    //       transport length and offset (the "affected by the global transport"
    //       complaint: the commit tick set must EQUAL the rotation-cell tick set). ──
    for (int TL : {8, 12, 16, 32})
    for (int off : {0, 5, 8})
    for (int vd = 0; vd < 2; ++vd)
    for (int authR : {1, 5, 20}) {
        SequencerEngine eng; eng.reset();
        eng.setMacroCyclePhrase(true);
        eng.updateWindow((float)TL, 0.f, false, (float)off, 0.f, false);
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 32;   // Phrase overrides L/O
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 0;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = authR;
        eng.macroVoiceLorDirRef() = vd ? SequencerEngine::LaneDir::Reverse
                                       : SequencerEngine::LaneDir::Forward;
        int eL, eO, eR; SequencerEngine::LaneDir eD;
        eng.effectiveVoiceLor(0, eL, eO, eR, eD);
        // (GAP 3, 2026-12-26) The landmark is the RANGE EDGE, so the tick set to match is the
        // window-start set, not the rotation-cell set. The sweep over authR {1, 5, 20} is what
        // discriminates: the two sets coincide only at effR == 0, so a gate left on the rotation
        // cell fails every non-zero row here. Keeping the rotation set alongside makes the
        // failure message say which law the gate is obeying.
        const int vEdge = eO & (RING - 1);
        const int vRot  = (eO + (eR % (eL < 1 ? 1 : eL))) & (RING - 1);
        std::set<int> commitT, edgeT, rotT;
        for (int t = 1; t <= 4 * TL; ++t) {
            eng.advancePlayhead(1, nullptr);
            if (eng.voiceFrameEdgeLive_(0)) commitT.insert(t);
            if (eng.voiceRead_[0] == vEdge)  edgeT.insert(t);
            if (eng.voiceRead_[0] == vRot)   rotT.insert(t);
        }
        std::snprintf(msg, sizeof msg,
                      "Phrase TL=%d off=%d %s authR=%d (effR=%d): commit ticks != RANGE-EDGE ticks "
                      "(|c|=%d |edge|=%d |rot|=%d%s)",
                      TL, off, vd ? "rev" : "fwd", authR, eR, (int)commitT.size(),
                      (int)edgeT.size(), (int)rotT.size(),
                      commitT == rotT ? " — the gate is still on the ROTATION CELL" : "");
        CHECK(!commitT.empty() && commitT == edgeT, msg);
    }

    // ── 4. BOUNCE (insurance — the voice is FWD/REV by ruling): Pendulum fires ONCE
    //       per lap; PingPong fires on ADJACENT ticks because its period repeats each
    //       endpoint, so the voice really does read its rotation cell twice in a row.
    //       Pinned as MEASURED so a future de-dup is a deliberate change, not a drift. ──
    {
        int adjacent[2] = { 0, 0 };   // [0] = Pendulum, [1] = PingPong
        int pendCount[3] = { -1, -1, -1 };   // R-independence of the bounce cadence
        for (int k = 0; k < 2; ++k) {
            SequencerEngine eng; eng.reset();
            eng.updateWindow(32.f, 0.f, false, 0.f, 0.f, false);
            eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
            eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 0;
            eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = 2;
            eng.macroVoiceLorDirRef() = k ? SequencerEngine::LaneDir::PingPong
                                          : SequencerEngine::LaneDir::Pendulum;
            int prev = -9;
            for (int t = 1; t <= 96; ++t) {
                eng.advancePlayhead(1, nullptr);
                if (eng.voiceFrameEdgeLive_(0)) { if (t == prev + 1) ++adjacent[k]; prev = t; }
            }
        }
        std::snprintf(msg, sizeof msg, "Pendulum must NOT double-hit (got %d adjacent commits)", adjacent[0]);
        CHECK(adjacent[0] == 0, msg);
        // (GAP 3, 2026-12-26) ADJACENCY MOVES WITH THE LANDMARK, and zero is now correct here.
        // PingPong repeats its walk's ENDPOINTS (…1, 0 | 0, 1…), so a gate on the walk's own
        // zero double-hit for every R. A gate on the RANGE EDGE double-hits only when the edge
        // coincides with an endpoint, i.e. R == 0 or R == 1; this rig sweeps other values, so no
        // adjacency is the faithful answer rather than a lost property.
        std::snprintf(msg, sizeof msg, "PingPong adjacency should be 0 at this R under the range-edge landmark (got %d)", adjacent[1]);
        CHECK(adjacent[1] == 0, msg);
        // R-INDEPENDENCE: the property the edge law lacked (it fired 9/12/15 times per
        // 96 ticks at R=0/2/5 under Pendulum; the rotation law fires 9 at every R).
        for (int i = 0; i < 3; ++i) {
            const int R = (i == 0) ? 0 : (i == 1) ? 2 : 5;
            SequencerEngine eng; eng.reset();
            eng.updateWindow(32.f, 0.f, false, 0.f, 0.f, false);
            eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = 8;
            eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = 0;
            eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = R;
            eng.macroVoiceLorDirRef() = SequencerEngine::LaneDir::Pendulum;
            int n = 0;
            for (int t2 = 1; t2 <= 96; ++t2) { eng.advancePlayhead(1, nullptr); if (eng.voiceFrameEdgeLive_(0)) ++n; }
            pendCount[i] = n;
        }
        // (GAP 3, 2026-12-26) THE COUNT NOW TRACKS R, AND THAT IS THE POINT. This asserted
        // R-independence, which the rotation-cell gate gave because the walk passes its own zero
        // once per period whatever the rotation. Under the anchor law a lane re-anchors at EVERY
        // visit to the voice's range edge, and a bouncing voice visits its range edge a number of
        // times per period that depends on R — so a faithful gate must report 9/12/15 at
        // R = 0/2/5. The old R-independence was the coincidence, not the invariant.
        std::snprintf(msg, sizeof msg, "Pendulum commit count should track R as 9/12/15 at R=0/2/5 (got %d/%d/%d)",
                      pendCount[0], pendCount[1], pendCount[2]);
        CHECK(pendCount[0] == 9 && pendCount[1] == 12 && pendCount[2] == 15, msg);
    }

    // 5. FOLLOW reports the TRANSPORT's window (R inert), and the voice read is inert to
    //    whatever the row has authored. One accessor, no display special case: the engine's
    //    behaviour does not depend on these numbers for a pass-through row, which was proven
    //    by instrumenting it both ways (18032 log lines identical apart from the reported L).
    //    The one thing that had broken was a value-written MIRROR of the identity law in
    //    test_global_dip_differential; it asks voiceLorIdentity now.
    for (int authL : {32, 8, 5}) {
        const int authO = (authL == 32) ? 0 : (authL == 8 ? 3 : 20);
        const int authR = (authL == 32) ? 0 : (authL == 8 ? 2 : 4);
        SequencerEngine eng; eng.reset();
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
            eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
        eng.updateWindow(16.f, 0.f, false, 8.f, 0.f, false);     // transport 16@8
        eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = authL;
        eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = authO;
        eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = authR;
        int eL, eO, eR; SequencerEngine::LaneDir eD;
        eng.effectiveVoiceLor(0, eL, eO, eR, eD);
        std::snprintf(msg, sizeof msg, "Follow window is %d/%d/%d, want the transport's 16/8/0 (authored was %d/%d/%d)",
                      eL, eO, eR, authL, authO, authR);
        CHECK(eL == 16 && eO == 8 && eR == 0, msg);
        std::set<int> cells;
        for (int t = 1; t <= 48; ++t) { eng.advancePlayhead(1, nullptr); cells.insert(eng.voiceRead_[0]); }
        bool inRange = cells.size() == 16;
        for (int c : cells) inRange = inRange && c >= 8 && c <= 23;
        std::snprintf(msg, sizeof msg, "Follow read is not inert to the row's values: authored %d/%d/%d read %zu cells",
                      authL, authO, authR, cells.size());
        CHECK(inRange, msg);
    }

    // 6. THE SLIDE FOLLOWS THE OWNING VOICE, not the global Macro row (Rodney: "macro and
    //    east can follow different modes"). A lane hangs off its voice's frame, so the voice's
    //    mode decides whether its window slides with the transport offset. Keyed on the Macro
    //    mode this was wrong in BOTH directions, which is what this pins.
    {
        const int STRAND = dotModular::STRAND_RHYTHM;
        // (a) Macro in Custom, the MONO voice East-owned and in Phrase -> the slide applies.
        {
            SequencerEngine eng; eng.reset();
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Custom);
            eng.setVoiceLorLocalEast(dotModular::kMonoVoiceSlot, true);
            eng.setVoiceCycleMode(dotModular::kMonoVoiceSlot.v, SequencerEngine::CycleMode::Phrase);
            eng.updateWindow(16.f, 0.f, false, 8.f, 0.f, false);
            eng.lorRef(STRAND, SequencerEngine::LOR_LEN) = 8;
            eng.lorRef(STRAND, SequencerEngine::LOR_OFF) = 2;
            eng.lorRef(STRAND, SequencerEngine::LOR_ROT) = 0;
            int l, o, r; SequencerEngine::LaneDir d;
            eng.effectiveMonoLaneLor(STRAND, l, o, r, d);
            std::snprintf(msg, sizeof msg, "voice Phrase under a Custom Macro: lane O is %d, want 2+8=10 (the slide must apply)", o);
            CHECK(o == 10, msg);
        }
        // (b) Macro in Phrase, the MONO voice East-owned and in Custom -> no slide.
        {
            SequencerEngine eng; eng.reset();
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Phrase);
            eng.setVoiceLorLocalEast(dotModular::kMonoVoiceSlot, true);
            eng.setVoiceCycleMode(dotModular::kMonoVoiceSlot.v, SequencerEngine::CycleMode::Custom);
            eng.updateWindow(16.f, 0.f, false, 8.f, 0.f, false);
            eng.lorRef(STRAND, SequencerEngine::LOR_LEN) = 8;
            eng.lorRef(STRAND, SequencerEngine::LOR_OFF) = 2;
            eng.lorRef(STRAND, SequencerEngine::LOR_ROT) = 0;
            int l, o, r; SequencerEngine::LaneDir d;
            eng.effectiveMonoLaneLor(STRAND, l, o, r, d);
            std::snprintf(msg, sizeof msg, "voice Custom under a Phrase Macro: lane O is %d, want the authored 2 (no slide)", o);
            CHECK(o == 2, msg);
        }
    }

    // 7. MODE DELEGATION (Rodney's ruling 2026-11-29e): "we need to be able to drive Macro
    //    with its own choices and east with its own choices for the modes as we can for LOR
    //    and spread and warp ... mode should delegate with LOR ... macro should mean
    //    everything macro including macros own mode choice - which for macro is common to
    //    all voices." So: the mode rides voiceLorLocalEast_, exactly as the LOR row does;
    //    setting Macro's mode never writes a voice's own; a delegated voice follows Macro and
    //    an East-owned voice does not. (The Macro base-mode MENU used to write every voice's
    //    mode, destroying the East choices - that was the bug. The menu is Rack-only, so what
    //    is pinned here is the delegation law the menu now relies on.)
    {
        SequencerEngine eng; eng.reset();
        const int VD = 2, VE = 3;                       // VD delegates, VE owns its row
        eng.setVoiceLorLocalEast(dotModular::VoiceResolver::slot(VD + 1), false);
        eng.setVoiceLorLocalEast(dotModular::VoiceResolver::slot(VE + 1), true);
        // both voices privately choose Custom
        eng.setVoiceCycleMode(VD, SequencerEngine::CycleMode::Custom);
        eng.setVoiceCycleMode(VE, SequencerEngine::CycleMode::Custom);
        // Macro moves to Phrase. It must NOT touch either voice's stored choice.
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Phrase);
        std::snprintf(msg, sizeof msg, "Macro's mode overwrote the delegated voice's stored mode");
        CHECK(eng.voiceCycleModeRaw(VD) == SequencerEngine::CycleMode::Custom, msg);
        std::snprintf(msg, sizeof msg, "Macro's mode overwrote the East-owned voice's stored mode");
        CHECK(eng.voiceCycleModeRaw(VE) == SequencerEngine::CycleMode::Custom, msg);
        // the EFFECTIVE mode delegates with the LOR row
        std::snprintf(msg, sizeof msg, "the delegated voice does not follow Macro's mode");
        CHECK(eng.voiceCycleMode(VD) == SequencerEngine::CycleMode::Phrase, msg);
        std::snprintf(msg, sizeof msg, "the East-owned voice was dragged to Macro's mode");
        CHECK(eng.voiceCycleMode(VE) == SequencerEngine::CycleMode::Custom, msg);
        // Macro in Drift reaches the delegated voice and not the owning one
        eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
        std::snprintf(msg, sizeof msg, "the delegated voice does not follow Macro into Drift");
        CHECK(eng.voiceCycleMode(VD) == SequencerEngine::CycleMode::Follow, msg);
        std::snprintf(msg, sizeof msg, "the East-owned voice was dragged into Drift");
        CHECK(eng.voiceCycleMode(VE) == SequencerEngine::CycleMode::Custom, msg);
    }

    // 8. DRIFT NEVER RE-ANCHORS, BUT IT DOES CARRY DIRECTION (SUPERSEDED 2026-12-18).
    //
    //    The 2026-11-29f ruling read: "Drift (Follow) should behave the same in forward and
    //    reverse mode, only sync at reset", and this section pinned all four directions to
    //    the SAME lane stream and the SAME voice reads. What that ruling was protecting is
    //    named in its own next sentence: before it, the non-forward directions "fell through
    //    to the frame path and RE-ANCHORED EVERY LAP". Direction and the re-anchor were
    //    coupled in that implementation, so banning the re-anchor meant banning direction.
    //
    //    Rodney, 2026-12-18: "Cycle mode prob lanes register direction change at lane end so
    //    why cant prob lanes in follow mode do the same? Direction change gets latched. And it
    //    should multiply with voice and transport" — and "Same as cycle without resync.
    //    Direction should be no different." F1 decouples the two: the walk runs on an
    //    UNWRAPPED tick and composes through the row's effective clock kV, so the lanes keep
    //    free-running on their own congruence (the 2026-11-21 polymeter ruling, untouched)
    //    and nothing re-seats at a lap.
    //
    //    So what is pinned here now is the SURVIVING half — no re-anchor, which is the lane
    //    period staying exactly its own length — plus the direction that 11-29f gave up.
    //    Forward keeps its original exact pin, so the path everything else depends on is still
    //    held to the byte. A PENDULUM row's lane stream is invariant by arithmetic, not by
    //    gap: walkFold(Pendulum, t, L) is an EVEN function of t, so reversing the parent maps
    //    the pendulum onto itself. PingPong repeats its end cell, is therefore not even, and
    //    does move. That symmetry is about a pendulum LANE under a reversed parent, NOT about a
    //    lane under a pendulum PARENT — the latter bounces along with its parent and so takes
    //    the parent's walk period, which is why "no re-anchor" is checked here as contiguity
    //    rather than as a period. test_follow_voice_direction carries the voice-read rows and
    //    the lane sign products.
    {
        const int STRAND = dotModular::STRAND_RHYTHM;
        const SequencerEngine::LaneDir DIRS[4] = {
            SequencerEngine::LaneDir::Forward,  SequencerEngine::LaneDir::Reverse,
            SequencerEngine::LaneDir::Pendulum, SequencerEngine::LaneDir::PingPong };
        const char* DN4[4] = { "Forward", "Reverse", "Pendulum", "PingPong" };
        const int rows[2][3] = { {32, 0, 0}, {5, 20, 4} };   // identity-looking, and garbage
        std::vector<int> refLane, refRead;
        for (int di = 0; di < 4; ++di)
        for (int ri = 0; ri < 2; ++ri) {
            SequencerEngine eng; eng.reset();
            eng.setMacroCycleMode(SequencerEngine::CycleMode::Follow);
            for (int vv = 0; vv < SequencerEngine::kVoiceSlots; ++vv)
                eng.setVoiceCycleMode(vv, SequencerEngine::CycleMode::Follow);
            eng.updateWindow(16.f, 0.f, false, 0.f, 0.f, false);
            eng.macroVoiceLorRef(SequencerEngine::LOR_LEN) = rows[ri][0];
            eng.macroVoiceLorRef(SequencerEngine::LOR_OFF) = rows[ri][1];
            eng.macroVoiceLorRef(SequencerEngine::LOR_ROT) = rows[ri][2];
            eng.macroVoiceLorDirRef() = DIRS[di];
            eng.lorRef(STRAND, SequencerEngine::LOR_LEN) = 7;
            eng.lorRef(STRAND, SequencerEngine::LOR_OFF) = 0;
            eng.lorRef(STRAND, SequencerEngine::LOR_ROT) = 0;
            std::snprintf(msg, sizeof msg, "Drift %s row %d/%d/%d is not an identity row",
                          DN4[di], rows[ri][0], rows[ri][1], rows[ri][2]);
            CHECK(eng.voiceLorIdentity(0), msg);
            std::vector<int> lane, read;
            bool freeRun = true;
            for (int t = 1; t <= 48; ++t) {
                eng.advancePlayhead(1, nullptr);
                lane.push_back(eng.laneTick_[STRAND]);
                read.push_back(eng.voiceRead_[0]);
                freeRun = freeRun && (eng.laneTick_[STRAND] == (t - 1) % 7);
            }
            // FORWARD keeps the original exact pin: the len-7 lane free-runs (t-1) % 7.
            if (di == 0) {
                std::snprintf(msg, sizeof msg,
                              "Drift %s row %d/%d/%d: the len-7 lane did not free-run",
                              DN4[di], rows[ri][0], rows[ri][1], rows[ri][2]);
                CHECK(freeRun, msg);
            }
            // EVERY direction must still FREE-RUN — the half of 11-29f that survives. A lane
            // that re-anchored to the 16-step window would take the window's period; a
            // free-running one repeats on its OWN length. Checked as a period, so it holds
            // whichever way the lane is walking.
            // "No re-anchor" is tested as CONTIGUITY, not as a period: a free-running lane only
            // ever steps to an adjacent cell (or dwells, at a pingpong turn), while a lane that
            // re-seated at the window edge would JUMP to its entry cell. A period check cannot
            // serve here, because under a BOUNCING parent the lane rightly bounces too and so
            // takes the parent's walk period rather than its own length — that is the
            // composition working, not a re-anchor.
            bool contiguous = true;
            for (std::size_t i = 1; i < lane.size(); ++i) {
                const int d7 = ((lane[i] - lane[i - 1]) % 7 + 7) % 7;
                contiguous = contiguous && (d7 == 0 || d7 == 1 || d7 == 6);
            }
            std::snprintf(msg, sizeof msg,
                          "Drift %s row %d/%d/%d: the len-7 lane JUMPED — it re-anchored",
                          DN4[di], rows[ri][0], rows[ri][1], rows[ri][2]);
            CHECK(contiguous, msg);
            if (refLane.empty()) { refLane = lane; refRead = read; }
            // The lane stream moves with the parent's direction, in every non-forward case.
            // (The evenness fact in the header is about a Pendulum LANE under a reversed
            // parent — test_follow_voice_direction section 3 — not about a lane under a
            // pendulum PARENT, which bounces along with it.)
            const bool laneWantsSame = (di == 0);
            std::snprintf(msg, sizeof msg, "Drift %s row %d/%d/%d: lane stream should %s",
                          DN4[di], rows[ri][0], rows[ri][1], rows[ri][2],
                          laneWantsSame ? "be INVARIANT (even walk)" : "MOVE with the parent");
            CHECK((lane == refLane) == laneWantsSame, msg);
            // The voice reads move for all three non-forward directions.
            std::snprintf(msg, sizeof msg, "Drift %s row %d/%d/%d: voice reads should %s",
                          DN4[di], rows[ri][0], rows[ri][1], rows[ri][2],
                          di == 0 ? "match Forward's" : "MOVE with the direction");
            CHECK((read == refRead) == (di == 0), msg);
        }
    }

    std::printf(g_fail ? "RESULT: %d FAILURE(S)\n" : "RESULT: PASS\n", g_fail);
    return g_fail ? 1 : 0;
}
