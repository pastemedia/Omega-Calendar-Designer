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
