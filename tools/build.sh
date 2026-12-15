#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
case "$(uname -s)" in
    Darwin) os=macos ;;
    Linux) os=linux ;;
    *) echo 'Use macOS or Linux.' >&2; exit 2 ;;
esac
case "$(uname -m)" in
    x86_64) arch=amd64 ;;
    aarch64|arm64) arch=arm64 ;;
    *) arch=$(uname -m) ;;
esac
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DGATEWAY_TESTS=ON
cmake --build build/release -j "${JOBS:-4}"
ctest --test-dir build/release --output-on-failure
cmake --install build/release --prefix "$PWD/dist/$os-$arch"
