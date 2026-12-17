# Repository Guidelines

## Project Structure & Module Organization

This repository is an ESP-IDF application project for the ESP32-C3-based FoloToy AI Passport. Version 2.0.0 opens a three-icon launcher for online music, radio and settings. See [current documentation](docs/README.md).

- `components/bsp/` contains shared hardware drivers. Keep pin definitions in `bsp_pins.h`.
- `components/audio_stream/`, `bounded_http/` and the music clients implement online transport and audio.
- `main/` contains navigation, RGB565 rendering, playback, settings, city lookup and provisioning. See `main/CMakeLists.txt` for the active files. Local MP3, upload and fixed station code remains for historical tests.
- `tests/`, `tests/online/`, `tools/` and `docs/` contain host tests, preparation, packaging, verification and dated evidence.

Keep reusable hardware logic in `components/bsp`; keep player UI and playback behavior in `main`. Font-derived application assets are generated locally from a builder-supplied font and are excluded from Git; see `docs/ASSET_PREPARATION.md`.

## Build, Test, and Development Commands

Use ESP-IDF 5.5.4 and the [asset preparation steps](docs/ASSET_PREPARATION.md). On the configured Ubuntu host use an isolated build with repository defaults. Never reuse a historical root sdkconfig.

```bash
.venv/bin/python tools/prepare_online.py
.venv/bin/python tools/idf_linux.py -B build_online_check -DEVA_DEVICE_TEST=OFF build size
.venv/bin/python tools/check_online_build.py build_online_check
```

Follow [CONTRIBUTING.md](CONTRIBUTING.md) for host dependencies and regression commands. Keep serial test builds separate. See [hardware guide](docs/AI_HARDWARE_DEVELOPMENT_GUIDE.md) for acceptance.

## Coding Style & Naming Conventions

Write C using four-space indentation and K&R-style braces, following nearby files. Use `snake_case` for functions and locals, `BSP_*` for public hardware constants, and `s_` for file-local state. Keep BSP APIs prefixed with `bsp_`; keep player APIs prefixed with `eva_`; legacy demo entry points use `demo_<feature>_<action>`. Prefer `static` for internal symbols. Preserve comments documenting hardware-specific register values and memory constraints.

## Testing Guidelines

Before submitting, build from the repository root and inspect warnings. Run relevant host tests. On hardware, verify startup, display, buttons, audio playback, and the affected BSP behavior. For pin, display-rotation, codec-clock, ADC, partition, asset, or DMA changes, explicitly record the observed hardware result in the PR. Do not increase LVGL buffers, generated assets, embedded audio, or audio allocations without checking ESP32-C3 Flash and internal RAM usage; the board has no PSRAM.

## Commit & Pull Request Guidelines

History follows Conventional Commit-style subjects such as `feat(player): ...`, `feat(bsp): ...`, `fix(player): ...`, `fix(bsp): ...`, and `docs: ...`. Keep commits focused by subsystem. Pull requests should explain the hardware/revision tested, summarize behavior changes, list build and on-device results, and include photos or screenshots for display changes. Link related issues and call out wiring, pin-map, asset, licensing, Flash, or compatibility impacts.

## Current Navigation and Delivery

UP/DOWN move between home icons. OK enters. Double OK goes back, and long OK opens settings from playback. Long UP/DOWN changes volume during playback. Double UP manages a radio favorite. See [controls and Wi-Fi](docs/USER_GUIDE.zh_CN.md).

Keep dated device evidence separate from host results. See [latest device record](docs/EVA_BUFFER_RETEST.md) and [release checks](docs/RELEASING.md). The 2.x layout overlaps 1.x song storage. Verify identity and the physical partition table before applying an app-only update. Never substitute a device dump for a clean full image or commit release outputs. Packaging does not authorize flashing or clearing device data.
