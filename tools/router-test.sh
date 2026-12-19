#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
arch=${1:-arm64}
profile=${2:-64}
case "$profile" in 64) dir="router-$arch";; 128) dir="router-$arch-128";; *) exit 2;; esac
case "$arch" in arm64|amd64) ;; *) exit 2;; esac
# The offline harness needs the separately built test target (the production
# binary has no test authentication switch).
mkdir -p "build/$dir"
docker run --rm --platform linux/$arch --network none -v "$PWD:/tree:ro" \
  -e PROFILE="$profile" -v "$PWD/build/$dir:/out" iptv-builder:$arch sh -ec '
  cmake -S /tree -B /tmp/obj -DROUTER=ON -DMEMORY_PROFILE="$PROFILE" -DGATEWAY_TESTS=ON -DCMAKE_BUILD_TYPE=MinSizeRel
  cmake --build /tmp/obj -j4
  cmake --install /tmp/obj --prefix /out --strip
  mkdir -p /out/bin
  cp /tmp/obj/iptv-gateway-test /out/bin/iptv-gateway-test'
app="/tree/build/$dir/bin/iptv-gateway-test"
docker run --rm --platform linux/$arch --network none --read-only --memory="${profile}m" --memory-swap="${profile}m" \
  --tmpfs /tmp:rw,nosuid,size=12m,mode=1777 -v "$PWD:/tree:ro" iptv-builder:$arch \
  python3 -B /tree/tests/router.py "$app"
