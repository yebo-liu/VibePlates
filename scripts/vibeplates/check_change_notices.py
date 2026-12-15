#!/usr/bin/env python3
#
# Copyright (C) 2026 Curtin University
#
# This file is part of VibePlates, a fork of GPlates.
#
# VibePlates is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License, version 2, as published by
# the Free Software Foundation.
#
# VibePlates is distributed in the hope that it will be useful, but WITHOUT
# ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
# FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License
# for more details.
#
"""List upstream GPlates files that VibePlates modified but that lack a change notice.

GPL v2 clause 2(a) asks that modified files carry a prominent notice saying they were changed,
and when. VibePlates puts one line in each modified file's header comment, after the copyright
lines:

    Modified for VibePlates by Yebo Liu (Curtin University), 2026.

"Modified" means: present in the merge base with upstream (``git merge-base HEAD upstream/main``)
and different in the working tree. Files the fork added are not listed (they carry the fork's own
copyright line). Files with no header comment to put a notice in (binary files, Qt Designer .ui,
.plist.in, Markdown) are listed separately: CHANGES-VibePlates.md covers them.

Re-run after every upstream merge:

    python3 scripts/vibeplates/check_change_notices.py          # report; exit 1 if any lack it
    python3 scripts/vibeplates/check_change_notices.py --fix    # also insert the missing notices

Run it from anywhere inside the repository.
"""

import argparse
import datetime
import os
import re
import subprocess
import sys

NOTICE_MARKER = "Modified for VibePlates"
NOTICE_TEMPLATE = "Modified for VibePlates by Yebo Liu (Curtin University), {year}."

# How many leading lines may hold the header comment.
HEADER_LINES = 80

C_STYLE_EXTENSIONS = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".mm", ".m"}
HASH_STYLE_EXTENSIONS = {".py", ".cmake", ".sh", ".yml", ".yaml", ".toml"}
HASH_STYLE_NAMES = {"CMakeLists.txt", ".gitignore", ".gitattributes"}


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def comment_style(path):
    name = os.path.basename(path)
    ext = os.path.splitext(name)[1].lower()
    # Configured templates such as Foo.h.in or Foo.cmake.in take the style of their inner extension.
    if ext == ".in":
        ext = os.path.splitext(name[: -len(".in")])[1].lower()
    if ext in C_STYLE_EXTENSIONS:
        return "c"
    if ext in HASH_STYLE_EXTENSIONS or name in HASH_STYLE_NAMES:
        return "hash"
    return None


def is_binary(path):
    with open(path, "rb") as f:
        return b"\0" in f.read(8192)


def has_notice(lines):
    return any(NOTICE_MARKER in line for line in lines[:HEADER_LINES])


def insert_notice(lines, style, notice):
    """Return the lines with the notice inserted after the header's last copyright line."""
    copyright_re = re.compile(r"^(.*?)Copyright\b", re.IGNORECASE)
    last = None
    in_block = False  # inside a /* */ comment (C style) or a """ docstring (Python)
    for i, line in enumerate(lines[:HEADER_LINES]):
        stripped = line.strip()
        if style == "c":
            if in_block or stripped.startswith(("/*", "//")):
                in_block = (in_block or stripped.startswith("/*")) and "*/" not in stripped
                is_header = True
            else:
                is_header = not stripped
        else:
            quotes = stripped.count('"""') + stripped.count("'''")
            is_header = in_block or quotes > 0 or not stripped or stripped.startswith("#")
            if quotes % 2:
                in_block = not in_block
        if not is_header:
            break  # code: the header has ended
        if copyright_re.match(line):
            last = i
    newline = "\r\n" if lines and lines[0].endswith("\r\n") else "\n"
    if last is not None:
        prefix = copyright_re.match(lines[last]).group(1)
        if style == "c" and "*/" in lines[last]:
            text = "/* " + notice + " */"  # a one-line /* Copyright ... */ comment
        else:
            text = prefix + notice
        return lines[: last + 1] + [text + newline] + lines[last + 1 :]
    # No copyright line: put a one-line comment at the top (after a shebang/encoding line).
    start = 0
    while start < len(lines) and start < 2 and (
        lines[start].startswith("#!") or re.match(r"^#.*coding[:=]", lines[start])
    ):
        start += 1
    comment = ("/* " + notice + " */" if style == "c" else "# " + notice) + newline
    return lines[:start] + [comment, newline] + lines[start:]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--upstream", default="upstream/main",
                        help="upstream ref to compare with (default: upstream/main)")
    parser.add_argument("--fix", action="store_true",
                        help="insert the notice into files that lack it")
    parser.add_argument("--year", type=int, default=datetime.date.today().year,
                        help="year written by --fix (default: this year)")
    args = parser.parse_args()

    os.chdir(git("rev-parse", "--show-toplevel").strip())
    merge_base = git("merge-base", "HEAD", args.upstream).strip()
    modified = git("diff", "--name-only", "--no-renames", "--diff-filter=M", merge_base).split()

    missing, no_header = [], []
    for path in sorted(modified):
        style = comment_style(path)
        if style is None or is_binary(path):
            no_header.append(path)
            continue
        with open(path, encoding="utf-8", newline="") as f:
            lines = f.readlines()
        if has_notice(lines):
            continue
        missing.append(path)
        if args.fix:
            new_lines = insert_notice(lines, style, NOTICE_TEMPLATE.format(year=args.year))
            with open(path, "w", encoding="utf-8", newline="") as f:
                f.writelines(new_lines)

    print("Merge base with %s: %s" % (args.upstream, merge_base[:10]))
    print("Upstream files modified: %d" % len(modified))
    if missing:
        print("\n%s (%d):" % ("Change notice added to" if args.fix else "Lacking the change notice", len(missing)))
        for path in missing:
            print("  " + path)
    else:
        print("\nEvery modified file with a header comment has the change notice.")
    if no_header:
        print("\nNo header comment to hold a notice - covered by CHANGES-VibePlates.md (%d):" % len(no_header))
        for path in no_header:
            print("  " + path)
    return 1 if missing and not args.fix else 0


if __name__ == "__main__":
    sys.exit(main())
