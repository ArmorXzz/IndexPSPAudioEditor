# Bundled fonts

`OPPO Sans 4.0` is used by the GUI for Simplified Chinese and English. Japanese uses a standard
system font (Yu Gothic UI → Meiryo UI → MS Gothic).

The font file itself is **not** committed to this repository (it is a 21 MB binary); the release
archive ships it in this folder together with `OPPO Sans 4.0 License Notice.txt`.

Rules taken from the OPPO Sans license that this project follows:

- the font is distributed **unmodified** — no subsetting, no instancing, no glyph edits;
- the editor loads it privately at runtime
  (`AddFontResourceExW(..., FR_PRIVATE, ...)`), it is never installed system-wide;
- the copyright notice and `OPPO Sans 4.0 License Notice.txt` ship alongside it;
- the user interface states that the software uses OPPO Sans (`README.md`, *Fonts* section).

If `fonts/OPPO Sans 4.0.ttf` is missing, the editor falls back to `Microsoft YaHei UI` (zh) /
`Segoe UI` (en) and records the fallback in `IndexPSPSNDEditor.log`.