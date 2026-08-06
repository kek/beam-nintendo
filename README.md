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
  src/lib/platform_nifs.c   the :ctr module (input, vblank, citro2d shapes+text)
  src/lib/ctr_convert.c     pure value conversions (key bitmask, colour packing)
  src/lib/ctr_sys.h         port/NIF registries, EventListener
  src/lib/platform_defaultatoms.c
apps/hello/hello.erl        M1 smoke test
apps/demo/demo.erl          interactive demo (Circle Pad/D-pad move a labelled
                            square; START=quit)
test/host/                  host unit tests for the pure logic
test/avm/                   the demo's Erlang run under AtomVM on the host
tools/build.sh              compile -> pack app.avm -> embed -> build .3dsx
tools/test_host.sh          run the host unit tests (no devkitPro, no 3DS)
tools/test_avm.sh           run the demo's Erlang under a host AtomVM
third_party/AtomVM          upstream AtomVM (submodule, pinned v0.6.6)
docs/superpowers/specs/     design spec
```

## Requirements

- **devkitPro** with devkitARM, libctru, citro2d/citro3d (`DEVKITPRO` set).
- **erlc from OTP ≤ 27.** AtomVM 0.6.6 cannot read BEAM files from newer OTP.
  Set `ERLC` to an OTP 26/27 `erlc` (e.g. via asdf). Building with a newer OTP
  will pack fine but the modules may fail to load at runtime.
- **mbedtls@3** on the host (only to build the PackBEAM packing tool):
  `brew install mbedtls@3`.
- Clone with submodules: `git clone --recurse-submodules …` (or
  `git submodule update --init`).

## Build

```sh
export DEVKITPRO=/opt/devkitpro
export ERLC="$HOME/.asdf/installs/erlang/26.2.5/bin/erlc"   # any OTP <= 27

tools/build.sh apps/demo      # interactive graphics/text demo (default)
# or
tools/build.sh apps/hello     # M1 hello
```

Output: `build/atomvm_ctr.3dsx`.

## Run

- **Hardware** (3DS running the Homebrew Launcher):
  `3dslink build/atomvm_ctr.3dsx` (or copy to the SD card's `/3ds/`).
  Output prints to the bottom screen.
- **Emulator**: open `build/atomvm_ctr.3dsx` in the **Azahar** desktop app
  (a maintained Citra fork). A copy is vendored under `tools/emu/`.

## How it works

1. `tools/build.sh` compiles the app's `.erl` with host `erlc`, builds the
   AtomVM standard library (`atomvmlib.avm`, Elixir disabled), then packs the
   app `.beam`s **plus** `atomvmlib.avm` into `app.avm` (PackBEAM format) with
   the start module flagged. Standard-library modules load lazily on first call.
2. `app.avm` is embedded as a **RomFS** asset in the `.3dsx`.
3. On boot, `main.c` inits libctru (gfx + bottom-screen console + RomFS), reads
   `romfs:/app.avm` into RAM, and runs the start module's `start/0` via
   `context_execute_loop`.
4. Elixir/Erlang reaches the hardware through the `:ctr` NIFs:
   - input: `ctr:main_loop/0`, `ctr:scan_input/0`, `ctr:keys_down/0`,
     `ctr:keys_held/0` (the full 32-bit bitmask from `3ds/services/hid.h`,
     `KEY_CPAD_*` included), `ctr:circle_pad/0` (`{DX, DY}`, roughly -156..156
     per axis, DY positive **upwards**). All of them read the state latched by
     the last `ctr:scan_input/0`.
   - graphics (citro2d, top screen): `ctr:frame_begin/1` (clear to `0xRRGGBB`),
     `ctr:draw_rect/5` (x,y,w,h,rgb), `ctr:draw_circle/4` (x,y,r,rgb),
     `ctr:draw_text/5` (x,y,scale,rgb,iodata — scale 1.0 is the system font's
     native 30px), `ctr:frame_end/0` (present, waits for vblank).
   - `ctr:wait_vblank/0` for text-only apps; console output uses `io:format`.

   `keys_down/0` and `keys_held/0` no longer mask to `0xFFFF`, so `KEY_CPAD_*`
   (bits 28-31) reach Erlang; the value is boxed when it exceeds AtomVM's
   immediate-integer range. The `ctr:draw_text/5` glyph buffer is allocated once
   and cleared by `frame_begin/1`, so text can be redrawn every frame.

## Tests

```sh
tools/test_host.sh     # pure C conversions + the demo's movement maths
tools/test_avm.sh      # the demo's Erlang under a real AtomVM (generic_unix)
```

Both run on the host, so they gate every change. `test_avm.sh` executes the app's
Erlang on upstream AtomVM's Unix platform — no `:ctr` NIFs and 64-bit rather than
32-bit terms, so it proves the language and standard-library features the app
relies on (`band` over a mask too wide for an immediate integer, `io_lib:format`,
list comprehensions, float literals) rather than anything about the 3DS.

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
