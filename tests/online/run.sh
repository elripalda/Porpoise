#!/usr/bin/env bash
# The menus' internet side on a PC, with made-up answers: finding a game's RetroAchievements by its name,
# reading the answers, damaged ones, and SteamGridDB's.
#   tests/online/run.sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd); out=$root/build/tests/online; mkdir -p "$out"
clang++ -std=c++20 -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -Wextra -DPORPOISE_ONLINE_TEST \
    -I"$root/src" "$root/tests/online/test.cpp" "$root"/src/porpoise_{online,racat,sgdb}.cpp -lpthread -o "$out/test"
rm -rf "$out/data"; mkdir -p "$out/data"
"$out/test" "$out/data"
