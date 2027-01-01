<img src="app/src/main/res/mipmap-xxxhdpi/ic_launcher.png" width="192" height="192" alt="PUKEY GODDESS SHOT TRICK launcher icon">

# PUKEY GODDESS SHOT TRICK — Android ARM64 Port

![Android 8.0+](https://img.shields.io/badge/Android-8.0%2B-3DDC84)
![ARM64](https://img.shields.io/badge/ABI-ARM64-34495E)
![OpenGL ES 3.0](https://img.shields.io/badge/OpenGL%20ES-3.0-5586A4)
![GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue)
![v1.4](https://img.shields.io/badge/Release-v1.4-8250DF)

**English** · **[Русский](README.ru.md)**

**[Latest Release (v1.4)](https://github.com/F1xTrack/pukey-goddess-android/releases/latest)** · **Upstream:** [Jenova776/pukey-goddess-vita](https://github.com/Jenova776/pukey-goddess-vita)

## Overview

An unofficial, native Android port based on the PS Vita port. It runs directly on Android without an emulator and is not affiliated with the original developers or publisher. **The repository and APK do not include the game files.**

### Key Features

- **Graphics:** Native 1080p (1920 × 1080) 3D rendering with OpenGL ES 3.0. DXT1 and DXT5 textures are decoded on the CPU for compatibility with Mali and Adreno GPUs.
- **Audio and video:** AAudio output with automatic reconnection after audio-stream disconnects, and video playback through Android MediaCodec.
- **Frame rate:** Choose **30, 60, or 120 FPS** in the in-game settings. These are targets, not guarantees; actual performance and display refresh depend on the device.
- **Progress and settings:** Persistent game saves, settings, and in-game trophies.
- **Exit and restart:** Use **Quit Game** to exit cleanly. Open the app again whenever you want to resume playing.

## Screenshots

| Title Screen | 3D Bar & Touch Controls |
| :---: | :---: |
| ![Title Screen](docs/img/screen-title.jpg) | ![3D Bar & Touch Controls](docs/img/screen-walk.jpg) |
| **Table & Glass Selection** | **Settings (30/60/120 FPS & Camera)** |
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
- About **2.5 GB of free space** on the Android device during copying and import, when both copies may be present.
- Your own legally obtained **Steam copy of the PC game, version 1.0.2**, and a Windows PC to prepare the `conv/` folder once with the upstream converter.

## Installation (Step by Step)

1. **Download the APK.** From this fork’s [Latest Release (v1.4)](https://github.com/F1xTrack/pukey-goddess-android/releases/latest), download `PukeyGoddessDroid-v1.4-arm64.apk`.

   **SHA-256:** `532ebcb05157fcc9706ff1836d576c8077a752e9d97b2876f87aecec4411ce76`

2. **Prepare the game data on your PC.** The Android app includes a built-in SAF data importer, but it does **not** convert raw Steam files on the phone: the game engine requires pre-converted `conv/` files (`schema.bin`, transcoded video, texture/lighting caches). Download the Windows converter ZIP from [upstream Releases](https://github.com/Jenova776/pukey-goddess-vita/releases) and follow the [upstream installation instructions](https://github.com/Jenova776/pukey-goddess-vita/tree/363415f6fb0090e865e8eb30593229742457296f#installation) to run `Convert.bat` against your Steam installation. You need neither a PS Vita nor the `.vpk`. The converter produces this folder:

   ```text
   copy_to_vita/
   └── data/
       └── pukey/
           ├── Paks/
           └── conv/
   ```

3. **Copy `pukey/` to your Android device.** For example, put it inside `Download/`. Keep `Paks/` and `conv/` side by side inside `pukey/`.
4. **Install, launch, and import.** In Android’s system folder picker (Storage Access Framework), select **`pukey/` itself**, not `Paks/` or `conv/`. Confirm access and wait for the built-in importer to copy and verify the files. After a verified import, the app offers to delete the selected source folder from shared storage (if your Android storage provider supports folder deletion), or you can remove it manually.

## FAQ & Troubleshooting

### Why is 120 FPS capped at 60?

Android’s **Power Saving** or **Battery Saver** mode often caps the display at 60 Hz even if you select 120 FPS in the game. If your display supports 120 Hz, turn off battery saving, enable the higher refresh rate in Android’s display settings, and select **120 FPS** in the game. A 120 FPS target does not guarantee that the game will sustain that frame rate.

### Why won’t the release install over my old debug build?

The public APK is signed with a separate release key. Android will not install it over a debug APK signed with a different key. **Uninstalling the debug app erases its saves and other app-local data.** Back up anything you can and want to keep before uninstalling, then install the release APK and import the game data again.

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

Without signing credentials, the release APK is unsigned. Keep keystores and passwords out of Git.

## Credits & License

The port code is licensed under the [GNU General Public License v3.0](LICENSE). Thanks to [Jenova776](https://github.com/Jenova776) and the Vita port contributors for the work this port builds on.

The original **PUKEY GODDESS SHOT TRICK** game, the launcher icon sourced from the upstream Vita port, and the gameplay screenshots in `docs/img/` belong to **Alliance Arts Inc.** and are not covered by the GPL. See [Third-party notices](THIRD_PARTY.md) for attribution and corresponding source, and the [project documentation index](.docs/README.md) for architecture and development guides.
