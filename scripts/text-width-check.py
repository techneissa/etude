#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""A label is drawn at a whole point (`label_at`), so a box that holds it takes its width from
`label_width`, not from a measure at the asked size: that one can be narrower than the words drawn.
This counts, file by file under app/, the widths taken from `text_size`, `text_width` or
`CalcTextSizeA` at a size not passed through `label_size`, and holds them to
scripts/text-width-allow.txt (text drawn at the asked size, with `text_at` or `AddText`). A file
over its count fails (a new one); a file under it fails too, so the list only shrinks.

Run it with `python3 -I scripts/text-width-check.py` (`just test` does). `--update` rewrites the
list after one is removed; it refuses to raise any count.
"""
import re
import sys
from pathlib import Path

ALLOW = "scripts/text-width-allow.txt"
CODE = (".cpp", ".hpp", ".h", ".cc", ".inc")
CALL = re.compile(r"\b(text_size|text_width|CalcTextSizeA)\(")
# The name a result is kept under: `ts = text_size(` or `ts = font->CalcTextSizeA(`.
KEPT = re.compile(r"\b(\w+)\s*=\s*(?:[\w.]+(?:->|\.))?$")
COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', re.S)


def closing(text, at, opening="(", shut=")"):
    """The index of the bracket that closes the one open at `at` (or the end of the text)."""
    depth = 0
    for i in range(at, len(text)):
        depth += (text[i] == opening) - (text[i] == shut)
        if depth < 0:
            return i
    return len(text)


def widths(text):
    """How many places in one file take a width measured at the asked size."""
    code = COMMENT_OR_STRING.sub(lambda m: "" if m.group().startswith("/") else '""', text)
    found = 0
    for m in CALL.finditer(code):
        before = code[max(0, m.start() - 80):m.start()]
        end = closing(code, m.end())
        if re.search(r"\b(?:ImVec2|float) $", before) or "label_size(" in code[m.end():end]:
            continue  # a declaration, or a measure at the drawn size
        if m.group(1) == "text_width" or re.match(r"\)\s*\.x\b", code[end:]):
            found += 1
            continue
        kept = KEPT.search(before)
        if kept:
            scope = code[end:closing(code, end + 1, "{", "}")]
            found += bool(re.search(rf"\b{kept.group(1)}\.x\b", scope))
    return found


def count(root):
    found = {}
    for p in (root / "app").rglob("*"):
        if p.suffix in CODE and p.is_file():
            n = widths(p.read_text(errors="replace"))
            if n:
                found[p.relative_to(root).as_posix()] = n
    return found


def read_allow(file):
    allowed = {}
    for line in file.read_text().splitlines():
        if line and not line.startswith("#"):
            path, n = line.rsplit(" ", 1)
            allowed[path] = int(n)
    return allowed


def problems(found, allowed):
    """What is wrong: new widths first, then entries the tree no longer needs."""
    out = [f"{p}: {found[p]} widths at the asked size, {allowed.get(p, 0)} allowed: use label_width"
           for p in sorted(found) if found[p] > allowed.get(p, 0)]
    out += [f"{p}: {found.get(p, 0)} widths at the asked size, {allowed[p]} listed: "
            "shrink the list (--update)"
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
            print("text-width-check: --update only shrinks the list; use label_width in:")
            for p in sorted(raised):
                print("  " + p)
            return 1
        head = ("# Widths measured at the asked size, by file: text drawn at that size. The list only "
                "shrinks (scripts/text-width-check.py).\n")
        file.write_text(head + "".join(f"{p} {found[p]}\n" for p in sorted(found)))
        allowed = dict(found)
    bad = problems(found, allowed)
    if bad:
        print("text-width-check: FAIL")
        for line in bad:
            print("  " + line)
        return 1
    print(f"text-width-check: ok ({sum(found.values())} widths at the asked size in "
          f"{len(found)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
