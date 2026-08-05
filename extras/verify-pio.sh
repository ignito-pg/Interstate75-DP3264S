#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu

pioasm_bin=${PIOASM:-pioasm}
if ! command -v "$pioasm_bin" >/dev/null 2>&1; then
    echo "pioasm not found; set PIOASM to the Arduino-Pico tool path" >&2
    exit 2
fi

repo_dir=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
source_file="$repo_dir/extras/pio/dp3264s_i75.pio"
committed_header="$repo_dir/src/dp3264s_i75.pio.h"
temporary_dir=$(mktemp -d)
trap 'rm -rf "$temporary_dir"' EXIT HUP INT TERM
generated_header="$temporary_dir/dp3264s_i75.pio.h"

"$pioasm_bin" -o c-sdk "$source_file" "$generated_header"

extract_program()
{
    program=$1
    input=$2
    sed -n "/${program}_program_instructions\[\]/,/^};/p" "$input" |
        sed -n 's/.*\(0x[[:xdigit:]][[:xdigit:]][[:xdigit:]][[:xdigit:]]\).*/\1/p'
}

extract_metadata()
{
    program=$1
    input=$2
    grep "^#define ${program}_wrap_target " "$input"
    grep "^#define ${program}_wrap " "$input"
    sed -n "/static const struct pio_program ${program}_program = {/,/^};/p" "$input" |
        sed -n 's/^[[:space:]]*\(\.length = [[:digit:]][[:digit:]]*,\).*/\1/p'
}

for program in clock_latches dmd_out_spwm clock_cnt2 dmd_hw_mux; do
    extract_program "$program" "$generated_header" >"$temporary_dir/generated-$program"
    extract_program "$program" "$committed_header" >"$temporary_dir/committed-$program"
    if ! diff -u "$temporary_dir/generated-$program" "$temporary_dir/committed-$program"; then
        echo "$program instructions differ from extras/pio/dp3264s_i75.pio" >&2
        exit 1
    fi
    extract_metadata "$program" "$generated_header" >"$temporary_dir/generated-meta-$program"
    extract_metadata "$program" "$committed_header" >"$temporary_dir/committed-meta-$program"
    if ! diff -u "$temporary_dir/generated-meta-$program" "$temporary_dir/committed-meta-$program"; then
        echo "$program wrap metadata differs from extras/pio/dp3264s_i75.pio" >&2
        exit 1
    fi
done

echo "PIO instruction check passed."
