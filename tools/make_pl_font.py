#!/usr/bin/env python3
"""Generate Polish diacritic glyphs for the WIIUpout bitmap UI font.

The game font (content/wipeout/textures/drfonts.cmp) only contains A-Z, 0-9,
':' and '.'. This tool decodes that atlas, composes the missing Polish capital
letters (Ą Ć Ę Ł Ń Ó Ś Ź Ż) from the original glyph bitmaps plus small
diacritic marks, and writes a compact RGBA-indexed atlas as a C header
(wipeout-rewrite/src/wipeout/font_pl.h).

The English CRC atlas stays untouched at runtime; ui.c only uses the extra
atlas for the Polish codepoints, so non-Polish rendering is unchanged.

Usage:
    python3 tools/make_pl_font.py [--preview /tmp/pl_font_preview.png]
"""

import argparse
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "content", "wipeout", "textures", "drfonts.cmp")
OUT = os.path.join(ROOT, "wipeout-rewrite", "src", "wipeout", "font_pl.h")

POLISH = "ĄĆĘŁŃÓŚŹŻ"
BASE_OF = {"Ą": "A", "Ć": "C", "Ę": "E", "Ł": "L", "Ń": "N", "Ó": "O", "Ś": "S", "Ź": "Z", "Ż": "Z"}
CODEPOINTS = {"Ą": 0x0104, "Ć": 0x0106, "Ę": 0x0118, "Ł": 0x0141, "Ń": 0x0143,
              "Ó": 0x00D3, "Ś": 0x015A, "Ź": 0x0179, "Ż": 0x017B}

# UI_SIZE_* order in ui.h: 16, 12, 8.
SIZES = (16, 12, 8)
BASE_H = {16: 16, 12: 12, 8: 8}
PAD = {16: (4, 4), 12: (4, 4), 8: (2, 2)}  # rows reserved above/below the base glyph
ATLAS_W = 256

# Base glyph rectangles copied from ui.c (A-Z, 0-9, ':', '.').
G = {
    16: [
        (0, 0, 25), (25, 0, 24), (49, 0, 17), (66, 0, 24), (90, 0, 24), (114, 0, 17), (131, 0, 25), (156, 0, 18),
        (174, 0, 7), (181, 0, 17), (0, 16, 17), (17, 16, 17), (34, 16, 28), (62, 16, 17), (79, 16, 24), (103, 16, 24),
        (127, 16, 26), (153, 16, 24), (177, 16, 18), (195, 16, 17), (0, 32, 17), (17, 32, 17), (34, 32, 29), (63, 32, 24),
        (87, 32, 17), (104, 32, 18), (122, 32, 24), (146, 32, 10), (156, 32, 18), (174, 32, 17), (191, 32, 18), (0, 48, 18),
        (18, 48, 18), (36, 48, 18), (54, 48, 22), (76, 48, 25), (101, 48, 7), (108, 48, 7),
    ],
    12: [
        (0, 0, 19), (19, 0, 19), (38, 0, 14), (52, 0, 19), (71, 0, 19), (90, 0, 13), (103, 0, 19), (122, 0, 14),
        (136, 0, 6), (142, 0, 13), (155, 0, 14), (169, 0, 14), (0, 12, 22), (22, 12, 14), (36, 12, 19), (55, 12, 18),
        (73, 12, 20), (93, 12, 19), (112, 12, 15), (127, 12, 14), (141, 12, 13), (154, 12, 13), (167, 12, 22), (0, 24, 19),
        (19, 24, 13), (32, 24, 14), (46, 24, 19), (65, 24, 8), (73, 24, 15), (88, 24, 13), (101, 24, 14), (115, 24, 15),
        (130, 24, 14), (144, 24, 15), (159, 24, 18), (177, 24, 19), (196, 24, 5), (201, 24, 5),
    ],
    8: [
        (0, 0, 13), (13, 0, 13), (26, 0, 10), (36, 0, 13), (49, 0, 13), (62, 0, 9), (71, 0, 13), (84, 0, 10),
        (94, 0, 4), (98, 0, 9), (107, 0, 10), (117, 0, 10), (127, 0, 16), (143, 0, 10), (153, 0, 13), (166, 0, 13),
        (179, 0, 14), (0, 8, 13), (13, 8, 10), (23, 8, 9), (32, 8, 9), (41, 8, 9), (50, 8, 16), (66, 8, 14),
        (80, 8, 9), (89, 8, 10), (99, 8, 13), (112, 8, 6), (118, 8, 11), (129, 8, 10), (139, 8, 10), (149, 8, 11),
        (160, 8, 10), (170, 8, 10), (180, 8, 12), (192, 8, 14), (206, 8, 4), (210, 8, 4),
    ],
}


