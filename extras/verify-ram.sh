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
        $2 ~ /^[TW]$/ {
            if ($0 ~ /DMD_Mux3to8::set_mux/ ||
                $0 ~ /DMD_RGB_DP3264.*load_config_regs/ ||
                $0 ~ /DMD_RGB_SPWM_DRIVER_BASE.*(hw_mux_wrap_isr|scan_isr_trampoline|scan_dmd|refresh_greyscale_data\(\)|refresh_greyscale_data_hot|refresh_greyscale_data_full|expand_planes|stop_GCLK|data_transfer\(\)|data_transfer_hot|send_to_allRGB|send_clocks|send_latches|send_vsync\(\)|send_vsync_hot|swap_clk_source|sync_clk_low|init_mux)/) {
                print
            }
        }
    '
)

echo "$symbols"

count=$(printf '%s\n' "$symbols" | awk 'NF { count++ } END { print count + 0 }')
bad=$(printf '%s\n' "$symbols" | awk 'NF && $1 !~ /^2000/ { print }')

if [ "$count" -lt 19 ]; then
    echo "expected RAM-path symbols are missing (found $count, expected at least 19)" >&2
    exit 1
fi

if [ -n "$bad" ]; then
    echo "timing-critical symbols linked outside SRAM:" >&2
    echo "$bad" >&2
    exit 1
fi

echo "RAM residency check passed ($count symbols)."
