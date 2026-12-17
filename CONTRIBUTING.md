# Contributing to EVA 2.0.0

Start with the [user guide](docs/USER_GUIDE.zh_CN.md), [architecture](ARCHITECTURE.md), [board guide](docs/AI_HARDWARE_DEVELOPMENT_GUIDE.md) and [release notes](docs/RELEASING.md). Preserve local changes and keep hardware pin definitions in `components/bsp/include/bsp_pins.h`. The archived [1.x workflow](docs/history/CONTRIBUTING.md) is for historical reference.

## Run the checks

Prepare [startup audio and UI assets](docs/ASSET_PREPARATION.md) first. Use ESP-IDF 5.5.4, Python with pytest, Node.js, a C compiler, zlib development files, and host mbedcrypto. Set IDF_PATH to the SDK root. MBED_ROOT points to the host prefix containing include/ and lib/x86_64-linux-gnu/libmbedcrypto.a. Set ZIG to an installed Zig executable if using Zig cc. Run from the repository root.

```bash
set -e
bash tools/test_online.sh
PATH="$PWD/build_online/host:$PATH" .venv/bin/python -m pytest -q tests
for test_file in tests/*.js; do node "$test_file"; done
.venv/bin/python tools/idf_linux.py -B build_online_check -DEVA_DEVICE_TEST=OFF build size
.venv/bin/python tools/check_online_build.py build_online_check
git diff --check
```

The Linux wrapper uses the local isolated toolchain described in [host setup](docs/EVA_ONLINE_TEST.md). Elsewhere use an activated IDF environment and a fresh SDKCONFIG derived from sdkconfig.defaults. Some 1.x regressions require local assets and may skip. Report skipped checks separately. Use disposable fixtures for destructive tests.

## Review expectations

- Keep callbacks short. Dispatch input through the UI queue and run network work outside the UI lock. Preserve cancellation, bounded retries, PCM handoff and DMA buffer ownership.
- Test partial redraws against full frames. For changes to memory, audio, fonts or DMA record flash size, DRAM and the largest available heap block during playback. The ESP32-C3 has no PSRAM.
- Verify the affected behavior on an authorized board. Keep test and ordinary firmware in separate build directories. Record exact build identity, test scope and failures. Never infer successful playback from a connectivity probe.
- Include sanitized evidence only. Follow the [Git rules](docs/GIT_RULES.md) and [third-party terms](NOTICE.md).
