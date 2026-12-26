# Omega Calendar Studio — Operator & Print Guide

Omega Calendar Studio is an offline-first desktop studio for designing, localizing, preflighting, imposing, and batch-branding wall and table calendars.

## Studio 3.0 preview

### Make a business calendar

1. Choose **Start → Business calendar**. Leave **Exhibit** selected and choose **Next**.
2. Choose an industry. The A1 poster has a wide picture frame and four editable icons. Select **Photo collage** if you prefer five photos.
3. Select the language for calendar headings and digits. Bengali script here means Manipuri written in Bengali. Check Thaban and holiday coverage before creating a different year. Changing the year does not supply a new dataset.
4. Enter the heading, logo and footer. **Save kit locally** stores the contact details and logo in the current user account. Reusing the same heading replaces that kit. Use **Design → Brand kits** to apply a saved kit to existing linked layers, choose a font pair and band colour, or delete a kit.
5. Select **Choose photos immediately** or drag a picture onto the empty frame later. Double-click text to type. Use **Check calendar** before exporting. Choose **File → Save .ocal** to keep your editable copy.

### Edit the artwork

- **Design → Asset library** lets you favourite designs, revisit recent inserts, or open a floating panel with **Drag from panel**. Drag items to the page. Double-click to insert at the centre.
- **Design → Edit curve nodes** works on unlocked Curves and Shapes from the library. Drag a blue anchor or orange control point. **Reset points** restores the shape from when the dialog opened. Use Undo after applying.
- Corner handles keep photos and business icons proportional. Hold Shift to stretch. Shift snaps rotations to 15° increments. Alt bypasses the small automatic snap near right angles.
- Group a selection that includes an existing group, then ungroup once to return to the inner groups. Copy and paste within the same running window carries embedded photos between projects.
- **Design → Replace colour** matches the displayed RGB equivalent of fills and optional strokes. Replacements use RGB and can change CMYK or spot definitions. Check separations before production. **Design → Grid presets** saves line style, date size and the positions of holiday and lunar labels.
- **File → Version history** restores a copy from up to ten previous saves in the adjacent `.ocal.versions` folder. The snapshots can contain customer data. Keep this folder private. Delete it separately when retiring a project. **Recover autosave** opens the last automatic snapshot after an interruption. Work committed since the previous minute may need to be redone.

### Prepare for print

Use **Design → Production checks** to review likely text frame overlaps, punch clearance and resolution after cropping. The clearance setting is for inspection. The check does not reposition artwork. **Fit overflowing text** can reduce type size. Review the result at actual size.

**Print Studio** remains the route for production marks, bleed and imposition. For a finished-size PDF with a printer-supplied CMYK output profile, install a current Ghostscript release and use **Production checks → Export CMYK PDF/X-3**. This option exports at trim size without extra bleed. Choose outlining only when editable or searchable text is unnecessary. Keep the original project.

The conversion checks output intent, page boxes, basic font structure and whether Ghostscript can interpret every output page. A separate PDF/X validator and printer proof are still needed for compliance and colour approval. The report beside the PDF identifies the selected profile by checksum. Automatic checks cannot judge whether the profile matches your paper, press or ink.

Save a separate copy before upgrading older projects. Earlier versions can show rectangles in place of new symbols or edited curves.

## SVG asset library

Choose **Design → Asset library** or click **Asset library** when nothing is selected. Search by name or choose a category. Double-click a preview or press **Insert on page**. The artwork starts in the centre of the current page.

- Use **Curves** to make a header or footer. Stretch a wave across the page and move it behind the title in Layers.
- Use **Shapes** to ring a date, frame a picture or make a month banner.
- Use **Icons** for birthdays, anniversaries, holidays, lunar dates and contact details.

### Business collections

There are 12 editable icons in each of 12 industries. Choose Education, Healthcare, Construction, Automobiles, Jewellery, Fashion, Food and dining, Travel and hotels, Agriculture, Banking and finance, Real estate or Technology. Try **clinic**, **jewelry ring**, **boutique** or **rupee** in All assets. Clear the search to see every item in the chosen category.

