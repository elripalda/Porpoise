#!/usr/bin/env bash
# The tile helper on a PC, with a made-up home screen database: a logo put on, seen to again after an install,
# changed, taken off; a tile that comes later; nobody else's title touched.
#   tests/tile-helper/run.sh
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd); out=$root/build/tests/tile-helper; mkdir -p "$out"; r=$out/console
flags="-DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_LOAD_EXTENSION=1 -DSQLITE_DQS=0"
[[ $out/sqlite3.o -nt $root/third_party/sqlite/sqlite3.c ]] || clang -O1 -w $flags -c "$root/third_party/sqlite/sqlite3.c" -o "$out/sqlite3.o"
clang -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -DTILE_HELPER_TEST -DTILE_HELPER_ROOT="\"$r\"" -I"$root/third_party/sqlite" \
    "$root/tools/tile-helper/tile_helper.c" "$root/tests/tile-helper/console.c" "$out/sqlite3.o" -lpthread -lm -o "$out/helper"
python3 -I "$root/tests/tile-helper/test.py" "$out/helper" "$r"
