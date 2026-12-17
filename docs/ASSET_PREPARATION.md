# Asset Preparation

The source repository excludes locally generated audio, font files, font-derived UI assets, and firmware images containing them. Supply your own materials for local builds. Check redistribution rights separately before publishing a binary.

## Startup sound

The firmware embeds one local EVA1/IMA ADPCM startup clip. Generate it from a legally usable source:

```powershell
.\tools\prepare_startup_audio.ps1 -InputFile 'C:\path\to\startup.mp3'
```

The Windows script needs Python 3.13 and FFmpeg (or `imageio_ffmpeg` installed for Python 3.13). It creates `assets/audio/startup.adpcm` at 8 kHz, mono. This file is ignored by Git. The provided local MP3 is only an input for this checkout; it is not part of the source release.

## Online UI for 2.0.0

Use a licensed display font via `EVA_FONT_PATH` (the local fallback is `FOT-MatissePro-EB.otf` at the project root). Supply a CJK font at `assets/fonts/radio-source.otf`. Install Pillow and fontTools in a local Python environment. On Linux the equivalent startup sound conversion and UI preparation are:

```bash
ffmpeg -i "$STARTUP_SOURCE" -ac 1 -ar 8000 -sample_fmt s16 assets/audio/startup.adpcm.wav
.venv/bin/python tools/encode_adpcm.py assets/audio/startup.adpcm.wav assets/audio/startup.adpcm
.venv/bin/python tools/prepare_online.py
```

Set STARTUP_SOURCE to your own audio file. Skip audio conversion when reusing an existing startup clip. Run commands from the repository root. Recreate both `main/online_assets/online.bin` and `online.h` together. The setup form is embedded from `main/eva_setup.html`. No local song presets or generated upload page are required for 2.0.0. See [build and packaging](RELEASING.md) and [1.x asset history](history/ASSET_PREPARATION.md).
