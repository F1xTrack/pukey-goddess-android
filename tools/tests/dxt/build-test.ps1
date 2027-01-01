$ErrorActionPreference = "Stop"

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME }
       elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
       else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }

$ndkRoot = Join-Path $sdk "ndk"
if (-not (Test-Path $ndkRoot)) {
    throw "Android NDK not found under $ndkRoot"
}

$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$clang = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path $clang)) {
    throw "clang not found: $clang"
}

$outDir = Join-Path $repoRoot "build\checks\dxt"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$out = Join-Path $outDir "dxt_test"

& $clang `
  --target=aarch64-linux-android26 `
  -std=c11 -O2 -Wall -Wextra -Werror `
  -I (Join-Path $repoRoot "app\src\main\cpp\platform") `
  (Join-Path $repoRoot "app\src\main\cpp\platform\android_dxt.c") `
  (Join-Path $repoRoot "tools\tests\dxt\dxt_test.c") `
  -o $out

if ($LASTEXITCODE -ne 0) {
    throw "DXT build failed with exit code $LASTEXITCODE"
}

Write-Host "Built $out"