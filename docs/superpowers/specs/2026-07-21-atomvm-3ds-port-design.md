# AtomVM on the Nintendo 3DS — Design

Date: 2026-07-21
Status: Draft for review
Repo: `~/src/beam-nintendo`

## Goal

Run real compiled Elixir/Erlang (`.beam`) on a Nintendo 3DS by porting
[AtomVM](https://github.com/atomvm/AtomVM) — a small, complete BEAM implementation
built for microcontrollers — to the 3DS as a new platform, `ctr`.

Success milestone (agreed): an **interactive demo** — an Elixir/Erlang program
using `spawn`/`send`/`receive` and reading the 3DS buttons drives something on
screen.

Non-goals (YAGNI for now): full OTP, SMP/multicore scheduling, networking/sockets,
crypto/SSL, filesystem persistence, upstreaming the port. These are deliberately
out of the first spec; the design leaves room for them but does not build them.

## Why AtomVM (not upstream OTP)

Cross-compiling upstream ERTS to ARM11/Horizon is a weeks-to-months effort with a
real risk of an unfixable wall (it wants pthreads, mmap, `select`, dlopen, a POSIX
fs). AtomVM is a from-scratch BEAM designed for constrained targets (ESP32, STM32,
RP2040, generic Unix, WASM). It already has a clean platform seam, so a new port is
days-to-weeks and genuinely runs `.beam` files. The **rp2 (Raspberry Pi Pico) port
is our template** — it is the closest analog to a no-full-OS target.

## Ground truth (verified 2026-07-21)

- devkitPro toolchain present: `devkitARM`, `libctru`, `libcitro2d`, `libcitro3d`,
  `3dsxtool`, `3dslink`. `DEVKITPRO=/opt/devkitpro`.
- CMake cross-toolchain file present: `/opt/devkitpro/cmake/3DS.cmake` — AtomVM's
  own CMake can target the 3DS the same way rp2/stm32 do.
- libctru provides `console.h` (text to a screen) and `services/hid.h` (buttons).
- Host has Erlang + Elixir via asdf — enough to compile `.beam` and build AtomVM's
  host tools (PackBEAM).
- A working reference project, `~/src/3ds-hello`, already produces `.3dsx` via a
  devkitARM Makefile with romfs + citro2d + `3dslink` deploy.
- No 3DS emulator installed → we install one (Azahar) for autonomous validation;
  real hardware via `3dslink` remains the ultimate target.

## Architecture

Layered exactly like AtomVM's rp2 port:

```
Elixir/Erlang source ──erlc/elixirc──▶ .beam ──PackBEAM(host)──▶ app.avm
                                                                    │ (embedded as RomFS asset)
┌──────────────────────────── 3DS (.3dsx) ───────────────────────────────┐
│  main.c  ── make GlobalContext → load app.avm from RomFS → run          │
│                                                                          │
│  platform ctr layer (src/platforms/ctr/):                               │
│    sys.c            time, monotonic time, poll/tick loop (single core)  │
│    smp stubs        AVM_DISABLE_SMP — one scheduler, no pthreads         │
│    platform_atomic  GCC __atomic builtins                               │
│    platform_nifs.c  the :ctr NIF module (console, buttons, draw)        │
│                                                                          │
│  libAtomVM (core, portable, cross-compiled UNCHANGED):                  │
│    bytecode loader · scheduler · GC · terms/heap · pattern match        │
│                                                                          │
│  libctru / citro2d  (Horizon OS services: video, input, timing)         │
└──────────────────────────────────────────────────────────────────────────┘
```

### Components and their contracts

1. **`libAtomVM` core** — vendored from upstream AtomVM, cross-compiled unchanged.
   Depends only on the `sys.h` platform interface + libc (newlib via devkitARM).
   We do not modify it; if we must, we document the diff for a future upstream PR.

2. **`ctr` platform lib** (`src/platforms/ctr/lib/`) — implements the `sys.h`
   contract. What it must provide (from `sys.h` / rp2's `sys.c`):
   - `sys_init_platform` / `sys_free_platform` — init libctru services (gfx, hid,
     console, romfs), teardown on exit.
   - `sys_monotonic_time_*` / `sys_time` — from `svcGetSystemTick` /
     `osGetTime`; the scheduler's notion of time.
   - `sys_poll_events(glb, timeout_ms)` — the single-core wait/tick. For M0–M2
     this can block up to `timeout_ms` yielding to Horizon (`svcSleepThread`)
     and pumping one `hidScanInput()`; no `select`/socket event sources.
   - `sys_register_select_event` / listeners — no-op stubs initially (no sockets).
   - `sys_open_avm_from_file` — `fopen("romfs:/app.avm")` → `fread` into a heap
     buffer (no mmap needed). Also support an in-flash/embedded pack if simpler.
   - SMP: build with `AVM_DISABLE_SMP`; provide `platform_smp.h`/`smp.c` stubs.

3. **`main.c`** — mirrors rp2: `globalcontext_new()` →
   `nif_collection_init_all()` → load `app.avm` (RomFS) → find start module →
   `module_new_from_iff_binary` → `globalcontext_run`. Banner + errors to the
   bottom-screen console.

4. **`:ctr` NIFs** (`platform_nifs.c`) — the I/O bridge that makes the demo
   reachable from Elixir. Minimal set for M1/M2:
   - `:ctr.print(iodata)` — write to bottom-screen console.
   - `:ctr.keys_down()` / `:ctr.keys_held()` — return an atom list of pressed
     buttons (`:a`, `:b`, `:up`, `:start`, …) from `hidKeysDown/Held`.
   - `:ctr.frame()` — advance one frame / vsync (so an Erlang loop paces itself).
   - Demo drawing: start with console-text output; add citro2d sprite draw NIFs
     only if M2 needs graphics beyond text.

5. **Host tooling** — build AtomVM's `PackBEAM` on host (Unix build) to turn
   `.beam` into `app.avm`. A small `Makefile`/script wraps: `elixirc/erlc` →
   `PackBEAM` → drop `app.avm` into the romfs dir → CMake build.

### Build system

AtomVM's **own CMake**, invoked with
`-DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/3DS.cmake`, plus a new
`src/platforms/ctr/` dir modeled on `src/platforms/rp2/`. CMake generates
AtomVM's codegen headers (version, defaultatoms) for us. A post-build step wraps
the ELF into `.3dsx` (`3dsxtool` / `-specs=3dsx.specs`, as 3ds-hello does).
Host tools (PackBEAM) are built in a separate host CMake build, not cross-compiled.

Repo layout:
```
~/src/beam-nintendo/
  third_party/AtomVM/        # vendored upstream (submodule or pinned copy)
  src/platforms/ctr/         # our port: main.c, lib/{sys.c,smp,atomic,nifs}
  apps/demo/                 # Demo.ex + build glue → app.avm
  romfs/                     # app.avm lands here for embedding
  cmake/                     # 3ds wrapper / 3dsx packaging
  docs/superpowers/specs/    # this doc + plan
  README.md
```
(Exact placement of `ctr` — inside vendored tree vs. an out-of-tree platform dir
that `add_subdirectory`s the core — is a plan-level detail; both are viable.)

### AVM pack loading

RomFS is the 3DS-native analog of rp2/stm32's fixed flash addresses: embed
`app.avm` as a romfs asset, `fopen("romfs:/app.avm")`, `fread` into a malloc'd
buffer, hand to `avmpack`. Simple, uses the proven 3ds-hello romfs path, no mmap.

### Error handling

- Boot/service init failures, missing/invalid `app.avm`, and missing start module
  print a clear message to the bottom-screen console and hold (so the user can
  read it) before exit, mirroring rp2's `AVM_ABORT` pattern.
- VM crashes (uncaught Erlang error) print the reason/stacktrace to console.
- Out-of-memory on the (limited) 3DS heap surfaces as an AtomVM OOM, reported to
  console rather than a silent hang.

### Testing / validation

- **Emulator (Azahar)** installed for autonomous, screenshot-based validation of
  M0–M2 in background jobs. Load the `.3dsx` (or a `.cia`/`.elf` as the emulator
  accepts), capture the bottom screen, assert expected text/state.
- **Hardware** via `3dslink app.3dsx` to a 3DS running Homebrew Launcher is the
  ultimate truth; used to confirm milestones the emulator can't fully model
  (real HID timing, performance).
- **Host unit tests** for pure helpers (e.g. button-bitmask → atom-list mapping)
  where practical, compiled for host.

## Milestone ladder

- **M0 — Boots.** `ctr` platform compiles to `.3dsx`; AtomVM banner + "no app"
  message render on the bottom screen; clean exit. Proves toolchain + core VM +
  console bridge.
- **M1 — Runs Elixir/Erlang.** A host-compiled `hello.beam`/`.avm` loads from
  RomFS and prints from Elixir/Erlang via `:ctr.print`. Proves loader +
  interpreter + I/O NIF end to end.
- **M2 — Interactive (success bar).** A Demo module `spawn`s processes that
  `send`/`receive`, reads buttons via `:ctr.keys_down`, and updates on-screen
  state each frame (e.g. a counter/mover reacting to D-pad + A/B). Proves
  scheduler + concurrency + input on real BEAM semantics.

Each milestone is validated on the emulator (and, where you can, on hardware)
before moving up.

## Risks & open questions (to resolve in the plan)

- **CMake vs cross toolchain friction**: host-tool vs cross-target separation,
  and compiler-feature detection under devkitARM. Mitigation: follow rp2/stm32
  patterns; fall back to a devkitARM Makefile for the device build if CMake
  fights the toolchain (core stays the same C either way).
- **newlib gaps**: AtomVM core may touch libc/POSIX bits Horizon/newlib handle
  differently (time, `fopen` semantics under romfs, `malloc` arena size). Surface
  early at M0.
- **Emulator fidelity for `.3dsx`**: confirm Azahar can boot homebrew `.3dsx`
  (or that we produce a loadable format); if not, lean harder on hardware.
- **Heap/memory sizing** on Old vs New 3DS (128 vs 256 MB app memory) — pick
  conservative AtomVM heap defaults.
