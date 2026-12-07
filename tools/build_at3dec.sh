#!/bin/sh
# Build the built-in ATRAC3+ decoder (tools/at3dec.exe) that gets embedded into
# IndexPSPAudioEditor as a Win32 RCDATA resource.
#
# Why a separate executable instead of linking libav* into the editor:
#   * FFmpeg is LGPL-2.1-or-later; keeping it in its own process keeps the editor
#     MIT-licensed and makes the FFmpeg build trivially replaceable (LGPL §6).
#   * Only a bare ATRAC3+ decoder is needed, so the resulting binary is ~1.2 MB
#     after strip instead of a ~90 MB full ffmpeg.exe.
#
# Requirements
#   * w64devkit (gcc/make/sh/strip/ar) on PATH, or W64DEVKIT pointing at it.
#   * ffmpeg-7.1 sources somewhere writable (default: ../../toolchain/ffmpeg-7.1).
#   * xz + tar to unpack the release tarball if the sources are missing.
#
# Usage
#   tools/build_at3dec.sh [path-to-ffmpeg-sources]
#
# Output: tools/at3dec.exe
set -e

here=$(cd "$(dirname "$0")" && pwd)
root=$(dirname "$here")

if [ -n "$W64DEVKIT" ]; then
  PATH="$W64DEVKIT/bin:$PATH"
  export PATH
fi
command -v gcc >/dev/null 2>&1 || { echo "error: gcc not found (set W64DEVKIT)" >&2; exit 1; }

src=${1:-"$root/../toolchain/ffmpeg-7.1"}
if [ ! -f "$src/configure" ]; then
  echo "error: no FFmpeg sources at $src" >&2
  echo "       download https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz and unpack it," >&2
  echo "       or pass the path as the first argument." >&2
  exit 1
fi

# configure needs a POSIX-style writable temp dir (w64devkit's sh rejects /c/...),
# and the compiler needs %TMP%/%TEMP% to be writable too.
tmp="$root/build/tmp/at3dec"
mkdir -p "$tmp"
TMPDIR=$(cygpath -m "$tmp" 2>/dev/null || echo "$tmp")
export TMPDIR
TMP="$tmp"; TEMP="$tmp"; export TMP TEMP

build="$src/build-at3dec"
mkdir -p "$build"
cd "$build"

# --target-os is mandatory: w64devkit reports uname -s = Windows_NT, which the
# FFmpeg configure script does not recognise.
"$src/configure" \
  --target-os=mingw32 --arch=x86_64 \
  --disable-everything --disable-programs --disable-doc --disable-network \
  --disable-autodetect --disable-asm --disable-shared --enable-static \
  --enable-decoder=atrac3p --enable-decoder=pcm_s16le \
  --enable-demuxer=wav --enable-protocol=file --enable-swresample \
  --prefix="$build/out"

make -j"$(nproc 2>/dev/null || echo 4)"
make install

# The decoder's *configure* name is atrac3p (the runtime descriptor is called
# atrac3plus); --enable-decoder=atrac3plus matches nothing and silently leaves
# CONFIG_ATRAC3P_DECODER undefined.
grep -q '^#define CONFIG_ATRAC3P_DECODER 1' config.h || {
  echo "error: ATRAC3+ decoder was not enabled" >&2
  exit 1
}

gcc -O2 -I"$build" -o "$here/at3dec.exe" "$here/at3dec.c" \
  "$build/libavformat/libavformat.a" \
  "$build/libavcodec/libavcodec.a" \
  "$build/libswresample/libswresample.a" \
  "$build/libavutil/libavutil.a" \
  -lws2_32 -lsecur32 -lbcrypt -lole32 -luuid -lshell32 -luser32

strip "$here/at3dec.exe"
ls -l "$here/at3dec.exe"
echo "ok: $here/at3dec.exe"