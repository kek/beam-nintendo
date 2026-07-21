#!/usr/bin/env bash
#
# Build the AtomVM 3DS (ctr) homebrew: compile the demo, pack it into app.avm,
# embed it in RomFS, and produce atomvm_ctr.3dsx.
#
# Usage:  tools/build.sh [app_dir]
#   app_dir  directory holding the .erl demo (default: apps/demo)
#
# Requires: devkitPro (DEVKITPRO set), an OTP 26/27 erlc, and mbedtls@3 on the
# host (for the PackBEAM tool). See README.md.

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ATOMVM="$ROOT/third_party/AtomVM"
APP_DIR="${1:-$ROOT/apps/demo}"
BUILD="$ROOT/build"
HOST_BUILD="$BUILD/host"
CTR_BUILD="$BUILD/ctr"
ROMFS="$ROOT/src/platforms/ctr/romfs"

: "${DEVKITPRO:?set DEVKITPRO (e.g. /opt/devkitpro)}"

# erlc: prefer OTP <= 27 (AtomVM 0.6.6 does not read newer BEAM files).
ERLC="${ERLC:-erlc}"
MBEDTLS3="$(brew --prefix mbedtls@3 2>/dev/null || echo /opt/homebrew/opt/mbedtls@3)"

echo ">> [1/5] Build host PackBEAM tool"
cmake -S "$ATOMVM" -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$MBEDTLS3" >/dev/null
cmake --build "$HOST_BUILD" --target PackBEAM -j4 >/dev/null
PACKBEAM="$HOST_BUILD/tools/packbeam/PackBEAM"

echo ">> [2/5] Compile demo (.erl -> .beam) with $($ERLC -version 2>&1 | head -1 || echo erlc)"
BEAM_OUT="$BUILD/beam"
mkdir -p "$BEAM_OUT"
# Compile the start module first so PackBEAM flags it as the entry point.
START_SRC="$(ls "$APP_DIR"/*.erl | head -1)"
"$ERLC" -o "$BEAM_OUT" "$APP_DIR"/*.erl

echo ">> [3/5] Pack app.avm"
START_BEAM="$BEAM_OUT/$(basename "${START_SRC%.erl}").beam"
OTHER_BEAMS=$(ls "$BEAM_OUT"/*.beam | grep -v "$START_BEAM" || true)
"$PACKBEAM" "$ROMFS/app.avm" "$START_BEAM" $OTHER_BEAMS
"$PACKBEAM" -l "$ROMFS/app.avm"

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
