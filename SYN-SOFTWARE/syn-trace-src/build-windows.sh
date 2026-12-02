#!/bin/bash
# SYN-TRACE for Windows, built on SYN-OS (or any Arch): the same build as
# build-windows.ps1, with MSYS2's UCRT64 toolchain run under wine.
#
#   ./build-windows.sh [-o dist-windows] [-z] [-t]
#
#   -o DIR  where the program and everything it needs to run go
#   -z      also pack DIR as DIR.zip
#   -t      a test build: the --shot option (see src/main.cpp)
#
# The first run fetches MSYS2's packages (the compiler, cmake, ninja, Qt,
# libmaxminddb, zlib and what they need: 200 MB down, 1.3 GB unpacked)
# from repo.msys2.org into ~/.cache/syn-msys2, with pacman, as files
# only: nothing is installed on this system. Later runs use them as they
# are; delete the folder to fetch them fresh.
#
# Needs: wine, pacman, fakeroot, zip (for -z).
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
out=$here/dist-windows
zip=0
test=OFF
while getopts o:zt opt; do
  case $opt in
    o) out=$(realpath -m "$OPTARG") ;;
    z) zip=1 ;;
    t) test=ON ;;
    *) exit 2 ;;
  esac
done

msys=${SYN_MSYS2:-$HOME/.cache/syn-msys2}
root=$msys/root
bin=$root/ucrt64/bin
if [ ! -e "$bin/windeployqt6.exe" ] || [ ! -e "$bin/libmaxminddb.dll" ]; then
  mkdir -p "$root/var/lib/pacman" "$msys/cache"
  # The packages' checksums come with the list, over https; MSYS2's
  # signing keys aren't on this system to check more than that.
  printf '[options]\nArchitecture = auto\nSigLevel = Never\n[ucrt64]\nServer = https://repo.msys2.org/mingw/ucrt64\n' \
    > "$msys/pacman.conf"
  fakeroot pacman --config "$msys/pacman.conf" --root "$root" --dbpath "$root/var/lib/pacman" \
    --cachedir "$msys/cache" --noscriptlet --noconfirm --needed -Sy \
    mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,qt6-base,libmaxminddb,zlib}
fi

# A wine of its own, so the build leaves ~/.wine alone.
export WINEPREFIX=$msys/wine WINEDEBUG=-all
export WINEPATH
WINEPATH=$(winepath -w "$bin")

build=$here/build-windows
wine cmake -S "$here" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSYN_TRACE_TEST=$test
wine cmake --build "$build"

rm -rf "$out"
mkdir -p "$out"
wine cmake --install "$build" --prefix "$(winepath -w "$out")"

# Qt's own: its DLLs, the platform, style and TLS plugins, image formats.
wine windeployqt6 --no-translations --no-system-d3d-compiler --no-opengl-sw "$(winepath -w "$out/syn-trace.exe")"

# Everything else: follow the imports of the exe and every DLL (plugins
# too) and copy in whatever MSYS2's bin has, until nothing new turns up.
# What isn't there is Windows' own.
declare -A seen
queue=()
while IFS= read -r -d '' f; do
  queue+=("$f")
  seen[$(basename "${f,,}")]=1
done < <(find "$out" \( -iname '*.exe' -o -iname '*.dll' \) -print0)
while [ ${#queue[@]} -gt 0 ]; do
  f=${queue[0]}
  queue=("${queue[@]:1}")
  while read -r dll; do
    [ -n "${seen[${dll,,}]:-}" ] && continue
    seen[${dll,,}]=1
    src=$(find "$bin" -maxdepth 1 -iname "$dll" -print -quit)
    if [ -n "$src" ]; then
      cp "$src" "$out/"
      queue+=("$out/$(basename "$src")")
    fi
  done < <(wine objdump -p "$(winepath -w "$f")" | tr -d '\r' | sed -n 's/^\s*DLL Name:\s*//p')
done

if [ $zip = 1 ]; then
  rm -f "$out.zip"
  (cd "$(dirname "$out")" && zip -qr "$out.zip" "$(basename "$out")")
  echo "Packed $out.zip"
fi
echo "SYN-TRACE for Windows is in $out (run syn-trace.exe)"
