$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$outDir = Join-Path $root "build\host-input-edge"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$out = Join-Path $outDir "input_edge_test"

$src = Join-Path $root "app\src\main\cpp\platform\android_platform.c"
$test = Join-Path $root "tools\tests\input-edge\input_edge_test.c"
$inc1 = Join-Path $root "app\src\main\cpp"
$inc2 = Join-Path $root "app\src\main\cpp\platform"

# Host build via WSL gcc (pthread available on Linux).
$wslRoot = ($root -replace '\\','/' -replace '^([A-Za-z]):','/mnt/$1').ToLower()
$cmd = "gcc -std=c11 -Wall -Wextra -Werror -pthread -I'$wslRoot/app/src/main/cpp' -I'$wslRoot/app/src/main/cpp/platform' '$wslRoot/app/src/main/cpp/platform/android_platform.c' '$wslRoot/tools/tests/input-edge/input_edge_test.c' -o '$wslRoot/build/host-input-edge/input_edge_test' -lm"
wsl -d Ubuntu-24.04 -- sh -c $cmd
if ($LASTEXITCODE -ne 0) { throw "host build failed" }

# Run
wsl -d Ubuntu-24.04 -- "$wslRoot/build/host-input-edge/input_edge_test"
if ($LASTEXITCODE -ne 0) { throw "host test failed" }
Write-Host "BUILD_AND_RUN_OK"