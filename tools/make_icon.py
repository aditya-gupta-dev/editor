#!/usr/bin/env python3
"""Generates the pixel-art app icon (SVG + PNGs) into data/icons. Standard library only.

    python3 tools/make_icon.py
"""
import os
import struct
import zlib

APP_ID = "local.editor.Editor"

# 16x16: a tiny editor window with title-bar dots, line numbers, code and a cursor.
PIXELS = [
    "..BBBBBBBBBBBB..",
    ".BTTTTTTTTTTTTB.",
    "BTrTyTgTTTTTTTTB",
    "BTTTTTTTTTTTTTTB",
    "BBBBBBBBBBBBBBBB",
    "BBBBBBBBBBBBBBBB",
    "BnBaaaaBwwwwBBBB",
    "BBBBBBBBBBBBBBBB",
    "BnBBBccccBwwwBBB",
    "BBBBBBBBBBBBBBBB",
    "BnBBBwwwwwBaaBBB",
    "BBBBBBBBBBBBBBBB",
    "BnBggggBCBBBBBBB",
    "BBBBBBBBCBBBBBBB",
    ".BBBBBBBBBBBBBB.",
    "..BBBBBBBBBBBB..",
]

COLORS = {
    "B": (0x1F, 0x1B, 0x2E),  # window
    "T": (0x2E, 0x28, 0x48),  # title bar
    "r": (0xFF, 0x6B, 0x81),
    "y": (0xFF, 0xD1, 0x66),
    "g": (0x7B, 0xD8, 0x8F),
    "a": (0xA5, 0x94, 0xFF),  # accent purple
    "c": (0x6C, 0xD4, 0xFF),
    "w": (0xE8, 0xE4, 0xFF),
    "n": (0x5B, 0x54, 0x78),  # line numbers
    "C": (0xFF, 0x7A, 0xB6),  # cursor
}


def svg():
    rects = []
    for y, row in enumerate(PIXELS):
        x = 0
        while x < len(row):
            ch = row[x]
            run = 1
            while x + run < len(row) and row[x + run] == ch:
                run += 1
            if ch != ".":
                r, g, b = COLORS[ch]
                rects.append(f'<rect x="{x}" y="{y}" width="{run}" height="1" fill="#{r:02x}{g:02x}{b:02x}"/>')
            x += run
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="256" height="256" '
            'shape-rendering="crispEdges">' + "".join(rects) + "</svg>\n")


def png(scale):
    size = 16 * scale
    raw = bytearray()
    for row in PIXELS:
        line = bytearray([0])  # filter: none
        for ch in row:
            px = bytes((0, 0, 0, 0)) if ch == "." else bytes(COLORS[ch] + (255,))
            line += px * scale
        raw += bytes(line) * scale

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)  # 8-bit RGBA
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")


def main():
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "icons")
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, f"{APP_ID}.svg"), "w") as f:
        f.write(svg())
    for size in (16, 32, 48, 64, 128, 256):
        with open(os.path.join(out, f"{APP_ID}-{size}.png"), "wb") as f:
            f.write(png(size // 16))


if __name__ == "__main__":
    main()
