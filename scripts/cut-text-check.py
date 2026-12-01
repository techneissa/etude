#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Text is never cut with an ellipsis or hidden overflow: it wraps (`wrapped_lines`, `label_lines`)
or gets a layout that fits. This fails on any call or mark under app/ and core/ that cuts text,
outside the counts in `ACCEPTED`. A file under its count fails too, so those only shrink. Comments
are not counted.

Run it with `python3 -I scripts/cut-text-check.py` (`just test` does).
"""
import re
import sys
from pathlib import Path

# Marks that do not cut text on a screen, by file.
# app/ui/fit_text.hpp: inline 255-byte buffer for zero-alloc short lines; longer text overflows
# into std::string without cutting.
# core/src/crash_report.cpp: the address that opens a prefilled issue has a hard length limit (250
# characters for the QR code), so a long fact or stack frame in it is shortened and ends in "...".
# The report file keeps everything.
ACCEPTED = {
    "app/ui/fit_text.hpp": 3,
    "core/src/crash_report.cpp": 2,
}
CODE = (".cpp", ".hpp", ".h", ".cc", ".inc")
PAGES = (".html", ".css", ".js")
# A fixed char buffer in app/ui/ at or above this size is a display-text buffer (small ones hold
# numbers, note names or ImGui IDs).
FIXED_BUF_LIMIT = 128

# Names of helpers that end a line in an ellipsis, so none comes back, and ImGui's own. A
# declaration with the type before the name is not a call.
CALL = re.compile(
    r"(?<![A-Za-z0-9_])"
    r"(?<!FitText )(?<!TitleLines& )(?<!void )"
    r"(?:fit|shorten|shorten_line|title_lines|end_with_ellipsis"
    r"|RenderTextEllipsis)(?:<[^()<>]*>)?\(")
# Fixed-size text copies in app/ui/ that silently cut long strings.
FIXED_COPY = re.compile(r"\b(?:cut_to|strncpy|strlcpy|vsnprintf)\s*\(")
FIXED_SV_PRINT = re.compile(r"\bsnprintf\s*\([^;]*%\.\*s")
FIXED_ARRAY = re.compile(r"\bstd::array\s*<\s*char\s*,\s*([^>]+)>")
FIXED_CHAR_BUF = re.compile(r"\bchar\s+[A-Za-z_]\w*(?:\s*\[[^\]]*\])*\s*\[([^\]]+)\]")
CONST_INT = re.compile(r"\bconstexpr\b[^;=\n]*\b([A-Za-z_]\w*)\s*=\s*(\d+)[uUlL]*\s*;")
# An ellipsis made by hand: the constant, or a string that is nothing else (put on the end of a cut
# line). Words that end in one ("Searching…") are not cuts.
MARK = re.compile(r'\bkEllipsis\b|"(?:\\xE2\\x80\\xA6|\\u2026|\u2026|\.\.\.)"', re.I)
# The same in a page the app serves.
STYLE = re.compile(r"text-overflow\s*:\s*ellipsis|line-clamp|textOverflow")
COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', re.S)


SIMPLE_SIZE = re.compile(r"^\s*[+-]?\s*[A-Za-z0-9_:]+(?:\s*[+-]\s*[A-Za-z0-9_:]+)*\s*$")


def eval_size(expr, consts):
    """Evaluate a simple fixed-buffer size (digits, named constexprs, + / -), or None."""
    if not SIMPLE_SIZE.match(expr):
        return None
    total = 0
    for sign, tok in re.findall(r"([+-]?)\s*([A-Za-z0-9_:]+)", expr):
        if tok.isdigit():
            val = int(tok)
        else:
            name = tok.rsplit("::", 1)[-1]
            if name not in consts:
                return None
            val = consts[name]
        total += -val if sign == "-" else val
    return total


def fixed_buffers(bare, kept, consts):
    """Count fixed-size char buffers and truncating copies in an app/ui/ file."""
    n = len(FIXED_COPY.findall(bare)) + len(FIXED_SV_PRINT.findall(kept))
    for rx in (FIXED_ARRAY, FIXED_CHAR_BUF):
        for m in rx.finditer(bare):
            val = eval_size(m.group(1), consts)
            if val is None or val >= FIXED_BUF_LIMIT:
                n += 1
    return n


def cuts(path, text, consts=None):
    """How many places in one file cut text."""
    if path.endswith(PAGES):
        return len(STYLE.findall(text))
    kept = COMMENT_OR_STRING.sub(lambda m: "" if m.group().startswith("/") else m.group(), text)
    bare = COMMENT_OR_STRING.sub('""', kept)
    # core/ draws nothing: the helpers are not there to call.
    calls = len(CALL.findall(bare)) if path.startswith("app/") else 0
    bufs = fixed_buffers(bare, kept, consts or {}) if path.startswith("app/ui/") else 0
    return calls + bufs + len(MARK.findall(kept))


def count(root):
    files = []
    consts = {}
    for top in ("app", "core"):
        for p in (root / top).rglob("*"):
            rel = p.relative_to(root).as_posix()
            if p.suffix in CODE + PAGES and p.is_file():
                text = p.read_text(errors="replace")
                files.append((rel, text))
                if rel.startswith("app/ui/") and p.suffix in CODE:
                    for name, val in CONST_INT.findall(text):
                        consts[name] = int(val)
    found = {}
    for rel, text in files:
        n = cuts(rel, text, consts)
        if n:
            found[rel] = n
    return found


def problems(found, accepted):
    """What is wrong: new cuts first, then accepted counts the tree no longer needs."""
    out = [f"{p}: {found[p]} places cut text, {accepted.get(p, 0)} accepted: wrap the new one"
           for p in sorted(found) if found[p] > accepted.get(p, 0)]
    out += [f"{p}: {found.get(p, 0)} places cut text, {accepted[p]} accepted: lower ACCEPTED"
            for p in sorted(accepted) if found.get(p, 0) < accepted[p]]
    return out


def main():
    bad = problems(count(Path(__file__).resolve().parent.parent), ACCEPTED)
    if bad:
        print("cut-text-check: FAIL")
        for line in bad:
            print("  " + line)
        return 1
    print("cut-text-check: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
