#!/usr/bin/env python3
#
# Copyright 2026 Karl Eklund
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
#
# Prove that files staged in src/platforms/ctr/romfs/ actually shipped inside a
# built .3dsx.
#
# Usage:  tools/check_romfs.py <artefact.3dsx> <staged-file>...
#
# Why this exists: nothing else in the build can tell you the payload is in
# there. cmake's ctr_create_3dsx tracks only the ELF and SMDH, so a RomFS that
# changed after the last link is silently left stale -- which is why
# tools/build.sh deletes the .3dsx before rebuilding. That deletion is a fix you
# have to trust; this is a check you can read. It is also the only way to answer
# the question at all on a bench with no 3DS: a missing asset otherwise shows up
# as an app that starts and then cannot find its texture, on a screen nobody
# here can see.
#
# The check is a byte search, not a filename search. RomFS stores file contents
# verbatim and uncompressed, so the staged file's own bytes appear in the .3dsx
# if and only if it was packed; the directory entry -- the name in UTF-16LE --
# is checked too, because content without a name would not be openable.

import os
import sys


def check(artefact, path):
    with open(artefact, "rb") as f:
        haystack = f.read()
    with open(path, "rb") as f:
        payload = f.read()
    name = os.path.basename(path)

    ok = True
    offset = haystack.find(payload)
    if offset < 0:
        print("MISSING %s: its %d bytes do not appear in %s"
              % (name, len(payload), os.path.basename(artefact)))
        ok = False
    else:
        print("ok  %s: %d bytes at offset 0x%X" % (name, len(payload), offset))

    # RomFS directory entries hold names as UTF-16LE.
    encoded = name.encode("utf-16-le")
    if haystack.find(encoded) < 0:
        print("MISSING %s: no RomFS directory entry for the name" % name)
        ok = False
    return ok


def main(argv):
    if len(argv) < 2:
        print(__doc__ or "usage: check_romfs.py <artefact.3dsx> <staged-file>...")
        return 2
    artefact = argv[0]
    ok = True
    for path in argv[1:]:
        if not os.path.exists(path):
            print("MISSING %s: not staged at all" % path)
            ok = False
            continue
        ok = check(artefact, path) and ok
    if not ok:
        print("RomFS payload check FAILED")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
