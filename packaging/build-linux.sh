#!/bin/sh
# Runs inside Alpine: a fully static binary that works on any distribution.
set -eu
apk add -q build-base curl xz perl pkgconf linux-headers openssl-dev openssl-libs-static python3
sh packaging/build-curl.sh --with-openssl
export PKG_CONFIG_PATH="$PWD/deps/lib/pkgconfig"
make test CXXFLAGS="-O2 -std=c++20 -Wall -Wextra -DYIKE_FIND_CA" LDFLAGS="-static -s" \
  CURL_CFLAGS="$(pkg-config --static --cflags libcurl)" CURL_LIBS="$(pkg-config --static --libs libcurl)"
curl -fsSL --retry 3 -o deps/licenses/openssl.txt "https://raw.githubusercontent.com/openssl/openssl/openssl-$(pkg-config --modversion openssl)/LICENSE.txt"
curl -fsSL --retry 3 -o deps/licenses/musl.txt https://raw.githubusercontent.com/bminor/musl/master/COPYRIGHT
