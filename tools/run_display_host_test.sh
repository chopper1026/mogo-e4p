#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 mindreset
# SPDX-License-Identifier: Apache-2.0
# 编译真实显示出口，只替换硬件边界。/ Compile the production display path, replacing hardware boundaries only.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/book-tests
link_gc=(-Wl,--gc-sections)
if [[ "$(uname -s)" == "Darwin" ]]; then link_gc=(-Wl,-dead_strip); fi
for night in 0 1; do
    output=build/book-tests/display
    if [[ "$night" == 1 ]]; then output+=-night; fi
    cc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined -DMOGO_READER_NIGHT_27="$night" \
        -ffunction-sections -fdata-sections "${link_gc[@]}" \
        -Itools/display_host_stubs -Icomponents/e0470_page_turn/include -Imain -Imain/display -Imain/power -Imain/ota -Imain/settings -Imain/app -Icomponents/epdiy/src \
        tools/display_host_test.c main/display/display.c main/display/display_static_black.c -o "$output"
    "$output"
done
