# Omega Calendar Studio Architecture

Omega Calendar Studio separates domain logic (`omega_core`, pure C++20 with SQLite and zlib) from the Qt 6 Widgets desktop shell (`omega-calendar-studio`).

## Modules
- `src/core/` — Zero-dependency SHA-256 hashing and strict JSON value/serializer/parser.
- `src/calendar/` — Civil-date Gregorian calendar engine (1900–2199), leap years, ISO weeks, variable/fixed 6-row layout, adjacent context dates.
- `src/localization/` — BCP 47 locale tags (`en`, `mni-Mtei`, `mni-Beng`, `hi-Deva`), independent numeral mapping, editable JSON dictionaries.
- `src/datasets/` — RFC 4180 UTF-8/BOM CSV parser, Holiday & Thaban importers, SQLite storage with immutable dataset revisions and SHA-256 pinning.
- `src/document/` — Integer micrometre geometry (`int64_t`), canonical document graph, CMYK/Spot/RGB color model, layout regeneration with override preservation, and secure `.ocal` ZIP archive (path traversal & decompression bomb checks).
- `src/preflight/` — Blocking production errors, warning tracking, customer approval locking.
- `src/imposition/` — DC, Demy, and 12×18 in sheet imposition manifests with gripper/gutter/duplex flip.
- `src/batch/` — Client CSV branding merge with isolated failures and output manifest.
- `src/workers/` — Bounded subprocess runner contract for PDFium, qpdf, and optional external CLI workers.
- `src/app/`, `src/ui/`, `src/canvas/`, `src/typography/` — Qt 6 Widgets dockable workspace, QGraphicsView canvas, HarfBuzz text shaping.
