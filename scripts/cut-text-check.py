#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Text is never cut with an ellipsis or hidden overflow: it wraps (`wrapped_lines`, `label_lines`)
or gets a layout that fits. This counts, file by file under app/ and core/, the calls that cut text
and holds them to scripts/cut-text-allow.txt. A file over its count fails (a new cut); a file under
it fails too, so the list only shrinks. Comments are not counted.

Run it with `python3 -I scripts/cut-text-check.py` (`just test` does). After removing a cut,
`--update` rewrites the list; it refuses to raise any count.
"""
import re
import sys
from pathlib import Path

ALLOW = "scripts/cut-text-allow.txt"
CODE = (".cpp", ".hpp", ".h", ".cc", ".inc")
PAGES = (".html", ".css", ".js")
HELPER = "app/ui/fit_text.hpp"  # the helpers themselves

# The helpers that end a line in an ellipsis. A declaration or a definition (a type before the name)
# is not a call. `title_lines` keeps two lines and cuts the second; `row_label` cuts what two lines
# do not hold; `shorten` is `FitCache`'s own.
CALL = re.compile(
    r"(?<![A-Za-z0-9_])"
    r"(?<!FitText )(?<!TitleLines& )(?<!RowLabel )(?<!void )"
    r"(?:fit|fit_unreported|shorten|shorten_line|title_lines|row_label|end_with_ellipsis"
    r"|RenderTextEllipsis)(?:<[^()<>]*>)?\(")
# An ellipsis made by hand: the constant, or a string that is nothing else (put on the end of a cut
# line). Words that end in one ("Searching…") are not cuts.
MARK = re.compile(r'\bkEllipsis\b|"(?:\\xE2\\x80\\xA6|\\u2026|\u2026|\.\.\.)"', re.I)
# The same in a page the app serves.
STYLE = re.compile(r"text-overflow\s*:\s*ellipsis|line-clamp|textOverflow")
COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', re.S)


def cuts(path, text):
    """How many places in one file cut text."""
    if path.endswith(PAGES):
        return len(STYLE.findall(text))
    kept = COMMENT_OR_STRING.sub(lambda m: "" if m.group().startswith("/") else m.group(), text)
    bare = COMMENT_OR_STRING.sub('""', kept)
    # core/ draws nothing: the helpers are not there to call.
    calls = len(CALL.findall(bare)) if path.startswith("app/") else 0
    return calls + len(MARK.findall(kept))


def count(root):
    found = {}
    for top in ("app", "core"):
        for p in (root / top).rglob("*"):
            rel = p.relative_to(root).as_posix()
            if p.suffix in CODE + PAGES and p.is_file() and rel != HELPER:
                n = cuts(rel, p.read_text(errors="replace"))
                if n:
                    found[rel] = n
    return found


def read_allow(file):
    allowed = {}
    for line in file.read_text().splitlines():
        if line and not line.startswith("#"):
            path, n = line.rsplit(" ", 1)
            allowed[path] = int(n)
    return allowed


def problems(found, allowed):
    """What is wrong: new cuts first, then entries the tree no longer needs."""
    out = [f"{p}: {found[p]} places cut text, {allowed.get(p, 0)} allowed: wrap the new one"
           for p in sorted(found) if found[p] > allowed.get(p, 0)]
    out += [f"{p}: {found.get(p, 0)} places cut text, {allowed[p]} listed: shrink the list (--update)"
            for p in sorted(allowed) if found.get(p, 0) < allowed[p]]
    return out


def main():
    root = Path(__file__).resolve().parent.parent
    file = root / ALLOW
    found = count(root)
    allowed = read_allow(file) if file.is_file() else {}
    if "--update" in sys.argv[1:]:
        raised = [p for p in found if found[p] > allowed.get(p, 0)]
        if raised:
            print("cut-text-check: --update only shrinks the list; wrap the new cuts in:")
            for p in sorted(raised):
                print("  " + p)
            return 1
        head = ("# Places that still cut text, by file. The list only shrinks "
                "(scripts/cut-text-check.py).\n")
        file.write_text(head + "".join(f"{p} {found[p]}\n" for p in sorted(found)))
        allowed = dict(found)
    bad = problems(found, allowed)
    if bad:
        print("cut-text-check: FAIL")
        for line in bad:
            print("  " + line)
        return 1
    print(f"cut-text-check: ok ({sum(found.values())} places in {len(found)} files still cut text)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
