#!/usr/bin/env bash
# Starts the real Dolphin core on Linux the way Porpoise does on a PS5 - no
# libvulkan to open, the device made through the core - with a small GameCube
# program of our own, and looks at what it draws. Run it for every new core.
#   tests/core-start/run.sh <dolphin source> [build folder]
# Needs clang, lld, cmake, ninja, libvulkan-dev and Mesa's lavapipe.
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd); root=$here/../..
src=$(cd -- "$1" && pwd); b=${2:-$root/build/core-start}; mkdir -p "$b"; b=$(cd -- "$b" && pwd)
[[ -f $b/core/build.ninja ]] || cmake -G Ninja -S "$src" -B "$b/core" -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS_RELEASE="-O1 -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG -Wno-builtin-macro-redefined -D__cpp_concepts=202002L" \
    -DLIBRETRO=ON -DENABLE_X11=OFF -DENABLE_EGL=OFF -DUSE_SYSTEM_LIBS=OFF -DUSE_MGBA=OFF -DENABLE_LLVM=OFF -DENCODE_FRAMEDUMPS=OFF \
    -DUSE_UPNP=OFF -DENABLE_SDL=OFF -DENABLE_CLI_TOOL=OFF -DENABLE_TESTS=OFF -DENABLE_QT=OFF -DENABLE_AUTOUPDATE=OFF -DENABLE_ANALYTICS=OFF \
    -DUSE_DISCORD_PRESENCE=OFF -DENABLE_ALSA=OFF -DENABLE_PULSEAUDIO=OFF -DENABLE_EVDEV=OFF -DENABLE_CUBEB=OFF -DENABLE_BLUEZ=OFF
ninja -C "$b/core" dolphin_libretro
cd "$b"
clang -w -target powerpc-unknown-elf -mcpu=750 -O2 -ffreestanding -fno-builtin -fno-pic -mno-altivec -c "$here/program.c" -o program.o
"${LLD:-ld.lld-18}" -m elf32ppc -T "$here/program.ld" -o program.elf program.o
python3 "$here/make-dol.py" program.elf program.dol
clang++ -std=c++20 -O1 -g -w -I"$root/third_party/libretro" "$here/frontend.cpp" -o frontend -rdynamic -lvulkan -ldl -lpthread
rm -rf sys save; mkdir -p sys/dolphin-emu save; cp -r "$src/Data/Sys" sys/dolphin-emu/
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
STATE=1 ROUNDS=2 ./frontend core/dolphin_libretro.so program.dol 200 > log.txt 2>&1 || { tail -20 log.txt; echo "core-start: FAIL"; exit 1; }
grep -E "^(create_device|shot|state|frames)" log.txt
awk '/^shot/ && $NF >= 10 {n++} END {exit n != 4}' log.txt || { echo "core-start: FAIL (nothing drawn)"; exit 1; }
echo "core-start: PASS"
