#!/bin/bash
# Builds HorizonXYZ. Needs zig (or "pip install ziglang"), which can build for every system from any system.
#   ./build.sh          just for this computer
#   ./build.sh all      every download
set -e
cd "$(dirname "$0")"
zig version >/dev/null 2>&1 && Z=zig || Z="python3 -m ziglang"
F="-std=gnu23 -O3 -Wall"
mkdir -p build
if [ "$1" != all ]; then $Z cc $F -march=native -o build/horizonxyz src/*.c -lm -lpthread; echo "build/horizonxyz is ready"; exit; fi

V=$(sed -n 's/#define VERSION "\(.*\)"/\1/p' src/uci.c)
rm -rf build/out; mkdir -p build/out site/downloads site/engine
pack() { # name, files...
  local n="HorizonXYZ-$V-$1"; shift
  mkdir "build/out/$n"; cp "$@" LICENSE "build/out/$n/"
  (cd build/out && rm -f "../../site/downloads/$n.zip" && zip -qr "../../site/downloads/$n.zip" "$n")
}
$Z cc $F -target x86_64-windows-gnu -mcpu=x86_64_v2 -s -o build/horizonxyz.exe src/*.c
pack windows build/horizonxyz.exe
$Z cc $F -target x86_64-windows-gnu -mcpu=x86_64_v3 -s -o build/horizonxyz.exe src/*.c
pack windows-avx2 build/horizonxyz.exe
$Z cc $F -target x86_64-linux-musl -mcpu=x86_64_v2 -s -o build/horizonxyz src/*.c
pack linux build/horizonxyz
$Z cc $F -target x86_64-linux-musl -mcpu=x86_64_v3 -s -o build/horizonxyz src/*.c
pack linux-avx2 build/horizonxyz
$Z cc $F -target aarch64-macos -mcpu=apple_m1 -o build/horizonxyz src/*.c
pack mac-apple-silicon build/horizonxyz
$Z cc $F -target x86_64-macos -mcpu=x86_64_v2 -o build/horizonxyz src/*.c
pack mac-intel build/horizonxyz
$Z cc $F -target wasm32-wasi -mexec-model=reactor -mcpu=generic+simd128+bulk_memory -Wl,-z,stack-size=4194304 -Wl,--strip-all -o build/horizonxyz.wasm src/*.c -lm
pack browser build/horizonxyz.wasm site/engine/horizonxyz.js
cp build/horizonxyz.wasm site/engine/
(cd site/downloads && sha256sum *.zip > checksums.txt)
ls -l site/downloads
