#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
arch=${1:?amd64 or arm64}
case "$arch" in amd64|arm64) ;; *) exit 2;; esac
mkdir -p "dist/linux-$arch"
docker run --rm --network none --platform "linux/$arch" \
  -v "$PWD:/tree:ro" -v "$PWD/dist/linux-$arch:/out" \
  "iptv-builder:$arch" sh -ec '
  cmake -S /tree -B /tmp/build -DCMAKE_BUILD_TYPE=Release -DGATEWAY_TESTS=ON
  cmake --build /tmp/build -j4
  ctest --test-dir /tmp/build --output-on-failure
  cmake --install /tmp/build --prefix /out --strip
  file /out/bin/*
'
