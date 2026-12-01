#!/bin/sh
# The chip emulator's own figures for a run of the cats package: how much of the first core's time went to
# interrupts (tools/emu.sh hides that line). Same arguments as tools/emu.sh without the app:
#   apps/cats/tools/emu_load.sh [MS] [KEYS] [SNAPS]      e.g. 6000 '2500-5500:n7,2500-5500:n11,2500-5500:n14,2500-5500:n19'
# Writes apps/cats/build/emu-load/. Build first: ./build.sh cats
set -e
cd "$(dirname "$0")/../../.."
MS="${1:-6000}"; KEYS="${2:-}"; SNAPS="${3:-2000}"; CHIP="${CHIP:-uc25hq80}"
EMU="${FM3000_HOME:-$HOME/Documents/FM-3000}/third_party/emu-target"
PKG=$(ls apps/cats/build/*-usb.fwsc | head -1)
OUT="$PWD/apps/cats/build/emu-load"; mkdir -p "$OUT/work"; cp "$PKG" "$OUT/pkg.fwsc"
docker run --rm --network none -v "$EMU":/target:ro -v "$OUT":/out -w /out debian:trixie-slim sh -c \
    "/target/release/fm1-emu --fwsc pkg.fwsc --flash-chip $CHIP --ms $MS --keys '$KEYS' --wav load.wav --snap $SNAPS 2>&1 | grep -E '^(cpu0|time|wav|lcd|fault|panic)'"
