# Omega Calendar Studio — Operator & Print Guide

Omega Calendar Studio is an offline-first desktop studio for designing, localizing, preflighting, imposing, and batch-branding wall and table calendars.

## 1. Quick Start Workflow
1. **New Project (`Ctrl+N`)**: Pick from 16 print-ready templates matched to standard press sizes (including NPCCHH `17.5 × 24.75 in`, DMU `9.55 × 6.50 in` desk tent, Demy `17 × 22 in`, DC Single Mount, and Tall Slim multi-month layouts). Configure page count (`1/2/3/4/6/12 + optional covers` for Wall; `12 months + 12 planners + 2 covers = 26 pages` for Desk).
2. **Import Data**:
   - **Holidays CSV**: Multi-row holidays per date supported (`date,name_en,name_hi,name_mni_mtei,category,color`).
   - **Thaban CSV**: Authoritative Manipur lunar calendar data (`date,lunar_month_mtei,lunar_month_beng,lunar_day,phase,display_mtei,display_beng,raw_label`). Repeated and combined lunar days are preserved verbatim.
3. **Design Directly on the Canvas**:
   - **Select / Move**: Drag any object; smart cyan/magenta alignment guides snap to trim edges, safe margins, centers, and sibling objects. Hold **`Alt`** to bypass snapping.
   - **Multi-Select**: Drag across empty canvas (marquee) or **`Ctrl+Click`**, then use **`Align L / Center H / Align R / Align T / Center V / Align B`** and **`Dist H / Dist V`**.
   - **Resize**: Drag any of the 8 corner/edge handles. Hold **`Shift`** on corner handles to lock aspect ratio. A live geometry HUD shows `X · Y` or `W × H` in `mm`.
   - **Edit Text & Images**: Double-click text to edit inline. Double-click an image placeholder (or drag an image file from disk) to insert/replace artwork. Use the **Props** tab for non-destructive crop (`%`), opacity, linear/radial gradient opacity fade, brightness, contrast, grayscale, and bilingual font/style controls.
   - **Shortcuts**: Arrow nudge (`1 mm`, `Shift+Arrow` = `5 mm`), `Ctrl+D` duplicate, `Delete` remove, `Ctrl+Wheel` zoom, `Space` + drag or middle-click pan, `Ctrl+Z` / `Ctrl+Y` undo/redo.
4. **Calendar & Bilingual Typography (`Calendar` tab)**:
   - Toggle **Compact 5-row wrap (24/31)** to fold overflow dates like Jan 31 into Row 0 / Sunday slot.
   - Toggle **Bilingual weekday headers** and switch secondary script between **Meitei Mayek**, **Bengali**, and **English**. Both month header (with lunar month subtitle) and weekday strip auto-fit optically to prevent clipping.
   - Lunar phase markers render automatically: solid dark circle (**Thashi**), outlined circle (**Purnima**), and teal crescent arc (**Ekadashi**).
5. **Print Studio & Prepress (`Ctrl+P`)**:
   - Run automated preflight checks (missing Thaban, safe-zone clipping, resolution hints).
   - **Export CMYK Prepress PDF**: Writes PDF 1.6 with `DeviceCMYK` color operators, distinct `/MediaBox`, `/BleedBox`, `/TrimBox`, 400% registration targets, corner crop marks, CMYK process color bar, native JPEG `/DCTDecode` + zlib `DeviceCMYK` `/FlateDecode` image embedding, cover holiday table, and a companion `.prepress.json` report.
   - **Export Imposed Sheet PDF**: Automatically lays out duplex N-up sheets for standard stocks.
   - **Lock Proof Approval**: Records approver name, ISO timestamp, and SHA-256 document hash.
6. **Bulk Client Branding (`Batch Clients`)**:
   - Load a client CSV (`client_id,company_name,address,phone,website,logo_path`).
   - Click **Validate Manifest** to preview filenames and flag missing logos.
   - Click **Export Batch CMYK PDFs...** to generate per-client branded CMYK PDFs plus `batch_manifest.json` containing SHA-256 hashes and isolated failure details.

## 2. File Format (`.ocal`)
Projects save as atomic `.ocal` ZIP archives containing `document.json`, embedded assets, and SHA-256 integrity metadata. Path-traversal and zip-bomb checks guard archive loading.

## 3. Headless CLI
```bash
omega-calendar-cli --help
```
Build with CMake (`-DOMEGA_BUILD_GUI=ON -DOMEGA_BUILD_TESTS=ON`) and verify via `ctest --output-on-failure`.
