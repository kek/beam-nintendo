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
#   app_dir  directory holding the .erl app (default: apps/demo)
#
# Requires: devkitPro (DEVKITPRO set), an OTP 26/27 erlc (ERLC), and mbedtls@3
# on the host (for PackBEAM). See README.md.

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ATOMVM="$ROOT/third_party/AtomVM"
APP_DIR="${1:-$ROOT/apps/demo}"
BUILD="$ROOT/build"
HOST_BUILD="$BUILD/host"
CTR_BUILD="$BUILD/ctr"
ROMFS="$ROOT/src/platforms/ctr/romfs"

: "${DEVKITPRO:?set DEVKITPRO (e.g. /opt/devkitpro)}"

# erlc: MUST be OTP <= 27 (AtomVM 0.6.6 cannot read newer BEAM files). The same
# OTP is used to compile the app and the bundled standard library.
ERLC="${ERLC:-erlc}"
ERLC_BIN="$(command -v "$ERLC")"
# Put this OTP's bin first so the AtomVM lib build (erlc/escript) uses it too.
export PATH="$(cd "$(dirname "$ERLC_BIN")" && pwd):$PATH"
MBEDTLS3="$(brew --prefix mbedtls@3 2>/dev/null || echo /opt/homebrew/opt/mbedtls@3)"

echo ">> [1/5] Build host PackBEAM + AtomVM standard library (atomvmlib), OTP-pinned, no Elixir"
cmake -S "$ATOMVM" -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$MBEDTLS3" \
    -DCMAKE_DISABLE_FIND_PACKAGE_Elixir=TRUE >/dev/null
cmake --build "$HOST_BUILD" --target PackBEAM atomvmlib -j4 >/dev/null
PACKBEAM="$HOST_BUILD/tools/packbeam/PackBEAM"
ATOMVMLIB="$HOST_BUILD/libs/atomvmlib.avm"
[ -f "$ATOMVMLIB" ] || { echo "atomvmlib.avm not built"; exit 1; }

echo ">> [2/5] Compile app (.erl -> .beam)"
BEAM_OUT="$BUILD/beam"
rm -rf "$BEAM_OUT"; mkdir -p "$BEAM_OUT"
# The first .erl (alphabetically) is the start module; PackBEAM flags it.
START_SRC="$(ls "$APP_DIR"/*.erl | head -1)"
"$ERLC" -o "$BEAM_OUT" "$APP_DIR"/*.erl

echo ">> [3/5] Pack app.avm (app + atomvmlib for spawn/1, io, lists, ...)"
START_BEAM="$BEAM_OUT/$(basename "${START_SRC%.erl}").beam"
OTHER_BEAMS=$(ls "$BEAM_OUT"/*.beam | grep -v "^$START_BEAM$" || true)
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
