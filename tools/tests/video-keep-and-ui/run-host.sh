#!/usr/bin/env bash
# Host (WSL gcc) part of video-keep-and-ui: compiles the real pk_video.c against a fake
# <jni.h> and the real pk_settings.c with -D__ANDROID__. Everything stays in
# <repo>/build/tmp-test/video-keep-and-ui and build-test.ps1 removes it afterwards.
set -euo pipefail

script_dir="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$script_dir/../../.." && pwd)"
out="$root/build/tmp-test/video-keep-and-ui/c"
rm -rf "$out"
mkdir -p "$out"

inc=(
  "-I$root/app/src/main/cpp/platform"
  "-I$root/app/src/main/cpp"
  "-I$root/app/src/main/cpp/engine/include"
  "-I$root/app/src/main/cpp/engine/core"
  "-I$root/app/src/main/cpp/engine/gfx"
)

echo "== video_keep_test (pk_video.c + fake JNI) =="
gcc -D_GNU_SOURCE -std=c11 -Wall -Wextra -Wno-unused-parameter \
  -I "$script_dir/fake_include" \
  "${inc[@]}" \
  "$script_dir/video_keep_test.c" \
  "$root/app/src/main/cpp/engine/gfx/pk_video.c" \
  -o "$out/video_keep_test"
"$out/video_keep_test"

echo "== settings_android_test (pk_settings.c com -D__ANDROID__) =="
gcc -D_GNU_SOURCE -D__ANDROID__ -std=c11 -Wall -Wextra -Werror -Wno-format-truncation \
  "${inc[@]}" -ffunction-sections -fdata-sections \
  "$script_dir/settings_android_test.c" \
  "$root/app/src/main/cpp/engine/core/pk_settings.c" \
  -Wl,--gc-sections -o "$out/settings_android_test"
"$out/settings_android_test"

echo "HOST_OK"