# ---------------------------------------------------------------------------
# CMP + LZSS + TIM decoding (mirrors image.c / the original PSX atlas format)
# ---------------------------------------------------------------------------

def lzss_decompress(data, pos, out_len):
    out = bytearray()
    window = bytearray(8192)
    cur = 1
    rack = 0
    mask = 0x80
    ip = pos

    def nextbit():
        nonlocal rack, mask, ip
        if mask == 0x80:
            rack = data[ip]
            ip += 1
        value = rack & mask
        mask >>= 1
        if mask == 0:
            mask = 0x80
        return 1 if value else 0

    while True:
        if nextbit():
            value = 0
            for _ in range(8):
                value = (value << 1) | nextbit()
            cc = value & 0xFF
            out.append(cc)
            window[cur] = cc
            cur = (cur + 1) & 8191
        else:
            value = 0
            for _ in range(13):
                value = (value << 1) | nextbit()
            match_pos = value
            if match_pos == 0:
                break
            value = 0
            for _ in range(4):
                value = (value << 1) | nextbit()
            match_len = value + 2
            for i in range(match_len + 1):
                cc = window[(match_pos + i) & 8191]
                out.append(cc)
                window[cur] = cc
                cur = (cur + 1) & 8191

    if len(out) != out_len:
        raise ValueError("LZSS size mismatch: got %d, expected %d" % (len(out), out_len))
    return bytes(out)


def parse_tim(blob):
    magic, ptype = struct.unpack_from("<II", blob, 0)
    if magic != 0x10:
        raise ValueError("not a TIM image")
    offset = 8
    tim_type = ptype & 0xF
    palette = None
    if tim_type in (8, 9):
        offset += 4  # palette header length
        _px, _py, colors, _pals = struct.unpack_from("<HHHH", blob, offset)
        offset += 8
        palette = []
        for _ in range(colors):
            c = struct.unpack_from("<H", blob, offset)[0]
            offset += 2
            palette.append((
                ((c >> 0) & 0x1F) << 3,
                ((c >> 5) & 0x1F) << 3,
                ((c >> 10) & 0x1F) << 3,
                0 if c == 0 else 255,
            ))
    offset += 4  # image data size
    _sx, _sy, entries_per_row, rows = struct.unpack_from("<HHHH", blob, offset)
    offset += 8
    bpp_groups = {8: 4, 9: 2, 2: 1}[tim_type]
    width = entries_per_row * bpp_groups
    pixels = []
    if tim_type == 2:
        for _ in range(entries_per_row * rows):
            c = struct.unpack_from("<H", blob, offset)[0]
            offset += 2
            pixels.append((((c >> 0) & 0x1F) << 3, ((c >> 5) & 0x1F) << 3,
                           ((c >> 10) & 0x1F) << 3, 0 if c == 0 else 255))
    else:
        for _ in range(entries_per_row * rows):
            v = struct.unpack_from("<H", blob, offset)[0]
            offset += 2
            if tim_type == 9:
                pixels.append(palette[v & 0xFF])
                pixels.append(palette[(v >> 8) & 0xFF])
            else:
                pixels.append(palette[v & 0xF])
                pixels.append(palette[(v >> 4) & 0xF])
                pixels.append(palette[(v >> 8) & 0xF])
                pixels.append(palette[(v >> 12) & 0xF])
    return {"w": width, "h": rows, "pix": pixels}


