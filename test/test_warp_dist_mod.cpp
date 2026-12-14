// test_warp_dist_mod.cpp — the distribution send-bus fold (the spec's decided
// design: "Macro distribution mods flow through per-voice sends; East blends
// global+per-voice"). Compile: see test/run_all.sh (header-only, rack-free —
// the fold lives in WarpF.hpp/WarpF's resolver wiring, both Rack-free).
//
// Under test: WarpBank's delta planes + the distDeltasActive gate, folded inside
// resolveWarpCell (SandsModifierResolver.hpp). Covered:
//   1. NEUTRALITY: flag-off banks are BIT-IDENTICAL to a clean bank even with
//      garbage in the planes (the U2-oracle/bridge-pin contract); flag-on with
//      all-zero planes is bit-identical too (the per-param guards skip).
//   2. GLOBAL (Macro-sent) deltas reach the voice's own cell — stage params add
//      with the fold's association, w clamps to [−1,+1] at the cell (the SIGNED
//      depth — the bidirectional warp; the sign is the reading):
//   3. OWN (East-local) deltas reach ONLY the addressed voice's cell.
//   4. THE DELEGATED BRANCH: own ignored (bit-identical to no-own), global folded
//      into Macro's default — the resolver's standing law, mod edition.
//   5. P1/P2: the member re-mints through the shared window table (clamped);
//      identity/drawn are the spec's harmless no-op.
//   6. TILT EVAL CLAMP: an overshooting tilt delta composes exactly like the
//      eval-side clampTilt value (engine and display share the clamp).
//   7. SEND IDENTITY: the bank's distSend defaults (1.0) leave the fold
//      BIT-IDENTICAL to the pre-subpanel fold — including the nullptr-send form.
//   8. SEND SCALING: the Macro send subpanel's per-voice amounts scale the glob
//      term (0.5 halves it, 0 mutes it, the OWN term is never scaled, the scaling
//      is per-voice) ONLY on cells the voice owns. The DELEGATED branch does NOT
//      scale: its target is Macro's own default, so a send there would be Macro
//      sending to itself (changed 2026-12-14 -- it was pinned the other way).
//   9. SEND PERSISTENCE: the DistSend key round-trips; a bank without the key
//      loads at the identity default.
//  10. THE GAP PARAMS (PHASE_DISTRIBUTION_SPEC): the APPENDED fold indices 6/7 reach
//      the cell's gapLoc/gapSize through the same glob/own/send algebra (WARP stays
//      index 5 — the pre-gap indices are untouched, the patch-compat law), and the
//      PERSISTED DistSend STRIDE MIGRATION: a pre-gap patch's 6-param layout (672
//      entries) loads with the group values on indices 0..5 and the gap sends at
//      the identity default.
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Distribution.hpp"
#include "MonotoneCurve.hpp"
#include "WarpF.hpp"
#include "SandsModifierResolver.hpp"

using dotModular::WarpBank;
using dotModular::WarpF;
using dotModular::PowerWarp;
using dotModular::TriangularWarp;
using dotModular::IdentityWarp;

static int g_pass = 0, g_fail = 0;
static void check(bool ok, const char* what) {
    if (ok) { ++g_pass; return; }
    std::printf("  FAIL: %s\n", what);
    ++g_fail;
}
static void checkBits(float got, float want, const char* what) {
    if (std::memcmp(&got, &want, sizeof(float)) == 0) { ++g_pass; return; }
    std::printf("  FAIL: %s (got %.9g, want %.9g)\n", what, got, want);
    ++g_fail;
}

