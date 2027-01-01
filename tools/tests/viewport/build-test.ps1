$ErrorActionPreference = "Stop"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) {
    $sdkRoot = $env:ANDROID_SDK_ROOT
}
if (-not $sdkRoot) {
    $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk"
}
$clang = Join-Path $sdkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) {
    throw "clang not found: $clang"
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$src = Join-Path $root "app\src\main\cpp\platform\android_viewport.c"
$test = Join-Path $PSScriptRoot "viewport_test.c"
$outDir = Join-Path $root "build\checks\viewport"
$out = Join-Path $outDir "viewport_test"

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
if (-not (Test-Path -LiteralPath $test)) { throw "missing test: $test" }

$includeCpp = Join-Path $root "app\src\main\cpp"
$includePlatform = Join-Path $root "app\src\main\cpp\platform"

& $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror `
    -I $includeCpp -I $includePlatform `
    $test $src -o $out

if ($LASTEXITCODE -ne 0) {
    throw "compile failed with exit code $LASTEXITCODE"
}

Write-Host "Built $out"