#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Build the AtomVM 3DS (ctr) homebrew: compile the app, bundle it with the
# AtomVM standard library (atomvmlib), embed in RomFS, and produce
# atomvm_ctr.3dsx.
#
# Usage:  tools/build.sh [app_dir]
#   app_dir  directory holding the app's .erl and/or .ex sources
#            (default: apps/demo)
#
# Requires: devkitPro (DEVKITPRO set), an OTP 26/27 erlc (ERLC), and mbedtls@3
# on the host (for PackBEAM). An elixirc on the same OTP is optional and adds
# Elixir support; without it, Erlang apps build exactly as before. See
# README.md.

set -euo pipefail
shopt -s nullglob

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ATOMVM="$ROOT/third_party/AtomVM"
APP_DIR="${1:-$ROOT/apps/demo}"
BUILD="$ROOT/build"
HOST_BUILD="$BUILD/host"
CTR_BUILD="$BUILD/ctr"
ROMFS="$ROOT/src/platforms/ctr/romfs"

: "${DEVKITPRO:?set DEVKITPRO (e.g. /opt/devkitpro)}"

# Resolves and pins the host compilers (erlc, and elixirc when it is usable),
# putting both on PATH -- the AtomVM lib build finds them by bare name.
. "$ROOT/tools/toolchain.sh"
MBEDTLS3="$(brew --prefix mbedtls@3 2>/dev/null || echo /opt/homebrew/opt/mbedtls@3)"

# With Elixir enabled, libs/CMakeLists.txt also builds exavmlib and packs it
# into atomvmlib.avm, which is what makes Elixir modules resolvable on device.
echo ">> [1/5] Build host PackBEAM + AtomVM standard library (atomvmlib), OTP-pinned, Elixir=$ELIXIR_ENABLED"
cmake -S "$ATOMVM" -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$MBEDTLS3" \
    -DCMAKE_DISABLE_FIND_PACKAGE_Elixir="$ELIXIR_DISABLE_FLAG" >/dev/null
cmake --build "$HOST_BUILD" --target PackBEAM atomvmlib -j4 >/dev/null
PACKBEAM="$HOST_BUILD/tools/packbeam/PackBEAM"
ATOMVMLIB="$HOST_BUILD/libs/atomvmlib.avm"
[ -f "$ATOMVMLIB" ] || { echo "atomvmlib.avm not built"; exit 1; }

echo ">> [2/5] Compile app (.erl/.ex -> .beam)"
BEAM_OUT="$BUILD/beam"
rm -rf "$BEAM_OUT"; mkdir -p "$BEAM_OUT"
ERL_SRCS=("$APP_DIR"/*.erl)
EX_SRCS=("$APP_DIR"/*.ex)
if [ ${#ERL_SRCS[@]} -eq 0 ] && [ ${#EX_SRCS[@]} -eq 0 ]; then
    echo "no .erl or .ex sources in $APP_DIR"; exit 1
fi
if [ ${#EX_SRCS[@]} -gt 0 ] && [ "$ELIXIR_ENABLED" -eq 0 ]; then
    echo "$APP_DIR has Elixir sources but no usable elixirc -- see the warning above."
    exit 1
fi

if [ ${#ERL_SRCS[@]} -gt 0 ]; then
    "$ERLC" -o "$BEAM_OUT" "${ERL_SRCS[@]}"
fi
if [ ${#EX_SRCS[@]} -gt 0 ]; then
    # Same flags AtomVM compiles exavmlib with: no docs or debug chunks to pack.
    "$ELIXIRC_BIN" --no-docs --no-debug-info --ignore-module-conflict \
        -o "$BEAM_OUT" "${EX_SRCS[@]}"
fi

# The first source (alphabetically, Erlang first) is the start module; PackBEAM
# flags it and main.c calls its start/0. An Elixir file must therefore be named
# after the module it defines -- DemoEx.ex holds DemoEx -- which is the same
# convention AtomVM's own exavmlib sources follow.
if [ ${#ERL_SRCS[@]} -gt 0 ]; then
    START_BEAM="$BEAM_OUT/$(basename "${ERL_SRCS[0]%.erl}").beam"
else
    START_BEAM="$BEAM_OUT/Elixir.$(basename "${EX_SRCS[0]%.ex}").beam"
fi
[ -f "$START_BEAM" ] || {
    echo "no start module: expected $(basename "$START_BEAM"); name the source file after its module"
    exit 1
}

echo ">> [3/5] Pack app.avm (app + atomvmlib for spawn/1, io, lists, ...)"
OTHER_BEAMS=$(ls "$BEAM_OUT"/*.beam | grep -vxF "$START_BEAM" || true)
# PackBEAM merges .beam and .avm inputs; the standard library is loaded lazily.
"$PACKBEAM" "$ROMFS/app.avm" "$START_BEAM" $OTHER_BEAMS "$ATOMVMLIB"
"$PACKBEAM" -l "$ROMFS/app.avm" | head -1

echo ">> [4/5] Configure + build ctr .3dsx"
cmake -S "$ROOT/src/platforms/ctr" -B "$CTR_BUILD" \
    -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/3DS.cmake" \
    -DCMAKE_BUILD_TYPE=Release >/dev/null
# ctr_create_3dsx tracks only the ELF/SMDH, so force-regen to pick up romfs.
rm -f "$CTR_BUILD/src/atomvm_ctr.3dsx"
cmake --build "$CTR_BUILD" -j4 >/dev/null

echo ">> [5/5] Done"
cp "$CTR_BUILD/src/atomvm_ctr.3dsx" "$BUILD/atomvm_ctr.3dsx"
ls -la "$BUILD/atomvm_ctr.3dsx"
echo "Run on hardware:  3dslink $BUILD/atomvm_ctr.3dsx"
echo "Run in emulator:  open the .3dsx in Azahar (GUI)."
