#!/usr/bin/env python3
"""One-time source transform: turns the decompiled GBA sources (game/src, game/include) into code that a
modern compiler can build for another machine. Run once on a fresh import; the result is committed.

1. Hard-coded GBA addresses (0x02.. to 0x07..) become offsets from the region macros of gba/io_reg.h, which
   the port points at its own buffers.
2. register ... asm("rN") pins (needed only to match the original compiler) are dropped.
3. Structs and unions get the 4-byte minimum alignment the original compiler (agbcc) gives them.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent / "game"
REGION = {"2": "EWRAM", "3": "IWRAM", "5": "PLTT", "6": "VRAM", "7": "OAM"}
LITERAL = re.compile(r"\b0x0([23567])([0-9A-Fa-f]{6})\b")


def split_comment(line):
    i = line.find("//")
    return (line, "") if i < 0 else (line[:i], line[i:])


def fix_literal(m):
    region, off = REGION[m.group(1)], int(m.group(2), 16)
    if region == "EWRAM":
        off &= 0x3FFFF  # 0x02040000 is a mirror of 0x02000000
    return "(%s + 0x%X)" % (region, off) if off else region


def main():
    changed = 0
    for f in sorted(list(ROOT.glob("src/**/*.c")) + list(ROOT.glob("include/**/*.h"))):
        if f.name == "io_reg.h":
            continue
        text = f.read_text(encoding="utf-8")
        out = []
        for line in text.split("\n"):
            code, comment = split_comment(line)
            if not code.lstrip().startswith("/*") and not code.lstrip().startswith("*"):
                code = LITERAL.sub(fix_literal, code)
            out.append(code + comment)
        new = "\n".join(out)
        new = re.sub(r'\basm\s*\(\s*"r\d+"\s*\)', "", new)
        new = re.sub(r"\b(struct|union)(\s+\w+)?\s*\{", lambda m: "%s GBA_ALIGN%s {" % (m.group(1), m.group(2) or ""), new)
        if new != text:
            f.write_text(new, encoding="utf-8", newline="\n")
            changed += 1
    print("transformed", changed, "files")


if __name__ == "__main__":
    sys.exit(main())
