# Releasing

Use this checklist before publishing the project or attaching build artifacts.

## 2.0.0 online edition (2026-12-18)

The local full image is `release/FoloToy-EVA-2.0.0-full-8MB-20261218.bin` (8,388,608 bytes). Use offset `0x0` on FoloToy AI Passport with ESP32-C3, 8 MiB flash, DIO at 80 MHz. **Back up first. A full write erases Wi-Fi settings, logins, favorites, preferences and any old music library.** The 2.x layout overlaps 1.x music storage. Never install the 2.x application alone on a 1.x partition table.

SHA-256 is `7f9f9f0a56d66e178abe9ff4b514295188460963c34572a10d0c90d012c0288a`. The local `.sha256` and `.json` companions contain the file checksum and segment manifest.

ESP-IDF 5.5.4 built the bootloader, partition table and 4,419,232-byte app in `build_online_200` with `EVA_DEVICE_TEST=OFF`. The output from `tools/package_online.py` matched an independent esptool merge byte for byte. Version, image checksums, partition layout and empty data regions passed verification. The host suite passed. This full image has not been flashed. [Device testing](EVA_BUFFER_RETEST.md) covered 2.0.0-dev. Continuous radio playback on weak Wi-Fi remains unverified.

## Source build and packaging

Prepare [local assets](ASSET_PREPARATION.md) first. Activate ESP-IDF 5.5.4 with the RISC-V tools on PATH. On the configured Ubuntu host use a fresh build directory. The packager refuses to overwrite a previous package.

```bash
.venv/bin/python tools/idf_linux.py -B build_online_release -DEVA_DEVICE_TEST=OFF build size
.venv/bin/python tools/check_online_build.py build_online_release
.venv/bin/python tools/package_online.py build_online_release
(cd build_online_release/package && sha256sum -c SHA256SUMS)
```

The package contains a bootloader at `0x0`, partition table at `0x8000` and application at `0x10000`. NVS, PHY and eva_data are blank. Only update the application at `0x10000` after verifying that the physical device has the matching online partition table. Keep a private backup before migration. A build, package or Git push does not involve a device write.

## Verification on 2026-12-18

- Local release app SHA-256 is `dce6b69e6b9bcdf854cf7fef3f5d553be87489a08b4d8c08c42335c9d070740b`. Free application space is 2,920,800 bytes. Static DRAM remaining is 180,880 bytes.
- The host run passed 22 C programs, 60 pytest cases and 4 JavaScript scripts. Pytest reported 10 existing Pillow deprecation warnings. The SDK reported missing ROM ELF debugger metadata on this host. Firmware linking and image validation completed.
- Two isolated exports of the staged source built and packaged successfully. Regenerating the online assets reproduced both local files byte for byte. With the local release dependency versions, app size and static DRAM matched. Unlocked resolution selected newer button, codec, LVGL and LVGL port components and produced a 4,421,904-byte app. Partition tables matched in both builds. Rebuild hashes can differ. Neither verification image replaced the original local release.
- Release inputs were IDF 5.5.4, button 4.2.0, esp_codec_dev 1.5.10, esp_lvgl_port 2.9.0, LVGL 9.6.0~1, esp_audio_codec 2.6.2, esp-libhelix-mp3 1.0.3 and cmake_utilities 1.4.1. The local dependency lock is ignored. Verify component resolution when reproducing this build.

See [source boundaries](GIT_RULES.md), [device records](EVA_BUFFER_RETEST.md) and [1.x delivery history](history/RELEASING.md).
