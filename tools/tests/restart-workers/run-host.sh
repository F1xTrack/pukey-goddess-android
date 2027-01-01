#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
cd "$root"
out="$root/build/work/restart-workers"
mkdir -p "$out"
export TMPDIR="$out" TEMP="$out" TMP="$out"

src=app/src/main/cpp
engine=$src/engine
"${CC:-cc}" -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pthread \
    -I"$src/platform" -I"$engine/gfx" -I"$engine/include" -I"$engine/audio" \
    -I"$src/third_party/binkaudio" \
    "$engine/gfx/pk_watch.c" "$engine/gfx/pk_saver.c" \
    "$engine/audio/pk_audio.c" "$engine/audio/pk_voicefx.c" \
    tools/tests/restart-workers/workers.c tools/tests/restart-workers/audio-fixture.c \
    -Wl,--wrap=pthread_create -Wl,--wrap=pthread_join -lm -o "$out/workers"
"$out/workers"
