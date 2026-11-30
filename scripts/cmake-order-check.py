#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check that every CMakeLists.txt source list is one file per line in LC_ALL=C order, and never
uses file(GLOB ...).

Run it with `python3 -I scripts/cmake-order-check.py` (`just test` does).
"""
import sys
from pathlib import Path

SOURCE_EXTS = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".m", ".mm")
SKIP_DIRS = frozenset({"third_party"})
TARGET_CMDS = frozenset({"add_library", "add_executable", "target_sources"})
VISIBILITY = frozenset({"PRIVATE", "PUBLIC", "INTERFACE"})
SKIP_TARGETS = frozenset({"ALIAS", "IMPORTED"})


def tokenize(text):
    """Yield (kind, value, line) for CMake tokens: '(', ')', or 'word'."""
    i = 0
    n = len(text)
    line = 1
    while i < n:
        ch = text[i]
        if ch in " \t\r":
            i += 1
        elif ch == "\n":
            line += 1
            i += 1
        elif ch == "#":
            # Line comment (or bracket comment #[[...]]).
            if text.startswith("#[[", i):
                end = text.find("]]", i + 3)
                if end == -1:
                    break
                line += text.count("\n", i, end + 2)
                i = end + 2
            else:
                end = text.find("\n", i)
                if end == -1:
                    break
                i = end
        elif ch in "()":
            yield (ch, ch, line)
            i += 1
        elif ch == '"':
            start_line = line
            j = i + 1
            buf = []
            while j < n and text[j] != '"':
                if text[j] == "\\" and j + 1 < n:
                    if text[j + 1] == "\n":
                        line += 1
                    buf.append(text[j + 1])
                    j += 2
                else:
                    if text[j] == "\n":
                        line += 1
                    buf.append(text[j])
                    j += 1
            yield ("word", "".join(buf), start_line)
            i = j + 1 if j < n else n
        else:
            start_line = line
            j = i
            while j < n and text[j] not in " \t\r\n()#\"":
                j += 1
            yield ("word", text[i:j], start_line)
            i = j


def commands(text):
    """Yield (name_lower, open_line, [(arg_value, arg_line), ...]) for top-level CMake calls."""
    toks = list(tokenize(text))
    i = 0
    n = len(toks)
    while i < n:
        kind, val, line = toks[i]
        if kind == "word" and i + 1 < n and toks[i + 1][0] == "(":
            name = val.lower()
            open_line = toks[i + 1][2]
            depth = 1
            j = i + 2
            args = []
            while j < n and depth > 0:
                tk, tv, tl = toks[j]
                if tk == "(":
                    depth += 1
                elif tk == ")":
                    depth -= 1
                elif depth == 1 and tk == "word":
                    args.append((tv, tl))
                j += 1
            yield (name, open_line, args)
            i = j
        else:
            i += 1


def is_source_file(token):
    return token.endswith(SOURCE_EXTS)


def source_groups(name, args):
    """Extract lists of (value, line) source-file entries from one CMake command."""
    if not args:
        return []
    if name in ("add_library", "add_executable"):
        if any(v in SKIP_TARGETS for v, _ in args[1:]):
            return []
        return [[(v, ln) for v, ln in args[1:] if is_source_file(v)]]
    if name == "target_sources":
        groups = []
        current = []
        for v, ln in args[1:]:
            if v in VISIBILITY:
                if current:
                    groups.append(current)
                    current = []
            elif is_source_file(v):
                current.append((v, ln))
        if current:
            groups.append(current)
        return groups
    if name == "set":
        return [[(v, ln) for v, ln in args[1:] if is_source_file(v)]]
    if name == "list" and len(args) >= 3 and args[0][0] == "APPEND":
        return [[(v, ln) for v, ln in args[2:] if is_source_file(v)]]
    return []


def check_file(rel, text):
    """Return (problems, list_count) for one CMakeLists.txt."""
    problems = []
    list_count = 0
    for name, open_line, args in commands(text):
        if name == "file" and args and args[0][0] in ("GLOB", "GLOB_RECURSE"):
            problems.append(f"{rel}:{open_line}: file({args[0][0]} ...) is not allowed; list sources explicitly")
            continue
        if name not in TARGET_CMDS and name not in ("set", "list"):
            continue
        for group in source_groups(name, args):
            if not group:
                continue
            list_count += 1
            if len(group) < 2:
                continue
            prev_val = None
            prev_line = None
            for val, ln in group:
                if ln == open_line:
                    problems.append(
                        f"{rel}:{ln}: {val} shares the opening line of a multi-file source list")
                elif prev_line is not None and ln == prev_line:
                    problems.append(
                        f"{rel}:{ln}: {val} is on the same line as {prev_val} (one file per line)")
                if prev_val is not None:
                    b_val = val.encode("utf-8")
                    b_prev = prev_val.encode("utf-8")
                    if b_val == b_prev:
                        problems.append(f"{rel}:{ln}: duplicate source {val}")
                    elif b_val < b_prev:
                        problems.append(
                            f"{rel}:{ln}: {val} is out of LC_ALL=C order (after {prev_val})")
                prev_val = val
                prev_line = ln
    return problems, list_count


def cmake_files(root):
    found = []
    for p in sorted(root.rglob("CMakeLists.txt")):
        rel_parts = p.relative_to(root).parts
        if any(part.startswith((".", "build")) or part in SKIP_DIRS for part in rel_parts[:-1]):
            continue
        found.append(p)
    return found


def main():
    root = Path(__file__).resolve().parent.parent
    files = cmake_files(root)
    problems = []
    total_lists = 0
    for path in files:
        rel = path.relative_to(root).as_posix()
        p_errs, count = check_file(rel, path.read_text(encoding="utf-8", errors="replace"))
        problems.extend(p_errs)
        total_lists += count
    if problems:
        print("cmake-order-check: FAIL")
        for line in problems:
            print("  " + line)
        return 1
    print(f"cmake-order-check: ok ({total_lists} source lists in {len(files)} files)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
