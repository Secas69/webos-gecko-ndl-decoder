#!/bin/sh
# Copies the WebOS NDL video decoder module into a Firefox/Gecko source tree
# (ESR 153) and applies the three integration patches.
#
# usage: scripts/apply-to-gecko.sh <path-to-firefox-source>
#
# SPDX-License-Identifier: AGPL-3.0-or-later
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
GECKO=${1:-}
if [ -z "$GECKO" ] || [ ! -d "$GECKO/dom/media/platforms" ]; then
    echo "usage: $0 <path-to-firefox-source>" >&2
    exit 2
fi

DEST="$GECKO/dom/media/platforms/webos"
mkdir -p "$DEST"

# Gecko module + portable NDL core live in the same Gecko directory.
cp "$ROOT"/gecko/WebOSNDLDecoderModule.h "$DEST"/
cp "$ROOT"/gecko/WebOSNDLDecoderModule.cpp "$DEST"/
cp "$ROOT"/gecko/WebOSNDLVideoDecoder.h "$DEST"/
cp "$ROOT"/gecko/WebOSNDLVideoDecoder.cpp "$DEST"/
cp "$ROOT"/gecko/WebOSNDLVideoOverlay.h "$DEST"/
cp "$ROOT"/gecko/WebOSNDLVideoOverlay.cpp "$DEST"/
cp "$ROOT"/gecko/moz.build "$DEST"/
cp "$ROOT"/src/*.h "$ROOT"/src/*.cpp "$DEST"/
echo "copied module into $DEST"

for patch in "$ROOT"/gecko/patches/*.patch; do
    name=$(basename "$patch")
    if git -C "$GECKO" apply --check "$patch" 2>/dev/null; then
        git -C "$GECKO" apply "$patch"
        echo "applied $name"
    elif git -C "$GECKO" apply --reverse --check "$patch" 2>/dev/null; then
        echo "already applied: $name"
    else
        echo "FAILED to apply $name" >&2
        exit 1
    fi
done

echo "done. Build with ./mach build; the prefs are in modules/libpref/init/StaticPrefList.yaml"
