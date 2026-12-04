# IndexPSPSNDEditor — C++ version (100% C++17)

A dependency-free C++17 implementation of the same tool as the Python package in the parent
directory. No Python, no third-party libraries: only the C/C++ standard library and, for the GUI,
plain Win32.

```
cpp/
  src/pspsnd.hpp      public interface (Sample / Section / Report / Pspsnd)
  src/pspsnd.cpp      container, PS-ADPCM, WAV, resampling, VAGp, structural report
  src/main.cpp        command line front end
  src/gui_win32.cpp   Win32 GUI (ListView + buttons + status bar)
  tests/test_core.cpp self tests (synthetic fixture + optional real file)
  tests/gui_smoke.cpp headless GUI harness that renders a screenshot
  CMakeLists.txt      CMake build
  build_mingw.bat     one-click MinGW-w64 build (sets TMP/TEMP inside the project)
  build_msvc.bat      one-click MSVC build
```

## Build

### MinGW-w64 (no installation needed)

```bat
build_mingw.bat
```

The script looks for `g++.exe` in `%W64DEVKIT%\bin` or `..\..\toolchain\w64devkit\bin`, then
`PATH`. It sets `TMP`/`TEMP` to `build\tmp` so builds also work in sandboxes that deny the user
temp directory.

### CMake

```bash
cmake -S cpp -B cpp/build
cmake --build cpp/build --config Release
ctest --test-dir cpp/build --output-on-failure
```

### MSVC

Open an *x64 Native Tools Command Prompt* and run `build_msvc.bat`.

## Usage

```text
indexpspsnd <PSPSND.BIN> check                          structural report (JSON)
indexpspsnd <PSPSND.BIN> list [--seg N]                 list sections / samples
indexpspsnd <PSPSND.BIN> dump --seg 5 --idx 1 -o a.wav  export one sample to WAV
indexpspsnd <PSPSND.BIN> repl --seg 5 --idx 1 --wav b.wav -o out.BIN
indexpspsnd <PSPSND.BIN> vag  --seg 5 --idx 1 -o a.vag  wrap as VAGp (for MFAudio / PSound)
```

`indexpspsnd-gui.exe` opens the same functionality in a Win32 window (open, export WAV,
replace WAV, save as; double-click a row to export).

## Verification (included in the tests)

* synthetic fixture: 2 sections / 2 samples / 0 problems, ADPCM round trip SNR 21.2 dB
* real `PSPSND.BIN` (The Index PSP, `ULJS00329`): `sections 2124 / samples 1301 / problems 0`
* sample `seg 5 #1`: `rate 22045`, `size 38064` bytes, decodes to **66612** samples
* `dump --seg 5 --idx 1` produces a WAV that is **byte-identical** to the Python implementation
  (133268 bytes, SHA-256 starts with `B3F114636898F065`)

## Format notes

* container header (little endian): `count / chunk=2048 / scale=64 / shift=15 / mask=0x7FFF`
* section start = `(entry >> 15) * 2048`; section layout: 0x20 prefix, `PPHD` at +0x20 (56 bytes,
  `+0x14` → `PPTN`, `+0x18` → `PPVA` directory header), `PPPG`, `PPTN`, `PPVA`
* **audio base = section start + 0x800** (verified on 2923 records: 98.8 % legal ADPCM headers,
  all other candidate formulas give 27 %–60 %)
* records are 16 bytes `(off, rate, size, -1)` relative to the audio base
* audio is raw PS-ADPCM, 16-byte frames of 28 samples, low nibble first, coefficients
  `{0/0, 60/0, 115/-52, 98/-55, 122/-60}`
* `frame[1] == 7` can appear in the middle of a stream — never stop decoding on it

## Known limitations (same as the Python version)

1. ADPCM rounding may differ by ±1 LSB from MFAudio (which accumulates in double and adds 0.5).
2. Sections 2 and 4 contain a tail record slightly past the section end; it is filtered out.
3. `v0.1` only supports **same-length** sample replacement (no automatic re-layout).
4. PSPSND has no metadata (names/loops); everything is index based.

## License

MIT — see `../LICENSE`.
