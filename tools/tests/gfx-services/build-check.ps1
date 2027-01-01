$ErrorActionPreference = "Stop"

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) { $sdkRoot = $env:ANDROID_SDK_ROOT }
if (-not $sdkRoot) { $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$clang = Join-Path $sdkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) { throw "clang not found: $clang" }

$gfxDir = Join-Path $root "app\src\main\cpp\engine\gfx"
$outDir = Join-Path $root "build\checks\gfx-services"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$names = @(
    "pk_log.c", "pk_msgscreen.c", "pk_saver.c", "pk_watch.c",
    "pk_trophy_np.c", "pk_bench.c", "pk_shcache.c", "pk_shlab.c"
)
$includeCpp = Join-Path $root "app\src\main\cpp"
$includePlatform = Join-Path $root "app\src\main\cpp\platform"
$includeEngine = Join-Path $root "app\src\main\cpp\engine\include"
$includeCore = Join-Path $root "app\src\main\cpp\engine\core"

$failed = 0
foreach ($name in $names) {
    $src = Join-Path $gfxDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror -c `
        -I $gfxDir -I $includeCpp -I $includePlatform -I $includeEngine -I $includeCore `
        $src -o $obj
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "FAILED $name (clang exit $LASTEXITCODE)"
    } else {
        Write-Host "OK $name -> $obj"
    }
}
if ($failed -gt 0) { throw "$failed gfx-services source(s) failed to compile" }
Write-Host "Compiled $($names.Count) source(s) into $outDir"