# beam-nintendo — AtomVM on the Nintendo 3DS

Run real compiled **Elixir/Erlang** on a Nintendo 3DS by porting
[AtomVM](https://github.com/atomvm/AtomVM) — a small, complete BEAM built for
microcontrollers — to the 3DS as a new platform, **`ctr`**.

The core `libAtomVM` (bytecode loader, scheduler, GC, terms) is cross-compiled
**unchanged** for the ARM11; only a thin platform layer is new. The port is
modeled on AtomVM's rp2040 (Raspberry Pi Pico) port.

## Status

| Milestone | What it proves | State |
|-----------|----------------|-------|
| **M0** boots | core BEAM cross-compiles, links, packages to `.3dsx` | ✅ builds |
| **M1** runs Erlang | a compiled `.beam` loads from RomFS and runs | ✅ hardware |
| **M2** interactive | `spawn`/`send`/`receive` + button input | ✅ builds |
| **M3** graphics | citro2d drawing on the top screen (movable square) | ✅ builds |
| **M4** text + analog | citro2d text on the top screen, Circle Pad as input | ✅ builds |
| **M5** Elixir | `exavmlib` is packed and a compiled `.ex` drives the `:ctr` NIFs | ✅ builds |
| **M6** touch | the bottom screen's touch panel reaches Erlang as a point | ✅ builds |
| **M7** sprites | PNG → `tex3ds` → RomFS, and citro2d draws a textured sprite | ✅ builds |

**M1 confirmed on hardware.** `hello` runs on a real 3DS. **M2** initially
crashed with `error:undef` because only the app `.beam` was packed and AtomVM
0.6.6 has no built-in `spawn/1`; the build now **bundles the AtomVM standard
library** (`atomvmlib`: estdlib + eavmlib + alisp), so `spawn/1`, `io:format`,
`lists`, etc. resolve. The stdlib is compiled with the same OTP as the app and
loaded lazily from the pack.

## Layout

```
src/platforms/ctr/          the port (kept out of the pristine submodule)
  src/main.c                libctru init, RomFS app.avm loader, run start/0
  src/lib/sys.c             sys.h contract: single-core, ARM11-tick time, loader
  src/lib/platform_nifs.c   the :ctr module (input, vblank, citro2d shapes,
                            text and sprites)
  src/lib/ctr_convert.c     pure value conversions (key bitmask, colour packing,
                            touch point) and the sprite-sheet handle table
  src/lib/ctr_sys.h         port/NIF registries, EventListener
  src/lib/platform_defaultatoms.c
assets/                     sprite source art + the tex3ds atlas description
apps/hello/hello.erl        M1 smoke test
apps/demo/demo.erl          interactive demo (Circle Pad/D-pad/touch move a
                            labelled sprite; A swaps it; START=quit)
apps/demo_ex/DemoEx.ex      the same demo in Elixir, on the same :ctr NIFs
test/host/                  host unit tests for the pure logic
test/avm/                   the demos' Erlang and Elixir run under AtomVM on
                            the host
tools/build.sh              compile -> pack app.avm -> convert assets -> embed
                            -> build .3dsx -> verify the RomFS payload
tools/toolchain.sh          resolves the pinned erlc and (optional) elixirc
tools/make_assets.py        regenerate the placeholder sprite PNGs
tools/check_romfs.py        assert a staged RomFS file really is in the .3dsx
tools/test_host.sh          run the host unit tests (no devkitPro, no 3DS)
tools/test_avm.sh           run both demos' code under a host AtomVM
third_party/AtomVM          upstream AtomVM (submodule, pinned v0.6.6)
docs/superpowers/specs/     design spec
```

## Requirements

- **devkitPro** with devkitARM, libctru, citro2d/citro3d (`DEVKITPRO` set).
- **erlc from OTP ≤ 27.** AtomVM 0.6.6 cannot read BEAM files from newer OTP.
  Set `ERLC` to an OTP 26/27 `erlc` (e.g. via asdf). Building with a newer OTP
  will pack fine but the modules may fail to load at runtime.
- **elixirc — optional, only for Elixir apps.** Set `ELIXIRC` to an `elixirc`
  that *runs on the OTP `ERLC` pins*: the BEAM format comes from whichever ERTS
  executes the compiler, not from the one Elixir was built against. Elixir
  **1.17.2 built for OTP 26** (asdf's `1.17.2-otp-26`) matches the pinned OTP
  26.2.5 and is what this port is developed against; an Elixir built for OTP 28
  or newer cannot boot on OTP 26 at all. `tools/toolchain.sh` checks this by
  starting the compiler, and falls back to an Erlang-only build with a warning
  rather than producing a pack that only fails on hardware. Don't rely on a bare
  `elixirc` from an asdf shim — it resolves to whatever the global
  `.tool-versions` says.
- **mbedtls@3** on the host (only to build the PackBEAM packing tool):
  `brew install mbedtls@3`.
- Clone with submodules: `git clone --recurse-submodules …` (or
  `git submodule update --init`).

## Build

```sh
export DEVKITPRO=/opt/devkitpro
export ERLC="$HOME/.asdf/installs/erlang/26.2.5/bin/erlc"   # any OTP <= 27
# Optional, for Elixir apps; must run on the OTP above:
export ELIXIRC="$HOME/.asdf/installs/elixir/1.17.2-otp-26/bin/elixirc"

tools/build.sh apps/demo      # interactive graphics/text demo (default)
tools/build.sh apps/demo_ex   # the same demo, written in Elixir
tools/build.sh apps/hello     # M1 hello
```

Output: `build/atomvm_ctr.3dsx`.

## Writing apps

An app is a directory under `apps/` holding `.erl` and/or `.ex` sources. The
first source alphabetically (Erlang before Elixir) is the **start module**, and
its `start/0` is what boots. `.ex` files must be named after the module they
define — `DemoEx.ex` holds `DemoEx` — because that is how the build finds the
compiled `Elixir.DemoEx.beam`; AtomVM's own `exavmlib` sources follow the same
convention.

Erlang apps do not need Elixir. `ELIXIRC` only decides whether `exavmlib` is
packed and whether `.ex` sources can be compiled at all; without it, an Erlang
app builds byte for byte as before, and an app containing `.ex` sources fails
with a message instead of silently dropping them.

Elixir on this VM is AtomVM's `exavmlib`, not the full Elixir standard library:
`Enum`, `Kernel`, `IO`, `List`, `Map`, `MapSet`, `Keyword`, `Process`, `Range`,
`Base`, `Integer`, `Tuple`, the exception structs and the `String.Chars` /
`List.Chars` / `Collectable` / `Enumerable` protocols. Anything outside that set
compiles happily on the host and then raises `error:undef` on the 3DS, so run
`tools/test_avm.sh` — it executes the app's own Elixir against the same
`exavmlib` that gets packed. (Compiling `exavmlib` with a modern `elixirc` also
prints a page of deprecation warnings from those upstream sources; they are
upstream's, and harmless.)

Elixir strings are binaries and `ctr:draw_text/5` folds chardata, so an
interpolated string can be passed to it directly, as can an iolist.

## Run

- **Hardware** (3DS running the Homebrew Launcher):
  `3dslink build/atomvm_ctr.3dsx` (or copy to the SD card's `/3ds/`).
  Output prints to the bottom screen.
- **Emulator**: open `build/atomvm_ctr.3dsx` in the **Azahar** desktop app
  (a maintained Citra fork). A copy is vendored under `tools/emu/`.

## How it works

1. `tools/build.sh` compiles the app's `.erl` with host `erlc` and its `.ex`
   with host `elixirc`, builds the AtomVM standard library (`atomvmlib.avm` —
   estdlib + eavmlib + alisp, plus `exavmlib` when Elixir is available), then
   packs the app `.beam`s **plus** `atomvmlib.avm` into `app.avm` (PackBEAM
   format) with the start module flagged. Standard-library modules load lazily
   on first call.
2. `app.avm` is embedded as a **RomFS** asset in the `.3dsx`.
3. On boot, `main.c` inits libctru (gfx + bottom-screen console + RomFS), reads
   `romfs:/app.avm` into RAM, and runs the start module's `start/0` via
   `context_execute_loop`.
4. Elixir/Erlang reaches the hardware through the `:ctr` NIFs:
   - input: `ctr:main_loop/0`, `ctr:scan_input/0`, `ctr:keys_down/0`,
     `ctr:keys_held/0` (the full 32-bit bitmask from `3ds/services/hid.h`,
     `KEY_CPAD_*` included), `ctr:circle_pad/0` (`{DX, DY}`, roughly -156..156
     per axis, DY positive **upwards**), `ctr:touch/0` (`{X, Y} | none`, in the
     bottom screen's 320x240 space). All of them read the state latched by
     the last `ctr:scan_input/0`.
   - graphics (citro2d, top screen): `ctr:frame_begin/1` (clear to `0xRRGGBB`),
     `ctr:draw_rect/5` (x,y,w,h,rgb), `ctr:draw_circle/4` (x,y,r,rgb),
     `ctr:draw_text/5` (x,y,scale,rgb,iodata — scale 1.0 is the system font's
     native 30px), `ctr:frame_end/0` (present, waits for vblank).
   - sprites: `ctr:load_spritesheet/1` (`{ok, Sheet} | {error, enoent | emfile}`),
     `ctr:sheet_count/1`, `ctr:draw_sprite/4` (sheet, index, x, y — top-left
     corner), `ctr:free_spritesheet/1`. See **Sprites** below.
   - `ctr:wait_vblank/0` for text-only apps; console output uses `io:format`.

   `keys_down/0` and `keys_held/0` no longer mask to `0xFFFF`, so `KEY_CPAD_*`
   (bits 28-31) reach Erlang; the value is boxed when it exceeds AtomVM's
   immediate-integer range. The `ctr:draw_text/5` glyph buffer is allocated once
   and cleared by `frame_begin/1`, so text can be redrawn every frame.

   `ctr:touch/0` decides "is a finger down" from `KEY_TOUCH` alone, never from
   the coordinates: libctru copies the touch position out of HID shared memory
   whether or not the screen is being touched, so a released screen keeps
   reporting the last point — and `(0, 0)` is the top-left corner, a legitimate
   touch. Note that the panel is on the **bottom** screen, which is also where
   the console prints, so an app that wants to see its own touch readout should
   draw it on the top screen with `ctr:draw_text/5`; `apps/demo` does exactly
   that.

## Sprites

```erlang
{ok, Sheet} = ctr:load_spritesheet("romfs:/sprites.t3x"),
ctr:frame_begin(16#101828),
ctr:draw_sprite(Sheet, 0, X, Y),      % top-left corner, per frame
ctr:frame_end(),
ctr:free_spritesheet(Sheet).
```

Art lives in `assets/` as PNGs plus a `tex3ds` atlas description; `tools/build.sh`
step 4 converts it to `src/platforms/ctr/romfs/sprites.t3x`, which ships in the
`.3dsx` alongside `app.avm`. See `assets/README.md` for the `.t3s` format and
its lack of a comment syntax.

`Sheet` is an **opaque integer handle, not a pointer.** This is the first `:ctr`
call that hands Erlang something with a lifetime, and Erlang is an untyped
caller: any integer it passes back is arbitrary input as far as C is concerned.
Handing out the `C2D_SpriteSheet` pointer would turn a stale or invented handle
into a use-after-free — on hardware, silently. So sheets live in a fixed table
in the platform layer and the handle encodes `(generation << 4) | slot`:

- **A freed handle is dead immediately.** `free_spritesheet/1` clears the slot,
  so every copy Erlang still holds stops resolving.
- **A reused slot does not revive it.** The generation counter is what makes a
  stale handle distinguishable from a live one at the same slot; without it,
  free-then-load would silently resolve the old handle to a *different* sheet.
- **A bad handle or an out-of-range index raises `badarg`**, never a
  dereference. `C2D_SpriteSheetGetImage` does no range checking of its own, so
  the table's bounds check is the only one there is.
- **Dropping a handle without freeing it leaks a slot,** not memory without
  limit: there are `CTR_SHEET_SLOTS` (8) of them, a ninth load returns
  `{error, emfile}`, and everything still held is freed at shutdown.

The whole validity decision is integer arithmetic in `ctr_convert.c` with no
libctru in it, so it is unit-tested on the build machine — which matters more
here than anywhere else in the port, because a lifetime bug is exactly the class
of failure that a build cannot catch and no one can watch a 3DS screen for.

## Tests

```sh
tools/test_host.sh          # pure C conversions, sprite handles, movement maths
tools/test_avm.sh           # both demos' code under a real AtomVM (generic_unix)
tools/make_assets.py --check  # the committed PNGs still match their generator
```

Both run on the host, so they gate every change. `test_avm.sh` executes the apps'
own code on upstream AtomVM's Unix platform — no `:ctr` NIFs and 64-bit rather
than 32-bit terms, so it proves the language and standard-library features the
apps rely on (`band` over a mask too wide for an immediate integer,
`io_lib:format`, list comprehensions, float literals) rather than anything about
the 3DS. Its Elixir half runs `apps/demo_ex`'s compiled `.beam` against the same
`exavmlib` the build packs, which is the only cheap way to catch an Elixir call
that exists on the host but not in AtomVM's subset — that failure is an
`error:undef` at runtime, exactly the bug that bit M2. It is skipped when
`elixirc` is absent.

Neither can prove a pixel reaches a screen. That needs `3dslink` to real
hardware; Azahar is GUI-only and cannot be driven headlessly.

## License and attribution

Licensed under **Apache-2.0 OR LGPL-2.1-or-later**, the same dual license as
AtomVM. Full texts: [`LICENSE`](LICENSE) (Apache-2.0) and
[`LICENSES/`](LICENSES) (both).

The `ctr` platform is a **derivative work of AtomVM**, adapted from its rp2040
(Raspberry Pi Pico) port — Copyright 2022–2023 Paul Guyot and the AtomVM
contributors. Per-file `Copyright` headers record which upstream file each one
derives from. `third_party/AtomVM` is upstream AtomVM, unmodified, under its own
license.

The 3DS is Nintendo hardware; this project contains no Nintendo code or assets.
It builds against [devkitPro](https://devkitpro.org/)'s devkitARM, libctru, and
citro2d/citro3d, which carry their own licenses and are not redistributed here.
"Nintendo 3DS" and "CTR" are used descriptively to identify the target platform.
