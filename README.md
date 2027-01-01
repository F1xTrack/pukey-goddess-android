# PUKEY GODDESS SHOT TRICK

**Android ARM64 port — v1.4**

An unofficial native Android port forked from [Jenova776/pukey-goddess-vita at `363415f`](https://github.com/Jenova776/pukey-goddess-vita/tree/363415f6fb0090e865e8eb30593229742457296f). It uses OpenGL ES 3.0 for graphics, AAudio for audio and MediaCodec for video. No emulator is needed.

The port is not affiliated with the original developers or publisher. **The repository and APK do not include the game files.**

## What’s in v1.4

- Native 1080p 3D rendering and 30, 60 or 120 FPS targets selectable in the in-game settings. Actual performance depends on your device.
- Multitouch controls: virtual stick, camera swipe with 5× sensitivity by default (adjustable in the in-game settings), and localized contextual buttons that can collapse into a compact icon. Tap glasses and menus directly.
- Gamepad support, saves, settings and in-game trophies.
- First-run data import through Android’s Storage Access Framework (SAF), with no broad storage permission.
- **Quit Game** exits cleanly so the app can be launched again.

## Requirements

- Android 8.0 or newer (API 26+), an ARM64 device (`arm64-v8a`), and OpenGL ES 3.0 or newer.
- Your own legally obtained copy of the PC game. Use the upstream Vita converter to prepare its `Paks/` and `conv/` folders. The port expects the Steam 1.0.2 game files; other versions may not work.
- Free internal storage for the imported game data in addition to the copy you select.

## Install and play

1. Download the Android v1.4 APK from this fork’s [GitHub Releases](../../releases).
2. On your PC, follow the [upstream converter instructions](https://github.com/Jenova776/pukey-goddess-vita/tree/363415f6fb0090e865e8eb30593229742457296f#installation). Extract the Windows converter ZIP and run `Convert.bat` against your PC installation. You don’t need the Vita `.vpk` or a Vita.
3. Copy the resulting `copy_to_vita/data/pukey/` folder to your Android device, for example under `Downloads`. Keep `Paks/` and `conv/` side by side inside that folder.
4. Install and launch the APK. In Android’s folder picker, select the **`pukey/` folder** (not `Paks/` or `conv/`), confirm access, and let the import finish.

**Coming from a debug build?** The public APK is signed with a different key. Android cannot install it over the debug build. Back up any saves you want to keep before uninstalling the debug app: uninstalling removes app-local data. Then install the release APK and import the game data again.

## Build from source

Install JDK 17+, Android SDK Platform 35, NDK `29.0.14206865`, and CMake `3.22.1`. Set `JAVA_HOME` and `ANDROID_HOME` for your installation. The included wrapper uses Gradle `8.12.1`.

```sh
./gradlew :app:assembleDebug
./gradlew :app:assembleRelease
```

On Windows, use `.\gradlew.bat` instead of `./gradlew`. For a **signed** release, set all four environment variables before running `assembleRelease`:

| Variable | Value |
| --- | --- |
| `PUKEY_RELEASE_STORE_FILE` | Path to your keystore |
| `PUKEY_RELEASE_STORE_PASSWORD` | Keystore password |
| `PUKEY_RELEASE_KEY_ALIAS` | Signing key alias |
| `PUKEY_RELEASE_KEY_PASSWORD` | Signing key password |

Without signing credentials the release APK is unsigned. Keep keys and passwords out of Git. APKs are written to `app/build/outputs/apk/`. Add `--offline` once the Gradle wrapper and dependency caches are populated.

## License and credits

The port code is licensed under [GNU GPL 3.0](LICENSE). Thanks to Jenova776 and the upstream contributors for the Vita port. The original game and upstream-sourced launcher icon belong to Alliance Arts Inc. and are not covered by the GPL. See [Third-party notices](THIRD_PARTY.md) for attribution and corresponding source.
