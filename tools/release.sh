#!/bin/sh
# Build on Apple Silicon with Rosetta and the two Linux builder images.
set -eu
cd "$(dirname "$0")/.."
version=$(awk '/^project\(iptv_gateway VERSION/ {print $3}' CMakeLists.txt)
test -n "$version"
case "${1:-build}" in
  build)
    test "$(uname -sm)" = "Darwin arm64"
    tools/build.sh
    cmake -S . -B build/release-amd64 -DCMAKE_BUILD_TYPE=Release \
      -DGATEWAY_TESTS=ON -DCMAKE_OSX_ARCHITECTURES=x86_64
    cmake --build build/release-amd64 -j "${JOBS:-4}"
    ctest --test-dir build/release-amd64 --output-on-failure
    cmake --install build/release-amd64 --prefix "$PWD/dist/macos-amd64"
    tools/linux.sh arm64
    tools/linux.sh amd64
    tools/router-test.sh
    tools/router-test.sh arm64 128
    MEMORY_PROFILE=128 tools/openwrt.sh k2pb1
    MEMORY_PROFILE=64 tools/openwrt.sh mt7620
    ;;
  --pack-only) ;;
  *) echo 'usage: tools/release.sh [--pack-only]' >&2; exit 2 ;;
esac

python3 tools/docs.py --check
out="dist/v$version"
mkdir -p "$out"
export COPYFILE_DISABLE=1
for target in macos-arm64 macos-amd64 linux-arm64 linux-amd64; do
  tar -czf "$out/iptv-gateway-$target.tar.gz" -C "dist/$target" \
    bin/iptv-gateway bin/rtp2httpd share/iptv-gateway/LICENSES/rtp2httpd.txt \
    share/iptv-gateway/LICENSES/zlib.txt
done
cp dist/openwrt-k2pb1-128mib/iptv-gateway-k2pb1-arm_cortex-a9.tar.gz "$out/"
cp "dist/openwrt-mt7620-64mib/iptv-gateway_${version}-1_mipsel_24kc.ipk" \
   "$out/xiaomi-mini-iptv-gateway_${version}-1_mipsel_24kc.ipk"
(
  cd "$out"
  set -- ./*.tar.gz ./*.ipk
  test "$#" = 6
  shasum -a 256 "$@" > SHA256SUMS
  shasum -a 256 -c SHA256SUMS
)
python3 tools/audit.py
