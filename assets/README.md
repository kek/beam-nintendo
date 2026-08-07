<!--
Copyright 2026 Karl Eklund

SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
-->

# Sprite assets

Source art for the demo's spritesheet. `tools/build.sh` step 4 converts it with
devkitPro's `tex3ds` into `src/platforms/ctr/romfs/sprites.t3x`, which ships
inside the `.3dsx` next to `app.avm`; the demos load it as
`romfs:/sprites.t3x` via `ctr:load_spritesheet/1`.

| File | What it is |
|------|------------|
| `sprites.t3s` | the tex3ds atlas description — the build's actual input |
| `diamond.png` | sprite **0**, a 32×32 blue diamond |
| `ring.png` | sprite **1**, a 32×32 amber ring |
| *(generator)* | `tools/make_assets.py` writes both PNGs |

Both PNGs are placeholders whose only job is to prove the pipeline. They are
committed so the build needs no Python, and generated so the art has a source
rather than being an opaque blob: `tools/make_assets.py --check` regenerates
them in memory and diffs against what is on disk. The output is deterministic —
no timestamps, fixed zlib level — so a clean checkout round-trips byte for byte.

## The `.t3s` format, and its one sharp edge

A `.t3s` is a `tex3ds` *options file*: a line of flags, a blank line, then the
input images, **in the order that becomes the sprite index**. Adding a sprite
means adding a PNG here and a line there; inserting one in the middle
renumbers everything after it.

`--atlas` is what makes the output a sheet rather than a single texture —
without it `C2D_SpriteSheetCount` would return 1 and `Index` would be
meaningless. `-f rgba8888` keeps the alpha channel, which is the visible
difference from `ctr:draw_rect/5`. `-z auto` lets tex3ds pick a compression
(it chooses LZ11 here); `C2D_SpriteSheetLoad` decompresses it.

**There is no comment syntax.** A leading `#` is not ignored — tex3ds hands the
line to ImageMagick as a filename and the build dies with the distinctly
unhelpful `Failed to open options file`. That is why this file exists instead
of a header comment in `sprites.t3s`.

Paths in a `.t3s` resolve against the working directory, not against the file,
so `tools/build.sh` runs `tex3ds` from inside this directory.
