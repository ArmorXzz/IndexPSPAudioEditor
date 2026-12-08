# Other audio formats

`IndexPSPAudioEditor` was written for the two containers of the Shade engine
(`PSPSND.BIN` with PS-ADPCM samples, `PSPBGM.BIN` with ATRAC3plus tracks), but the
same embedded decoder can open almost any audio file you throw at it. This
document describes what the **Other** tab accepts, how it recognises files, the
two non-standard wrappers that show up in the wild, and what it deliberately
refuses.

## 1. How files are recognised

Recognition is by **content first, extension last**. For every candidate file the
scanner reads the first 64 KiB and applies these tests in order:

| Test | Result |
|---|---|
| `IF PACKTYPE==2` at offset 0 | `.vpk` pack (see §3) — expanded into one row per track |
| `IF PACKTYPE==0` at offset 0 | `.vaw` (YuzuSoft / Falcom wrapper, see §2) |
| 16 spaces then `OGG ` inside the first 64 bytes | `.wgq` (YuzuSoft letterhead Ogg, see §4) |
| `RIFF` at 0 … `WAVE` at 8 | WAV / RIFF container |
| `RIFF` anywhere in the first 4 KiB, followed by `WAVE` | RIFF container with a letterhead |
| `OggS` | Ogg (Vorbis / Opus / FLAC) |
| `ID3` or a validated MPEG audio frame | MP3 |
| `fLaC` | FLAC |
| `ftyp` at offset 4 | MP4 / M4A / AAC in MP4 |
| `0x30 0x26 0xB2 0x75 0x8E 0x66 0xCF 0x11` | ASF / WMA |
| `FORM` … `AIFF` / `AIFC` | AIFF |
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

An MP3 is only claimed when the first bytes form a **real** MPEG frame header:
version ≠ reserved, layer ≠ reserved, bitrate index ≠ 15, sample-rate index ≠ 3,
and a second sync word must exist exactly one frame length later (the length is
computed from the tables for Layer I/II/III and MPEG-1/2). A loose `0xFF 0xEx`
test is not enough — UTF-16LE text files start with `FF FE`, and an earlier build
therefore listed Chinese `.txt` files as MP3.

Extension fallback (`vaw`, `wav`, `ogg`, `mp3`, `flac`, `m4a`, `aac`, `wma`,
`aif`, `aiff`, `au`, `caf`, `at3`, `vag`, `adx`, `hca`, `dsf`, `wv`, `tta`,
`ape`, `qoa`, `sbc`, `raw`) only decides whether the file is *offered* to the
decoder when the magic is inconclusive.

Finally, an extension **denylist** is applied when and only when the magic is
inconclusive. These are never audio:

```
.txt .log .md .ini .cfg .json .xml .html .htm .csv .bat .cmd .ps1 .py .js .css
.c .h .cpp .hpp .exe .dll .sys .ttf .otf .bmp .png .jpg .jpeg .gif .ico
.zip .7z .rar .iso .sav .db .mdb .lnk .url .chm .pdf .doc .docx
```

The denylist runs *after* magic sniffing, so a `.dat` that really starts with
`RIFF` is still offered to the decoder.

## 2. The VAW wrapper

`YuzuSoft` / `Falcom` sound folders (`SDB\vaw`, `SDB\vaw\se`, `SDB\vaw\sys`, …)
contain `.vaw` files that are **not** a real format: each file is

```
offset 0x00   64 bytes of ASCII, identical in every file:
              "IF PACKTYPE==0  CUT THIS 64 BYTE THEN REMAKE WAV PACKTYPE=0     "
offset 0x40   a complete RIFF/WAVE file
```

Measured on `E:\Program Files (x86)\YuzuSoft\狂之血\SDB\vaw` (146 `.vaw` files,
100 % identical letterhead):

```
ame.vaw         289,228 bytes   payload 289,164   PCM, mono, 22050 Hz, 16 bit, 6.555 s
aruki1.vaw      123,406 bytes   payload 123,342   PCM, mono, 22050 Hz, 16 bit, 2.794 s
baibu.vaw        16,946 bytes   payload  16,882   PCM, mono, 96000 Hz, 24 bit, 5.842 s
```

`baibu.vaw` / `baibu_fo.vaw` are the two high-resolution files of that folder:
mono, **96 kHz, 24 bit**. The editor converts 8/16/24/32-bit integer PCM and
32/64-bit float PCM to 16-bit on load, so they preview correctly (the rate is
kept, and anything above 48 kHz is resampled before playback on old sound
hardware).

That is why PSound and PotPlayer can play these files directly: after the 64-byte
letterhead the bytes are already a valid WAV. The author of the conversion tool
left the instruction in the file itself.

The editor therefore:

* **scans** the file as `${name, VAW, rate, ch, bits, length, size}` with `off=64`;
* **plays** it by slicing from `0x40` and handing the slice to the decoder;
* **exports** it with `-o out.wav` by copying the slice (no re-encoding, bit exact).

## 3. The VPK pack (YuzuSoft)

`SDB\cdvaw\{aa,bb,cc}.vpk` are not ordinary archives: they are a **concatenation
of letterheaded Ogg Vorbis streams**, 108 bytes of header in front of each:

