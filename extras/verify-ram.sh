#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu

if [ "$#" -ne 1 ]; then
    echo "usage: $0 path/to/sketch.ino.elf" >&2
    exit 2
fi

elf=$1
nm_bin=${NM:-arm-none-eabi-nm}

if ! command -v "$nm_bin" >/dev/null 2>&1; then
    echo "arm-none-eabi-nm not found; set NM to the Arduino-Pico tool path" >&2
    exit 2
fi

symbols=$(
    "$nm_bin" -C "$elf" | awk '
        $2 ~ /^[TtWw]$/ {
            if ($0 ~ /DP3264SBackend::(hwMuxWrapIsr|scanIsr|scanDmd|refreshGreyscaleData\(\)|refreshGreyscaleDataHot|refreshGreyscaleDataFull|expandPlanes|stopGclk|startDclk|dataTransfer\(\)|dataTransferHot|sendToAllRgb|sendClocks|sendLatches|sendOe|sendVsync\(\)|sendVsyncHot|swapClockSource|syncClockLow|initMux|loadConfigRegister)/ ||
                $0 ~ /\(anonymous namespace\)::reinitSm/) {
                print
            }
        }
    '
)

echo "$symbols"

count=$(printf '%s\n' "$symbols" | awk 'NF { count++ } END { print count + 0 }')
bad=$(printf '%s\n' "$symbols" | awk 'NF && $1 !~ /^2000/ { print }')

if [ "$count" -lt 22 ]; then
    echo "expected RAM-path symbols are missing (found $count, expected at least 22)" >&2
    exit 1
fi

if [ -n "$bad" ]; then
    echo "timing-critical symbols linked outside SRAM:" >&2
    echo "$bad" >&2
    exit 1
fi

echo "RAM residency check passed ($count symbols)."
