> **1.x archive** · [2.0.0 documentation](../README.md) · 仅供历史查阅。旧分区、烧录命令及配网方式不适用于在线版。

## Historical 1.x architecture

The BSP under `components/bsp` owns hardware drivers. `main` owns the EVA player, local music storage, internet radio, settings, transfer/setup service, and UI. The BSP does not depend on application code.

## Startup and playback

`app_main` initializes I2C, display, buttons, battery, and NVS, then shows the NERV splash and starts a local EVA1 ADPCM clip. The FAT music partition is mounted and its catalog validated while that splash is visible. The splash stays for at least three seconds and until both the clip and catalog scan finish. The local player starts stopped with a dynamic catalog that may be empty; a persisted radio mode starts only after the splash and catalog scan finish.

The BSP pulls the backlight pin low at the start of `app_main`. The app keeps it off during early hardware initialization, forces the first NERV frame through LVGL, allows 40 ms for the final SPI transfer, then enables the backlight and starts the audio clip. This avoids showing uninitialized panel memory during startup while the longer catalog scan runs under the visible splash.

The audio worker reads one validated FAM1 block at a time from Flash, decodes it into a 512-sample PCM buffer, and writes it through the BSP codec. A track is validated for structure and CRC when uploaded and again when scanned at boot. The worker releases I2S and codec resources while paused so the open Wi-Fi access point can use internal RAM. Songs play at 8 or 12 kHz mono. At end of track, the UI holds for about two seconds before starting the next track.

Long `UP` persists and switches the source mode. Long `OK` opens shared EVA settings, whose volume row adjusts a 0–100% level in 5% steps. The BSP installs an ES8311 volume curve with points (0%, -50 dB), (70%, -15 dB), and (100%, +6 dB); 0% explicitly mutes output. This preserves the former levels through 70% and raises only the upper range, without scaling/clipping PCM or changing assumed PA hardware parameters. The audio worker applies changes to the codec while playing; the setting is saved to NVS when settings are saved and closed and restored for playback and the startup clip on the next boot.

The CW2017 fuel gauge supplies a 0–100% state of charge. The player selects one, two, or three generated “INTERNAL” badge variants at 1–33%, 34–66%, or 67–100%; 0% and invalid readings select the unlit variant. It polls every 30 seconds.

The 8 MB Flash table allocates 2 MB to the application and the remaining approximately 5.9 MB to the FAT music partition. The startup clip is embedded in the application; user songs and per-song title masks live in FAT. The title image is rendered by the browser and uploaded as an A8 mask so local song titles do not require a device font containing every possible character; radio and settings have a separate small CJK subset. The display keeps two image objects for its marquee.

The optional factory packaging path prepares the same FAM1/ETT1 files using `tools/prepare_music.py`, then `tools/package_factory.py` creates an ESP-IDF wear-levelled FAT image at the existing music partition offset and merges the complete 8 MiB image. The mount code accepts this valid volume without formatting it, even on first boot with blank NVS. Presets have no special runtime flag or embedded backup: the normal catalog, delete and upload paths handle them. Emptying the library remains persistent; only flashing the complete factory image restores its initial files. The application partition and playback buffer sizes are unchanged.

Songs and their title masks use stable FAT slots (`aNNN.fam` / `tNNN.bin`). The visible playlist is sorted by occupied slot, with consecutive display indices. Deleting a song removes its optional title first and then its audio, without renaming other songs. A restart accepts gaps, including gaps left by the earlier delete algorithm. An interruption between the two removals leaves a playable song without its title mask; the existing title-sync operation restores the mask. Actual FAT corruption remains an error. Uploads reuse the first free slot, remove any orphan title in that slot, insert the new song at its sorted position, and return that exact visible index. No permanent migration or new on-disk metadata is required.

Fixed labels and buttons are pre-rendered from a font supplied locally by the builder. Two small ASCII subsets provide the runtime LVGL labels. The compressed browser page embeds a compact WOFF subset of the same font and loads it automatically for page text and title rendering; characters outside that subset use a browser fallback and are reported on title sync. The source font and all generated glyph/page files are excluded from Git; builders regenerate them with `tools/prepare_local_font.ps1`. The segmented clock is drawn directly into its reusable A8 canvas.

## Transfer flow

Long `DOWN` stops either source and enters transfer mode after its audio worker releases resources. The device hotspot screen shares the EVA header, battery and bordered panels. `eva_wifi` starts an open AP for up to two clients and serves the compressed EVA-style page at `192.168.4.1`. The browser decodes and resamples the user's local audio, encodes FAM1/IMA ADPCM, then posts the file in chunks. The server checks length and free space, writes a temporary file, validates it, and commits it to the catalog. The page can list and delete songs and upload a title mask. The page layout follows the supplied EVA/NERV reference image, with responsive mobile layout. Long `DOWN` stops the AP and refreshes the on-device catalog. Exit is refused during an upload.

