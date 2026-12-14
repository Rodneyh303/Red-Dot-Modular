#!/usr/bin/env python3
"""A container that hosts the Macro host band must implement MacroTierSurface.

WHY THIS EXISTS (Rodney in Rack, 2026-12-11): the fold's Macro SPREAD knob did nothing.
The knob was fine. It runs through the shared builder's bindStoreKnob and wrote
editor.globalSpread correctly. Nothing ever READ it.

The engine reaches the Macro tier only through redDot::MacroTierSurface.
MonsoonExpanderManager's hop-through arm claims cachedMacroSandsVisual with

    if (auto* s = dynamic_cast<redDot::MacroTierSurface*>(curr)) { ... }

and SandsFold declared `: fold::ContainerModule` only. The cast found nothing, the cache
stayed null, MonsoonSandsManager::publishGlobalProduce_ returned on its first line
(`if (!macroVis) return;`), and every global LOR and spread consumer reads the store
through `gMon = lookupMonsoon(macroVis->asModule())` -- which never ran.

The manager's comment on that claim had already named the symptom in advance: "without it
the fold hops through, nothing sets the cache, and the publish returns on its first line
(the 'lane lengths stuck at 16, spread does nothing' report)". The claim arm was correct
all along. It had nothing to land on, and nothing failed until a person turned the knob.

WHY THE TRIGGER IS THE DESCRIPTOR AND NOT macroRole. The first draft of this gate keyed on
`/*macroRole*/ true`, which is WRONG and would have fired on a Distribution-only fold.
macroRole is the identity of the GROUP hosting a band -- global (Macro) versus per-voice
(East) -- so kSandsDistributionDescriptor carries it too (FoldBand.hpp: "global-vs-per-voice
IS the Macro/East distinction"). Hosting the macro TIER is a different fact, and the band
that does it is the one built from kSandsMacroHostDescriptor.

KNOWN LIMIT, deliberate: textual, and it keys on the descriptor by name. A second macro-host
descriptor (the East fold's, when that model returns) must be added to MACRO_HOST_DESCRIPTORS
below. That is a deliberate choice over trying to infer "hosts a tier" from structure: this
file is read when it fires, and a named list says what to do.
"""
import pathlib
import re
import sys


_LINE_COMMENT_RE  = re.compile(r"//[^\n]*")
_BLOCK_COMMENT_RE = re.compile(r"/\*.*?\*/", re.DOTALL)

def _code(src):
    """`src` with comments removed. Match against this, never the raw text.

    This gate looks for a container that builds a band from kSandsMacroHostDescriptor and
    checks it declares MacroTierSurface. Both halves were matched against raw source, so
    commenting out the real `, redDot::MacroTierSurface` base and leaving any comment that
    named it still PASSED -- the container would host the band with no surface, which is the
    dead-spread-knob bug this gate exists for. Proven by mutation 2026-12-14. It has no
    comment-borne opt-out, so stripping both comment forms wholesale is safe here.

    Fourth gate in this tree found trusting documentation: see #519 and the note in
    lint_sends_band_geometry.
    """
    return _LINE_COMMENT_RE.sub("", _BLOCK_COMMENT_RE.sub("", src))

# Descriptors whose band hosts the Macro tier. Add the East fold's when that model returns.
MACRO_HOST_DESCRIPTORS = ("kSandsMacroHostDescriptor",)

SURFACE = "MacroTierSurface"

# struct X : <bases> {    -- bases may wrap onto following lines
CONTAINER = re.compile(
    r"\bstruct\s+(\w+)\s*:\s*([^{]*?)\{", re.S)


def main() -> int:
    root = pathlib.Path(__file__).resolve().parent.parent
    files = sorted(
        p for p in root.joinpath("src").rglob("*.hpp")
        if "deprecated" not in p.parts
    ) + sorted(
        p for p in root.joinpath("src").rglob("*.cpp")
        if "deprecated" not in p.parts
    )

    checked = 0
    bad: list[tuple[str, str, str]] = []

    for path in files:
        rel = path.relative_to(root).as_posix()
        text = _code(path.read_text(encoding="utf-8", errors="replace"))
        # strip // comments so a descriptor named in prose is not mistaken for a construction
        code = "\n".join(ln.split("//", 1)[0] for ln in text.splitlines())

        for m in CONTAINER.finditer(code):
            name, bases = m.group(1), m.group(2)
            if "ContainerModule" not in bases:
                continue
            # the body: from this struct's opening brace to the end of the file is enough --
            # we only ask whether it CONSTRUCTS a macro-host band anywhere inside.
            body = code[m.end():]
            # cut at the next top-level `struct ` so we do not read a sibling's body
            nxt = re.search(r"\nstruct\s+\w+\s*[:{]", body)
            if nxt:
                body = body[: nxt.start()]

            hosts = [d for d in MACRO_HOST_DESCRIPTORS if d in body]
            if not hosts:
                continue
            checked += 1
            if SURFACE not in bases:
                bad.append((rel, name, hosts[0]))

    if bad:
        print("lint_macro_host_needs_surface: FAIL")
        for rel, name, desc in bad:
            print(f"  {rel}: struct {name} builds a band from {desc}")
            print(f"      but does not declare redDot::{SURFACE} among its bases.")
        print()
        print("  The engine reaches the Macro tier ONLY through that base. Without it,")
        print("  MonsoonExpanderManager's dynamic_cast finds nothing, cachedMacroSandsVisual")
        print("  stays null, and publishGlobalProduce_ returns on its first line -- the global")
        print("  LOR and spread knobs write the store and nothing reads it. Nothing crashes;")
        print("  the controls are simply inert, which is why only a Rack session caught it.")
        print()
        print(f"  Fix: `struct {bad[0][1]} : redDot::fold::ContainerModule, redDot::{SURFACE}`")
        print("  plus its three virtuals (asModule, macroCvPort, macroVoiceLorCvPort),")
        print("  mapping band-local ids through redDot::sandsMacro::globalInput.")
        return 1

    if checked == 0:
        print("lint_macro_host_needs_surface: FAIL - no container builds a macro-host band")
        print("  Expected at least one (SandsFold). Either a descriptor in")
        print("  MACRO_HOST_DESCRIPTORS was renamed, or this gate has stopped looking at")
        print("  anything -- a gate that checks nothing reports success, so it fails instead.")
        return 1

    print(
        f"lint_macro_host_needs_surface: OK - {checked} container(s) hosting the macro "
        f"band declare {SURFACE}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
