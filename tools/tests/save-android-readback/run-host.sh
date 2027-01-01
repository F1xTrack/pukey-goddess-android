#!/usr/bin/env bash
set -euo pipefail
script_dir="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$script_dir/../../.." && pwd)"
if [ ! -f "$root/app/src/main/cpp/CMakeLists.txt" ]; then
    echo "repo root not found from $script_dir (got $root)" >&2
    exit 1
fi
out="${TMPDIR:-/tmp}/pukey-save-readback"
rm -rf "$out"
mkdir -p "$out"
inc=(
  "-I$root/app/src/main/cpp/platform"
  "-I$root/app/src/main/cpp"
  "-I$root/app/src/main/cpp/engine/include"
  "-I$root/app/src/main/cpp/engine/core"
  "-I$root/app/src/main/cpp/engine/gfx"
  "-I$root/app/src/main/cpp/platform"
)
gcc -D_GNU_SOURCE -D__ANDROID__ -std=c11 -Wall -Wextra -Werror -Wno-format-truncation \
  "${inc[@]}" -ffunction-sections -fdata-sections \
  "$script_dir/save_android_readback_test.c" \
  "$root/app/src/main/cpp/platform/android_saves.c" \
  "$root/app/src/main/cpp/engine/core/pk_save.c" \
  "$root/app/src/main/cpp/engine/core/pk_settings.c" \
  "$root/app/src/main/cpp/engine/core/pk_trophy.c" \
  "$root/app/src/main/cpp/engine/core/android_pk_compat.c" \
  -Wl,--gc-sections -lpthread -o "$out/save_android_readback_test"
"$out/save_android_readback_test"

# Old save-flow test (non-Android branch) compiled against the integrated save/compat/saves.
gcc -D_GNU_SOURCE -std=c11 -Wall -Wextra -Werror -Wno-format-truncation \
  -I "$root/tools/tests/save-flow" \
  "${inc[@]}" \
  -include stdio.h \
  "$root/tools/tests/save-flow/save_flow_test.c" \
  "$root/app/src/main/cpp/engine/core/pk_save.c" \
  "$root/app/src/main/cpp/engine/gfx/pk_saver.c" \
  "$root/app/src/main/cpp/engine/gfx/pk_log.c" \
  "$root/app/src/main/cpp/engine/core/android_pk_compat.c" \
  "$root/app/src/main/cpp/platform/android_saves.c" \
  -lpthread -o "$out/save_flow_test"
mkdir -p "$out/old-saveflow"
SAVEFLOW_DIR="$out/old-saveflow" "$out/save_flow_test"
