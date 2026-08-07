#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Run the demo's Erlang -- and, when Elixir is available, the Elixir demo's
# Elixir -- under a real AtomVM 0.6.6 on the host, using upstream's generic_unix
# platform. No 3DS and no :ctr NIFs, so this proves nothing about the screen;
# what it proves is that the language and standard-library features the apps
# depend on exist in this AtomVM and behave as expected (band against a mask too
# large for an immediate integer, io_lib:format/2, list comprehensions, float
# literals, and for Elixir the exavmlib modules a compiled .ex actually calls).
# The cross-compiler cannot check any of that, and a module that packs but does
# not resolve fails only at runtime.
#
# Requires the same host toolchain as tools/build.sh step 1: an OTP <= 27 erlc
# (ERLC) and mbedtls@3. The Elixir half is skipped when elixirc is absent.
#
# Usage:  tools/test_avm.sh

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ATOMVM="$ROOT/third_party/AtomVM"
HOST_BUILD="$ROOT/build/host"
OUT="$ROOT/build/avm-test"

. "$ROOT/tools/toolchain.sh"
MBEDTLS3="$(brew --prefix mbedtls@3 2>/dev/null || echo /opt/homebrew/opt/mbedtls@3)"

echo ">> [1/4] Build the host AtomVM, PackBEAM and atomvmlib (Elixir=$ELIXIR_ENABLED)"
cmake -S "$ATOMVM" -B "$HOST_BUILD" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$MBEDTLS3" \
    -DCMAKE_DISABLE_FIND_PACKAGE_Elixir="$ELIXIR_DISABLE_FLAG" >/dev/null
cmake --build "$HOST_BUILD" --target AtomVM PackBEAM atomvmlib -j4 >/dev/null

AVM="$HOST_BUILD/src/AtomVM"
PACKBEAM="$HOST_BUILD/tools/packbeam/PackBEAM"
ATOMVMLIB="$HOST_BUILD/libs/atomvmlib.avm"

echo ">> [2/4] Compile and pack the smoke test"
rm -rf "$OUT"; mkdir -p "$OUT"
# -DTEST exposes the demo's pure helpers so the smoke test can call them.
"$ERLC" -DTEST -o "$OUT" "$ROOT/apps/demo/demo.erl"
"$ERLC" -o "$OUT" "$ROOT/test/avm/avm_smoke.erl"
"$PACKBEAM" "$OUT/smoke.avm" "$OUT/avm_smoke.beam" "$OUT/demo.beam" "$ATOMVMLIB"

echo ">> [3/4] Run under AtomVM"
# Assert on the module's own verdict, not only on the exit status.
if "$AVM" "$OUT/smoke.avm" | tee "$OUT/smoke.out" && grep -q "^AVM-OK" "$OUT/smoke.out"; then
    echo "AtomVM smoke test passed"
else
    echo "AtomVM smoke test FAILED"
    exit 1
fi

if [ "$ELIXIR_ENABLED" -eq 0 ]; then
    echo ">> [4/4] Elixir smoke test SKIPPED (no usable elixirc)"
    exit 0
fi

echo ">> [4/4] Compile, pack and run the Elixir smoke test"
# Both modules go through the same elixirc as the device build, and run against
# the exavmlib packed into this atomvmlib -- so an Elixir function that exists
# on the host but not in AtomVM's subset shows up here as undef, not on a 3DS.
"$ELIXIRC_BIN" --no-docs --no-debug-info --ignore-module-conflict -o "$OUT" \
    "$ROOT/apps/demo_ex/DemoEx.ex" "$ROOT/test/avm/ExSmoke.ex"
"$PACKBEAM" "$OUT/ex_smoke.avm" "$OUT/Elixir.ExSmoke.beam" "$OUT/Elixir.DemoEx.beam" \
    "$ATOMVMLIB"
if "$AVM" "$OUT/ex_smoke.avm" | tee "$OUT/ex_smoke.out" \
    && grep -q "^AVM-EX-OK" "$OUT/ex_smoke.out"; then
    echo "AtomVM Elixir smoke test passed"
else
    echo "AtomVM Elixir smoke test FAILED"
    exit 1
fi
