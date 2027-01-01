#!/usr/bin/env bash
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
out="$root/build/work/video-pak-range"
engine="$root/app/src/main/cpp/engine"
mkdir -p "$out"
touch "$out/v11.pak"
trap 'rm -f -- "$out/v11.pak" "$out/v8b.pak"' EXIT

python3 "$here/make_fixtures.py" "$out"
gcc -D_GNU_SOURCE -D__ANDROID__ -std=c11 -Wall -Wextra -Werror \
    -I"$here/fake_include" -I"$here/../video-keep-and-ui/fake_include" \
    -I"$engine/include" -I"$engine/core" -I"$engine/gfx" \
    "$here/range_test.c" "$here/route_test.c" "$engine/core/pk_pak.c" "$engine/gfx/pk_video.c" \
    -o "$out/range_test"
"$out/range_test" "$out/v11.pak" "$out/v8b.pak"
