#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes assets/fonts/Fallback-*.ttf, the subtitle letters Inter lacks, from Noto Sans (OFL 1.1).

    make-fallback-fonts.py NOTO_DIR      (Debian: /usr/share/fonts/truetype/noto, from fonts-noto-core)

libass, without a font provider, looks for a missing letter only in fonts of the style's family and
of the family "sans-serif". So each font is changed in three ways:
  - its family is "sans-serif";
  - its character map keeps only its script, so Latin letters, digits and spaces stay Inter's;
  - its line metrics are Inter's, so libass sizes it like Inter.
The glyphs and the shaping tables are Noto's, unchanged.

Fallback-Latin.ttf is Inter itself, only renamed. libass's own last resort, the default font file,
gets no face ID, so libass can take it for a face it already has and draw boxes, spaces included.
Found as a "sans-serif" font, Inter never comes that way.
"""
import struct
import sys
from pathlib import Path

JOINERS = [(0x200C, 0x200F), (0x25CC, 0x25CC)]  # joiners, direction marks, the dotted circle
SCRIPTS = {
    "Arabic": [(0x0600, 0x06FF), (0x0750, 0x077F), (0x08A0, 0x08FF), (0xFB50, 0xFDFF), (0xFE70, 0xFEFF)],
    "Hebrew": [(0x0590, 0x05FF), (0xFB1D, 0xFB4F)],
    "Thai": [(0x0E00, 0x0E7F)],
    "Devanagari": [(0x0900, 0x097F), (0x1CD0, 0x1CFF), (0xA8E0, 0xA8FF)],
    "Bengali": [(0x0980, 0x09FF)],
    "Gurmukhi": [(0x0A00, 0x0A7F)],
    "Gujarati": [(0x0A80, 0x0AFF)],
    "Oriya": [(0x0B00, 0x0B7F)],
    "Tamil": [(0x0B80, 0x0BFF), (0x11FC0, 0x11FFF)],
    "Telugu": [(0x0C00, 0x0C7F)],
    "Kannada": [(0x0C80, 0x0CFF)],
    "Malayalam": [(0x0D00, 0x0D7F)],
    "Armenian": [(0x0530, 0x058F), (0xFB13, 0xFB17)],
}


def read_tables(data):
    count = struct.unpack_from(">H", data, 4)[0]
    tables = {}
    for i in range(count):
        tag, _, offset, length = struct.unpack_from(">4sIII", data, 12 + 16 * i)
        tables[tag] = data[offset:offset + length]
    return tables


def checksum(data):
    data += b"\0" * (-len(data) % 4)
    return sum(struct.unpack(">%dI" % (len(data) // 4), data)) & 0xFFFFFFFF


def write_font(tables):
    tables[b"head"] = tables[b"head"][:8] + b"\0\0\0\0" + tables[b"head"][12:]
    count = len(tables)
    power = count.bit_length() - 1
    header = struct.pack(">IHHHH", 0x00010000, count, 16 << power, power, 16 * count - (16 << power))
    records, body, offset, head_at = b"", b"", 12 + 16 * count, 0
    for tag in sorted(tables):
        table = tables[tag]
        if tag == b"head":
            head_at = offset
        records += struct.pack(">4sIII", tag, checksum(table), offset, len(table))
        padded = table + b"\0" * (-len(table) % 4)
        body += padded
        offset += len(padded)
    font = bytearray(header + records + body)
    struct.pack_into(">I", font, head_at + 8, (0xB1B0AFBA - checksum(bytes(font))) & 0xFFFFFFFF)
    return bytes(font)


def character_map(cmap):
    """Code point -> glyph, from the font's Unicode subtable (format 12, else 4)."""
    found = {}
    for i in range(struct.unpack_from(">H", cmap, 2)[0]):
        offset = struct.unpack_from(">I", cmap, 8 + 8 * i)[0]
        found[struct.unpack_from(">H", cmap, offset)[0]] = offset
    out = {}
    if 12 in found:
        at = found[12]
        for i in range(struct.unpack_from(">I", cmap, at + 12)[0]):
            first, last, glyph = struct.unpack_from(">III", cmap, at + 16 + 12 * i)
            out.update((c, glyph + c - first) for c in range(first, last + 1))
        return out
    at = found[4]
    segments = struct.unpack_from(">H", cmap, at + 6)[0] // 2
    ends = at + 14
    starts = ends + 2 * segments + 2
    deltas = starts + 2 * segments
    ranges = deltas + 2 * segments
    for i in range(segments):
        last = struct.unpack_from(">H", cmap, ends + 2 * i)[0]
        first = struct.unpack_from(">H", cmap, starts + 2 * i)[0]
        delta = struct.unpack_from(">H", cmap, deltas + 2 * i)[0]
        range_offset = struct.unpack_from(">H", cmap, ranges + 2 * i)[0]
        for c in range(first, min(last, 0xFFFE) + 1):
            if range_offset:
                glyph = struct.unpack_from(">H", cmap, ranges + 2 * i + range_offset + 2 * (c - first))[0]
                glyph = (glyph + delta) & 0xFFFF if glyph else 0
            else:
                glyph = (c + delta) & 0xFFFF
            if glyph:
                out[c] = glyph
    return out


