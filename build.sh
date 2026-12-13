#!/usr/bin/env bash
# Build DeepTerminal's C++ native core and copy it next to the Python package.
# Usage: ./build.sh [--clean]
set -euo pipefail

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD="$DIR/build/native"
JOBS="${JOBS:-$(nproc 2>/dev/null || echo 2)}"

if ! command -v cmake >/dev/null 2>&1; then
    echo "error: cmake is required to build the native core." >&2
    echo "       Arch: pacman -S cmake gcc; Debian: apt install cmake g++" >&2
    exit 1
fi
if ! command -v g++ >/dev/null 2>&1 && ! command -v c++ >/dev/null 2>&1; then
    echo "error: a C++20 compiler is required (g++ or clang++)." >&2
    exit 1
fi

echo "==> DeepTerminal native core"
if [[ "${1:-}" == "--clean" ]]; then
    rm -rf "$BUILD"
fi
cmake -S "$DIR/native" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD" -j"$JOBS"

cp "$BUILD/libdeepterminal_core.so" "$DIR/deepterminal/libdeepterminal_core.so"
echo "==> Copied libdeepterminal_core.so to deepterminal/"

if command -v ctest >/dev/null 2>&1; then
    ctest --test-dir "$BUILD" --output-on-failure
fi

if [[ -x "$BUILD/deepterminal-qt" ]]; then
    echo "==> Qt6 frontend: $BUILD/deepterminal-qt"
    echo "==> Done. Run: .venv/bin/python deepter.py (execs the Qt6 app)"
else
    echo "==> Core built. Qt6 Widgets was not found; deepter.py falls back to Python."
fi