The device transfer screen reuses the player panel geometry and a generated Chinese A8 title mask. Its time and track regions show the SSID and HTTP address; the bottom panel shows the exit control.

Catalog responses and upload results include an opaque revision composed of a random AP-session token and a catalog generation. Add/delete operations advance the generation. Delete and title-sync requests must supply the revision associated with their displayed index; stale or missing revisions receive HTTP 409 before file mutation. Each page row retains its own revision. On conflict the browser refreshes and asks the user to select again, without retrying the mutation. This also protects the separate title request following an upload and pages left open across AP restarts.

At end of track, navigation-key press/long-press events retain the two-second auto-advance deadline. Only a confirmed navigation click cancels it; editing volume in settings therefore does not cancel the next song.

## Internet radio

Device settings use the pure eva_settings model and eva_settings_store NVS adapter. The LVGL overlay holds a draft configuration; brightness previews immediately, while source changes are deferred until saved. Defaults retain 100% normal brightness and no idle timeout. Once a timeout is selected, the enabled-by-default screensaver reuses the startup NERV image in an opaque top-layer object at an independent 20% brightness (adjustable 10–100%). Disabling it restores backlight-off behavior. Audio and underlying pages continue updating; the first wake key removes the overlay and restores normal brightness without another action. No new framebuffer or image asset is allocated. EVS2 settings store the screensaver fields; EVS1 loads retain mode, normal brightness and timeout and initialize the new fields to defaults. Persisted source mode is restored after the splash and catalog scan complete.

The setup handlers and embedded page now live in main/eva_radio_setup.c and main/eva_radio_setup.html. GET /radio/scan temporarily switches the transfer driver from AP to APSTA without connecting an uplink, scans, releases the scan list, and restores AP on success or error. The page sorts the strongest 20 access points by signal, deduplicates names, and asks only for the selected network's password. Unsupported authentication remains visible but disabled. These scan operations do not launch the radio worker.

Radio is a source mode inside the existing player, selected with long UP or through the MODE row of the settings menu. Double-click OK on radio opens city/station selection; long DOWN within that list returns one level. Holding OK opens settings from local, radio or transfer screens. Local FAM1 files and storage are unchanged. A deferred source request waits for radio cleanup or local I2S/codec release before starting the destination; NETWORK stops playback and opens the existing setup hotspot. Settings edits do not stop current playback until an actual source/network change is applied. SoftAP transfer and STA radio playback remain mutually exclusive.

`eva_radio_catalog` stores 91 MP3 entries across 20 mainland cities, with source dates. Existing station IDs are retained for NVS compatibility; cities and each city list stay below the 32-entry UI limit. The host checker in tools/check_radio_sources.py accepts only HTTP audio responses with at least eight complete consecutive compatible MP3 frames; this sampling does not establish long-term availability or station identity. `eva_radio_config` persists router credentials and last selected station in a separate NVS namespace. The existing upload HTTP server exposes `/radio/setup` and a JSON-only `/radio/network` POST; credentials are never returned or logged. The hotspot remains open, so setup must occur in a trusted environment.

`eva_radio_player` owns one STA/HTTP/decoder task. It selects the strongest matching AP after scanning all channels, bounds redirects, retries connections and streams with exponential backoff capped at 30 seconds, strips ICY metadata, validates MP3 frame boundaries, decodes with ESP Audio Codec 2.6.2, downmixes stereo to mono, and uses existing BSP audio APIs. Input/PCM buffers are 4096/4608 bytes and task stack is 6144 bytes. Heap, largest internal block and stack watermark are logged at playback and release. All curated streams use HTTP to avoid certificate-clock/TLS heap requirements; stream transport is unencrypted. HLS and stream-title display are not implemented. Radio, city selection and settings use generated 16/20 px Chinese font subsets. See [radio development](../EVA_RADIO.md) for current checks and device acceptance gates.

## Key modules

The Chinese radio screen and city/station picker live in main/eva_radio_view.c. Local, radio, hotspot, city selection and settings share main/eva_player_frame.c for their EVA header and bordered panels. Radio replaces the playback-time caption with city and station index, the central instrument with the station name, and the track panel with live status; the bottom retains four controls. The radio caption includes genre and station index; a status lamp highlights actual streaming rather than worker allocation. Settings display five rows at a time and include the existing NVS-backed volume, screensaver controls and read-only esp_app_get_description version. Saving settings from the hotspot leaves it open until explicit exit. Instructions live in the settings help view. main/eva_player.c owns button routing and mode transitions; clearing the radio-exit flag after cleanup preserves local-mode settings access. tools/prepare_radio_fonts.py validates the supplied CJK font and generates ignored 16/20 px subsets.

