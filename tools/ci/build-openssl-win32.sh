#!/usr/bin/env bash
# Build the static 32-bit OpenSSL the Windows MinGW32 client links, from a
# pinned release. MSYS2 dropped mingw-w64-i686-openssl from the MINGW32 repo.
#
#   tools/ci/build-openssl-win32.sh <prefix> [download cache]
#
# Installs headers and static libraries into <prefix>; pass it to CMake as
# OPENSSL_ROOT_DIR. Does nothing when <prefix> already holds this build.
set -euo pipefail
version=3.5.9
sha256=603f5602e2eef00d77fbd429d34dcd5822bb301757a1bc9cdb24c670f1eb859a
prefix=${1:?usage: build-openssl-win32.sh <prefix> [download cache]}
cache=${2:-${TMPDIR:-/tmp}/openssl-download}
stamp="openssl $version mingw32"
if [ "$(cat "$prefix/BUILD-STAMP" 2>/dev/null)" = "$stamp" ]; then
  exit 0
fi
mkdir -p "$cache"
tarball=$cache/openssl-$version.tar.gz
if [ ! -f "$tarball" ] || [ "$(sha256sum "$tarball" | cut -d' ' -f1)" != "$sha256" ]; then
  curl -fsSL --retry 5 --retry-all-errors -o "$tarball.part" "https://github.com/openssl/openssl/releases/download/openssl-$version/openssl-$version.tar.gz"
  actual=$(sha256sum "$tarball.part" | cut -d' ' -f1)
  if [ "$actual" != "$sha256" ]; then
    echo "openssl-$version.tar.gz: SHA-256 $actual, expected $sha256" >&2
    rm -f "$tarball.part"
    exit 1
  fi
  mv "$tarball.part" "$tarball"
fi
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tar -xzf "$tarball" -C "$work"
cd "$work/openssl-$version"
rm -rf "$prefix"
perl ./Configure mingw no-shared no-tests no-docs no-apps \
  --prefix="$prefix" --libdir=lib
make -j "$(nproc)" build_libs
make install_dev
echo "$stamp" > "$prefix/BUILD-STAMP"
