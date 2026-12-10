#!/usr/bin/env bash
# Run in the MSYS2 UCRT64 shell after build.sh: makes dist/FrameByFrame with every DLL it needs.
set -euo pipefail
cd "$(dirname "$0")/.."
OUT=dist/FrameByFrame
rm -rf "$OUT" && mkdir -p "$OUT"
cp build/FrameByFrame.exe "$OUT/"
cp -r build/assets "$OUT/"
# copy all non-system DLL dependencies (recursively resolved by ldd)
ldd build/FrameByFrame.exe | grep -i -E "/ucrt64/|/mingw64/" | awk '{print $3}' | sort -u | while read -r dll; do cp "$dll" "$OUT/"; done
(cd dist && rm -f FrameByFrame-windows.zip && (command -v zip >/dev/null && zip -qr FrameByFrame-windows.zip FrameByFrame || powershell -NoProfile -Command "Compress-Archive -Path FrameByFrame -DestinationPath FrameByFrame-windows.zip"))
echo "Ready: dist/FrameByFrame/FrameByFrame.exe  (zip: dist/FrameByFrame-windows.zip)"