Radio playback uses bsp_audio_init_playback(), which creates only the I2S TX channel and DAC output; bsp_audio_init() retains full duplex for local/legacy callers. The LVGL pool is now 48 KiB (Chinese UI peak previously below 20 KiB), reserving memory for a TCP receive window of 11,520 bytes with a 10-entry receive mailbox. SACK is enabled. The first or resumed read prebuffers 3584 bytes in the existing input buffer before decoding. Each iteration emits one frame and refills up to 256 bytes, retaining compressed audio rather than draining the entire buffer. With a complete frame available, HTTP reads wait at most 2 ms and EAGAIN continues buffered playback; without a playable frame, reads can wait 1.5 seconds and rebuffer. Ten seconds without new bytes triggers reconnect. Other read failures and EOF drain buffered complete frames before reconnecting; allocation failure ends the worker instead of retrying indefinitely. No extra task, audio buffer or DMA allocation is added. The production-loop host harness reproduces a 200 ms network stall at the HTTP boundary and verifies continuous buffered output plus timeout/error/EOF handling. Playback heap/stack, PCM time and maximum completed-write interval are emitted every 30 seconds. Earlier user confirmation of layout, short playback and loudness remains historical evidence; current measurements and remaining audible/long-term acceptance are in docs/HARDWARE_TEST_20261103.md.

| Module | Responsibility |
| --- | --- |
| main/eva_player_frame.[ch] | Shared EVA panels, title and battery for local/radio/settings |
| main/eva_radio_* | City catalog, state, view, stream validation, setup, NVS and MP3 worker |
| main/eva_settings* | Settings model and NVS persistence |
| `main/eva_player.c`, `eva_player_model.c` | LVGL screens, buttons, playback state and audio worker |
| `main/eva_music_store.c`, `audio_catalog.c` | FAT mount, free space, validated song files and catalog |
| `main/eva_wifi.c`, `web_ui.html`, `audio_adpcm.js` | Open AP, HTTP API, browser upload and encoding |
| `main/fam1_format.c`, `eva_adpcm.c` | Uploaded song decoder and embedded startup decoder |
| `main/eva_title.c` | Browser-rendered title mask loading |
| `components/bsp/` | Display, audio codec, buttons and board pins |

The song format, catalog layout and browser encoder follow the public FoloToy Gallery implementation, with project-specific integration and UI. See [FoloToy Gallery](https://github.com/PhoenixZHC/folotoy_gallery).

## Build integrity

The Linux entrypoint isolates sdkconfig under build_linux_repo/ and selects repository sdkconfig.defaults and ESP32-C3 explicitly. Every build validates declared defaults with tools/check_sdkconfig.py and generated page hashes, gzip integrity and /radio/setup with tools/check_web_ui.py, preventing stale configuration or pages.

## Verification boundary

Version **1.2.2** adds Nantong FM92.9 and FM91.8 with stable new station IDs 91/92 and city ID 22; all 89 older records are unchanged. The partition layout, APIs and playback buffers are unchanged. Repository-config build passed: app 2,000,144 bytes, app free 97,008 bytes, static DRAM remaining 112,422 bytes. Host stream samples, 13 Python tests, one C catalog program and complete-image checks passed; no new device test was performed. Latest delivery is linked in [releasing](../RELEASING.md).

### Historical 1.2.1 evidence (2026-11-03)

Formal version **1.2.1** has no development suffix. ESP-IDF 5.5.4 build/size passed with repository defaults. Application: 1,999,696 bytes; app partition free: 97,456 bytes; static DRAM free: 112,422 bytes. Host regression: 47 passed, 0 failed. Earlier 1.2.0-dev with the same playback fixes passed application-only flash/hash verification and reached 99.4% steady PCM/wall time. The user reported essentially no stutter and cancelled the 30-minute run. Remaining 91–204 ms feed gaps and rebuffer events prevent a long-term zero-stutter guarantee. Formal 1.2.1 was rebuilt and packaged without another flash. See [November 3 evidence](../HARDWARE_TEST_20261103.md).

Formal full image: `release/FoloToy-EVA-1.2.1-full-8MB-20261103.bin`, 8,388,608 bytes, ESP32-C3 / 8MB / DIO / 80MHz, flash at `0x0`. Bootloader, partition table and 1.2.1 application come from the same build_linux_repo/ build. Component, version and blank-region checks passed. NVS, PHY and music are 0xFF, without user credentials or songs; embedded startup audio and UI fonts remain. **Full flashing replaces existing songs and settings.** This image was not flashed. The BIN and same-name SHA256/JSON companions stay Git-ignored. SHA256: `0974a5164f1dd115d597bb728bc9a7b3e542865fdd684656a0d49d87db0c4ac9`.
