#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Titles, headings and labels use Title Case or sentence case, never ALL CAPS. This fails on a
string literal under app/ui/ with no lowercase letter and a word of two or more capitals that is not
in `ALLOWED`. Comments, ImGui IDs, escapes and format specifiers are not read as words.

Run it with `python3 -I scripts/all-caps-check.py` (`just test` does).
"""
import re
import sys
from pathlib import Path

ALLOWED = {
    # Acronyms and units.
    "ABC", "CPDL", "GPU", "HTTP", "HTTPS", "IMSLP", "KB", "LAN", "MB", "MIDI", "OK", "PIN", "QMK",
    "SYS", "USB", "XL",
    # Key codes.
    "ALT", "CTRL", "ESC", "FN",
    # The initials on a song site's badge.
    "DCM", "HW", "MS", "OS", "PM", "TS",
    # The icon audit's output.
    "FAIL",
}
CODE = (".cpp", ".hpp", ".h", ".cc", ".inc")
COMMENT_OR_STRING = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])+\'', re.S)
ESCAPE = re.compile(r"\\x[0-9a-fA-F]{1,2}|\\u[0-9a-fA-F]{4}|\\.")
FORMAT = re.compile(r"%[-+ #0-9.*]*(?:hh|h|ll|l|z)?[a-zA-Z]")


def shouted(literal):
    """The all-caps words of one string literal's body (none when it has a lowercase letter)."""
    words = FORMAT.sub(" ", ESCAPE.sub(" ", literal.split("##")[0]))
    if any(c.islower() for c in words):
        return []
    return [w for w in re.findall(r"[A-Z]{2,}", words) if w not in ALLOWED]


def problems(path, text):
    out = []
    for m in COMMENT_OR_STRING.finditer(text):
        s = m.group()
        if s.startswith('"') and shouted(s[1:-1]):
            line = text.count("\n", 0, m.start()) + 1
            out.append(f"{path}:{line}: {s} is ALL CAPS: use Title Case (an acronym goes in ALLOWED)")
    return out


def main():
    root = Path(__file__).resolve().parent.parent
    bad = []
    for p in sorted((root / "app" / "ui").rglob("*")):
        if p.suffix in CODE and p.is_file():
            bad += problems(p.relative_to(root).as_posix(), p.read_text(errors="replace"))
    if bad:
        print("all-caps-check: FAIL")
        for line in bad:
            print("  " + line)
        return 1
    print("all-caps-check: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
