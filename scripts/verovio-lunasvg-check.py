#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that only the allowed files include Verovio or lunasvg headers or name their namespaces.

Verovio stays in app/sheet/sheet_engraver.cpp (plus app/sheet/verovio_zip_stub.cpp, which replaces
Verovio's filereader.cpp inside etude_verovio). lunasvg stays in the engraver and in the app/ui
icon drawing files that use it today (clef_icon.cpp, brand_marks.cpp). The lists only shrink: a
listed file that stops using its library fails too.

Run it with `python3 -I scripts/verovio-lunasvg-check.py` (`just test` does).
"""
import re
import sys
from pathlib import Path

DIRS = ("app", "core", "helper", "scripts", "tests", "tools")
EXTS = frozenset({".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inc", ".m", ".mm"})

# The allowed lists only shrink: never add a new file here.
ALLOWED_VEROVIO = frozenset({
    "app/sheet/sheet_engraver.cpp",
    "app/sheet/verovio_zip_stub.cpp",  # built into etude_verovio in place of its filereader.cpp
})
ALLOWED_LUNASVG = frozenset({
    "app/sheet/sheet_engraver.cpp",
    "app/ui/brand_marks.cpp",
    "app/ui/clef_icon.cpp",
})

TOKEN = re.compile(
    r'(?P<cmt>//[^\n]*|/\*.*?\*/)'
    r'|(?P<raw>R"(?P<d>[^()\\ \n]{0,16})\(.*?\)(?P=d)")'
    r'|(?P<str>"(?:\\.|[^"\\\n])*")'
    r"|(?P<chr>(?<![0-9A-Za-z_])(?:u8|[LuU])?'(?:\\.|[^'\\\n])+')",
    re.S,
)
INCLUDE = re.compile(r'^[ \t]*#[ \t]*include[ \t]*[<"]([^">\n]+)[>"]', re.M)

VEROVIO_INCLUDE = re.compile(
    r"(?:^|/)(?:verovio|vrv|libmei|hum|tuning-library)/"
    r"|(?:^|/)(?:toolkit|vrv[a-z0-9_]*|filereader|jsonxx|humlib|c_wrapper"
    r"|io(?:musxml|mei|midi|pae|humdrum|abc|darms|gabc)"
    r"|(?:svg|bbox)?devicecontext(?:base)?)\.h$"
)
VEROVIO_CODE = re.compile(
    r"\b(?:(?:vrv|verovio|vrv_pugi)\s*::"
    r"|namespace\s+(?:vrv|verovio)\b"
    r"|namespace\s+[A-Za-z_]\w*\s*=\s*(?:::\s*)?(?:vrv|verovio)\b"
    r"|vrvToolkit_\w+)"
)

LUNASVG_INCLUDE = re.compile(r"(?:^|/)(?:lunasvg|plutovg)(?:\.h$|/)")
LUNASVG_CODE = re.compile(
    r"\b(?:lunasvg\s*::"
    r"|namespace\s+lunasvg\b"
    r"|namespace\s+[A-Za-z_]\w*\s*=\s*(?:::\s*)?lunasvg\b"
    r"|(?:lunasvg|plutovg)_[A-Za-z0-9_]+)"
)


def strip_source(text):
    """Return (no_comments, code_only), both preserving line numbers."""
    def keep_lines(s):
        n = s.count("\n")
        return "\n" * n if n else " "

    no_comments = TOKEN.sub(
        lambda m: keep_lines(m.group()) if m.lastgroup == "cmt" else m.group(),
        text,
    )
    code_only = TOKEN.sub(
        lambda m: keep_lines(m.group()) if m.lastgroup == "cmt" else '""' + keep_lines(m.group()),
        text,
    )
    return no_comments, code_only


def line_at(text, pos):
    return text.count("\n", 0, pos) + 1


def scan_file(text):
    """Return (verovio_hits, lunasvg_hits), each a list of (line, detail)."""
    no_comments, code_only = strip_source(text)
    vrv_hits = []
    luna_hits = []

    for m in INCLUDE.finditer(no_comments):
        inc = m.group(1).replace("\\", "/")
        ln = line_at(no_comments, m.start())
        if VEROVIO_INCLUDE.search(inc):
            vrv_hits.append((ln, f"includes Verovio header `{inc}`"))
        if LUNASVG_INCLUDE.search(inc):
            luna_hits.append((ln, f"includes lunasvg header `{inc}`"))

    for m in VEROVIO_CODE.finditer(code_only):
        ln = line_at(code_only, m.start())
        vrv_hits.append((ln, f"uses Verovio symbol `{m.group().strip()}`"))

    for m in LUNASVG_CODE.finditer(code_only):
        ln = line_at(code_only, m.start())
        luna_hits.append((ln, f"uses lunasvg symbol `{m.group().strip()}`"))

    return vrv_hits, luna_hits


def source_files(root):
    found = []
    for top in DIRS:
        base = root / top
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if not p.is_file() or p.suffix not in EXTS:
                continue
            rel_parts = p.relative_to(root).parts
            if any(part.startswith((".", "build")) for part in rel_parts[:-1]):
                continue
            found.append(p)
    return found


def main():
    root = Path(__file__).resolve().parent.parent
    files = source_files(root)
    problems = []
    seen_verovio = set()
    seen_lunasvg = set()

    for path in files:
        rel = path.relative_to(root).as_posix()
        vrv_hits, luna_hits = scan_file(path.read_text(encoding="utf-8", errors="replace"))
        if vrv_hits:
            seen_verovio.add(rel)
            if rel not in ALLOWED_VEROVIO:
                for ln, detail in vrv_hits:
                    problems.append(f"{rel}:{ln}: {detail} (only ALLOWED_VEROVIO may see Verovio)")
        if luna_hits:
            seen_lunasvg.add(rel)
            if rel not in ALLOWED_LUNASVG:
                for ln, detail in luna_hits:
                    problems.append(f"{rel}:{ln}: {detail} (only ALLOWED_LUNASVG may see lunasvg)")

    for rel in sorted(ALLOWED_VEROVIO - seen_verovio):
        problems.append(f"{rel}: no longer uses Verovio; remove it from ALLOWED_VEROVIO")
    for rel in sorted(ALLOWED_LUNASVG - seen_lunasvg):
        problems.append(f"{rel}: no longer uses lunasvg; remove it from ALLOWED_LUNASVG")

    if problems:
        print("verovio-lunasvg-check: FAIL")
        for line in problems:
            print("  " + line)
        return 1
    print(
        f"verovio-lunasvg-check: ok ({len(seen_verovio)} Verovio, "
        f"{len(seen_lunasvg)} lunasvg files in {len(files)} scanned)"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
