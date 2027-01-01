# Third-party notices

## Upstream and corresponding source

The Android port is based on [Jenova776/pukey-goddess-vita at `363415f6fb0090e865e8eb30593229742457296f`](https://github.com/Jenova776/pukey-goddess-vita/tree/363415f6fb0090e865e8eb30593229742457296f). The combined port is distributed under [GNU GPL 3.0](LICENSE); individual components retain their notices and license terms.

For GPL-3.0 §6, the full corresponding source and build scripts for the Android APK are available in this repository at the branch/tag matching the release. They include the Java and native sources, vendored code, Gradle wrapper/build files and CMake files. See [Build from source](README.md#build-from-source).

## Android ARM64 APK

| Component | How it is used | License / attribution |
| --- | --- | --- |
| [ooz](app/src/main/cpp/third_party/ooz), based on Powzix’s `kraken.cpp` (commit `05038060`) | Compiled into the native library for Oodle decompression | GPL-3.0-or-later; Copyright (C) 2016, Powzix. `bitknit.cpp` and `lzna.cpp` are not included. |
| [Bink Audio decoder](app/src/main/cpp/third_party/binkaudio), derived from FFmpeg’s `libavcodec/binkaudio.c` | Modified decoder compiled into the native library; not a linked copy of FFmpeg | LGPL-2.1-or-later upstream, used here under GPL-3.0; Copyright (c) 2007–2011 Peter Ross and (c) 2009 Daniel Verkamp. |
| [stb_truetype 1.28](app/src/main/cpp/third_party/stb/stb_truetype.h) | Font rasterizer compiled into the native library | MIT or public domain; Copyright (c) 2017 Sean Barrett. |
| [bcdec 0.985](app/src/main/cpp/third_party/bcdec/bcdec.h) (Sergii Kudlai, commit `80859ed3`) | Compiled into the native library for on-device BC5/BC6H/BC7 texture decoding | MIT or Unlicense; Copyright (c) 2022 Sergii Kudlai. |
| Android NDK `GLESv3`, `AAudio` | Linked Android system libraries for OpenGL ES and audio output | Android platform/NDK terms; not bundled as third-party libraries. |
| Android EGL and `MediaCodec` | Android framework APIs, including `EGL14` and `MediaCodec` in the Java video player; no native EGL or MediaCodec library bundled | Supplied by Android. |

## Vita and PC conversion only

These dependencies are **not included in the Android APK**. See the [upstream notices](https://github.com/Jenova776/pukey-goddess-vita/blob/363415f6fb0090e865e8eb30593229742457296f/THIRD_PARTY.md) for their original use and license details.

| Where used | Components |
| --- | --- |
| Upstream PS Vita port | vitaGL, vitaShaRK, math-neon, SceShaccCgExt, taiHEN, and VitaSDK toolchain/runtime components. |
| Upstream PC converter | FFmpeg, Pillow, HarfBuzz, fontTools, and MSYS2 (optional; not required by Android v1.5). |

## Original game

**PUKEY GODDESS SHOT TRICK** and its original content are not covered by the port’s GPL-3.0 license. The launcher icon comes from upstream `Jenova776/pukey-goddess-vita`, [`docs/img/icon.png` at `363415f6fb0090e865e8eb30593229742457296f`](https://github.com/Jenova776/pukey-goddess-vita/blob/363415f6fb0090e865e8eb30593229742457296f/docs/img/icon.png), and the gameplay screenshots in `docs/img/` show the original game running on Android; both belong to Alliance Arts Inc. and are **not licensed under GPL-3.0**.

Apart from that launcher icon and those documentation screenshots, original game assets, audio, text and data are not included in the repository or APK. Players supply the data from their own legal copy.