```
offset +0x00   64 bytes ASCII, identical in every record:
               "IF PACKTYPE==2  CUT THIS 108BYTETHEN REMAKE OGG PACKTYPE=2     "
offset +0x40   44 bytes of a *fake* RIFF/WAVE header
                 +0x00 "RIFF"
                 +0x04  u32 = 36 + data_size          (little endian)
                 +0x08 "WAVEfmt "
                 +0x10  u32 = 16                      (fmt chunk size)
                 +0x14  u16 = 1                       (PCM)
                 +0x16  u16 = 1                       (mono — not the truth)
                 +0x18  u32 = 44100                   (sample rate)
                 +0x1C  u32 = 88200                   (byte rate)
                 +0x20  u16 = 2                       (block align)
                 +0x22  u16 = 16                      (bits)
                 +0x24 "data"
                 +0x28  u32 = data_size
offset +0x6C   a complete Ogg Vorbis stream ("OggS" … EOS page)
```

`data_size` is *not* the size of the Ogg stream. It equals
`granule_position * 2` of the EOS page, i.e. the size the file would have if the
Ogg were decoded to 16-bit stereo PCM. Anything that trusts `data_size` walks off
the record; the reader below walks the Ogg pages instead.

Measured on *狂之血*:

| file | size | records | first serial | last record ends at |
|---|---:|---:|---|---|
| `aa.vpk` | 43,720,195 | 856 | `0x6AA5xxx` | EOF, exact |
| `bb.vpk` | 21,658,166 | 501 | `0x14BBxxx` | EOF, exact |
| `cc.vpk` | 20,373,367 | 401 | `0x14BAxxx` | EOF, exact |
| **total** | | **1,758** | | |

The scanner turns every record into one row named `<file>#<n>` (e.g. `aa.vpk#1`),
with `off` = start of the Ogg stream, `rate` from the Vorbis identification
header, and `duration` from the granule of the EOS page. Playback and `Export
WAV…` slice exactly that stream, so no re-encoding happens and the Ogg bytes stay
untouched.

## 4. The WGQ letterhead Ogg

`SDB` also contains 30 `*.wgq` files: 64 bytes of letterhead (`16 spaces`, then
`"OGG "`, then spaces) followed by an Ogg Vorbis stream at `+0x40`. Measured:

```
BGM14_1.wgq      89,706 bytes   3.825 s
BGM14_2.wgq   3,397,788 bytes  139.289 s
BGM15.wgq     2,955,159 bytes  124.484 s
```

They are handled by the same "letterhead" path as `.vaw`, except that the payload
is Ogg rather than RIFF; the duration is read from the last Ogg page's granule in
the final 128 KiB of the file, so scanning a folder does not decode anything.

## 5. What is *not* audio (measured)

Running the scanner over `E:\Program Files (x86)\YuzuSoft\狂之血\SDB` (2,172 files)
gives **1,934 accepted / 238 skipped**. The accepted set is 1,788 Ogg (1,758 from
the three `.vpk` packs + 30 `.wgq`) and 146 VAW. Everything else is correctly
rejected:

| extension | what it really is |
|---|---|
| `.dwq`, `.gpk` | **PNG** images (`ev0.gpk` is 482 MB) |
| `.mml` | plain text BGM sequence (`bgm02_1 [0: bgm02_2]`) |
| `.xtx` | text script (`modename backlog … printLines 1`) |
| `.tbl` | `VOICEFLAGANDNAME` — voice flag / name table |
| `.vtb` | name table (`aa020001 …`) |
| `.gtb` | binary table |
| `.spt`, `.fxf`, `.dat`, `.raw` | sprites, effects, tables, one 1,184-byte blob |
| `.org`, `.sav` | save files (`FILE INFO`) |

## 6. Decoder coverage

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

## 7. Command line

```
indexpspaudio <file> other-list [--json]      (file *or* folder)
indexpspaudio <file> other-wav -o OUT.wav [--decoder PATH]
```

`other-list` on a folder prints one line per accepted file:

```
root      E:\...\SDB (folder)
files     1934 (skipped 238)
name                         format      rate      ch   bits   off  duration
aa.vpk#1                     OGG        44100       2     16   108     3.704
BGM14_1.wgq                  OGG        44100       2     16    64     3.825
ame.vaw                      VAW        22050       1     16    64     6.555
```

`off` is the payload offset inside the file (64 for `.vaw` / `.wgq`, 108 for a
`.vpk` record), which is exactly the column that makes these wrappers verifiable.
With `--json` the same data is printed as
`{"root":…,"dir":true,"count":N,"skipped":M,"items":[{…}]}` where each item has
`i, name, path, kind, size, off, rate, ch, bits, frames, dur, wav, ok`.

## 8. Limits

* Files that need a container the build does not include (for example audio-only
  streams in containers not listed above) are reported as `Unknown`.
* Multi-hour files are decoded fully in memory when previewing; keep an eye on RAM.
* `.gpk` / `.dwq` are images, not audio, and are not opened at all — use an
  image tool for them.