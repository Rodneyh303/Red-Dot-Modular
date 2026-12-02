#!/usr/bin/env python3
"""Gate: a fold container must size config() from its port plan, not from literals.

THE BUG THIS CATCHES. Rack calls config() ONCE per module and a re-call asserts, so a fold
container reserves the UNION of every band's jacks up front -- that is the whole reason
FoldPortPlanCore exists. But reserving happens in config(), and SandsFold wrote

    config(0, 0, 0, 0);   // the de-param law: no params of its own, no lights

which was true only because its single band has no ports. Add Distribution to that group
and config() still reserves 0 inputs while declareAllPorts hands the band a base of 0 and
a count of 8 -- eight writes past the end of a port vector, from a line nobody would think
to re-read, because it was correct when it was written.

So: the 2nd and 3rd arguments of a ContainerModule subclass's config() call must be
unionInCount() and unionOutCount(). Params and lights are the container's own business
(Rodney's 2026-12-02 ruling lets a container declare params for DAW automation), so the
1st and 4th arguments are not checked.

It also checks the ORDER inside the constructor: allBands() must be populated BEFORE
config(), or the union is computed over an empty band list and reserves nothing. That
failure looks exactly like the one above and the fix for one invites the other.

Run: python3 test/lint_container_port_config.py
"""

import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(HERE), "src")

# struct X : redDot::fold::ContainerModule   /   struct X : public fold::ContainerModule
SUBCLASS_RE = re.compile(
    r"\bstruct\s+(\w+)\s*:\s*(?:public\s+)?[\w:]*\bContainerModule\b"
)
CONFIG_RE = re.compile(r"\bconfig\s*\(([^;]*?)\)\s*;", re.S)
# allBands() const override { return bandList; }  -> the member the union is computed over
ALLBANDS_RE = re.compile(
    r"\ballBands\s*\(\s*\)[^{;]*\{\s*return\s+([A-Za-z_]\w*)\s*;", re.S
)

fails = []
checked = []


def split_args(s):
    """Top-level comma split, so config(a, f(b, c), d) yields three arguments."""
    out, depth, cur = [], 0, ""
    for ch in s:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def strip_comments(s):
    s = re.sub(r"/\*.*?\*/", "", s, flags=re.S)
    return re.sub(r"//[^\n]*", "", s)


def body_of(text, start):
    """The braced block beginning at or after `start`."""
    i = text.find("{", start)
    if i < 0:
        return None, -1
    depth, j = 0, i
    while j < len(text):
        if text[j] == "{":
            depth += 1
        elif text[j] == "}":
            depth -= 1
            if depth == 0:
                return text[i : j + 1], j
        j += 1
    return None, -1


def main():
    for root, _dirs, files in os.walk(SRC):
        for fn in sorted(files):
            if not fn.endswith((".hpp", ".cpp")):
                continue
            path = os.path.join(root, fn)
            rel = os.path.relpath(path, os.path.dirname(HERE))
            text = open(path, encoding="utf-8", errors="replace").read()
            for m in SUBCLASS_RE.finditer(text):
                name = m.group(1)
                body, _end = body_of(text, m.end())
                if body is None:
                    continue
                code = strip_comments(body)
                cfgs = list(CONFIG_RE.finditer(code))
                if not cfgs:
                    # A container that never calls config() reserves nothing and is a
                    # separate bug, but not this one -- and a base class may call it.
                    continue
                for cfg in cfgs:
                    args = split_args(cfg.group(1))
                    checked.append("%s (%s)" % (name, rel))
                    if len(args) < 3:
                        fails.append(
                            "%s in %s: config() has %d argument(s); expected "
                            "config(params, unionInCount(), unionOutCount(), lights)"
                            % (name, rel, len(args))
                        )
                        continue
                    got_in, got_out = args[1], args[2]
                    if "unionInCount()" not in got_in:
                        fails.append(
                            "%s in %s: config() reserves inputs as `%s`; must be "
                            "unionInCount(), or the container reserves fewer jacks than "
                            "its bands declare" % (name, rel, got_in)
                        )
                    if "unionOutCount()" not in got_out:
                        fails.append(
                            "%s in %s: config() reserves outputs as `%s`; must be "
                            "unionOutCount(), or the container reserves fewer jacks than "
                            "its bands declare" % (name, rel, got_out)
                        )
                # Order: the band list must be filled before config() sizes from it.
                #
                # Scoped to the CONSTRUCTOR body and to the actual band-list member. The first
                # version of this check asked whether "push_back" appeared anywhere in the
                # struct before config(), which onReset()'s enabledBands.push_back satisfied
                # on every container -- so it could not fail for the reason it claimed. A
                # mutant that moved config() above the band list still passed it.
                ab = ALLBANDS_RE.search(code)
                ctor = re.search(r"\b%s\s*\(\s*\)\s*(?::[^{;]*)?\{" % re.escape(name), code)
                if ab and ctor:
                    member = ab.group(1)
                    cbody, _ = body_of(code, ctor.end() - 1)
                    if cbody:
                        pushes = [
                            mm.start()
                            for mm in re.finditer(
                                r"\b%s\s*\.\s*(?:push_back|emplace_back)\b" % re.escape(member),
                                cbody,
                            )
                        ]
                        cfg_in_ctor = CONFIG_RE.search(cbody)
                        # Only decidable when the ctor both fills the list and calls config();
                        # a container that populates elsewhere is not judged here.
                        if pushes and cfg_in_ctor:
                            if min(pushes) > cfg_in_ctor.start():
                                fails.append(
                                    "%s in %s: config() is called BEFORE %s is populated, so "
                                    "the union is computed over an empty band list and "
                                    "reserves nothing" % (name, rel, member)
                                )

    if fails:
        print("container port config: %d FAILED" % len(fails))
        for f in fails:
            print("  - " + f)
        return 1
    if not checked:
        print("container port config: FAILED -- no ContainerModule subclass found to check")
        return 1
    print(
        "container port config: OK (%d config() call(s) sized from the port plan: %s)"
        % (len(checked), ", ".join(sorted(set(checked))))
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
