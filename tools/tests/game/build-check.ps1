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
$gameDir = Join-Path $root "app\src\main\cpp\engine\game"
$outDir = Join-Path $root "build\checks\game"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$sources = @(Get-ChildItem -LiteralPath $gameDir -Filter "*.c" -File -ErrorAction SilentlyContinue)
if ($sources.Count -eq 0) {
    Write-Host "SKIP: no .c sources in $gameDir (upstream SHA 363415f6fb0090e865e8eb30593229742457296f has no src/game/*.c)"
    exit 0
}

$includeCpp = Join-Path $root "app\src\main\cpp"
$includePlatform = Join-Path $root "app\src\main\cpp\platform"
$includeEngine = Join-Path $root "app\src\main\cpp\engine\include"
$includeCore = Join-Path $root "app\src\main\cpp\engine\core"

$failed = 0
foreach ($src in $sources) {
    $obj = Join-Path $outDir ($src.BaseName + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $includeCpp -I $includePlatform -I $includeEngine -I $includeCore -I $gameDir `
        $src.FullName -o $obj
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "FAILED $($src.Name) (clang exit $LASTEXITCODE)"
    } else {
        Write-Host "OK $($src.Name) -> $obj"
    }
}

if ($failed -gt 0) {
    throw "$failed game source(s) failed to compile"
}

Write-Host "Compiled $($sources.Count) source(s) into $outDir"