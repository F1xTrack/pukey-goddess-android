$ErrorActionPreference = "Stop"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) {
    $sdkRoot = $env:ANDROID_SDK_ROOT
}
if (-not $sdkRoot) {
    $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk"
}
$ndkRoot = Join-Path $sdkRoot "ndk"
if (-not (Test-Path -LiteralPath $ndkRoot)) {
    throw "Android NDK not found under $ndkRoot"
}
$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$bin = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $bin "clang.exe"
$clangpp = Join-Path $bin "clang++.exe"
foreach ($tool in @($clang, $clangpp)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "tool not found: $tool" }
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$platform = Join-Path $cpp "platform\android_files.c"
$saves = Join-Path $cpp "platform\android_saves.c"
$oozDir = Join-Path $cpp "third_party\ooz"
$coreDir = Join-Path $cpp "engine\core"
$includeCpp = $cpp
$includeEngine = Join-Path $cpp "engine\include"
$includePlatform = Join-Path $cpp "platform"
$test = Join-Path $PSScriptRoot "core_test.c"
$outDir = Join-Path $root "build\checks\core"
$out = Join-Path $outDir "core_test"

$cSources = @(
    $test,
    $platform,
    $saves,
    (Join-Path $coreDir "pk_pak.c"),
    (Join-Path $coreDir "pk_iostore.c"),
    (Join-Path $coreDir "pk_install.c"),
    (Join-Path $coreDir "pk_bmfont.c"),
    (Join-Path $coreDir "pk_save.c"),
    (Join-Path $coreDir "pk_settings.c"),
    (Join-Path $coreDir "pk_trophy.c"),
    (Join-Path $coreDir "pk_lz4.c"),
    (Join-Path $coreDir "android_pk_compat.c"),
    (Join-Path $oozDir "pk_oodle.cpp"),
    (Join-Path $oozDir "kraken_port.cpp")
)
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
foreach ($required in $cSources) {
    if (-not (Test-Path -LiteralPath $required)) { throw "missing source: $required" }
}

$common = @("--target=aarch64-linux-android26", "-O2",
    "-I$includeCpp", "-I$includeEngine", "-I$includePlatform", "-I$oozDir")
$cFlags = $common + @("-std=c11", "-Wall", "-Wextra", "-Werror")
# third_party/ooz is upstream GPL code (see tools/tests/ooz/build-test.ps1): no -Wall/-Werror here
$cxxFlags = $common + @("-std=c++14", "-fno-exceptions", "-fno-rtti")

$objects = @()
foreach ($src in $cSources) {
    $obj = Join-Path $outDir ((Split-Path -Leaf $src) + ".o")
    if ($src.EndsWith(".cpp")) {
        & $clangpp @cxxFlags -c $src -o $obj
    } else {
        & $clang @cFlags -c $src -o $obj
    }
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $src (exit $LASTEXITCODE)" }
    $objects += $obj
}

& $clangpp "--target=aarch64-linux-android26" @objects -o $out -lz
if ($LASTEXITCODE -ne 0) { throw "link failed with exit code $LASTEXITCODE" }

Write-Host "Built $out"
