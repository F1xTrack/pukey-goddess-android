$ErrorActionPreference = "Stop"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) { $sdkRoot = $env:ANDROID_SDK_ROOT }
if (-not $sdkRoot) { $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$ndkRoot = Join-Path $sdkRoot "ndk"
if (-not (Test-Path -LiteralPath $ndkRoot)) { throw "Android NDK not found under $ndkRoot" }
$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$bin = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $bin "clang.exe"
$nm = Join-Path $bin "llvm-nm.exe"
foreach ($tool in @($clang, $nm)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "tool not found: $tool" }
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$gfxDir = Join-Path $cpp "engine\gfx"
$includeEngine = Join-Path $cpp "engine\include"
$includePlatform = Join-Path $cpp "platform"
$outDir = Join-Path $root "build\checks\gfx-world"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$src = Join-Path $gfxDir "pk_world.c"
$obj = Join-Path $outDir "pk_world.o"
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }

& $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
    -I $gfxDir -I $includeEngine -I $includePlatform `
    $src -o $obj
if ($LASTEXITCODE -ne 0) { throw "compile failed: $src (clang exit $LASTEXITCODE)" }

$bad = & $nm $obj | Select-String -CaseSensitive -Pattern '\b(vgl[A-Za-z0-9_]*|sce[A-Z][A-Za-z0-9_]*)' -AllMatches
if ($bad) {
    Write-Host "FAILED pk_world.c (forbidden Vita symbols):"
    $bad | ForEach-Object { $_.Line }
    throw "forbidden symbols found"
}
Write-Host "OK pk_world.c -> $obj"
Write-Host "Compiled pk_world.c into $outDir"
