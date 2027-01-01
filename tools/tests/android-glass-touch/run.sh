#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/../../.." && pwd)"
out="$root/build/work/android-glass-touch"
mkdir -p "$out"
export TMPDIR="$out" TEMP="$out" TMP="$out"
cd "$root"
cpp=app/src/main/cpp
if [[ $# != 0 ]]; then
    [[ $# == 1 && "$1" == --legacy ]]
    # Replay the exact old picker against the same synthetic screen points.
    # A linked worktree created by Windows Git uses a Windows path in .git.
    git_cmd=git
    if ! git rev-parse --verify HEAD >/dev/null 2>&1; then
        git_cmd=git.exe
    fi
    {
        printf '#include "pk_glass.h"\n#include <math.h>\n#define PK_W_LAYOUT_W 1920.0f\n#define PK_W_LAYOUT_H 1080.0f\n'
        "$git_cmd" show a6ddf8e:app/src/main/cpp/engine/pk_main.c |
            sed -n '/^static int glass_under(/,/^}/p' |
            sed 's/^static int glass_under(/int legacy_glass_under(/'
    } > "$out/legacy.c"
    extra=(-DGLASS_TOUCH_LEGACY "$out/legacy.c")
else
    extra=()
fi
"${CC:-gcc}" -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
    -I"$cpp" -I"$cpp/platform" -I"$cpp/engine/include" \
    tools/tests/android-glass-touch/glass_touch_test.c \
    "$cpp/engine/core/pk_glass.c" "$cpp/platform/android_viewport.c" \
    "${extra[@]}" -Wl,--gc-sections -lm -o "$out/glass-touch"
"$out/glass-touch"
