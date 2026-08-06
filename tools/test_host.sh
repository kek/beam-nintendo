#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Run the host unit tests for the ctr platform's pure helpers. No devkitPro, no
# Erlang, no 3DS: just the host C compiler, so these can gate every change.
#
# Usage:  tools/test_host.sh

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
LIB="$ROOT/src/platforms/ctr/src/lib"
OUT="$ROOT/build/host-test"

CC="${CC:-cc}"
mkdir -p "$OUT"

status=0
for test_src in "$ROOT"/test/host/test_*.c; do
    name="$(basename "${test_src%.c}")"
    # Each test_<unit>.c tests <unit>.c.
    unit="$LIB/${name#test_}.c"
    echo ">> $name"
    "$CC" -std=c11 -Wall -Wextra -Werror -O1 -I "$LIB" \
        -o "$OUT/$name" "$test_src" "$unit"
    "$OUT/$name" || status=1
done

if [ "$status" -ne 0 ]; then
    echo "host tests FAILED"
    exit 1
fi
echo "host tests passed"
