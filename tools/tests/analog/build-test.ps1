$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
if (-not $env:ANDROID_HOME -and -not $env:ANDROID_SDK_ROOT) {
    $sdk = Join-Path $env:LOCALAPPDATA "Android\Sdk"
} else {
    $sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { $env:ANDROID_SDK_ROOT }
}

$clang = $null
$ndkRoot = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } elseif ($env:ANDROID_NDK_ROOT) { $env:ANDROID_NDK_ROOT } else { Join-Path $sdk "ndk" }
$ndkClang = Get-ChildItem -Path $ndkRoot -Recurse -Filter clang.exe -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match "toolchains[\\/]llvm[\\/]prebuilt[\\/]windows-x86_64[\\/]bin" } |
    Sort-Object FullName -Descending | Select-Object -First 1
if ($ndkClang) { $clang = $ndkClang.FullName }
if (-not $clang -or -not (Test-Path $clang)) {
    throw "clang not found under $ndkRoot"
}

$outDir = Join-Path $root "build/checks/analog"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$out = Join-Path $outDir "analog_platform_test"

& $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror `
    -I (Join-Path $root "app/src/main/cpp") `
    -I (Join-Path $root "app/src/main/cpp/platform") `
    (Join-Path $root "app/src/main/cpp/platform/android_platform.c") `
    (Join-Path $root "tools/tests/analog/analog_platform_test.c") `
    -o $out -lm

if ($LASTEXITCODE -ne 0) {
    throw "analog platform test build failed with exit code $LASTEXITCODE"
}

Write-Host "analog_platform_test built: $out"
Write-Host "BUILD_OK"