#!/usr/bin/env bash
# Porpoise - builds the payloads' startup code (third_party/ps5-payload-crt)
# and prints the object's path: linked with -nostartfiles in place of the SDK's
# own, which stops at firmware 13.60.
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
src="$root/third_party/ps5-payload-crt"
sdk="$root/.deps/native/ps5-payload-sdk"
out="$root/build/payload-crt"
mkdir -p "$out"
newest=$(ls -t "$src"/*.[chS] "$root/tools/payload-crt.sh" | head -1)
if [[ ! -f $out/crt1.o || $newest -nt $out/crt1.o ]]; then
    objects=()
    for f in "$src"/*.c "$src"/*.S; do
        o="$out/$(basename "${f%.*}").o"
        extra=()
        [[ $f == *.S ]] && extra=(-masm=intel)
        PS5_PAYLOAD_SDK="$sdk" "$sdk/bin/prospero-clang" -c -ffreestanding -fno-builtin -nostdlib -fPIC \
            -fno-plt -fno-stack-protector -Wall -Werror -fms-extensions -Wno-microsoft-anon-tag -O1 \
            -ffunction-sections -fdata-sections "${extra[@]}" -o "$o" "$f" >&2
        objects+=("$o")
    done
    "$sdk/bin/ld.lld" -m elf_x86_64 -r -o "$out/crt1.o" "${objects[@]}" >&2
fi
printf '%s\n' "$out/crt1.o"
