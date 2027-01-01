#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
work="$root/build/work/schema-gen"
mkdir -p "$work"
export TMPDIR="$work"
cd "$work"
engine="$root/app/src/main/cpp/engine"
# Optional flags, e.g. CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer -no-pie'.
# shellcheck disable=SC2086
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror ${CFLAGS:-} -I"$engine/include" \
    "$root/tools/tests/schema-gen/test.c" "$engine/core/pk_uprops.c" \
    "${SCHEMA_GEN_SRC:-$engine/core/pk_schema_gen.c}" -o schema-gen-test
./schema-gen-test
