#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
target=${1:?SDK target}
set -- $(awk -v t="$target" '$1==t' deploy/openwrt/sdk.lock)
[ "$#" = 5 ] || exit 2
mkdir -p build/sdk
cd build/sdk
check() { printf '%s  %s\n' "$5" "$4" | shasum -a 256 -c -; }
if [ -f "$4" ] && check "$@"; then exit; fi
curl --retry 3 -fLsS --connect-timeout 25 -C - "https://downloads.openwrt.org/releases/$2/targets/$3/$4" -o "$4"
check "$@"
