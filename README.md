# Omega Calendar Studio

Offline-first desktop calendar designer and commercial print production studio for **wall calendars**, **table/desk calendars**, annual posters, and quarterly layouts.

## Current Status
This repository implements the **C++20 core engine (`omega_core`)**, **headless CLI (`omega-calendar-cli`)**, **Qt 6 Widgets desktop shell (`omega-calendar-studio`)**, **SQLite dataset migrations**, **JSON schemas**, **Windows x64 GitHub Actions CI**, and **automated acceptance tests**.

## Build & Test (Headless Core)

Use CMake 3.24+, a C++20 compiler and the development packages for SQLite3, zlib, libjpeg-turbo and HarfBuzz. On Ubuntu install `cmake ninja-build libsqlite3-dev zlib1g-dev libjpeg-dev libharfbuzz-dev`. Without libjpeg development files, GUI builds use Qt’s JPEG codec. Headless builds without a JPEG decoder reject JPEG jobs with a diagnostic and still accept BMP and supported PNG images. The GUI test runs Qt offscreen and checks project switching, recovery prompts and calendar settings.

```bash
cmake -S . -B build -G Ninja -DOMEGA_BUILD_GUI=OFF -DOMEGA_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Build Qt 6 Desktop App
Requires Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`, `SvgWidgets`, `Network`):
```bash
cmake -S . -B build-gui -G Ninja -DOMEGA_BUILD_GUI=ON -DOMEGA_BUILD_TESTS=ON
cmake --build build-gui --parallel
```

## CLI Usage
```bash
./build/omega-calendar-cli generate 2027 sun
./build/omega-calendar-cli validate-holiday tests/fixtures/sample_holidays_2027.csv 2027
./build/omega-calendar-cli validate-thaban tests/fixtures/sample_thaban_schema_only.csv 2027
```

See [docs/architecture/README.md](docs/architecture/README.md) and [docs/licenses/THIRD_PARTY.md](docs/licenses/THIRD_PARTY.md).

## First calendar

1. Choose **Start → Create a calendar**. Pick wall, photo, desk or annual. Set the first month and week start. The included records cover 2027. For other dates, use Advanced setup with matching CSV files or turn off the unavailable layers.
2. Double-click a date to add a birthday or rename a holiday. Clear the personal event to remove it. Clear a custom holiday name to restore the imported name. Change number style in the calendar controls.
3. Drop a picture into a frame, then use **Apply design** to reuse text, frames, photos or decorations. Photo replacement matches images in page order. Use **Design → Remove unused photo frames** before printing if any frames are still empty.
4. When changing months per sheet, **Keep dates** adjusts the sheet count. **Keep sheets** adjusts the date range. Review the span shown first. If a sheet with artwork must be removed, save the original design when prompted.
5. Save the editable project as an .ocal file. An asterisk indicates changes. **Export** offers full-size PDFs without marks for home or sharing, a 2048-pixel PNG of the current page, and commercial output through Print Studio. Use **Show on page** to inspect a warning. Review small text after fitting.

The print check compares generated day labels against their assigned dates. It checks Thaban day by day. Holiday files are sparse, so a year with at least one holiday is treated as represented. Review the official list for completeness before publishing.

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

## Reviewing a calendar before printing

Use **Check calendar** to compare the number of visible calendar dates with the expected range, review page thumbnails and jump to a finding. **Design → Fit misplaced dates into cells** repairs misplaced date frames. Review the result before printing. The check uses frame geometry and cannot guarantee that every font, shape and photograph prints legibly. Print size uses the screen’s reported DPI. Verify a physical proof with a ruler.

- **Design → Apply design** lets you choose which month sheets to update. Select the master text option to synchronize wording on later edits. Use **Detach selected text from master** for local exceptions. Locked objects keep their existing edits.
- **Design → Calendar events and holidays** searches by date, lunar entry, holiday or personal event. Annual repeats use the same Gregorian month and day in years where the date exists. Holiday CSV files with invalid rows must be corrected before import.
- **Photos** lists frames, shows which are empty and lets you fill, replace or remove them. Page PNG and selected PDF exports scope artwork checks to the requested sheets. Full-document exports still require every frame to be resolved.
- For a one-sheet annual calendar choose **Year → A1 year poster** in the Style menu. With holidays enabled, each month gets a separate holiday key. Use **Zoom to selection** on any selected day or artwork, then **Ctrl+0** to return to the whole page.
- **F11** toggles focus mode. **Ctrl+F** locates the layer filter. Saved colours, background colour, calendar locking and component language settings are available in Design. Holiday languages require translated names in the active records.

The GUI test target `omega_studio_audit` exercises the beginner audit scenarios. Run it with `ctest --test-dir build-gui -R omega_studio_audit --output-on-failure` after building the Qt tests.
