#!/usr/bin/env bash
# Pins Mbed TLS (Apache 2.0) in vendor/mbedtls, for the secure connection to Archipelago rooms. The 3DS build uses devkitPro's.
set -euo pipefail
SRC=$(cd "$(dirname "$0")/.." && pwd)/vendor/mbedtls
TAG=v3.6.8
[ "$(git -C "$SRC" describe --tags 2>/dev/null || true)" = "$TAG" ] && exit 0
rm -rf "$SRC"
git -c advice.detachedHead=false clone -q --depth 1 --branch "$TAG" https://github.com/Mbed-TLS/mbedtls.git "$SRC"
