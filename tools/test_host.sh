#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Run the host unit tests for the pure logic in this port: the C value
# conversions in src/platforms/ctr/src/lib, and the demo's movement maths. No
# devkitPro and no 3DS, so these can gate every change.
#
# Usage:  tools/test_host.sh

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LIB="$ROOT/src/platforms/ctr/src/lib"
OUT="$ROOT/build/host-test"

CC="${CC:-cc}"
mkdir -p "$OUT"

status=0

# --- C: pure value conversions ------------------------------------------------
for test_src in "$ROOT"/test/host/test_*.c; do
    name="$(basename "${test_src%.c}")"
    # Each test_<unit>.c tests <unit>.c.
    unit="$LIB/${name#test_}.c"
    echo ">> $name"
    "$CC" -std=c11 -Wall -Wextra -Werror -O1 -I "$LIB" \
        -o "$OUT/$name" "$test_src" "$unit"
    "$OUT/$name" || status=1
done

# --- Erlang: the demo's movement maths ----------------------------------------
# Any OTP will do here; the ERLC <= 27 pin only matters for BEAM the VM loads.
if [ -n "${ERLC:-}" ] && [ -x "$(dirname "$ERLC")/erl" ]; then
    ERL="$(dirname "$ERLC")/erl"
else
    ERLC="$(command -v erlc || true)"
    ERL="$(command -v erl || true)"
fi

if [ -z "${ERLC:-}" ] || [ -z "$ERL" ]; then
    echo ">> demo_tests SKIPPED (no erlc/erl on PATH; set ERLC)"
else
    echo ">> demo_tests"
    # -DTEST exposes the demo's pure helpers; the device build keeps them private.
    "$ERLC" -DTEST -o "$OUT" "$ROOT/apps/demo/demo.erl"
    "$ERLC" -o "$OUT" "$ROOT/test/host/demo_tests.erl"
    "$ERL" -noshell -pa "$OUT" -s demo_tests run || status=1
fi

if [ "$status" -ne 0 ]; then
    echo "host tests FAILED"
    exit 1
fi
echo "host tests passed"
