// Poly (V2..V16) lane-direction AUTHORITY — the twin of test_mono_dir_authority.
//
// WHY THIS EXISTS (F4, DIRECTION_COMPOSITION_AUDIT.md). Direction is pushed into the
// engine by MonsoonExpanderManager with reset-then-push: every poly lane is staged
// Forward at the top of sync(), and the real value is pushed back afterwards. Until
// 2026-12-18 there was exactly ONE push site and it sat inside sync's East-gated block
//
//     if (eastLOR && (straits || eastVisual) && polyBaseActive) { ... }
//
// with eastLOR == the East visual module. So with Macro as the sole Sands visual editor
// the reset ran and nothing pushed back, and NO poly lane could reverse, bounce or
// ping-pong. Rodney, 2026-12-16: "no lane reverses ping pongs or pendulums in cycle or
// follow mode except variation reversing in both."
//
// The mono tier never had this problem: its push is ungated, through monoDirAuthority.
// So the two tiers disagreed about whose datum direction is — mono said "Macro present
// -> Macro's cell", poly said "East present, or nothing". That disagreement is the bug,
// and this file pins that they now answer alike.
//
// WHAT THIS TEST CAN AND CANNOT DO. MonsoonExpanderManager.cpp cannot be compiled in
// this harness — it pulls in the Rack GUI headers (GLFW -> GL/gl.h), which are not
// present and cannot be installed here. So, exactly like test_mono_dir_authority, this
// is a REPLICA: it pins the decision table the manager must implement, not the wiring
// that implements it. **The behaviour needs a Rack feel-test.** What a replica does buy
// is that the next person to change either tier has to change a stated table, and that
// the two tables are written side by side.
//
// Build: bash test/run_all.sh poly_dir_authority

#include <cstdio>

static int passed = 0, failed = 0;
static void check(bool ok, const char* what) {
    if (ok) ++passed; else { ++failed; std::printf("  FAIL: %s\n", what); }
}

// Where a lane's direction comes from. Mirrors resolveDirItem's selection plus the
// reachability of the push site that feeds it.
enum class Src { Forward, MacroGlobal, EastPerVoice };
static const char* name(Src s) {
    switch (s) { case Src::MacroGlobal:  return "Macro.globalDir";
                 case Src::EastPerVoice: return "East.getLaneDir";
                 default:                return "Forward (reset, never pushed)"; }
}

// THE RULE, both tiers. Macro present -> Macro's cell on ALL 7 lanes (the delegated
// arm); else East -> East's own slot; else nobody pushes and the reset stands.
// `delegated` is the TOPOLOGY answer (owner() == MACRO), not a raw store read —
// Layer-2 §3 option B, Rodney 2026-10-21.
static Src monoAuthority(bool macro, bool east) {
    if (macro) return Src::MacroGlobal;
    if (east)  return Src::EastPerVoice;
    return Src::Forward;
}

// The poly tier's answer, as the manager now implements it: sync's East-gated block
// when East is there, macroPopulationProduce_'s push when Macro is the sole editor.
// polyBaseActive (a poly voice expander AND numPolyVoices >= 1) gates BOTH paths — with
// no poly voices there is nothing to address, and Forward is then correct rather than a
// defect.
static Src polyAuthority(bool macro, bool east, bool polyBaseActive) {
    if (!polyBaseActive) return Src::Forward;
    if (east)  return macro ? Src::MacroGlobal : Src::EastPerVoice;   // sync's East block
    if (macro) return Src::MacroGlobal;                               // macroPopulationProduce_
    return Src::Forward;
}

int main() {
    std::printf("test_poly_dir_authority: poly direction answers the same authority as mono\n");

    // ── THE DEFECT, stated as a row. Macro sole editor, poly voices live.
    check(polyAuthority(/*macro=*/true, /*east=*/false, /*polyBaseActive=*/true)
              == Src::MacroGlobal,
          "F4: Macro-only with poly voices takes Macro's globalDir — it took Forward (the "
          "reset) until 2026-12-18, because the only push site was East-gated");

    // ── THE TWO TIERS AGREE wherever there is anything to address.
    for (int m = 0; m < 2; ++m) {
        for (int e = 0; e < 2; ++e) {
            const bool macro = m != 0, east = e != 0;
            const Src mono = monoAuthority(macro, east);
            const Src poly = polyAuthority(macro, east, /*polyBaseActive=*/true);
            char msg[200];
            std::snprintf(msg, sizeof msg,
                          "macro=%d east=%d: mono says %s, poly says %s — one datum, one "
                          "authority", macro, east, name(mono), name(poly));
            check(mono == poly, msg);
        }
    }

    // ── MACRO WINS WHEREVER IT IS PRESENT, on both tiers. This is the pinned-test
    // reconciliation test_mono_dir_authority records: ALL 7 lanes resolve through the
    // one authority, VAR and LEG included. There is no lane that opts out.
    check(polyAuthority(true, true,  true) == Src::MacroGlobal,
          "Macro beside East still wins on the poly tier (the delegated arm)");
    check(monoAuthority(true, true)        == Src::MacroGlobal,
          "Macro beside East still wins on the mono tier");

    // ── EAST ALONE still owns the per-voice datum; the fix must not have taken that.
    check(polyAuthority(false, true, true) == Src::EastPerVoice,
          "East alone keeps its per-voice getLaneDir — the Macro-only push must not "
          "shadow it");

    // ── NO EDITOR, and NO POLY VOICES: Forward is the answer, not a defect.
    check(polyAuthority(false, false, true)  == Src::Forward,
          "no Sands visual editor: Forward is correct (plans/lane_direction_homes.md — "
          "the datum's home is the expander that edits it, so no editor means no datum)");
    check(polyAuthority(true,  false, false) == Src::Forward,
          "polyBaseActive false: nothing to address, so Forward stands even with Macro "
          "present");
    check(polyAuthority(true,  true,  false) == Src::Forward,
          "polyBaseActive gates both paths alike");

    std::printf("%d passed, %d failed\n", passed, failed);
    if (failed == 0) std::printf("all green\n");
    return failed ? 1 : 0;
}
