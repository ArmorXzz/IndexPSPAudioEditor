# Encoding a BGM track (WAV → ATRAC3+)

The PSP has no free ATRAC3+ encoder.  `ffmpeg` decodes `atrac3p` fine (that is the decoder this
editor embeds for preview) but it cannot *write* ATRAC3+ — the format is only produced by Sony's
`at3tool`.  So the BGM replacement path is:

```
your.wav ──► resample to the track rate (44100 Hz) ──► 16-bit stereo WAV ──► at3tool -e ──► AT3 member
```

Everything except the `at3tool` step happens inside the editor.

## What the editor does

1. `Psbgm::replace_from_wav()` asks the track for its `rate` (44100 Hz for every retail track) and
   resamples the input with a windowed-sinc kernel (`Pspsnd::resample`, 12-tap Blackman window,
   `cutoff = min(1, dst/src)` so downsampling is low-passed too).
2. It writes a temporary **44-byte-header, 16-bit, 2-channel** WAV next to the container
   (`ipsaudio_encode.tmp.wav`) — exactly the layout `at3tool` accepts.
3. It runs `at3tool -e [-loop S E] tmp.wav tmp.at3`.  `S`/`E` are *music* sample indices, the same
   numbers shown in the loop editor, so the loop you set in the UI is written verbatim.
4. The resulting AT3 is validated (RIFF/WAVE, `0xfffe` + `{E923AABF-CB58-4471-A119-FFFA01E4CE62}`,
   `fact`, `data`) and staged as the new member; the container table is rebuilt on *Apply and save*.

`at3tool` itself stamps the RIFF: `fact[0]` = encoded sample count, `fact[1]` = the encoder's
lead-in bias, and `smpl.start/end = music coordinates + fact[1]`.  That is why the editor never
patches `fact` by hand — see `docs/PSPBGM_AT3.md` in the parent project for the measurements.

## Getting `at3tool`

`at3tool.exe` ships with the PSP SDK (and with tools such as AT9/AT3 Converter).  Point the editor
at it once:

- GUI: *Replace audio…* on a BGM slot → pick a `.wav` → choose `at3tool.exe`;
- CLI: `--at3tool PATH`, or the `encoder=` key in `IndexPSPAudioEditor.ini`.

The editor also looks in its own directory, `tools\`, and the usual install locations
(`C..H:\Program Files[ (x86)]\AT9_AT3_ Converter\at3tool\at3tool.exe`, `…\ATRAC\PSP_at3tool.exe`).
It is **not** redistributed here (Sony tool, no redistribution licence).

## Command line

```text
indexpspaudio <in.PSPBGM> bgmencode --wav new.wav [--rate 44100] [--loop S E]
                                    [--at3tool PATH] -o out.at3
indexpspaudio <in.PSPBGM> bgmreplace --idx 15 --wav new.wav [--loop S E]
                                    [--at3tool PATH] -o PSPBGM_new.BIN
```

`--rate` defaults to 44100.  `--loop` is optional; without it `at3tool` writes a plain one-shot
track (the game then plays it once, because `sceAtracSetLoopNum(-1)` runs on a track without an
`smpl` chunk).

## Measured behaviour

| input | result |
|---|---|
| 48 kHz stereo, 2 s (96,000 frames) | 88,200 frames @ 44.1 kHz → ATRAC3+, `fact[0] = 88200` |
| 22.05 kHz mono, 2 s (44,100 frames) | 88,200 frames @ 44.1 kHz → ATRAC3+ |
| 3 s @ 44.1 kHz, `-loop 22050 110250` | `fact = (132300, 4069)`, `smpl = (26119, 114319)` |

## Caveats

- ATRAC3+ is lossy and the retail tracks are already encoded, so re-encoding a decoded track loses
  a generation.  Start from the original WAV whenever possible.
- Loop points are in *frames of the new file*: if the new audio is a different length, the loop you
  set is written as given — check it on the bar before applying.
- The `smpl` chunk only exists if `at3tool` was told about a loop; a one-shot replacement drops the
  loop, which the game obeys.