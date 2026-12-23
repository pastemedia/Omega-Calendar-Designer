# Third-Party Dependencies & Licensing Inventory

| Dependency | Purpose | License | Notes |
| --- | --- | --- | --- |
| Qt 6 (Core, Gui, Widgets, Svg) | Windows x64 Desktop UI & HarfBuzz shaping | LGPL-3.0 / Commercial | Dynamically linked for LGPL compliance |
| SQLite 3 | Local dataset & revision database | Public Domain | Bundled / system |
| zlib | ZIP deflate/inflate for `.ocal` container | zlib License | Permissive |
| Noto Sans Meetei Mayek / Bengali / Devanagari | Multilingual typography candidates | SIL OFL 1.1 | Verify glyph coverage & packaging terms |
| PDFium (planned worker) | Reference PDF preview | BSD-3-Clause | Isolated worker |
| qpdf (planned worker) | PDF inspection/manipulation | Apache-2.0 | Not a PDF/X conformance validator |
| Inkscape / GIMP / Scribus (optional external) | User-configured batch adapters | GPL-2.0+ / GPL-3.0+ | Do not statically embed; invoke externally |