def load_atlases():
    data = open(SRC, "rb").read()
    count = struct.unpack_from("<i", data, 0)[0]
    sizes = struct.unpack_from("<%di" % count, data, 4)
    raw = lzss_decompress(data, 4 + 4 * count, sum(sizes))
    atlases = []
    offset = 0
    for size in sizes:
        atlases.append(parse_tim(raw[offset:offset + size]))
        offset += size
    return atlases


# ---------------------------------------------------------------------------
# Glyph composition
# ---------------------------------------------------------------------------

TRANSPARENT = (0, 0, 0, 0)
C_BRIGHT = (240, 240, 240, 255)  # same highlight as the original glyphs
C_MID = (192, 192, 192, 255)
C_SHADE = (144, 144, 144, 255)


def get_base(atlas, size, ch):
    ox, oy, gw = G[size][ord(ch) - 65]
    rows = []
    for y in range(BASE_H[size]):
        rows.append([atlas["pix"][(oy + y) * atlas["w"] + ox + x] for x in range(gw)])
    return rows


def compose(atlas, size, ch):
    src = get_base(atlas, size, BASE_OF[ch])
    width = len(src[0])
    base_h = len(src)
    top, bottom = PAD[size]
    height = top + base_h + bottom
    rows = [[TRANSPARENT] * width for _ in range(height)]
    for y in range(base_h):
        for x in range(width):
            rows[top + y][x] = src[y][x]

    def put(x, y, color):
        if 0 <= x < width and 0 <= y < height:
            rows[y][x] = color

    cx = width // 2

    def acute():
        if size == 16:
            # 3 rows, one blank row before the letter top
            for i in range(3):
                put(cx + 1 + i, 0, C_BRIGHT)
            for i in range(3):
                put(cx - 1 + i, 1, C_BRIGHT)
            for i in range(3):
                put(cx - 3 + i, 2, C_SHADE)
        elif size == 12:
            for i in range(3):
                put(cx + i, 0, C_BRIGHT)
            for i in range(3):
                put(cx - 1 + i, 1, C_BRIGHT)
            for i in range(3):
                put(cx - 3 + i, 2, C_SHADE)
        else:
            put(cx, 0, C_BRIGHT)
            put(cx + 1, 0, C_BRIGHT)
            put(cx - 1, 1, C_BRIGHT)
            put(cx, 1, C_BRIGHT)

    def dot():
        if size == 16:
            for dy in range(3):
                for dx in range(3):
                    put(cx - 1 + dx, dy, C_BRIGHT if dy < 2 else C_SHADE)
        elif size == 12:
            for dy in range(2):
                for dx in range(2):
                    put(cx - 1 + dx, 1 + dy, C_BRIGHT if dy == 0 else C_SHADE)
        else:
            for dy in range(2):
                for dx in range(2):
                    put(cx - 1 + dx, dy, C_BRIGHT if dy == 0 else C_MID)

    def ogonek():
        base_y = top + base_h
        if size == 16:
            c = width - 8
            for dx in (1, 2):
                put(c + dx, base_y + 0, C_BRIGHT)
            for dx in (1, 2):
                put(c + dx, base_y + 1, C_BRIGHT)
            for dx in (0, 1):
                put(c + dx, base_y + 2, C_BRIGHT)
            for dx in (-2, -1, 0):
                put(c + dx, base_y + 3, C_SHADE)
        elif size == 12:
            c = width - 6
            for dx in (1, 2):
                put(c + dx, base_y + 0, C_BRIGHT)
            for dx in (1, 2):
                put(c + dx, base_y + 1, C_BRIGHT)
            for dx in (0, 1):
                put(c + dx, base_y + 2, C_BRIGHT)
            for dx in (-2, -1, 0):
                put(c + dx, base_y + 3, C_SHADE)
        else:
            c = width - 3
            put(c, base_y + 0, C_BRIGHT)
            put(c + 1, base_y + 0, C_BRIGHT)
            put(c - 1, base_y + 1, C_BRIGHT)
            put(c, base_y + 1, C_SHADE)

    def stroke_l():
        if size == 16:
            points = {3: (7, 8, 9), 4: (6, 7, 8), 5: (4, 5, 6, 7),
                      6: (3, 4, 5), 7: (1, 2, 3, 4), 8: (0, 1, 2)}
        elif size == 12:
            points = {2: (6, 7), 3: (5, 6, 7), 4: (3, 4, 5, 6),
                      5: (2, 3, 4), 6: (0, 1, 2)}
        else:
            points = {1: (6, 7), 2: (5, 6), 3: (3, 4), 4: (2, 3), 5: (1, 2)}
        for y, xs in points.items():
            for x in xs:
                put(x, top + y, C_BRIGHT)

    if ch in "ĆŃÓŚŹ":
        acute()
    elif ch == "Ż":
        dot()
    elif ch in "ĄĘ":
        ogonek()
    elif ch == "Ł":
        stroke_l()

    return rows


