#!/usr/bin/env bash
set -euo pipefail

root="$(cd "$(dirname "$0")/../../.." && pwd)"
engine="$root/app/src/main/cpp/engine"
cpp="$root/app/src/main/cpp"
out="$root/build/work/light-bake"
mkdir -p "$out"

flags=()
if [[ "${SANITIZE:-0}" == 1 ]]; then
    flags=(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie)
fi

"${CC:-cc}" -std=c11 -O1 -g -Wall -Wextra -Werror -ffunction-sections \
    "${flags[@]}" -I"$engine/include" "$root/tools/tests/light-bake/layout_test.c" \
    "$engine/core/pk_light.c" "$engine/core/pk_smesh.c" \
    -Wl,--gc-sections -lm -o "$out/layout-test-${SANITIZE:-0}"
"$out/layout-test-${SANITIZE:-0}" "$@"

build="$out/host-${SANITIZE:-0}"
mkdir -p "$build"
cflags=(-std=c11 -O2 -g -D_POSIX_C_SOURCE=200809L -pthread -ffp-contract=off -I"$engine/include")
"${CC:-cc}" "${cflags[@]}" "${flags[@]}" -Wall -Wextra -Werror \
    "$root/tools/tests/light-bake/schema_test.c" "$engine/core/pk_uprops.c" -o "$build/schema-test"
if ! "$build/schema-test" 2>"$build/schema-test.stderr.log"; then
    cat "$build/schema-test.stderr.log" >&2
    exit 1
fi

"${CC:-cc}" "${cflags[@]}" "${flags[@]}" -Wall -Wextra -Werror -DPK_BAKE_MOUNT_ROOT \
    -I"$engine/core" -I"$cpp/platform" -c "$root/tools/tests/light-bake/bake_test.c" -o "$build/test.o"
objects=("$build/test.o")
for name in pk_light pk_smesh pk_scene pk_material pk_bpclass pk_uprops pk_iostore pk_zen pk_dxt; do
    "${CC:-cc}" "${cflags[@]}" "${flags[@]}" -c "$engine/core/$name.c" -o "$build/$name.o"
    objects+=("$build/$name.o")
done
"${CC:-cc}" "${cflags[@]}" "${flags[@]}" -c "$cpp/platform/android_files.c" -o "$build/files.o"
objects+=("$build/files.o")
for name in kraken_port pk_oodle; do
    "${CXX:-c++}" -std=c++11 -O2 -g "${flags[@]}" -c "$cpp/third_party/ooz/$name.cpp" -o "$build/$name.o"
    objects+=("$build/$name.o")
done
"${CXX:-c++}" "${flags[@]}" -pthread "${objects[@]}" -lm -o "$build/bake-test"
(cd "$build" && ./bake-test)

# Opt-in reproduction only. The caller supplies a private disposable tree.
if [[ -n "${BAKE_DATA_DIR:-}" ]]; then
    "$build/bake-test" "$BAKE_DATA_DIR"
    "$out/layout-test-${SANITIZE:-0}" "$BAKE_DATA_DIR/conv/light.bin"
fi
