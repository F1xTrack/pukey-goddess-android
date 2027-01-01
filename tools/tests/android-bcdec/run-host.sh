#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../../.." && pwd)"
cpp="$root/app/src/main/cpp"
testdir="$root/tools/tests/android-bcdec"
out="$root/build/work/android-bcdec"
mkdir -p "$out"
export TMPDIR="$out"
"${CC:-cc}" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -ffunction-sections -fdata-sections ${SANITIZE:+-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer} \
    -I"$testdir/fake_include" -I"$cpp/platform" -I"$cpp/engine/core" -I"$cpp/engine/include" -I"$cpp/engine/gfx" \
    "$testdir/texture_test.c" "$cpp/engine/gfx/pk_texture.c" "$cpp/engine/core/pk_zen.c" \
    "$cpp/engine/core/pk_iostore.c" "$cpp/platform/android_dxt.c" \
    -Wl,--gc-sections -lm -pthread -o "$out/texture_test"
"$out/texture_test"
