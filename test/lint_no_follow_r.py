#!/usr/bin/env python3
"""lint_no_follow_r — follow-R is deleted; keep it deleted.

Follow-R (abs3) made the painted mask rotate with the row's R. It was retired
2026-11-21 (it shifted the figure EARLIER for every voice direction, which is
right for Forward only), the engine machinery was deleted 2026-11-30, and on
2026-12-08 the last of it went: pushMaskEditor's accept-and-ignore parameters
and the editorMask{Macro,East}FollowR save/load keys. That last removal existed
only to keep old patches loading, which CLAUDE.md forbids outright.

This lint fails if any followR identifier, store or persistence key reappears in
src/. Prose mentioning the retirement is fine — what is banned is code.

Mutation-verified against both historical shapes: the editor stores
(editor.maskMacroFollowR / maskEastFollowR[16]) and the push parameters
(float macroFollowR, const float* eastFollowR).
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "src"

# An identifier containing followR in any casing: the stores, the params, the
# accessors, the persistence keys. Word-ish boundary so "follow-R" in prose and
# "FOLLOW-R RETIRED" in comments do not trip it (neither is a C++ identifier).
IDENT = re.compile(r"[A-Za-z0-9_]*follow_?r[A-Za-z0-9_]*", re.IGNORECASE)
# Persistence keys are string literals, not identifiers.
KEY = re.compile(r'"[^"]*[Ff]ollow_?[Rr][^"]*"')


def strip_comments(text):
    """Blank out // and /* */ comments so prose cannot trip the lint."""
    out, i, n = [], 0, len(text)
    while i < n:
        if text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(c if c == "\n" else " " for c in text[i:j]))
            i = j
        else:
            out.append(text[i])
            i += 1
    return "".join(out)


def main():
    bad = []
    for path in sorted(SRC.rglob("*")):
        if path.suffix not in (".cpp", ".hpp", ".h"):
            continue
        code = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for lineno, line in enumerate(code.splitlines(), 1):
            for rx in (IDENT, KEY):
                m = rx.search(line)
                if m:
                    rel = path.relative_to(ROOT)
                    bad.append(f"{rel}:{lineno}: {m.group(0).strip()}")
                    break

    if bad:
        print("lint_no_follow_r: FAIL — follow-R is deleted (CLAUDE.md: no backward")
        print("compatibility for saved patches). These are code, not prose:")
        for b in bad:
            print("  " + b)
        print()
        print("The painted mask is static, fixed to absolute global steps. Nothing")
        print("should store, push, accessor-wrap or persist a follow-R flag.")
        return 1

    print("lint_no_follow_r: OK — no follow-R identifiers or persistence keys in src/")
    return 0


if __name__ == "__main__":
    sys.exit(main())
