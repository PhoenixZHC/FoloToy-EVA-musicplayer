> **1.x archive** · [2.0.0 documentation](../README.md) · 仅供历史查阅。旧分区、烧录命令及配网方式不适用于在线版。

# Contributing

This project targets a small ESP32-C3 device with 8 MB Flash and no PSRAM. Keep changes small, measurable, and easy to test.

## Before Changing Code

1. Read [README.md](../../README.md), [ARCHITECTURE.md](../../ARCHITECTURE.md), and [docs/AI_HARDWARE_DEVELOPMENT_GUIDE.md](../AI_HARDWARE_DEVELOPMENT_GUIDE.md).
2. Check the current working tree and preserve existing user changes.
3. Decide whether the change belongs in `components/bsp` or `main`.
4. Do not copy pin numbers, I2C addresses, display sizes, or hardware constants into new files. Use `bsp_pins.h`.

## Code Rules

- Keep board-level reusable logic in `components/bsp`.
- Keep player-specific UI, state, playback, internet radio, Chinese settings, Wi-Fi setup/upload, and catalog behavior in `main`.
- Keep pure state logic testable without ESP-IDF or LVGL when practical.
- Do not block inside button callbacks or LVGL timer callbacks.
- Hold the LVGL lock when non-LVGL tasks touch LVGL objects.
- After editing `web_ui.html`, `web_style.css`, or `audio_adpcm.js`, regenerate the ignored `web_ui.h` using `tools/prepare_local_font.ps1` and check browser behavior.
- Do not increase image, font, audio, task stack, DMA, or LVGL buffers without checking Flash and internal RAM.
- Keep persistent song slots separate from visible playlist indices. Delete must not rename surviving files. Preserve catalog revision checks on delete/title requests and never automatically retry a stale destructive request.

## Asset Rules

Do not commit or publish copyrighted music or merged firmware images that contain protected assets unless you have rights to redistribute them. The source font, generated text/image glyphs, LVGL font subsets, and embedded WOFF page header are excluded from Git. Builders supply their own font and regenerate them locally.

Acceptable public files are:

- conversion scripts
- source code
- small self-made placeholders
- documentation explaining how users can prepare their own legal assets

See [docs/ASSET_PREPARATION.md](../ASSET_PREPARATION.md).

See [docs/GIT_RULES.md](../GIT_RULES.md) for the exact list of files that should and should not be committed.

## Required Checks

Before opening a pull request, generate local assets as described in [asset preparation](../ASSET_PREPARATION.md), then run the relevant host tests and an ESP-IDF build. Python tests require pytest, package-format tests also require Node.js, and the HTTP-handler test requires host GCC, generated `web_ui.h`, and three locally prepared preset tracks. Asset-dependent tests skip when their inputs are absent; report skips rather than counting them as passes.

```powershell
$env:PYTHONPATH = "tools"
py -m pytest tests
node tests/test_audio_adpcm.js
node tests/test_web_catalog.js
node tests/test_radio_setup.js
idf.py build
```

For UI, button, audio, display, partition, or memory changes, also test on real hardware and record what was observed. Build results and an older hardware check do not establish that the newest font and upload-page revision has passed on-device acceptance.

Run the relevant C tests as well. `test_audio_catalog.c` covers normal, failure, and gap modes; `test_preset_catalog.c` exercises deletion and restart with prepared presets. Both modify their input directories: supply disposable copies under an ignored `build_test_*` directory, never the original preset assets. The Python HTTP test creates its own isolated copy and ESP/network stubs; these stubs are not firmware inputs. A successful full-image flash and data checksum are separate evidence from boot, playback, and power-loss acceptance.

## Radio and Settings Checks

Radio catalogs retain stable station IDs used by NVS. Keep each city/station list within 32 entries. New streams require actual HTTP/audio/MP3 sampling with tools/check_radio_sources.py; a rewritten HLS URL alone is not verification. Record source/date and sampling failures. Regenerate the local 16/20 px CJK subsets after changing labels or station names, then run tests/test_radio_fonts.py.

Radio setup/settings C harnesses run through pytest with isolated stubs; standalone catalog/model/stream C tests must also be compiled and executed, alongside the existing local-player C programs. On Linux, put the project .venv/bin on PATH so test subprocesses can find Node.js. The installed local IDF wrapper is .venv/bin/python tools/idf_linux.py build size; it does not install tools or prepare assets.

The November 1 baseline is 32 Python tests passed/1 skipped, 9 standalone C programs and 3 JavaScript scripts passed. The skipped HTTP/catalog test requires three private preset songs that are absent locally; do not synthesize production media to remove the skip. The new navigation harness tests actual production functions with host-only boundary stubs. Device logs and their limits are in [historical November 1 evidence](../HARDWARE_TEST_20261101.md); they do not establish audible continuity or long-running/cross-network acceptance.

## Documentation and Local Delivery

Update both READMEs, the relevant technical document and current dated hardware evidence when behavior changes. Keep historical observations dated, and use [the documentation index](../README.md) to distinguish current guidance from history. Check full-image length, segments, blank private regions and SHA-256 before delivery. Full BINs, sidecar reports/checksums, fonts, music and raw serial logs stay local; only source and documentation are pushed. See [release guidance](../RELEASING.md).

## Pull Request Notes

Include:

- what changed
- which board was tested
- build result
- host test result
- hardware result, if relevant
- any remaining unverified hardware item

Keep asset licensing clear. Do not attach protected media or firmware images that embed protected media.

## Current verification (2026-11-03)

Formal version is 1.2.1. The Linux wrapper uses isolated build_linux_repo/sdkconfig and repository defaults. Every build checks configuration and generated web-page integrity with tools/check_sdkconfig.py and tools/check_web_ui.py. tests/test_eva_radio_player.py extracts the production loop and covers jitter, recovery, EOF and errors; test_build_config.py and test_web_ui_generation.py cover the guards. Current host regression is 47 passed, 0 failed; see [November 3 evidence](../HARDWARE_TEST_20261103.md) for actual device coverage.
