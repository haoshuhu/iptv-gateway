#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
export UV_CACHE_DIR="$PWD/build/uv-cache"
export PATH="$PWD/build/dev/bin:$PATH"
mkdir -p build/e2e/build
cp -R third_party/rtp2httpd/{scripts,e2e,pyproject.toml,uv.lock} build/e2e/
backend="${1:-build/release/rtp2httpd}"
gateway="$(dirname "$backend")/iptv-gateway-test"
# Never overwrite a previously executed Mach-O in place on macOS.
stage=$(mktemp build/e2e/build/worker.XXXXXX)
cp "$backend" "$stage"
chmod 755 "$stage"
mv -f "$stage" build/e2e/build/rtp2httpd
cd build/e2e
patch -f -F 0 -p1 < ../../tests/media-timeout.patch
R2H_E2E_NO_DEV=1 bash scripts/run-e2e.sh -p 1 -k 'unix_socket or test_ipv6 or test_multicast or test_rtsp_eof'
cd ../..
build/e2e/.venv/bin/python -B tests/rtsp.py "$gateway"
