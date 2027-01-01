$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$outDir = Join-Path $root "build\host-saveflow"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$wslRoot = (wsl -d Ubuntu-24.04 -- wslpath -a ($root -replace '\\','/')).Trim()
if (-not $wslRoot) { throw "wslpath failed" }

$cmd = "cd '$wslRoot' && gcc -D_GNU_SOURCE -std=c11 -Wall -Wextra -Werror -Wno-format-truncation -I '$wslRoot/tools/tests/save-flow' -I '$wslRoot/app/src/main/cpp' -I '$wslRoot/app/src/main/cpp/engine/include' -I '$wslRoot/app/src/main/cpp/engine/gfx' -I '$wslRoot/app/src/main/cpp/platform' -include stdio.h 'tools/tests/save-flow/save_flow_test.c' 'app/src/main/cpp/engine/core/pk_save.c' 'app/src/main/cpp/engine/gfx/pk_saver.c' 'app/src/main/cpp/engine/gfx/pk_log.c' 'app/src/main/cpp/engine/core/android_pk_compat.c' 'app/src/main/cpp/platform/android_saves.c' -o 'build/host-saveflow/save_flow_test' -lpthread"

wsl -d Ubuntu-24.04 -- bash -c $cmd
if ($LASTEXITCODE -ne 0) { throw "compile failed (exit $LASTEXITCODE)" }

$runCmd = "cd '$wslRoot' && ./build/host-saveflow/save_flow_test"
wsl -d Ubuntu-24.04 -- bash -c $runCmd
if ($LASTEXITCODE -ne 0) { throw "tests failed (exit $LASTEXITCODE)" }
Write-Host "OK: host save-flow tests passed"
