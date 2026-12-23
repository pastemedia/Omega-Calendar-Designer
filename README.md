# Omega Calendar Studio

Offline-first desktop calendar designer and commercial print production studio for **wall calendars**, **table/desk calendars**, annual posters, and quarterly layouts.

## Current Status
This repository implements the **C++20 core engine (`omega_core`)**, **headless CLI (`omega-calendar-cli`)**, **Qt 6 Widgets desktop shell (`omega-calendar-studio`)**, **SQLite dataset migrations**, **JSON schemas**, **Windows x64 GitHub Actions CI**, and **automated acceptance tests**.

## Build & Test (Headless Core)
```bash
cmake -S . -B build -G Ninja -DOMEGA_BUILD_GUI=OFF -DOMEGA_BUILD_TESTS=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

## Build Qt 6 Desktop App
Requires Qt 6 (`Core`, `Gui`, `Widgets`, `Svg`):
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