def cmap_table(mapping):
    groups = b"".join(struct.pack(">III", c, c, g) for c, g in sorted(mapping.items()))
    subtable = struct.pack(">HHIII", 12, 0, 16 + len(groups), 0, len(mapping)) + groups
    # Two records, one subtable: Unicode (0, 4) and Windows full Unicode (3, 10).
    return struct.pack(">HHHHIHHI", 0, 2, 0, 4, 20, 3, 10, 20) + subtable


def name_table(name, script, style="Bold"):
    """The new names; the copyright (0) and licence (13, 14) notices stay."""
    kept = {}
    count, strings = struct.unpack_from(">HH", name, 2)
    for i in range(count):
        platform, _, language, ident, length, offset = struct.unpack_from(">6H", name, 6 + 12 * i)
        if platform == 3 and language == 0x409 and ident in (0, 5, 13, 14):
            kept[ident] = name[strings + offset:strings + offset + length].decode("utf-16-be")
    kept.update({1: "sans-serif", 2: style, 4: "Pylon Fallback " + script, 6: "PylonFallback-" + script})
    records, data = b"", b""
    for ident in sorted(kept):
        text = kept[ident].encode("utf-16-be")
        records += struct.pack(">6H", 3, 1, 0x409, ident, len(text), len(data))
        data += text
    return struct.pack(">HHH", 0, len(kept), 6 + len(records)) + records + data


def set_line_metrics(tables, inter):
    """Ascender and descender as Inter's, in this font's units (libass sizes text by them)."""
    units = struct.unpack_from(">H", tables[b"head"], 18)[0]
    inter_units = struct.unpack_from(">H", inter[b"head"], 18)[0]
    win_ascent, win_descent = struct.unpack_from(">HH", inter[b"OS/2"], 74)
    ascent = round(win_ascent * units / inter_units)
    descent = round(win_descent * units / inter_units)
    hhea = bytearray(tables[b"hhea"])
    struct.pack_into(">hhh", hhea, 4, ascent, -descent, 0)
    os2 = bytearray(tables[b"OS/2"])
    struct.pack_into(">hhhHH", os2, 68, ascent, -descent, 0, ascent, descent)
    tables[b"hhea"], tables[b"OS/2"] = bytes(hhea), bytes(os2)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    fonts = Path(__file__).resolve().parent.parent / "assets" / "fonts"
    inter = read_tables((fonts / "Inter-SemiBold.ttf").read_bytes())
    latin = dict(inter)
    latin[b"name"] = name_table(latin[b"name"], "Latin", "Regular")
    latin.pop(b"DSIG", None)
    (fonts / "Fallback-Latin.ttf").write_bytes(write_font(latin))
    for script, ranges in SCRIPTS.items():
        tables = read_tables((Path(sys.argv[1]) / f"NotoSans{script}-Bold.ttf").read_bytes())
        wanted = ranges + JOINERS
        mapping = {c: g for c, g in character_map(tables[b"cmap"]).items() if any(a <= c <= b for a, b in wanted)}
        tables[b"cmap"] = cmap_table(mapping)
        tables[b"name"] = name_table(tables[b"name"], script)
        set_line_metrics(tables, inter)
        tables.pop(b"DSIG", None)  # a signature of the unchanged font
        out = fonts / f"Fallback-{script}.ttf"
        out.write_bytes(write_font(tables))
        print(f"{out.name}: {len(mapping)} characters, {out.stat().st_size} bytes")


if __name__ == "__main__":
    main()
