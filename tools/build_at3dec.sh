#!/bin/sh
# Build the built-in audio decoder (tools/at3dec.exe) that gets embedded into
# IndexPSPAudioEditor as a Win32 RCDATA resource.
#
# The executable started life as an ATRAC3+ decoder for PSPBGM.BIN; it is now a
# general "decode anything FFmpeg knows" helper used by the Other tab.  It still
# links only the pieces we enable here, so the binary stays a few megabytes
# instead of the ~90 MB of a full ffmpeg.exe.
#
# Why a separate executable instead of linking libav* into the editor:
#   * FFmpeg is LGPL-2.1-or-later; keeping it in its own process keeps the editor
#     MIT-licensed and makes the FFmpeg build trivially replaceable (LGPL 6).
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

build="$src/build-anydec"
mkdir -p "$build"
cd "$build"

# --target-os is mandatory: w64devkit reports uname -s = Windows_NT, which the
# FFmpeg configure script does not recognise.
"$src/configure" \
  --target-os=mingw32 --arch=x86_64 \
  --disable-everything --disable-programs --disable-doc --disable-network \
  --disable-autodetect --disable-asm --disable-shared --enable-static \
  --enable-protocol=file --enable-swresample \
  --enable-demuxer=wav --enable-demuxer=w64 --enable-demuxer=ogg --enable-demuxer=mp3 \
  --enable-demuxer=flac --enable-demuxer=aac --enable-demuxer=mov --enable-demuxer=asf \
  --enable-demuxer=aiff --enable-demuxer=au --enable-demuxer=caf --enable-demuxer=adx \
  --enable-demuxer=vag --enable-demuxer=hca --enable-demuxer=xwma --enable-demuxer=matroska \
  --enable-demuxer=avi --enable-demuxer=mpegps --enable-demuxer=wv --enable-demuxer=tta \
  --enable-demuxer=ape --enable-demuxer=qoa --enable-demuxer=sbc --enable-demuxer=dsf \
  --enable-demuxer=oma --enable-demuxer=wsaud \
  --enable-parser=mpegaudio --enable-parser=aac --enable-parser=flac \
  --enable-parser=vorbis --enable-parser=opus --enable-parser=ac3 \
  --enable-parser=adx --enable-parser=cook \
  --enable-decoder=pcm_u8 --enable-decoder=pcm_s8 \
  --enable-decoder=pcm_s16le --enable-decoder=pcm_s16be \
  --enable-decoder=pcm_s24le --enable-decoder=pcm_s24be \
  --enable-decoder=pcm_s32le --enable-decoder=pcm_s32be \
  --enable-decoder=pcm_f32le --enable-decoder=pcm_f32be --enable-decoder=pcm_f64le \
  --enable-decoder=pcm_alaw --enable-decoder=pcm_mulaw \
  --enable-decoder=adpcm_ms --enable-decoder=adpcm_ima_wav --enable-decoder=adpcm_ima_qt \
  --enable-decoder=adpcm_yamaha --enable-decoder=adpcm_psx --enable-decoder=adpcm_adx \
  --enable-decoder=adpcm_dtk --enable-decoder=adpcm_ct --enable-decoder=adpcm_sbpro_3 \
  --enable-decoder=adpcm_thp --enable-decoder=adpcm_thp_le --enable-decoder=adpcm_ima_dk4 \
  --enable-decoder=adpcm_ima_dk3 --enable-decoder=adpcm_ea --enable-decoder=adpcm_ea_r1 \
  --enable-decoder=adpcm_ea_r2 --enable-decoder=adpcm_ea_r3 --enable-decoder=adpcm_ea_xas \
  --enable-decoder=adpcm_ima_ssi --enable-decoder=adpcm_xa --enable-decoder=adpcm_ima_apc \
  --enable-decoder=adpcm_ima_oki --enable-decoder=adpcm_ima_ws --enable-decoder=adpcm_ima_amv \
  --enable-decoder=atrac1 --enable-decoder=atrac3 --enable-decoder=atrac3al \
  --enable-decoder=atrac3p --enable-decoder=atrac3pal --enable-decoder=atrac9 \
  --enable-decoder=mp3float --enable-decoder=aac --enable-decoder=aac_latm \
  --enable-decoder=vorbis --enable-decoder=opus --enable-decoder=cook \
  --enable-decoder=qdm2 --enable-decoder=qdmc --enable-decoder=gsm --enable-decoder=gsm_ms \
  --enable-decoder=wmav1 --enable-decoder=wmav2 --enable-decoder=wmapro \
  --enable-decoder=wmalossless --enable-decoder=hca --enable-decoder=sbc \
  --enable-decoder=alac --enable-decoder=flac --enable-decoder=wavpack \
  --enable-decoder=tta --enable-decoder=ape --enable-decoder=qoa \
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
echo "ok: tools/at3dec.exe rebuilt (broad format support)"