#!/usr/bin/env bash
# The installer on a PC: sent through a loader, over an older copy, cut off,
# from a USB drive. tests/installer/run.sh [installer.elf] [zip]
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
elf=$(realpath "${1:-$root/dist/Porpoise-Installer.elf}"); zip=$(realpath "${2:-$root/dist/Porpoise-PPSA99764.zip}")
t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; cd "$t"; export ASAN_OPTIONS=detect_leaks=0; at=data/homebrew/PPSA99764
clang -g -O1 -fsanitize=address,undefined -D_GNU_SOURCE -DINSTALLER_TEST -Wall -Wno-unused-function -o inst "$root/tools/installer/porpoise_installer.c" \
    -x assembler-with-cpp -DINSTALLER_ICON="\"$root/build/installer/icon.png\"" "$root/tools/installer/porpoise_installer_data.S" -lpthread
clang -D_GNU_SOURCE -o loader "$root/tests/installer/loader.c"
mkdir z a b c; unzip -q -d z "$zip"; same() { diff -r z/PPSA99764 "$1/$at" && echo "ok: $2"; }
python3 -I -c "import sys; d=open(sys.argv[1],'rb').read(); open('tail.bin','wb').write(d[d.rindex(b'PORPOISE-ZIP-1\n'):])" "$elf"
./loader ./inst a > log & sleep 0.5
python3 -I -c "
import socket,sys
s=socket.create_connection(('127.0.0.1',9021)); s.settimeout(60); s.sendall(open(sys.argv[1],'rb').read()); s.shutdown(1); s.recv(1)" "$elf"
wait %1; same a "through a loader"
echo mine > a/$at/mine.txt; echo old > a/$at/gone.txt; echo "$(printf '0%.0s' {1..64})  gone.txt" >> a/$at/manifest.sha256; echo vrr > a/$at/porpoise/refresh.txt
./inst a < tail.bin > log; [[ -f a/$at/mine.txt && ! -f a/$at/gone.txt ]]; grep -q 262208 a/$at/sce_sys/param.json; echo "ok: over an older copy"
python3 - a/$at <<'P'
import sys,os
r=sys.argv[1]; open(r+"/LEGAL.txt","ab").write(b"x"); p=r+"/eboot.bin"; d=bytearray(open(p,"rb").read()); d[5000]^=1; open(p,"wb").write(d); os.remove(r+"/assets/forwarder/eboot.bin")
P
./inst a < tail.bin > log; rm -f a/$at/mine.txt; diff -r z/PPSA99764 a/$at | grep -v "param.json\|refresh.txt\|^[<>-]\|^[0-9]" && false; grep -q " 5 of them new or changed" log; echo "ok: a file changed, damaged or missing is put right, the rest left alone ($(tail -2 log | head -1))"
sum=$(sha256sum < a/$at/eboot.bin); head -c 12000000 tail.bin > cut.bin; ! ./inst a < cut.bin > log; [[ $sum == "$(sha256sum < a/$at/eboot.bin)" && -z $(find a -name '*.new') ]]; echo "ok: cut off, nothing changed"
mkdir -p b/mnt/usb0; cp "$elf" b/mnt/usb0/Porpoise-Installer.elf; ./inst b < /dev/null > log; same b "from a USB drive"
! ./inst c < /dev/null > log; echo "ok: nothing found"
echo "installer: PASS"
