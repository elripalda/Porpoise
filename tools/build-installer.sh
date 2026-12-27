#!/usr/bin/env bash
# Porpoise - the installer payload: tools/installer with a release zip behind it.
#   tools/build-installer.sh [zip] [out.elf] [version]
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
zip=${1:-$root/dist/Porpoise-PPSA99764.zip}
out=${2:-$root/dist/Porpoise-Installer.elf}
version=${3:-5.5}
export PS5_PAYLOAD_SDK="$root/.deps/native/ps5-payload-sdk"
build="$root/build/installer"
mkdir -p "$build"
python3 - "$root/assets/brand/dolphin-mask.png" "$build/icon.png" <<'PY'
# The notification's icon: the dolphin, white.
import sys
from PIL import Image
m = Image.open(sys.argv[1]).convert("RGBA")
a = m.getchannel("A")
box = a.getbbox()
a = a.crop(box)
side = 192
k = min(168 / a.width, 168 / a.height)
a = a.resize((round(a.width * k), round(a.height * k)), Image.LANCZOS)
out = Image.new("RGBA", (side, side), (255, 255, 255, 0))
alpha = Image.new("L", (side, side), 0)
alpha.paste(a, ((side - a.width) // 2, (side - a.height) // 2))
out.putalpha(alpha)
out.save(sys.argv[2], optimize=True)
PY
payload_crt=$(bash "$root/tools/payload-crt.sh")
"$PS5_PAYLOAD_SDK/bin/prospero-clang" -nostartfiles -Wno-unused-command-line-argument -Wall -O2 -std=c11 -D_DEFAULT_SOURCE -DVERSION="\"$version\"" \
    -Wno-unused-function -DINSTALLER_ICON="\"$build/icon.png\"" -o "$build/program.elf" \
    "$root/tools/installer/porpoise_installer.c" "$root/tools/installer/porpoise_installer_data.S" "$payload_crt" -lpthread
"$PS5_PAYLOAD_SDK/bin/prospero-strip" "$build/program.elf"
# The loader takes the program (it ends with its section headers) and leaves the
# rest on the connection: a mark, the zip's size and the zip.
python3 - "$build/program.elf" "$zip" "$out" <<'PY'
import struct, sys
elf, zipped = (open(p, "rb").read() for p in sys.argv[1:3])
shoff, = struct.unpack_from("<Q", elf, 40)
shnum, = struct.unpack_from("<H", elf, 60)
end = shoff + shnum * 64
assert end <= len(elf) and not any(elf[end:]), "the program doesn't end with its section headers"
assert zipped[:4] == b"PK\3\4"
open(sys.argv[3], "wb").write(elf[:end] + b"PORPOISE-ZIP-1\n" + struct.pack("<Q", len(zipped)) + zipped)
print(f"program {end} bytes, zip {len(zipped)}")
PY
chmod +x "$out"
printf '==> [installer] %s (%s bytes)\n' "$out" "$(stat -c %s "$out")"
