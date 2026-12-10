#!/usr/bin/env bash
# Build FrameByFrame (Linux, macOS, or Windows MSYS2 UCRT64 shell)
set -euo pipefail
cd "$(dirname "$0")/.."
GEN=""
command -v ninja >/dev/null 2>&1 && GEN="-G Ninja"
cmake -S . -B build $GEN -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
echo
echo "Built: $(ls build/FrameByFrame* | head -1)"
