#!/usr/bin/env python3
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Generate the placeholder sprite PNGs in assets/.
#
# The PNGs are committed, so nothing in the build depends on Python -- this
# script exists so the art has a source rather than being an opaque blob, and so
# a reviewer can regenerate it byte-for-byte. Output is deterministic: no
# timestamps, fixed zlib level.
#
# Usage:  tools/make_assets.py [--check]
#   --check  regenerate into memory and diff against the committed files
#            (exit 1 on a mismatch) instead of writing them
#
# Uses only the standard library: struct + zlib is all a PNG writer needs.

import os
import struct
import sys
import zlib

ASSETS = os.path.join(os.path.dirname(os.path.abspath(__file__)), os.pardir, "assets")

# Deliberately small and deliberately crude: these are placeholders whose job is
# to prove the pipeline (PNG -> tex3ds -> .t3x -> RomFS -> C2D_SpriteSheetLoad),
# not to look like anything. 32x32 keeps the atlas tiny and the sprite visible
# against the demo's 400x240 top screen.
SIZE = 32


def png_bytes(pixels, width, height):
    """Encode RGBA pixel rows (a list of rows of (r, g, b, a)) as a PNG."""

    def chunk(tag, data):
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    # Colour type 6 is RGBA; the alpha channel is the point, since a sprite with
    # an opaque background would be indistinguishable from ctr:draw_rect/5.
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    raw = bytearray()
    for row in pixels:
        raw.append(0)  # filter type 0 (None), so the bytes stay readable
        for r, g, b, a in row:
            raw += bytes((r, g, b, a))
    return (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )


def diamond():
    """Sprite 0: a filled blue diamond with a lighter rim."""
    c = (SIZE - 1) / 2.0
    rows = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            d = abs(x - c) + abs(y - c)
            if d <= 12.0:
                row.append((0x68, 0xB0, 0xD8, 0xFF))
            elif d <= 15.0:
                row.append((0xF0, 0xF4, 0xF8, 0xFF))
            else:
                row.append((0, 0, 0, 0))
        rows.append(row)
    return rows


def ring():
    """Sprite 1: an amber annulus, visibly not the diamond.

    Two distinguishable sprites are what make the Index argument of
    ctr:draw_sprite/4 mean something on a screen no test can read.
    """
    c = (SIZE - 1) / 2.0
    rows = []
    for y in range(SIZE):
        row = []
        for x in range(SIZE):
            d = ((x - c) ** 2 + (y - c) ** 2) ** 0.5
            if 9.0 <= d <= 15.0:
                row.append((0xE8, 0xA0, 0x40, 0xFF))
            elif d < 4.0:
                row.append((0xE8, 0xA0, 0x40, 0xFF))
            else:
                row.append((0, 0, 0, 0))
        rows.append(row)
    return rows


# Order matters: it is the order tex3ds packs them, and therefore the Index
# ctr:draw_sprite/4 takes. assets/sprites.t3s lists the same files in the same
# order, and the demos name the indices.
SPRITES = [("diamond.png", diamond), ("ring.png", ring)]


def main():
    check = "--check" in sys.argv[1:]
    status = 0
    for name, build in SPRITES:
        path = os.path.join(ASSETS, name)
        data = png_bytes(build(), SIZE, SIZE)
        if check:
            with open(path, "rb") as f:
                on_disk = f.read()
            if on_disk == data:
                print("ok   %s (%d bytes)" % (name, len(data)))
            else:
                print("DIFF %s: on disk %d bytes, generated %d bytes"
                      % (name, len(on_disk), len(data)))
                status = 1
        else:
            with open(path, "wb") as f:
                f.write(data)
            print("wrote %s (%d bytes)" % (path, len(data)))
    return status


if __name__ == "__main__":
    sys.exit(main())
