# Other audio formats

`IndexPSPAudioEditor` was written for the two containers of the Shade engine
(`PSPSND.BIN` with PS-ADPCM samples, `PSPBGM.BIN` with ATRAC3plus tracks), but the
same embedded decoder can open almost any audio file you throw at it.  This
document describes what the **Other** tab accepts, how it recognises files, and
where the one non-standard wrapper in the wild comes from.

## 1. How files are recognised

Recognition is by **content first, extension second**.  For every candidate file
the scanner reads the first 64 KB and applies these tests in order:

| Test | Result |
|---|---|
| `IF PACKTYPE==0` at offset 0 | `.vaw` (Falcom / YuzuSoft wrapper) |
| `RIFF` at 0 … `WAVE` at 8 | WAV / RIFF container |
| `RIFF` anywhere in the first 4 KB, followed by `WAVE` | RIFF container with a letterhead (same as `.vaw`, generic) |
| `OggS` | Ogg (Vorbis / Opus / FLAC) |
| `ID3` or `0xFF 0xEx` sync | MP3 |
| `fLaC` | FLAC |
| `ftyp` at offset 4 | MP4 / M4A / AAC in MP4 |
| `0x30 0x26 0xB2 0x75 0x8E 0x66 0xCF 0x11` | ASF / WMA |
| `FORM` … `AIFF` / `AIFC` | AIFF |
| `.snd` or `0x00000000` + `.snd` magic | AU / SND |
| `caff` | CAF |
| `0x80 0x00` + `(c)ATRAC3` | Sony ATRAC3 / ATRAC3plus (`.at3`) |
| `VAGp` / `pGAV` | Sony VAG |
| `ADX` | CRI ADX |
| `HCA\0` | CRI HCA |
| `DSD ` | DSF |
| `wvpk` | WavPack |
| `TTA1` | TTA |
| `MAC ` | Monkey's Audio |
| `qoaf` | QOA |
| `SBC\0` | SBC |

Extension fallback (`vaw`, `wav`, `ogg`, `mp3`, `flac`, `m4a`, `aac`, `wma`,
`aif`, `aiff`, `au`, `caf`, `at3`, `vag`, `adx`, `hca`, `dsf`, `wv`, `tta`,
`ape`, `qoa`, `sbc`, `raw`) only decides whether the file is *offered* to the
decoder when the magic is inconclusive.

## 2. The VAW wrapper

`YuzuSoft` / `Falcom` sound folders (`SDB\vaw\se`, `SDB\vaw\sys`, …) contain
`.vaw` files that are **not** a real format: each file is

```
offset 0x00   64 bytes of ASCII, identical in every file:
              "IF PACKTYPE==0  CUT THIS 64 BYTETHEN REMAKE WAV PACKTYPE=0      "
offset 0x40   a complete RIFF/WAVE file (PCM)
```

Measured on `E:\Program Files (x86)\YuzuSoft\狂之血\SDB\vaw` (146 `.vaw` files,
100 % identical letterhead):

```
ame.vaw         289,228 bytes   payload 289,164   PCM, mono, 22050 Hz, 16 bit, 6.555 s
aruki1.vaw      123,406 bytes   payload 123,342   PCM, mono, 22050 Hz, 16 bit, 2.794 s
at_dageki1.vaw   17,784 bytes   payload  17,720   PCM, mono, 22050 Hz, 16 bit, 0.399 s
```

That is why PSound and PotPlayer can play these files directly: after the 64-byte
letterhead the bytes are already a valid WAV.  The author of the conversion tool
left the instruction in the file itself ("cut this 64 byte, then remake WAV").

The editor therefore:

* **scans** the file as `${name, VAW, rate=22050, ch=1, bits=16, length, size}`
  with `off=64` (the column is shown by `other-list`);
* **plays** it by slicing from `0x40` and handing the slice to the decoder;
* **exports** `-o out.wav` by copying the slice (no re-encoding, bit exact);
* leaves files without the letterhead (plain `.wav`, `.ogg`, …) untouched.

One stray file in that folder, `sys\CHA2.raw`, is not audio (1,184 bytes starting
`00 06 44 35 …`); it is skipped and reported in the `skipped` list.

## 3. Decoder coverage

The embedded decoder is a FFmpeg 7.1 build with only audio kept:

* **demuxers (26)** — `wav`, `w64`, `ogg`, `mp3`, `flac`, `aac`, `mov`/`mp4`,
  `asf`, `aiff`, `au`, `caf`, `adx`, `vag`, `hca`, `xwma`, `matroska`, `avi`,
  `mpegps`, `wv`, `tta`, `ape`, `qoa`, `sbc`, `dsf`, `oma`, `wsaud`
* **decoders** — full PCM family (`u8/s8/s16le/s16be/s24le/s24be/s32le/s32be/
  f32le/f32be/f64le/f64be/alaw/mulaw`), 24 ADPCM variants (`adpcm_ms`,
  `ima_wav`, `ima_qt`, `yamaha`, `psx`, `adx`, `dtk`, `ct`, `sbpro_3`, `thp`,
  `thp_le`, …), `atrac1`, `atrac3`, `atrac3al`, `atrac3p`, `atrac3pal`,
  `atrac9`, `mp3float`, `aac`, `aac_latm`, `vorbis`, `opus`, `cook`, `qdm2`,
  `qdmc`, `gsm`, `gsm_ms`, `wmav1`, `wmav2`, `wmapro`, `wmalossless`, `hca`,
  `alac`, `flac`, `wavpack`, `tta`, `ape`, `qoa`, `sbc`
* **protocols** — `file` only; no network access at all.

`ATRAC3plus` is the one used by `PSPBGM.BIN`; PS-ADPCM (`adpcm_psx`) is decoded by
the editor's own code because the container stores bare frames without a header.

## 4. Command line

```
indexpspaudio other-list <file|folder> [--json]
indexpspaudio other-wav <file> -o OUT.wav
```

`other-list` prints one line per file:

```
  #  name          kind      rate   ch  bits   length      size
  0  ame.vaw       VAW      22050    1    16   6.555s    289228
```

With `--json` the same data is printed as
`{"root":…,"dir":true,"count":N,"skipped":M,"items":[{…}]}` where each item has
`i, name, path, kind, size, off, rate, ch, bits, frames, dur, wav, ok`.

`other-wav` writes decoded 16-bit PCM WAV.  For wrapped RIFF (VAW) the payload is
copied verbatim; for anything else the embedded decoder is invoked.

## 5. Web UI

`indexpspaudio-gui.exe --web` opens the player window in Edge/Chrome.  The third
tab ("Other") has:

* `Open folder…` — recursive scan of a directory
* `Open file…` — a single file
* the list itself (name, format, rate, channels, bits, length)
* click a row to preview, `Export WAV…` to write it out

By default the HTTP server picks a random free port and prints it; set
`IPSAUDIO_WEB_PORT=18080` (or any free port) to pin it.  `POST /api/quit` stops
the server.

## 6. Limits

* The **native** window (no `--web`) currently shows only the PSPSND and PSPBGM
  tabs; the Other tab lives in the web UI and the command line.
* Files that need a container the build does not include (for example video
  containers with audio-only streams not listed above) are reported as `Unknown`.
* Multi-hour files are decoded fully in memory when previewing; keep an eye on RAM.