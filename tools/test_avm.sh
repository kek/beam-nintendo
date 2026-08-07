#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Run the demo's Erlang under a real AtomVM 0.6.6 on the host, using upstream's
# generic_unix platform. No 3DS and no :ctr NIFs, so this proves nothing about
# the screen -- what it proves is that the language and standard-library features
# the app depends on exist in this AtomVM and behave as expected (band against a
# mask too large for an immediate integer, io_lib:format/2, list comprehensions,
# float literals). The cross-compiler cannot check any of that.
#
# Requires the same host toolchain as tools/build.sh step 1: an OTP <= 27 erlc
# (ERLC) and mbedtls@3.
#
# Usage:  tools/test_avm.sh

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ATOMVM="$ROOT/third_party/AtomVM"
HOST_BUILD="$ROOT/build/host"
OUT="$ROOT/build/avm-test"

ERLC="${ERLC:-erlc}"
ERLC_BIN="$(command -v "$ERLC")"
export PATH="$(cd "$(dirname "$ERLC_BIN")" && pwd):$PATH"
MBEDTLS3="$(brew --prefix mbedtls@3 2>/dev/null || echo /opt/homebrew/opt/mbedtls@3)"

echo ">> [1/3] Build the host AtomVM, PackBEAM and atomvmlib"
cmake -S "$ATOMVM" -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$MBEDTLS3" \
    -DCMAKE_DISABLE_FIND_PACKAGE_Elixir=TRUE >/dev/null
cmake --build "$HOST_BUILD" --target AtomVM PackBEAM atomvmlib -j4 >/dev/null

AVM="$HOST_BUILD/src/AtomVM"
PACKBEAM="$HOST_BUILD/tools/packbeam/PackBEAM"
ATOMVMLIB="$HOST_BUILD/libs/atomvmlib.avm"

echo ">> [2/3] Compile and pack the smoke test"
rm -rf "$OUT"; mkdir -p "$OUT"
# -DTEST exposes the demo's pure helpers so the smoke test can call them.
"$ERLC" -DTEST -o "$OUT" "$ROOT/apps/demo/demo.erl"
"$ERLC" -o "$OUT" "$ROOT/test/avm/avm_smoke.erl"
"$PACKBEAM" "$OUT/smoke.avm" "$OUT/avm_smoke.beam" "$OUT/demo.beam" "$ATOMVMLIB"

echo ">> [3/3] Run under AtomVM"
# Assert on the module's own verdict, not only on the exit status.
if "$AVM" "$OUT/smoke.avm" | tee "$OUT/smoke.out" && grep -q "^AVM-OK" "$OUT/smoke.out"; then
    echo "AtomVM smoke test passed"
else
    echo "AtomVM smoke test FAILED"
    exit 1
fi
