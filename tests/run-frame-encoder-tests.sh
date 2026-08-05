#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/dp3264s-frame-encoder.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror -pedantic \
    -I"$root/src" \
    "$root/src/DP3264SFrameEncoder.cpp" \
    "$root/tests/DP3264SFrameEncoderTest.cpp" \
    -o "$work/DP3264SFrameEncoderTest"
"$work/DP3264SFrameEncoderTest"

echo "DP3264S frame encoder host tests passed."
