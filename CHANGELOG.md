# Changelog


## Unreleased

- add a 100% C++17 implementation under `cpp/` (core + CLI + Win32 GUI, no dependencies)
- C++ self tests cover ADPCM round trip, container fixture, WAV, VAGp and the real file
- cross-checked: C++ and Python WAV exports are byte-identical

## 0.1.0 - 2026-12-03

* First public release.
* Container / section / sample parsing (`PPHD`, `PPPG`, `PPTN`, `PPVA`).
* Audio base resolved to `section + 0x800` (empirically, 2923 samples).
* PS-ADPCM decode (int + MFAudio-compatible float) and encode.
* WAV import/export, VAGp wrapper, structural report, CLI and tkinter GUI.
* Same-length replacement with automatic re-read verification.
