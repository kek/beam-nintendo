#!/usr/bin/env bash
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Shared host-toolchain resolution for tools/build.sh and tools/test_avm.sh.
# Source it -- it runs nothing by itself.
#
# The BEAM files a compiler emits carry the format of whichever ERTS runs it,
# and AtomVM 0.6.6 cannot read anything newer than OTP 27. That is why $ERLC is
# pinned, and it is why elixirc has to run on that same OTP: an Elixir built
# against a newer OTP would pack fine and then fail to load on the 3DS. So both
# compilers go on PATH with the pinned OTP first, and the result is probed
# rather than assumed.
#
# Elixir is optional. When it is missing -- or present but built for a
# different OTP -- everything still builds, just without exavmlib; Erlang apps
# do not depend on it.
#
# Sets:
#   ERLC                 the pinned erlc (unchanged if already set)
#   ELIXIRC_BIN          resolved elixirc, empty when none is usable
#   ELIXIR_ENABLED       1 when Elixir is usable, 0 otherwise
#   ELIXIR_DISABLE_FLAG  TRUE/FALSE, for -DCMAKE_DISABLE_FIND_PACKAGE_Elixir
# and prepends both compilers' directories to PATH.

# erlc: MUST be OTP <= 27. The same OTP compiles the app and the bundled
# standard library.
ERLC="${ERLC:-erlc}"
ERLC_BIN="$(command -v "$ERLC")"

# elixirc: optional. AtomVM's own CMake finds it by bare name on PATH
# (CMakeModules/FindElixir.cmake), so the app and atomvmlib get the same one.
ELIXIRC="${ELIXIRC:-elixirc}"
ELIXIRC_BIN="$(command -v "$ELIXIRC" 2>/dev/null || true)"
ELIXIRC_FOUND="$ELIXIRC_BIN"
if [ -n "$ELIXIRC_BIN" ]; then
    ELIXIRC_BIN="$(cd "$(dirname "$ELIXIRC_BIN")" && pwd)/$(basename "$ELIXIRC_BIN")"
    export PATH="$(dirname "$ELIXIRC_BIN"):$PATH"
fi
# The pinned OTP goes on last so it wins: elixirc must run on this erl.
export PATH="$(cd "$(dirname "$ERLC_BIN")" && pwd):$PATH"

ELIXIR_ENABLED=0
if [ -n "$ELIXIRC_BIN" ]; then
    # An Elixir compiled against a newer OTP cannot even boot on an older one,
    # so asking it for its version is a complete compatibility check. Keep the
    # crash dump such a failure writes out of the tree.
    if elixir_banner="$(ERL_CRASH_DUMP=/dev/null "$ELIXIRC_BIN" --version 2>&1)"; then
        ELIXIR_ENABLED=1
        echo ">> Elixir: $ELIXIRC_BIN -- $(echo "$elixir_banner" | tail -1)"
    else
        echo ">> WARNING: $ELIXIRC_BIN cannot run on the OTP that \$ERLC pins;"
        echo ">>          continuing without Elixir (no exavmlib, no .ex apps)."
        echo ">>          Use an Elixir built for that OTP, e.g. asdf's 1.17.2-otp-26."
        ELIXIRC_BIN=""
    fi
fi

if [ "$ELIXIR_ENABLED" -eq 1 ]; then
    ELIXIR_DISABLE_FLAG=FALSE
else
    ELIXIR_DISABLE_FLAG=TRUE
    if [ -z "$ELIXIRC_FOUND" ]; then
        echo ">> Elixir: none on PATH -- building Erlang only (set ELIXIRC to override)."
    fi
fi
