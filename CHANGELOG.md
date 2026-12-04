# Changelog

## v0.2.0
- **Repository is now 100% C++** (Python implementation moved to the `python-legacy` branch)
- New dark themed Win32 GUI: header strip, owner-drawn buttons, accent colour, per-row duration
- **Added audio preview** (试听 / 停止) via `PlaySoundW(SND_MEMORY)`
- `--shot out.bmp [file]` headless screenshot mode for docs/CI
- CI now builds and tests only the C++ target

## v0.1.0
- First public release: parser, PS-ADPCM codec, WAV export, in-place replace, VAG wrapper, CLI + GUI