# Notice

The source code in this repository is licensed under the MIT License unless a file states otherwise.

The MIT License does not grant rights to third-party content. This includes, but is not limited to:

- songs, lyrics, recordings, and extracted audio
- official logos and franchise artwork
- names, trademarks, and trade dress from third-party works
- commercial fonts, including licensed EVA-style fonts

This is an unofficial fan-made firmware project. It is not affiliated with, endorsed by, or sponsored by the owners of Evangelion, NERV, FoloToy, or any music rights holders.

If you publish a fork, make sure you only include assets you have the right to redistribute. When in doubt, publish source code and asset-generation instructions only.

The following preset-song notes apply to the 1.x archive. The source checkout provides conversion and packaging tools, not the three local song recordings or their generated FAM1/title files. A full image can contain those recordings, the startup clip, and font derivatives; they are not covered by the source-code license.

Internet radio addresses and names are third-party directory references, not recordings distributed by this repository. Public availability does not establish official identity, continued availability, or permission to retransmit or redistribute a broadcast. Version 2.0.0 looks up live streams via Radio Browser. See [radio documentation](docs/EVA_RADIO.md). The local city index is derived from [AreaCity-JsSpider-StatsGov](https://github.com/xiangyuecn/AreaCity-JsSpider-StatsGov) under its [MIT notice](docs/AreaCity-LICENSE.txt).

The reference implementation leo0183/leo-radio is MIT-licensed. The downloaded espressif/esp_audio_codec 2.6.2 dependency is separately licensed under the Espressif Modified MIT License (LicenseRef-Espressif-Modified-MIT), restricted to use with Espressif products; retain its upstream notices when redistributing that dependency. It is not relicensed by this repository. Noto CJK fonts, when supplied locally, retain their own SIL Open Font License 1.1 terms; fonts and generated subsets remain excluded from Git under the project asset policy.

The historical November 1 clean full-image delivery omits user songs and saved network/device settings, but still embeds the locally supplied startup clip and generated font/UI resources. Blank user-data regions do not grant redistribution rights to those embedded assets. This local BIN and its reports are not published with the source repository; see [release guidance](docs/RELEASING.md).

The formal 1.2.1 local clean image (2026-11-03) retains locally prepared startup audio and UI fonts but includes no user or preset songs. Local delivery does not expand third-party redistribution rights.

The online player adapts music and audio modules from the Folo Music 2.3.0 project described in the [migration review](docs/EVA_MIGRATION_REVIEW.md). Platform names, artwork, lyrics and playback permissions remain subject to the respective services and rights holders. Keep platform sessions private. The managed chmorgan/esp-libhelix-mp3 dependency and its underlying decoder are subject to their upstream terms. Review those terms and all embedded asset permissions before distributing binaries. The 2.0.0 source delivery excludes local firmware, credentials, recordings and generated font data.