The preview colour is the initial fill. Match it to a business logo with the colour controls after insertion. Business icons include adapted [Lucide](https://lucide.dev) artwork and original designs. The license is included in the saved business SVGs and in `resources/licenses/Lucide.txt`.

Drag to position the artwork. Use Properties to resize, recolour, add an outline or change the shape style. Save the project to retain those edits. **Save SVG** in the library exports the original single-colour design for use in other programs. For the edited artwork, export the calendar page.

Open projects with these assets in a version that includes the library. Older versions may display the assets as rectangles.

## Photo layouts

Choose **New calendar → Photo layouts**. Select a preview to see its print size and sheet count.

| Layout | Sheets | Pictures per sheet |
| --- | ---: | --- |
| Panorama | 12 | One wide photo above the month |
| Triptych | 12 | One large photo and two stacked details |
| Portrait | 12 | One tall photo on the left |
| Mosaic | 12 | Four photos on the right |
| Filmstrip | 12 | Three photos beneath the month |
| Seasons | 6 | One wide photo over a title band and two months |
| Horizon | 4 | One panorama above three months |
| Exhibit | 1 | One main image and four details above the year |

Click **Next** to enter a heading, choose a logo and add a subtitle. Use **Footer left** for a credit or sponsor and **Footer right** for contact details. Leave optional text blank to omit it. Double-click linked text to update it across sheets. To personalise just one page, choose **Design → Detach selected text from master** first.

For multiple empty frames, number your files 01, 02, 03 and choose **Photos → Fill in filename order…**. This fills unlocked empty frames across pages and preserves existing pictures. One Undo reverses the batch. Use high-resolution originals and run **Check calendar** before printing.

## Print templates

Choose **New calendar** and select a design from the second row of **Classic & print**. The dimensions and number of sheets appear below the previews. Enter the organisation or publication name in **Heading**. The year follows the calendar dates. Double-click a heading to edit it across linked pages, or use **Design → Detach selected text from master** to change one.

| Layout | Finished size | Sheets | Composition |
| --- | --- | --- | --- |
| Journal | 492.76 × 736.6 mm | 1 | Three columns and four rows with a dated holiday directory below |
| Gallery | 482.6 × 736.6 mm | 1 | One panoramic frame and two detail frames above a full year |
| Lunar | 241.3 × 495.3 mm | 4 | Three bilingual months stacked vertically on each sheet |
| Campus | 242.57 × 165.1 mm | 12 | Monthly tabletop calendar with a portrait frame on the left |

Use **Photos** to fill the frames or drop images directly on them. Blank frames must be filled or removed before full export. The Journal uses a single directory with Classic grid. Choosing the Holiday key style switches to per-month lists. Use **Check calendar** before printing, especially after adding long names.

## Type directly on the canvas

Choose **Type** on the Design toolbar or double-click an unlocked text frame. If the whole line is selected, typing replaces it. Click inside it to place the caret. While editing, use the language buttons on the canvas or press **Ctrl+Space** to cycle through them. A small text frame automatically zooms in from Fit Page.

| Mode | Type on a physical keyboard | Canvas result |
| --- | --- | --- |
| ABC | English or your operating system input method | Original text |
| Meitei Mayek | `meitei mayek` | ꯃꯩꯇꯩ ꯃꯌꯦꯛ |
| Bengali | `baanglaa 2027` | বাংলা ২০২৭ |
| Hindi | `namaste hindii 2027` | नमस्ते हिन्दी २०२७ |

The three phonetic modes work offline. Each word changes as you type it. Backspace corrects the last Roman keystroke in the active word. Use **ABC** for native keyboards, English names and text that should stay literal. You can mix scripts on one line. Switching preserves the existing text and the last mode is remembered.

For Bengali and Hindi, use **aa**, **ii**, **uu** for long vowels, **kh** and **sh** for letter combinations, and **a** between consonants to keep the inherent vowel. **T**, **D** and **N** are retroflex sounds. Use **M** for the nasal dot. The input follows spelling rules and does not translate or predict words. Check the spelling of names before printing.

Press **Ctrl+Enter** or **Done** to finish. **Esc** cancels the edit. For individual characters, the optional **Design → Keyboard** command opens a key palette. The keyboard icon in title, holiday and event fields opens the same palette. Date numbers stay protected. Double-click a date to edit its event.

## 1. Quick Start Workflow
1. **Create a calendar** with `Ctrl+N`. Pick a wall, desk or poster size, or set a custom size. Choose the number of pages, year and starting month. For a blank layout, clear **Auto-insert editable calendar tables**. Select **Create Document** and save with `Ctrl+S`.
2. **Import Data**:
   - **Holidays CSV**: Multi-row holidays per date supported (`date,name_en,name_hi,name_mni_mtei,category,color`).
   - **Thaban CSV**: Authoritative Manipur lunar calendar data (`date,lunar_month_mtei,lunar_month_beng,lunar_day,phase,display_mtei,display_beng,raw_label`). Repeated and combined lunar days are preserved verbatim.
3. **Design Directly on the Canvas**:
   - With nothing selected, use **Add photo** and **Add text** in Properties. Type over the highlighted text. Press `Ctrl+Enter` to finish or `Esc` to discard the text edit.
   - For precise placement, choose a tool on the left and drag a frame. Press `Esc` while drawing to cancel. After adding a shape, move it with **Select**.
   - Use **Crop** on a selected photo and drag to adjust its framing. Return to **Select** with `V`. Check **Proof** before printing.
   - Use `Ctrl+0` to keep the whole page in view as the window resizes. Manual zoom keeps its scale. The arrows on the top toolbar reveal additional settings. Use `Page Up` and `Page Down` to change pages.
   - **Select / Move**: Drag any object; smart cyan/magenta alignment guides snap to trim edges, safe margins, centers, and sibling objects. Hold **`Alt`** to bypass snapping.
   - **Multi-Select**: Drag across empty canvas (marquee) or **`Ctrl+Click`**, then use **`Align L / Center H / Align R / Align T / Center V / Align B`** and **`Dist H / Dist V`**.
   - Open **Properties** to enter the left edge (X), top edge (Y), width (W) and height (H) in millimetres. With several unlocked layers selected, X and Y move them together. W and H scale their frames and spacing along the chosen axis. Font size has a separate control.
   - **Resize**: Drag any of the 8 corner/edge handles. Hold **`Shift`** on corner handles to lock aspect ratio. A live geometry HUD shows `X · Y` or `W × H` in `mm`.
   - **Edit Text & Images**: Double-click text to edit inline. Double-click an image placeholder (or drag an image file from disk) to insert/replace artwork. Use the **Props** tab for non-destructive crop (`%`), opacity, linear/radial gradient opacity fade, brightness, contrast, grayscale, and bilingual font/style controls.
   - **Shortcuts**: Arrow nudge (`1 mm`, `Shift+Arrow` = `5 mm`), `Ctrl+D` duplicate, `Delete` remove, `Ctrl+Wheel` zoom, `Space` + drag or middle-click pan, `Ctrl+Z` / `Ctrl+Y` undo/redo.
4. **Calendar & Bilingual Typography (`Calendar` tab)**:
   - Choose **Layout** before making individual adjustments. Each existing table receives the selected number of months in sequence. For a single year with two months per page, start with six calendar pages.
   - Choose **Language and numerals** to edit the month and weekday names and choose date digits independently. **Apply to all pages** changes calendar content. The application menus stay in English.
   - The **Thaban** control changes the lunar script. **Thaban Pos** and **Holiday Pos** place labels independently, including rotated side labels. **Holiday List** controls the separate legend. Holiday names use translations supplied in `name_mni_mtei`, `name_mni_beng` or `name_hi`, with English as the first fallback. Supply datasets for the year you are designing.
   - Toggle **Compact 5-row wrap (24/31)** to fold overflow dates like Jan 31 into Row 0 / Sunday slot.
   - Toggle **Bilingual weekday headers** and switch secondary script between **Meitei Mayek**, **Bengali**, and **English**. Both month header (with lunar month subtitle) and weekday strip auto-fit optically to prevent clipping.
   - Lunar phase markers render automatically: solid dark circle (**Thashi**), outlined circle (**Purnima**), and teal crescent arc (**Ekadashi**).
5. **Print Studio & Prepress (`Ctrl+P`)**:
   - Run automated preflight checks (missing Thaban, safe-zone clipping, resolution hints).
   - **Export CMYK Prepress PDF**: Writes PDF 1.6 with `DeviceCMYK` color operators, distinct `/MediaBox`, `/BleedBox`, `/TrimBox`, 400% registration targets, corner crop marks, CMYK process color bar, compressed `DeviceCMYK` images, cover holiday table, and a companion `.prepress.json` report.
   - **Export Imposed Sheet PDF** keeps the trim at actual size. Choose stock with room for gripper, gutter, bleed and 12 mm of marks on each edge. Mixed trim sizes require separate jobs.
   - Resolve blocking preflight findings before approving or exporting a PDF. You can still inspect PNG and SVG proofs. Approval records the rendered CMYK proof and sheet settings. Recheck approval after changing artwork or marks.
   - RGB images are separated using the built-in mathematical CMYK conversion. This does not simulate a specific press ICC profile. Verify separations against your printer’s requirements.
   - **Lock Proof Approval**: Records approver name, ISO timestamp, and SHA-256 document hash.
6. **Bulk Client Branding (`Batch Clients`)**:
   - Load a client CSV (`client_id,company_name,address,phone,website,logo_path`).
   - Resolve relative logo paths from the folder containing the client CSV. **Validate Manifest** renders each variant in memory and reports preflight and artwork failures.
   - Each export creates a fresh numbered subfolder such as `batch-1`. Review the manifest and any failed rows before releasing a job.
   - Click **Export Batch CMYK PDFs...** to generate per-client branded CMYK PDFs plus `batch_manifest.json` containing SHA-256 hashes and isolated failure details.

## 2. File Format (`.ocal`)
New, Open and Close prompt for unsaved edits. The first save of a new document asks for a filename. After an interruption, use **File → Recover autosave** and save the recovered project under a chosen name. Changed projects autosave every minute.

New saves retain the calendar range, week rules, display preferences and dictionary. For older files, verify the inferred starting month and year and review week rules before regenerating. Older files without a dated page ID default to January 2027.

Projects save as atomic `.ocal` ZIP archives containing `document.json`, embedded assets, and SHA-256 integrity metadata. Path-traversal and zip-bomb checks guard archive loading.

## 3. Headless CLI
```bash
omega-calendar-cli --help
```
Build with CMake (`-DOMEGA_BUILD_GUI=ON -DOMEGA_BUILD_TESTS=ON`) and verify via `ctest --output-on-failure`.

## Workspace and updates

With nothing selected, use **Properties → Quick actions** to add text or photos. Choose **Dates**, **Weekdays**, **Thaban** or **Holidays** to style matching unlocked layers in the first table on the page. For other tables, select a layer in that table and use the selection menu.

The Pages panel lets you jump to a month, move one page at a time or switch to large previews. **Duplicate** opens the copy for editing. Use **Proof** to inspect final artwork at print size.

The Windows wizard offers a destination folder, Start menu folder and optional desktop shortcut. **Help → About Omega Calendar Studio** identifies the installed version, author SB Luwang and publisher Omega Offset Printers.

On startup, Studio checks GitHub Releases at most once per day. The request identifies the app and version. No artwork or calendar data is sent. Clear **Help → Check GitHub daily for updates** to work without automatic checks. **Check for updates** starts a manual check. The app works offline.

On Windows, approve the download of a newer stable installer. Studio checks its size and SHA-256 against GitHub release metadata before asking to start setup. Save your project when prompted. Cancel to keep working. If a verified installer is unavailable, Studio offers the release page. Earlier versions without the updater need a manual installation first.
