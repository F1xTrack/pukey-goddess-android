$ErrorActionPreference = "Stop"

$sdkRoot = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$clang = Join-Path $sdkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) { throw "clang not found: $clang" }

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$audioDir = Join-Path $cpp "engine\audio"
$includeEngine = Join-Path $cpp "engine\include"
$binkaDir = Join-Path $cpp "third_party\binkaudio"
$platformDir = Join-Path $cpp "platform"

$sources = @(
    (Join-Path $PSScriptRoot "mixer_test.c"),
    (Join-Path $audioDir "pk_audio.c"),
    (Join-Path $audioDir "pk_ueba.c"),
    (Join-Path $audioDir "pk_zen.c"),
    (Join-Path $audioDir "pk_voicefx.c"),
    (Join-Path $binkaDir "pk_binka.c"),
    (Join-Path $cpp "engine\core\pk_iostore.c"),
    (Join-Path $platformDir "android_audio.c"),
    (Join-Path $platformDir "android_platform.c"),
    (Join-Path $platformDir "android_files.c")
)
foreach ($src in $sources) {
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
}

$outDir = Join-Path $root "build\checks\audio-mixer"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$out = Join-Path $outDir "mixer_test"

& $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra `
    -I $audioDir -I $includeEngine -I $binkaDir -I $platformDir -I $cpp `
    @sources -o $out -laaudio -llog -lm -pthread

if ($LASTEXITCODE -ne 0) {
    throw "mixer_test build failed with exit code $LASTEXITCODE"
}

Write-Host "Built $out"
