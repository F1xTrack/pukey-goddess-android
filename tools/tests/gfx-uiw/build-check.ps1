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
$outDir = Join-Path $root "build\checks\gfx-uiw"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$names = @("pk_video.c", "pk_avc.c", "pk_trophyui.c", "pk_uiw.c")
$failed = 0
foreach ($name in $names) {
    $src = Join-Path $gfxDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror -c `
        -I $gfxDir -I $includeEngine -I $includePlatform `
        $src -o $obj
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "FAILED $name (clang exit $LASTEXITCODE)"
        continue
    }
    $bad = & $nm $obj | Select-String -Pattern '\b(vgl|sce)[A-Za-z0-9_]*' -AllMatches
    if ($bad) {
        $failed++
        Write-Host "FAILED $name (forbidden Vita symbols):"
        $bad | ForEach-Object { $_.Line }
        continue
    }
    Write-Host "OK $name -> $obj"
}
if ($failed -gt 0) { throw "$failed gfx-uiw source(s) failed" }
Write-Host "Compiled $($names.Count) source(s) into $outDir"