# ---------------------------------------------------------------------------
# Atlas packing + C header
# ---------------------------------------------------------------------------

def build():
    atlases = load_atlases()
    glyphs = []  # (size_idx, codepoint, x, y, w, h, top, rows)
    y = 0
    for size in SIZES:
        base_h = BASE_H[size]
        top, bottom = PAD[size]
        x = 0
        row_h = base_h + top + bottom
        for ch in POLISH:
            rows = compose(atlases[SIZES.index(size)], size, ch)
            w = len(rows[0])
            glyphs.append([SIZES.index(size), CODEPOINTS[ch], x, y, w, row_h, top, rows])
            x += w
        if x > ATLAS_W:
            raise ValueError("atlas row overflow for size %d" % size)
        y += row_h
    atlas_h = y

    # Palette: 0 = transparent, 1.. = unique opaque colours, sorted deterministically.
    colors = set()
    for g in glyphs:
        for row in g[7]:
            for p in row:
                if p[3]:
                    colors.add(p)
    palette = [TRANSPARENT] + sorted(colors)
    color_index = {c: i for i, c in enumerate(palette)}

    indices = [0] * (ATLAS_W * atlas_h)
    for size_idx, cp, x, y, w, h, top, rows in glyphs:
        for dy, row in enumerate(rows):
            for dx, p in enumerate(row):
                indices[(y + dy) * ATLAS_W + x + dx] = color_index[p] if p[3] else 0

    lines = []
    lines.append("/* Generated by tools/make_pl_font.py - do not edit by hand. */")
    lines.append("#ifndef FONT_PL_H")
    lines.append("#define FONT_PL_H")
    lines.append("")
    lines.append("#define UI_PL_ATLAS_WIDTH  %d" % ATLAS_W)
    lines.append("#define UI_PL_ATLAS_HEIGHT %d" % atlas_h)
    lines.append("#define UI_PL_GLYPH_COUNT  %d" % len(POLISH))
    lines.append("")
    lines.append("typedef struct {")
    lines.append("\tuint16_t codepoint;")
    lines.append("\tuint8_t x, y, w, h;")
    lines.append("\tuint8_t top; /* rows above the normal line top */")
    lines.append("} ui_pl_glyph_t;")
    lines.append("")
    lines.append("/* Index 0 is transparent; RGBA order matches rgba_t. */")
    lines.append("static const rgba_t ui_pl_atlas_palette[] = {")
    for p in palette:
        lines.append("\t{%d, %d, %d, %d}," % p)
    lines.append("};")
    lines.append("")
    lines.append("static const uint8_t ui_pl_atlas_indices[UI_PL_ATLAS_WIDTH * UI_PL_ATLAS_HEIGHT] = {")
    for row in range(atlas_h):
        chunk = indices[row * ATLAS_W:(row + 1) * ATLAS_W]
        lines.append("\t" + ",".join(str(v) for v in chunk) + ",")
    lines.append("};")
    lines.append("")
    lines.append("/* Indexed by ui_text_size_t (0 = 16px, 1 = 12px, 2 = 8px). */")
    lines.append("static const ui_pl_glyph_t ui_pl_glyphs[3][UI_PL_GLYPH_COUNT] = {")
    for size_idx in range(len(SIZES)):
        lines.append("\t{")
        for g in glyphs:
            if g[0] != size_idx:
                continue
            _, cp, x, y, w, h, top, _rows = g
            lines.append("\t\t{0x%04X, %d, %d, %d, %d, %d}," % (cp, x, y, w, h, top))
        lines.append("\t},")
    lines.append("};")
    lines.append("")
    lines.append("#endif")
    lines.append("")

    with open(OUT, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print("wrote %s (%dx%d, %d palette colours)" % (OUT, ATLAS_W, atlas_h, len(palette)))


def preview(path):
    """Optional visual check; requires Pillow."""
    from PIL import Image

    atlases = load_atlases()
    cache = {}

    def glyph(size, ch):
        if ch in POLISH:
            key = (size, ch)
            if key not in cache:
                rows = compose(atlases[SIZES.index(size)], size, ch)
                cache[key] = (rows, PAD[size][0])
            return cache[key]
        if ch == " ":
            return None, 0
        return get_base(atlases[SIZES.index(size)], size, ch), 0

    lines = [
        (8, "JĘZYK  ĆWICZ  ŁÓDŹ  ŹDŹBŁO  ŚWIAT  MOC ĄĘ  ŻÓŁĆ"),
        (8, "DŹWIĘK  GŁOŚNOŚĆ  PRZYSPIESZENIE  OKRĄŻENIE  ZŁY KIERUNEK"),
        (12, "WYBIERZ KLASĘ  ŻYROSKOP  ŹRÓDŁO  ŁĄKA  ĆMA  ŚCIANA"),
        (16, "ĆMA  ŁÓDŹ  ŹDŹBŁO  ŻÓŁĆ  NÓŻ  SĄD  ŁĄKI"),
    ]
    scale, pad, gap = 4, 12, 14
    rendered = []
    max_w = 0
    for size, text in lines:
        top = PAD[size][0]
        height = size + PAD[size][0] + PAD[size][1]
        items = []
        x = 0
        for ch in text:
            if ch == " ":
                x += 8
                continue
            rows, gtop = glyph(size, ch)
            items.append((x, rows, top - gtop))
            x += len(rows[0])
        max_w = max(max_w, x)
        rendered.append((height, items))
    total_h = pad * 2 + sum(h + gap for h, _ in rendered)
    out = Image.new("RGBA", (max_w * scale + pad * 2 * scale, total_h * scale), (24, 28, 48, 255))
    px = out.load()
    tint = (150, 150, 150)
    y = pad
    for height, items in rendered:
        for x0, rows, y0 in items:
            for dy, row in enumerate(rows):
                for dx, p in enumerate(row):
                    if p[3]:
                        coord_x = (pad + x0 + dx) * scale
                        coord_y = (y + y0 + dy) * scale
                        color = (p[0] * tint[0] // 255, p[1] * tint[1] // 255, p[2] * tint[2] // 255, 255)
                        for sy in range(scale):
                            for sx in range(scale):
                                px[coord_x + sx, coord_y + sy] = color
        y += height + gap
    out.save(path)
    print("wrote preview %s" % path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--preview", metavar="PNG", help="also write a visual preview (needs Pillow)")
    args = parser.parse_args()
    build()
    if args.preview:
        preview(args.preview)
