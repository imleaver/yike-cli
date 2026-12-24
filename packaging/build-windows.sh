#!/bin/sh
# Runs inside MSYS2 UCRT64. TLS comes from Windows itself (Schannel).
set -eu
sh packaging/build-curl.sh --with-schannel
export PKG_CONFIG_PATH="$PWD/deps/lib/pkgconfig"
mkdir -p build
windres packaging/yike.rc -o build/yike-res.o
make test BIN=build/yike.exe EXTRA_OBJS=build/yike-res.o LDFLAGS="-static -s" \
  CXXFLAGS="-O2 -std=c++20 -Wall -Wextra -DNOMINMAX -DWIN32_LEAN_AND_MEAN -D_FILE_OFFSET_BITS=64" \
  CURL_CFLAGS="$(pkg-config --static --cflags libcurl) -DCURL_STATICLIB" CURL_LIBS="$(pkg-config --static --libs libcurl) -lshell32"
cp /ucrt64/share/licenses/crt/COPYING.MinGW-w64-runtime.txt deps/licenses/mingw-w64-runtime.txt
