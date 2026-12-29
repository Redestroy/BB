#!/usr/bin/env python3
"""Writes display/src/FontData.cpp from two sizes of the Terminus font (its licence: display/fonts/OFL.txt).

usage: make-fonts.py FOLDER   where FOLDER has ter-u20b.bdf and ter-u28b.bdf (the source of Ubuntu's package xfonts-terminus)
"""
import pathlib
import sys

# Latin with the letters of Latvian and its neighbours, and signs that programs print.
WANTED = [*range(0x20, 0x7F), *range(0xA0, 0x180), 0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC,
          0x2190, 0x2191, 0x2192, 0x2193, 0x2500, 0x2502, 0x2514, 0x251C, 0x2588, 0x25CF]


def read(path, width, height):
    glyphs, code = {}, None
    lines = iter(path.read_text(encoding="latin-1").splitlines())
    for line in lines:
        key, *rest = line.split() or [""]
        if key == "ENCODING":
            code = int(rest[0])
        elif key == "FONT_DESCENT":
            descent = int(rest[0])
        elif key == "BBX":
            w, h, x, y = map(int, rest)
        elif key == "BITMAP" and code in WANTED:
            rows = [0] * height
            top = height - descent - y - h
            for i in range(h):
                hexa = next(lines)
                bits = int(hexa, 16) >> (len(hexa) * 4 - w)
                rows[top + i] = bits << (width - w - x)
            glyphs[code] = rows
    return glyphs


def main():
    folder = pathlib.Path(sys.argv[1])
    out = ["// Made by tools/make-fonts.py from the font Terminus 4.49. Copyright (C) 2020 Dimitar Toshkov Zhekov.",
           "// Licensed under the SIL Open Font License, Version 1.1: see display/fonts/OFL.txt.",
           "// A row of a character is one number; its highest used bit is the pixel on the left.",
           "#include \"FontData.h\"", "", "// clang-format off", "namespace bb::display {"]
    for name, width, file in (("Small", 10, "ter-u20b"), ("Large", 14, "ter-u28b")):
        height = 2 * width
        glyphs = read(folder / f"{file}.bdf", width, height)
        out.append(f"\tconst Glyph<{height}> k{name}Glyphs[] = {{")
        for code in sorted(glyphs):
            out.append(f"\t\t{{0x{code:04X}, {{{', '.join(f'0x{row:04X}' for row in glyphs[code])}}}}},")
        out += ["\t};", f"\tconst std::size_t k{name}Count = sizeof k{name}Glyphs / sizeof *k{name}Glyphs;"]
    out += ["} // namespace bb::display", ""]
    target = pathlib.Path(__file__).resolve().parent.parent / "display/src/FontData.cpp"
    target.write_text("\n".join(out))


main()
