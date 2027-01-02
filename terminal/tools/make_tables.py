#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026-2027 Nexoniarz
"""Writes src/vt/tables.inc: the widths of characters and the lines of box drawings.

Run it after an update of Unicode: python3 tools/make_tables.py > src/vt/tables.inc
"""

import sys
import unicodedata

WEIGHTS = {"LIGHT": 1, "SINGLE": 1, "HEAVY": 2, "DOUBLE": 3}
SIDES = {"UP": (0,), "RIGHT": (1,), "DOWN": (2,), "LEFT": (3,), "VERTICAL": (0, 2), "HORIZONTAL": (1, 3)}


def ranges(wanted):
    """The first and last of each run of characters that are wanted."""
    out = []
    for code in range(0x110000):
        if not wanted(code):
            continue
        if out and out[-1][1] == code - 1:
            out[-1][1] = code
        else:
            out.append([code, code])
    return out


def is_zero(code):
    if code == 0xAD:  # the soft hyphen is shown by terminals
        return False
    return unicodedata.category(chr(code)) in ("Mn", "Me", "Cf") or 0x1160 <= code <= 0x11FF


def is_wide(code):
    if is_zero(code):
        return False
    if 0x20000 <= code <= 0x2FFFD or 0x30000 <= code <= 0x3FFFD:
        return True
    return unicodedata.east_asian_width(chr(code)) in ("W", "F") and unicodedata.category(chr(code)) != "Cn"


def is_ambiguous(code):
    return unicodedata.east_asian_width(chr(code)) == "A" and not is_zero(code)


def box(code):
    """The weights of the lines up, right, down and left; None for other drawings."""
    name = unicodedata.name(chr(code), "").removeprefix("BOX DRAWINGS ")
    if "DASH" in name or "DIAGONAL" in name or "ARC" in name:
        return None
    arms = [0, 0, 0, 0]
    # "DOWN LIGHT AND RIGHT HEAVY", "LIGHT DOWN AND RIGHT", "VERTICAL SINGLE AND LEFT DOUBLE"
    words = name.split()
    leading = WEIGHTS.get(words[0])
    for part in name.split(" AND "):
        words = part.split()
        weight = next((WEIGHTS[w] for w in words if w in WEIGHTS), leading)
        for word in words:
            for side in SIDES.get(word, ()):
                arms[side] = weight
    return arms


def table(name, wanted):
    print(f"constexpr Range {name}[] = {{")
    line = "   "
    for first, last in ranges(wanted):
        item = f" {{0x{first:X}, 0x{last:X}}},"
        if len(line) + len(item) > 110:
            print(line)
            line = "   "
        line += item
    print(line + "\n};\n")


def main():
    print("// SPDX-License-Identifier: Apache-2.0\n// Copyright 2026-2027 Nexoniarz\n//")
    print(f"// Made by tools/make_tables.py from Unicode {unicodedata.unidata_version}. Don't edit it.\n")
    table("kZeroRanges", is_zero)
    table("kWideRanges", is_wide)
    table("kAmbiguousRanges", is_ambiguous)
    print("// U+2500 to U+257F: 1 light, 2 heavy, 3 double, for up, right, down and left. All 0: another drawing.")
    print("constexpr unsigned char kBox[128][4] = {")
    for start in range(0x2500, 0x2580, 8):
        print("    " + " ".join("{%d, %d, %d, %d}," % tuple(box(c) or [0] * 4) for c in range(start, start + 8)))
    print("};")


if __name__ == "__main__":
    sys.exit(main())
