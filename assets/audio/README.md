# Startup audio for 2.0.0

The only local audio input embedded by the online app is `assets/audio/startup.adpcm`, a mono 8 kHz EVA1/IMA ADPCM startup clip. Use a recording you have permission to use. Follow [asset preparation](../../docs/ASSET_PREPARATION.md). Keep recordings and generated audio out of Git.

The startup sound uses the saved volume. Hold UP or DOWN during playback to adjust it. Verify actual sound on hardware after changing the clip. Codec initialization alone cannot confirm audible playback.

The online firmware has no local music partition, song upload or preset tracks. See [archived 1.x audio notes](../../docs/history/AUDIO.md).
