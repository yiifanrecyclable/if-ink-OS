#!/usr/bin/env bash
# 实际组件的方向、相位和失败基准回归。/ Exercise the real component's directions, phases and failure baseline.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build/book-tests
for profile in baseline shelf heatmap; do
    flags=()
    output=build/book-tests/water-turn
    if [[ "$profile" == shelf ]]; then
        flags=(-DIFINK_NAV_SHELF_EDGES=1)
        output+=-shelf
    fi
    if [[ "$profile" == heatmap ]]; then
        flags=(-DIFINK_NAV_HEATMAP_WHITE=1)
        output+=-heatmap
    fi
    cc ${flags[@]+"${flags[@]}"} -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
        -Itools/water_turn_stubs -Icomponents/e0470_page_turn/include \
        tools/water_turn_host_test.c components/e0470_page_turn/e0470_page_turn.c \
        -o "$output"
    "$output"
done
