#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
arch=${1:-arm64}
case "$arch" in arm64|amd64) ;; *) exit 2;; esac
# The offline harness needs the separately built test target (the production
# binary has no test authentication switch).
mkdir -p "build/router-$arch"
docker run --rm --platform linux/$arch --network none -v "$PWD:/tree:ro" \
  -v "$PWD/build/router-$arch:/out" iptv-builder:$arch sh -ec '
  cmake -S /tree -B /tmp/obj -DROUTER=ON -DMEMORY_PROFILE=64 -DGATEWAY_TESTS=ON -DCMAKE_BUILD_TYPE=MinSizeRel
  cmake --build /tmp/obj -j4
  cmake --install /tmp/obj --prefix /out --strip
  mkdir -p /out/bin
  cp /tmp/obj/iptv-gateway-test /out/bin/iptv-gateway-test'
app="/tree/build/router-$arch/bin/iptv-gateway-test"
docker run --rm --platform linux/$arch --network none --read-only --memory=64m --memory-swap=64m \
  --tmpfs /tmp:rw,nosuid,size=12m,mode=1777 -v "$PWD:/tree:ro" iptv-builder:$arch \
  python3 -B /tree/tests/router.py "$app"
