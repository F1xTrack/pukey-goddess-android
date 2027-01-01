#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/../../.." && pwd)"
scratch="$root/build/work/v14-preflight"
mkdir -p "$scratch"
work="$(mktemp -d "$scratch/android-save-delete.XXXXXXXX")"
printf 'Fixture: %s\n' "${work#"$root"/}"
export TMPDIR="$work" CCACHE_DISABLE=1
mkdir "$work/android" "$work/legacy"
src="$root/app/src/main/cpp"
flags=(-std=c11 -Wall -Wextra -Werror -D_GNU_SOURCE -ffunction-sections
       -I"$src" -I"$src/platform" -I"$src/engine/include" -I"$src/engine/core")
test_src="$root/tools/tests/android-save-delete/save_delete_test.c"

gcc "${flags[@]}" -D__ANDROID__ "$test_src" "$src/engine/core/pk_save.c" \
    "$src/platform/android_saves.c" -Wl,--gc-sections -pthread -o "$work/android-test"
gcc "${flags[@]}" "$test_src" "$src/engine/core/pk_save.c" \
    -Wl,--gc-sections -o "$work/legacy-test"

status=0
"$work/android-test" "$work/android" || status=1
"$work/legacy-test" "$work/legacy" || status=1
exit "$status"