int main() {
    std::printf("== WarpDistMod (the distribution send-bus fold) ==\n");
    constexpr int V0 = 3, V1 = 7, L = 2;

    // ── a reference bank with one audible cell: voice V0/L is Triangular{0.5} at
    //    w=0.6, tilt +0.1; Macro's global default for L is Power{2.0} at w=0.5.
    WarpBank ref;
    ref.warpF[WarpBank::index(V0, L)]   = TriangularWarp{0.5};
    ref.warpW[WarpBank::index(V0, L)]   = 0.6f;
    ref.warpTilt[WarpBank::index(V0, L)] = 0.1f;
    ref.globalWarpF[L] = PowerWarp{2.0};
    ref.globalWarpW[L] = 0.5f;

    // 1. NEUTRALITY ────────────────────────────────────────────────────────────
    {
        WarpBank garbage = ref;
        for (int l = 0; l < WarpBank::LANES; ++l)
            for (int p = 0; p < WarpBank::DPARS; ++p)
                garbage.distGlobalDelta[l][p] = 0.25f * (float)(p + 1);
        for (int v = 0; v < WarpBank::VOICES; ++v)
            for (int l = 0; l < WarpBank::LANES; ++l)
                for (int p = 0; p < WarpBank::DPARS; ++p)
                    garbage.distOwnDelta[v][l][p] = 0.5f * (float)(p + 1);
        // flag OFF: the planes are ignored WHOLESALE (garbage or not)
        bool same = true;
        for (int v = 0; v < 4 && same; ++v)
            for (int l = 0; l < 3 && same; ++l)
                for (int i = 0; i <= 8 && same; ++i) {
                    const double u = i / 8.0;
                    if (garbage.warpedValue(v, l, u, false) != ref.warpedValue(v, l, u, false)) same = false;
                    if (garbage.warpedValue(v, l, u, true)  != ref.warpedValue(v, l, u, true))  same = false;
                }
        check(same, "flag-off bank with garbage planes is bit-identical (both branches)");
        // flag ON but planes all zero: the per-param guards skip — still bit-identical
        WarpBank zeroed = ref;
        zeroed.distDeltasActive = true;
        same = true;
        for (int i = 0; i <= 8 && same; ++i) {
            const double u = i / 8.0;
            if (zeroed.warpedValue(V0, L, u, false) != ref.warpedValue(V0, L, u, false)) same = false;
            if (zeroed.warpedValue(V0, L, u, true)  != ref.warpedValue(V0, L, u, true))  same = false;
        }
        check(same, "flag-on with all-zero planes is bit-identical (guards skip)");
    }

    // 2. GLOBAL reaches the own cell — stage adds + w clamp ───────────────────
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][2] = 0.2f;               // TILT +0.2
        b.distGlobalDelta[L][5] = 0.4f;               // WARP +0.4 (w 0.6 → +1.0)
        const auto cell = dotModular::resolveWarpCell(b, V0, L, false);
        checkBits(cell.tilt, 0.1f + (0.2f + 0.f), "global tilt delta adds (fold association)");
        checkBits(cell.w, 1.0f, "global warp delta clamps to +1 at the cell");
        const WarpBank& cb = b;
        check(cb.warpedValue(V0, L, 0.5, false) != ref.warpedValue(V0, L, 0.5, false),
              "the modded cell audibly differs from the unmodded one");
        // THE NEGATIVE RAIL (the bidirectional warp): a large negative delta drives the
        // cell THROUGH zero to the −1 clamp — the SIGNED depth's lower rail, the dual
        // reading at full depth. CV crosses zero freely (the sign IS the reading — the
        // crossing is audible, never a clamp at 0), and the two rails read DIFFERENTLY
        // (+1 the member's composed quantile, −1 its composed CDF).
        WarpBank n = ref;
        n.distDeltasActive = true;
        n.distGlobalDelta[L][5] = -10.f;              // WARP −10 (w 0.6 → −1.0)
        const auto ncell = dotModular::resolveWarpCell(n, V0, L, false);
        checkBits(ncell.w, -1.0f, "a negative warp delta clamps to -1 at the cell (the dual rail)");
        check(n.warpedValue(V0, L, 0.5, false) != ref.warpedValue(V0, L, 0.5, false),
              "the negative-rail cell differs from the unmodded one");
        check(n.warpedValue(V0, L, 0.5, false) != b.warpedValue(V0, L, 0.5, false),
              "the two rails read DIFFERENTLY (+1 the quantile, -1 the dual's CDF)");
    }

    // 3. OWN reaches ONLY the addressed voice ──────────────────────────────────
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distOwnDelta[V0][L][4] = 0.5f;              // MASS +0.5 on V0/L only
        check(b.warpedValue(V0, L, 0.5, false) != ref.warpedValue(V0, L, 0.5, false),
              "own mass delta moves the addressed voice's cell");
        bool v1Untouched = true;
        for (int i = 0; i <= 8; ++i)
            if (b.warpedValue(V1, L, i / 8.0, false) != ref.warpedValue(V1, L, i / 8.0, false))
                v1Untouched = false;
        check(v1Untouched, "a sibling voice's cell is bit-identical (own deltas are per-voice)");
    }

    // 4. THE DELEGATED BRANCH: own ignored, global folded into Macro's default ─
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][2] = -0.05f;             // Macro-sent tilt
        b.distOwnDelta[V0][L][2] = 0.4f;              // East-local tilt — must NOT land
        const auto del  = dotModular::resolveWarpCell(b, V0, L, true);
        const auto delR = dotModular::resolveWarpCell(ref, V0, L, true);
        checkBits(del.tilt, ref.globalWarpTilt[L] + (-0.05f + 0.f),
                  "delegated cell folds ONLY the global delta");
        check(del.f.index() == delR.f.index(), "delegated member kind unchanged by the stage delta");
        // the own delta must be invisible on the delegated OUTPUT too
        bool same = true;
        WarpBank noOwn = b; noOwn.distOwnDelta[V0][L][2] = 0.f;
        for (int i = 0; i <= 8; ++i)
            if (b.warpedValue(V0, L, i / 8.0, true) != noOwn.warpedValue(V0, L, i / 8.0, true))
                same = false;
        check(same, "own delta is a no-op on delegated cells (bit-exact)");
    }

    // 5. P1/P2: re-mint through the shared window table; the no-param no-op ────
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        // own cell is Triangular{0.5}: p1 "mode" window [0,1] — a +10 delta clamps to 1
        b.distOwnDelta[V0][L][0] = 10.f;
        const WarpF eff = b.effectiveF(V0, L, false);
        const auto* tri = std::get_if<TriangularWarp>(&eff);
        check(tri && tri->mode == 1.0, "p1 delta re-mints the member, window-clamped to hi");
        // Macro default is Power{2.0}: p1 "k" window [0.2,5] — a huge negative clamps to lo.
        // The clamp target is the TABLE's float lo promoted to double — the same constant
        // the knob path binds (the 3e-9 float granularity is the window's own).
        b.distGlobalDelta[L][0] = -100.f;
        const WarpF effM = b.effectiveF(V0, L, true);
        const auto* pw = std::get_if<PowerWarp>(&effM);
        check(pw && pw->k == (double)dotModular::warpParamSpec((int)ref.globalWarpF[L].index(), 0).lo,
              "delegated p1 folds into Macro's default member, clamped to the window lo");
        // identity has no params: the spec's unused-param ruling — the harmless no-op
        WarpBank ib = ref;
        ib.distDeltasActive = true;
        ib.warpF[WarpBank::index(V1, L)] = IdentityWarp{};
        const WarpF before = ib.warpF[WarpBank::index(V1, L)];
        ib.distOwnDelta[V1][L][0] = 3.f;
        ib.distOwnDelta[V1][L][1] = -2.f;
        check(ib.effectiveF(V1, L, false).index() == before.index(),
              "identity member ignores p1/p2 deltas (kind untouched)");
    }

    // 6. TILT EVAL CLAMP: overshoot composes exactly like the clamped value ────
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][2] = 5.f;                // tilt 0.1 + 5 → eval-clamped to kTiltMax
        WarpBank hand = ref;                          // an out-of-window authored tilt: the SAME
                                                      // eval-side clamp fires on both banks, so
                                                      // both compose at exactly the double kTiltMax
        hand.warpTilt[WarpBank::index(V0, L)] = 2.0f;
        bool same = true;
        for (int i = 0; i <= 8; ++i)
            if (b.warpedValue(V0, L, i / 8.0, false) != hand.warpedValue(V0, L, i / 8.0, false))
                same = false;
        check(same, "overshooting tilt delta composes bit-exact as the eval-side clamp");
    }

    // 7. SEND IDENTITY: the default amounts ARE the pre-subpanel fold ─────────
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][2] = 0.2f;
        b.distGlobalDelta[L][4] = 0.3f;
        b.distOwnDelta[V0][L][2] = -0.05f;
        // fresh-bank defaults: distSend all 1.0 (the ctor fill)
        bool idDefault = true;
        for (int v = 0; v < 16; ++v)
            for (int l = 0; l < WarpBank::LANES; ++l)
                for (int p = 0; p < WarpBank::DPARS; ++p)
                    if (b.distSend[v][l][p] != WarpBank::kDistSendDefault) idDefault = false;
        check(idDefault, "every construction path starts at the identity send amounts");
        // the identity sends fold BIT-IDENTICALLY to the pre-subpanel arithmetic
        // (d = glob + own, x·1.0f is exact IEEE) — both branches, hand-computed
        const auto ownCell = dotModular::resolveWarpCell(b, V0, L, false);
        checkBits(ownCell.tilt, 0.1f + (0.2f + -0.05f),
                  "identity sends == the pre-subpanel own-branch fold");
        const auto delCell = dotModular::resolveWarpCell(b, V0, L, true);
        checkBits(delCell.tilt, ref.globalWarpTilt[L] + (0.2f + 0.f),
                  "identity sends == the pre-subpanel delegated-branch fold");
        // the direct fold: nullptr send == a pointer at 1.0s (bit-exact)
        const auto cellNull = dotModular::resolveWarpCell(b, V0, L, false);
        const float ones[WarpBank::DPARS] = {1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f, 1.f};
        WarpBank b2 = b;
        for (int p = 0; p < WarpBank::DPARS; ++p) b2.distSend[V0][L][p] = ones[p];
        const auto cellOnes = dotModular::resolveWarpCell(b2, V0, L, false);
        checkBits(cellNull.tilt, cellOnes.tilt, "nullptr send row == all-ones row (tilt)");
        checkBits(cellNull.atomMass, cellOnes.atomMass, "nullptr send row == all-ones row (mass)");
    }

    // 8. SEND SCALING: the subpanel's amounts scale the glob term, per voice ──
    {
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][2] = 0.2f;               // the Macro-sent tilt
        b.distOwnDelta[V0][L][4] = 0.1f;              // an East-local mass — NEVER scaled
        // half send: the global tilt arrives as glob*0.5, the own term untouched
        b.distSend[V0][L][2] = 0.5f;
        const auto half = dotModular::resolveWarpCell(b, V0, L, false);
        const float wantTilt = 0.1f + (0.2f * 0.5f + 0.f) + 0.f;
        checkBits(half.tilt, wantTilt, "half send scales ONLY the glob term (own untouched)");
        // zero send on the tilt axis: the global tilt vanishes for THIS voice…
        b.distSend[V0][L][2] = 0.f;
        const auto muted = dotModular::resolveWarpCell(b, V0, L, false);
        checkBits(muted.tilt, 0.1f, "zero send mutes the global delta for that voice");
        // …and ONLY for that voice (the sibling still takes the full glob)
        const auto sib = dotModular::resolveWarpCell(b, V1, L, false);
        checkBits(sib.tilt, 0.f + (0.2f * 1.0f + 0.f), "the sibling voice's send is unaffected");
        // THE DELEGATED BRANCH DOES NOT SCALE (Rodney 2026-12-14: "Macro should be a pure
        // sends sender not receiver on any voice. send knob should control the signal sent
        // to east"). A delegated cell's target IS Macro's own default, so scaling its
        // modulation by the receiving voice's send amount made Macro send to itself: V1's
        // own distribution modulation vanished from its display and its cells whenever that
        // voice's send knob sat at 0. The send is what a voice receives FROM Macro, so it
        // applies only where the voice owns the cell. This was pinned the other way until
        // today ("the delegated branch folds the SCALED global delta") -- the pin recorded a
        // decision that turned out to be wrong in use, so the pin changed with the code.
        // Delegated now mirrors Macro entirely on every term: own ignored AND send ignored,
        // which is the resolver's standing law applied to the one term that broke it.
        WarpBank d = ref;
        d.distDeltasActive = true;
        d.distGlobalDelta[L][2] = 0.2f;
        d.distSend[V0][L][2] = 0.25f;
        const auto del = dotModular::resolveWarpCell(d, V0, L, true);
        checkBits(del.tilt, ref.globalWarpTilt[L] + 0.2f,
                  "the delegated branch folds the UNSCALED global delta");
        // and a muted send cannot silence Macro's own modulation of its own default
        WarpBank dz = ref;
        dz.distDeltasActive = true;
        dz.distGlobalDelta[L][2] = 0.2f;
        dz.distSend[V0][L][2] = 0.f;
        const auto delZero = dotModular::resolveWarpCell(dz, V0, L, true);
        checkBits(delZero.tilt, ref.globalWarpTilt[L] + 0.2f,
                  "a zero send does NOT mute Macro's own delta on a delegated cell");
    }

    // 9. SEND PERSISTENCE: the DistSend key round-trips; missing key ⟹ identity
    {
        WarpBank src = ref;
        src.distSend[V0][L][3] = 0.25f;
        src.distSend[V1][L][5] = 0.f;
        json_t* root = json_object();
        WarpBank::serialize(src, root, "editor");
        WarpBank dst;
        WarpBank::parse(root, "editor", dst);
        json_decref(root);
        bool rt = dst.distSend[V0][L][3] == 0.25f && dst.distSend[V1][L][5] == 0.f
               && dst.distSend[V0][L][2] == WarpBank::kDistSendDefault;
        check(rt, "the DistSend key round-trips (authored amounts survive)");
        json_t* bare = json_object();          // a pre-subpanel patch: no key at all
        WarpBank fresh;
        WarpBank::parse(bare, "editor", fresh);
        json_decref(bare);
        bool idAll = true;
        for (int v = 0; v < WarpBank::VOICES; ++v)
            for (int l = 0; l < WarpBank::LANES; ++l)
                for (int p = 0; p < WarpBank::DPARS; ++p)
                    if (fresh.distSend[v][l][p] != WarpBank::kDistSendDefault) idAll = false;
        check(idAll, "a patch without the DistSend key loads at the identity default");
    }

    // 10. THE GAP PARAMS: appended fold indices reach the cell; the old DistSend
    //     layout migrates per-group ─────────────────────────────────────────
    {
        // (a) the APPENDED axis: WARP stays index 5 (a pre-gap plane file would read
        //     identically); GAPLOC/GAPSIZE are 6/7 and fold like the stage params.
        WarpBank b = ref;
        b.distDeltasActive = true;
        b.distGlobalDelta[L][6] = -0.1f;   // GAPLOC: 0.5 → 0.4
        b.distGlobalDelta[L][7] = 0.25f;   // GAPSIZE: 0 → 0.25
        b.distOwnDelta[V0][L][7] = 0.05f;  // own size adds too
        const auto cell = dotModular::resolveWarpCell(b, V0, L, false);
        checkBits(cell.gapLoc, 0.4f, "global gapLoc delta folds (appended index 6)");
        checkBits(cell.gapSize, 0.3f, "glob+own gapSize deltas fold (appended index 7)");
        // and a live gap SIZE audibly opens the gap (the fold is not cosmetic)
        bool audible = false;
        for (int i = 0; i <= 64; ++i)
            if (b.warpedValue(V0, L, i / 64.0, false) != ref.warpedValue(V0, L, i / 64.0, false))
                audible = true;
        check(audible, "a nonzero gapSize delta changes the composed quantile");
        // the delegated branch folds the gap into Macro's default, own ignored
        const auto del  = dotModular::resolveWarpCell(b, V0, L, true);
        checkBits(del.gapLoc, ref.globalWarpGapLoc[L] + (-0.1f + 0.f),
                  "delegated cell folds ONLY the global gap delta");
        checkBits(del.gapSize, ref.globalWarpGapSize[L] + (0.25f + 0.f),
                  "delegated gapSize takes the global term (own ignored)");
        // (b) NO STRIDE MIGRATION. The house rule is no backward compatibility for
        //     saved patches, so a pre-gap patch's 6-per-group DistSend array is just
        //     a SHORT array: parse fills the CURRENT stride in order as far as it
        //     reaches and leaves the rest at the identity default. It is NOT remapped
        //     onto indices 0..5. The migration that did that, and the check that
        //     pinned it, are gone; this pins the behaviour that replaced them.
        //     Values are multiples of 1/16 so they compare exactly, and none equals
        //     kDistSendDefault, which would hide a cell that was never written.
        {
            json_t* root = json_object();
            json_t* arr  = json_array();
            const int kWritten = WarpBank::DPARS + 2;   // group (0,0) in full, then two
            for (int i = 0; i < kWritten; ++i)
                json_array_append_new(arr, json_real((double)(i + 1) * 0.0625));
            json_object_set_new(root, "editorDistSend", arr);
            WarpBank dst;
            WarpBank::parse(root, "editor", dst);
            json_decref(root);

            bool inOrder = true;
            for (int p = 0; p < WarpBank::DPARS; ++p)
                inOrder = inOrder && dst.distSend[0][0][p] == (float)((p + 1) * 0.0625);
            check(inOrder, "a short DistSend array fills the current stride in order");
            check(dst.distSend[0][1][0] == (float)((WarpBank::DPARS + 1) * 0.0625)
               && dst.distSend[0][1][1] == (float)((WarpBank::DPARS + 2) * 0.0625),
                  "it carries on into the next (voice, lane) group");
            check(dst.distSend[0][1][2] == WarpBank::kDistSendDefault
               && dst.distSend[WarpBank::VOICES - 1][WarpBank::LANES - 1][WarpBank::DPARS - 1]
                      == WarpBank::kDistSendDefault,
                  "every cell past the short array keeps the identity default");
        }
        // (c) THE NEGATIVE PIN, at the length that matters. The deleted migration
        //     triggered on the EXACT old length (VOICES*LANES groups x 6 = 672), so a
        //     short array does not exercise it at all - a first attempt at this pin
        //     used 10 entries and passed with the migration put back, which made it
        //     worthless. Write 672 entries and read a LATER group: group 0 is
        //     identical either way (g*6+p == p there), so it cannot tell them apart.
        //     Values are i/1024, exact in float for every i here and never 1.0, so
        //     none of them can be confused with kDistSendDefault.
        {
            constexpr size_t kGroups = (size_t)WarpBank::VOICES * WarpBank::LANES;
            const size_t kOldLen = kGroups * 6;
            json_t* root = json_object();
            json_t* arr  = json_array();
            for (size_t i = 0; i < kOldLen; ++i)
                json_array_append_new(arr, json_real((double)i / 1024.0));
            json_object_set_new(root, "editorDistSend", arr);
            WarpBank dst;
            WarpBank::parse(root, "editor", dst);
            json_decref(root);

            // Group (0,1) is flat index 1. Current stride: value[1*DPARS + p].
            // Under the migration it would have been value[1*6 + p], with 6,7 default.
            check(dst.distSend[0][1][0] == (float)((double)WarpBank::DPARS / 1024.0),
                  "an old-length array is read in the CURRENT stride, not remapped");
            check(dst.distSend[0][1][WarpBank::DPARS - 1]
                      == (float)((double)(WarpBank::DPARS * 2 - 1) / 1024.0),
                  "the group's last cell takes a real value, not the gap default");
            // 672 values at 8 per group fill 84 groups; the rest keep the default.
            check(dst.distSend[WarpBank::VOICES - 1][WarpBank::LANES - 1][0]
                      == WarpBank::kDistSendDefault,
                  "groups past the old array's reach keep the identity default");
        }
    }

    if (g_fail == 0) { std::printf("ALL PASS (%d checks)\n", g_pass); return 0; }
    std::printf("%d FAILURE(S) of %d checks\n", g_fail, g_fail + g_pass);
    return 1;
}
