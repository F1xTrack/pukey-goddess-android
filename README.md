<img src="app/src/main/res/mipmap-xxxhdpi/ic_launcher.png" width="192" height="192" alt="PUKEY GODDESS SHOT TRICK launcher icon">

# PUKEY GODDESS SHOT TRICK — Android ARM64 Port

![Android 8.0+](https://img.shields.io/badge/Android-8.0%2B-3DDC84)
![ARM64](https://img.shields.io/badge/ABI-ARM64-34495E)
![OpenGL ES 3.0](https://img.shields.io/badge/OpenGL%20ES-3.0-5586A4)
![GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue)
![v1.5](https://img.shields.io/badge/Release-v1.5-8250DF)

**English** · **[Русский](README.ru.md)**

**[Latest Release (v1.5)](https://github.com/F1xTrack/pukey-goddess-android/releases/latest)** · **Upstream:** [Jenova776/pukey-goddess-vita](https://github.com/Jenova776/pukey-goddess-vita)

## Overview

An unofficial, native Android port based on the PS Vita port. It runs directly on Android without an emulator and is not affiliated with the original developers or publisher. **The repository and APK do not include the game files.**

**No PC converter needed:** starting with **v1.5**, you can copy your raw Steam 1.0.2 game folder directly to your phone and select it inside the app. Everything else happens automatically on-device.

### Key Features

- **Direct Steam 1.0.2 import on-device:** Select your raw Steam game folder via Android’s system folder picker. The app extracts the reflection schema from the Steam executable (without running it), bakes lighting on-device (~1.5–2 min, with an optional skip button for an instant start), and deletes the temporary executable automatically. Pre-converted `Paks + conv` folders remain supported as well.
- **Original 1080p / 1440p video directly from `.pak`:** Video clips play straight from the original `.pak` archive via Android MediaCodec with full quality (1080p title, 1440p character animations) — no FFmpeg downscaling required.
- **Graphics:** Native 1080p (1920 × 1080) 3D rendering with OpenGL ES 3.0. Direct CPU decoding for `BC7`, `BC5`, `BC6H`, `DXT1`, `DXT5`, `FloatRGBA`, and `R16F` textures straight from `Paks/` for Mali and Adreno GPUs.
- **Audio:** AAudio output with automatic reconnection after audio-stream disconnects.
- **Frame rate:** Choose **30, 60, or 120 FPS** in the in-game settings. These are targets, not guarantees; actual performance and display refresh depend on the device.
- **Progress and exit:** Persistent game saves, settings, and in-game trophies. **Quit Game** exits cleanly and allows seamless relaunch.

## Screenshots

| Title Screen | 3D Bar & Touch Controls |
| :---: | :---: |
| ![Title Screen](docs/img/screen-title.jpg) | ![3D Bar & Touch Controls](docs/img/screen-walk.jpg) |
| **Table & Glass Selection (1440p from `.pak`)** | **Settings (30/60/120 FPS & Camera)** |
| ![Table & Glass Selection](docs/img/screen-table.jpg) | ![Settings — 120 FPS & Camera](docs/img/screen-settings.jpg) |

## Controls (Touch & Gamepad)

| Action | How to use it |
| --- | --- |
| Move and look at the same time | Hold the virtual left stick with one thumb and swipe on the right half of the screen with the other to turn the camera. Both inputs work at once. |
| Adjust the camera | Open the in-game settings to adjust **Camera Sensitivity** or toggle **Invert Camera**. |
| Use contextual actions | The on-screen buttons are localized and change with the current scene. Collapse the controls into a compact icon to clear the view; tap the icon to bring them back. |
| Interact directly | Tap glasses or supported on-screen interface elements directly. |
| Play with a controller | Connect a physical gamepad recognized by Android to use controller inputs instead of the touch controls. |

## Requirements

- **Android 8.0 or newer** (API 26+).
- **ARM64** Android (`arm64-v8a`) and **OpenGL ES 3.0 or newer**.
- About **2.5 GB of free space** on the Android device during copying and import (the source copy can be deleted once import finishes).
- Your own legally obtained **Steam copy of the PC game, version 1.0.2**.

## Installation (Step by Step)

1. **Download the APK.** From [Latest Release (v1.5)](https://github.com/F1xTrack/pukey-goddess-android/releases/latest), download `PukeyGoddessDroid-v1.5-arm64.apk`.

   **SHA-256:** `d0cf91baeba8318971313b2886e178a909118b88092b095f6e2ec44f3d893ced`

2. **Copy your Steam game folder to your Android device** (for example into `Download/`). You can copy the entire Steam folder (`PUKEY GODDESS SHOT TRICK`), or just keep these two folders inside `PUKEY_GODDESS_SHOT_TRICK/`:

   ```text
   PUKEY_GODDESS_SHOT_TRICK/
   ├── Binaries/
   │   └── Win64/
   │       └── PUKEY_GODDESS_SHOT_TRICK-Win64-Shipping.exe
   └── Content/
       └── Paks/
           ├── PUKEY_GODDESS_SHOT_TRICK-Windows.pak
           ├── PUKEY_GODDESS_SHOT_TRICK-Windows.ucas
           ├── PUKEY_GODDESS_SHOT_TRICK-Windows.utoc
           ├── global.ucas
           └── global.utoc
   ```

3. **Install, launch, and select the folder.** In Android’s system folder picker (Storage Access Framework), select the copied game folder and confirm access.
4. **Wait for automatic on-device setup.** The app copies the 5 `.pak/.ucas/.utoc` files, generates `schema.bin` in a few seconds (deleting the temporary `.exe`), and bakes lighting (`light.bin`, about 1.5–2 minutes; you can also press **Skip lighting** to start immediately without baked lighting). Once finished, the app offers to delete the source folder from shared storage, and launches straight into the game.

## FAQ & Troubleshooting

### Why is 120 FPS capped at 60?

Android’s **Power Saving** or **Battery Saver** mode often caps the display at 60 Hz even if you select 120 FPS in the game. If your display supports 120 Hz, turn off battery saving, enable the higher refresh rate in Android’s display settings, and select **120 FPS** in the game. A 120 FPS target does not guarantee that the game will sustain that frame rate.

### Updating from v1.4 or an older debug build?

Starting with **v1.5**, the Android package ID changed to `com.pukeygoddess.android` (previously `com.nativeruntimetest`), so v1.5 installs cleanly alongside older v1.4/debug builds without overwriting them. After you verify v1.5 works, you can uninstall the older build to free up space.

### Why is there no storage permission prompt?

The app uses Android’s **Storage Access Framework (SAF)** and gets access only to the folder you select. It does not request broad storage access and does not declare the `INTERNET` permission.

### Where is the original Vita branch?

The original Vita branch is preserved unchanged as [`main`](https://github.com/F1xTrack/pukey-goddess-android/tree/main) in this fork. The Android port lives on [`android`](https://github.com/F1xTrack/pukey-goddess-android/tree/android).

<a name="build-from-source"></a>

## Building from Source

Install **JDK 17+**, **Android SDK Platform 35**, **NDK `29.0.14206865`**, and **CMake `3.22.1`**. Set `JAVA_HOME` and `ANDROID_HOME` for your installation. The included wrapper uses **Gradle `8.12.1`**.

From the repository root:

```sh
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

On Windows, use `.\gradlew.bat` instead of `./gradlew`. Build outputs are under `app/build/outputs/apk/`. Add `--offline` after the wrapper distribution and dependencies have been cached.

For a **signed** release build, set all four environment variables before running `assembleRelease`:

| Environment variable | Purpose |
| --- | --- |
| `PUKEY_RELEASE_STORE_FILE` | Path to your keystore |
| `PUKEY_RELEASE_STORE_PASSWORD` | Keystore password |
| `PUKEY_RELEASE_KEY_ALIAS` | Signing key alias |
| `PUKEY_RELEASE_KEY_PASSWORD` | Signing key password |

Without signing credentials the release APK is unsigned. Keep keystores and passwords out of Git.

## Credits & License

The port code is licensed under the [GNU General Public License v3.0](LICENSE). Thanks to [Jenova776](https://github.com/Jenova776) and the Vita port contributors for the work this port builds on.

The original **PUKEY GODDESS SHOT TRICK** game, the launcher icon sourced from the upstream Vita port, and the gameplay screenshots in `docs/img/` belong to **Alliance Arts Inc.** and are not covered by the GPL. See [Third-party notices](THIRD_PARTY.md) for attribution and corresponding source, and the [project documentation index](.docs/README.md) for architecture and development guides.
