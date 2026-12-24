#!/bin/sh
# Builds a small static libcurl (HTTP/1.1 and TLS only) into ./deps for the release binaries.
# Usage: build-curl.sh --with-openssl | --with-schannel [configure options]
set -eu
V=8.24.0
SHA=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
mkdir -p deps && cd deps
D=$(pwd)
curl -fsSL --retry 3 -o curl.tar.xz "https://github.com/curl/curl/releases/download/curl-$(echo $V | tr . _)/curl-$V.tar.xz"
echo "$SHA  curl.tar.xz" | sha256sum -c -
tar xf curl.tar.xz
cd "curl-$V"
./configure --prefix="$D" --disable-shared --enable-static --disable-dependency-tracking \
  --disable-ldap --disable-ldaps --disable-ftp --disable-file --disable-dict --disable-telnet --disable-tftp \
  --disable-pop3 --disable-imap --disable-smtp --disable-gopher --disable-mqtt --disable-rtsp --disable-smb \
  --disable-manual --disable-docs --without-libpsl --without-libidn2 --without-nghttp2 --without-brotli --without-zstd \
  --without-zlib --without-libssh2 --without-librtmp "$@" > configure.log || { tail -40 configure.log; exit 1; }
make -j"$(nproc)" -C lib > /dev/null
make -C lib install > /dev/null
make -C include install > /dev/null
mkdir -p "$D/lib/pkgconfig" "$D/licenses"
cp libcurl.pc "$D/lib/pkgconfig/"
cp COPYING "$D/licenses/curl.txt"
