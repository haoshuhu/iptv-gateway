#!/bin/bash
set -euo pipefail
# Cache the extracted SDK in a Docker volume, never in the working tree.
if [[ ! -f ".$1.ready" ]]; then
  cp "/tree/build/sdk/$1" "./$1"
  sha=$(awk -v name="$1" '$4==name {print $5}' /tree/deploy/openwrt/sdk.lock)
  echo "$sha  $1" | sha256sum -c -
  tar xf "$1" --strip-components=1
  rm "$1"
  touch ".$1.ready"
fi
export STAGING_DIR=$PWD/staging_dir
toolchains=("$STAGING_DIR"/toolchain-*/bin/*-openwrt-linux-gcc)
cc=${toolchains[0]}
arch=$(basename "$STAGING_DIR"/target-*)
arch=${arch#target-}; arch=${arch%_musl*}
# Different worktrees mount at the same /tree path. Never reuse their object
# files based on timestamps. Keep only the SDK in the persistent volume.
obj=$(mktemp -d)
trap 'rm -rf "$obj"' EXIT
cmake -S /tree -B "$obj" -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR="${arch%%_*}" \
  -DCMAKE_C_COMPILER="$cc" -DCMAKE_BUILD_TYPE=MinSizeRel -DROUTER=ON -DMEMORY_PROFILE="${MEMORY_PROFILE:-64}" \
  -DENABLE_AGGRESSIVE_OPT="${ENABLE_AGGRESSIVE_OPT:-OFF}" \
  -DCMAKE_C_FLAGS="-ffile-prefix-map=/tree=." -DCMAKE_EXE_LINKER_FLAGS="-static"
# OpenWrt GCC 14.3 can crash returning a make jobserver token during LTO.
jobs=3
if [[ ${ENABLE_AGGRESSIVE_OPT:-OFF} == ON ]]; then jobs=1; fi
cmake --build "$obj" --target "$2" -j"$jobs"
[[ "$2" == all ]] || exit 0
pkg=$(mktemp -d)
trap 'rm -rf "$obj" "$pkg"' EXIT
mkdir -p "$pkg"/{CONTROL,usr/lib/iptv-gateway,etc/init.d,usr/bin,usr/share/iptv-gateway}
for prog in iptv-gateway rtp2httpd; do
  install -m755 "$obj/$prog" "$pkg/usr/lib/iptv-gateway/$prog"
  bin="$pkg/usr/lib/iptv-gateway/$prog"
  "${cc%gcc}strip" "$bin"
  file "$bin"
  readelf -h "$bin" | grep -E 'Machine:|Data:|Class:|Flags:'
  if readelf -d "$bin" | grep -q NEEDED; then echo 'Unexpected shared library'; exit 1; fi
  case "$arch" in
    mipsel*) readelf -h "$bin" | grep -q MIPS ;;
    aarch64*) readelf -h "$bin" | grep -q AArch64 ;;
    arm*) readelf -h "$bin" | grep -q ARM ;;
    *) exit 2 ;;
  esac
done
ln -s ../lib/iptv-gateway/iptv-gateway "$pkg/usr/bin/iptv-gateway"
cp -R /tree/LICENSES "$pkg/usr/share/iptv-gateway/"
install -m755 /tree/deploy/openwrt/iptv-gateway.init "$pkg/etc/init.d/iptv-gateway"
# The vendor snapshot may have apk or opkg. Install the static files independently.
if [[ "$1" == *-bcm53xx-generic_* ]]; then
  [[ "$arch" == arm_cortex-a9 ]]
  tar -czf "/out/iptv-gateway-k2pb1-$arch.tar.gz" -C "$pkg" usr etc
  exit 0
fi
version=$(awk '/^project\(iptv_gateway VERSION/ {print $3}' /tree/CMakeLists.txt)
test -n "$version"
cat > "$pkg/CONTROL/control" <<EOF
Package: iptv-gateway
Version: ${version}-1
Architecture: $arch
Section: net
Priority: optional
Maintainer: IPTV Gateway <maintainer@example.invalid>
Description: Dual-stack IPTV gateway with private media backend
EOF
export SOURCE_DATE_EPOCH=1704067200
scripts/ipkg-build "$pkg" /out
tar -xOzf /out/iptv-gateway_${version}-1_*.ipk ./data.tar.gz | tar tzf -
