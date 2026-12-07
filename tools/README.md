# tools/

Build-time inputs, not shipped source.

## at3dec.exe — the built-in ATRAC3+ decoder

`at3dec.exe` is a tiny FFmpeg-based decoder (~1.2 MB after `strip`). It is
compiled into the editor as a Win32 `RCDATA` resource (`res/decoder.rc`, resource
id `1`), extracted to the application directory on first use, and invoked as a
child process:

```
at3dec <in.at3> <out.wav> [max_frames]
```

`in.at3` is a PSPBGM member (a complete RIFF/WAVE carrying ATRAC3+), `out.wav` is
16-bit stereo PCM at the source sample rate, and `max_frames` truncates to the
track's `fact[0]` sample count so the RIFF block padding never reaches the
speaker.

Because it ships inside the executable pair, preview and "export WAV" work with
no external `ffmpeg.exe` or Sony `at3tool.exe` installed.

### Rebuilding it

```sh
# ffmpeg-7.1 sources, e.g. https://ffmpeg.org/releases/ffmpeg-7.1.tar.xz
W64DEVKIT=/path/to/w64devkit tools/build_at3dec.sh /path/to/ffmpeg-7.1
```

The script configures FFmpeg with `--disable-everything` plus only the `atrac3p`
decoder, the `wav` demuxer, the `file` protocol and `swresample`, then links
`at3dec.c` against the static archives. Notes worth keeping:

* `--target-os=mingw32 --arch=x86_64` is mandatory — w64devkit reports
  `uname -s` as `Windows_NT`, which `configure` does not recognise.
* The configure name of the decoder is `atrac3p`, **not** `atrac3plus`
  (`atrac3plus` is the runtime descriptor; `--enable-decoder=atrac3plus` matches
  nothing and silently produces `CONFIG_ATRAC3P_DECODER` undefined).
* `configure` needs a POSIX-style writable `TMPDIR` (`C:/...`, not `/c/...`)
  *and* writable `%TMP%`/`%TEMP%` for the compiler probes.

The prebuilt binary is intentionally `.gitignore`d; `build_mingw.bat` requires it
and `CMakeLists.txt` warns and continues without it.

### Licensing

The bundled decoder is FFmpeg 7.1, **LGPL-2.1-or-later**, built with the minimum
set of components needed for ATRAC3+ playback. It runs as a separate process, so
the editor itself stays MIT-licensed. The full licence text ships as
`licenses/FFMPEG_LGPLv2.1.txt`; FFmpeg corresponding source is available from
<https://ffmpeg.org/download.html>, and the exact build recipe is the script in
this directory.

`at3dec.c` is the only file here that is part of this project (MIT); FFmpeg is
not modified.