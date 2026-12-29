#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
aggressive=OFF
suffix=
if [ "${1:-}" = --aggressive ]; then
  aggressive=ON
  suffix=-aggressive
  shift
fi
target=${1:?k2pb1, mt7620, mt7621, mt7623 or filogic}
default=64
if [ "$target" = k2pb1 ]; then default=128; fi
profile=${MEMORY_PROFILE:-$default}
case "$profile" in 64|128|256) ;; *) echo 'MEMORY_PROFILE must be 64, 128 or 256.' >&2; exit 2;; esac
tools/get-sdk.sh "$target"
sdk=$(awk -v t="$target" '$1==t {print $4}' deploy/openwrt/sdk.lock)
output="dist/openwrt-$target-${profile}mib$suffix"
mkdir -p "$output"
docker run --rm --platform linux/amd64 --network none -e "MEMORY_PROFILE=$profile" -v "$PWD:/tree:ro" \
  -e "ENABLE_AGGRESSIVE_OPT=$aggressive" \
  -v "$PWD/$output:/out" -v "iptvgw-sdk-$target:/work" -w /work \
  iptv-builder:amd64 bash /tree/deploy/openwrt/build.sh "$sdk" "${2:-all}"
