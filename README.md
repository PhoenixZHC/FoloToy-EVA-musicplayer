# FoloToy EVA Music Player

[简体中文](README.zh_CN.md) | English

## Online edition · 2.0.0

[Getting started in Chinese](docs/USER_GUIDE.zh_CN.md) · [Changelog](docs/CHANGELOG.md) · [Documentation](docs/README.md)

![EVA home, lyrics and radio layout reference](docs/EVA_SCREEN_GUIDE.svg)

On first boot select 设置 → 网络设置 → 热点配网. Join the displayed `EVA-PLAYER-XXXX` hotspot with its temporary password, open [http://192.168.4.1/](http://192.168.4.1/) and submit the name and password of your 2.4 GHz Wi-Fi. Check the device for 已连接 Wi-Fi. Alternatively choose 设备配网 to scan and enter the password on the device.

Choose 听歌 and scan the QR code with the matching music app. Confirm on your phone and select a playlist and track. For radio, choose 电台 → 搜索城市, enter the full city initials (e.g. NT for Nantong), select 完成, then choose a city and station.

The [full image](docs/RELEASING.md) targets ESP32-C3 with 8 MiB flash. **Writing it at `0x0` erases Wi-Fi settings, sessions, favorites, preferences and any old music library.** Version 2.0.0 passed host and image checks. The hardware results below cover 2.0.0-dev.

Music can buffer up to 20 KiB of extra compressed audio when memory permits. In shuffle mode, a quick return to the previous page can reuse its metadata. QQ Music can request smaller batches while another track is paused. Weak connections can still cause pauses. See the [on-device buffer and playback checks](docs/EVA_BUFFER_RETEST.md).

QQ Music labels fallback artist photos with `ARTIST`. For supported Qingting streams the radio can reconnect to a lower bitrate for the same station. See the [artwork and streaming retest](docs/EVA_STREAM_RETEST.md).

NetEase playlists are paged in groups of 20. Select 下一页 or 上一页 at the end of the list and press OK. Browsing another page preserves the current playback queue. QQ Music still shows up to 20 playlists. The player wraps long lines and scrolls lyrics upward. See [media and radio retest](docs/EVA_MEDIA_RETEST.md).

This working tree targets FoloToy AI Passport (ESP32-C3, 8 MiB). Use UP and DOWN to cycle through Music, Radio and Settings. OK opens the selected item. Hold OK for Settings, double-click OK to go back and hold UP or DOWN during playback to change volume. Music uses NetEase Cloud Music or QQ Music with a lyrics view. Radio starts with an empty library. Search by city initials and double-click UP during playback to manage favorites.

Prepare the existing local assets, run `.venv/bin/python tools/prepare_online.py`, then build with `.venv/bin/python tools/idf_linux.py -B build_online build size` on the configured Ubuntu host. See [verification and migration notes](docs/EVA_ONLINE_TEST.md) and [device results and remaining issues](docs/HARDWARE_TEST_20261217.md). **The new partition layout overlaps the old song storage. Back up the device before migration. Do not flash the app alone on a 1.x device or use the old packaging instructions.**

Run `bash tools/test_online.sh` for online host checks. Use `tools/package_online.py` only for a blank installation. Writing the full image erases user data. See the [review and packaging notes](docs/EVA_ONLINE_FIXES.md).

[Third-party terms](NOTICE.md) · [Contributing](CONTRIBUTING.md) · [1.x local player archive](docs/history/README.md)
