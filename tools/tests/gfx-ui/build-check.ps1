$ErrorActionPreference = "Stop"

# Upstream pinned commit (Jenova776/pukey-goddess-vita, GPL-3.0-or-later).
$upstreamSha = "363415f6fb0090e865e8eb30593229742457296f"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) {
    $sdkRoot = $env:ANDROID_SDK_ROOT
}
if (-not $sdkRoot) {
    $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk"
}
$ndkRoot = Join-Path $sdkRoot "ndk"
if (-not (Test-Path -LiteralPath $ndkRoot)) { throw "Android NDK not found under $ndkRoot" }
$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$ndkBin = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $ndkBin "clang.exe"
$nm = Join-Path $ndkBin "llvm-nm.exe"
foreach ($tool in @($clang, $nm)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "tool not found: $tool" }
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$gfxDir = Join-Path $cpp "engine\gfx"
$includeEngine = Join-Path $cpp "engine\include"
$includePlatform = Join-Path $cpp "platform"
$outDir = Join-Path $root "build\checks\gfx-ui"
$scaffold = Join-Path $outDir "upstream-include"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $scaffold | Out-Null

# UI headers owned by other import steps (pk_ui.h includes pk_font.h/pk_glyph.h).
# If absent from the repo, fetch them from the pinned upstream SHA into build/ (gitignored).
$neededHeaders = @("pk_font.h", "pk_glyph.h")
$repoIncludeDirs = @($gfxDir, $includeEngine)
$fetched = 0
foreach ($h in $neededHeaders) {
    $found = $false
    foreach ($dir in $repoIncludeDirs) {
        if (Test-Path -LiteralPath (Join-Path $dir $h)) { $found = $true; break }
    }
    if ($found) { continue }
    $dst = Join-Path $scaffold $h
    if (-not (Test-Path -LiteralPath $dst)) {
        $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/include/$h"
        & curl.exe -fsSL $url -o $dst
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dst)) {
            throw "missing header $h (not in repo, curl failed: $url)"
        }
        $fetched++
    }
}
if ($fetched -gt 0) {
    Write-Host "Scaffold: $fetched header(s) from upstream $upstreamSha -> $scaffold"
}

$src = Join-Path $gfxDir "pk_ui.c"
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
if (-not (Test-Path -LiteralPath (Join-Path $gfxDir "android_shaders_ui.h"))) {
    throw "missing android_shaders_ui.h under $gfxDir"
}
if (-not (Test-Path -LiteralPath (Join-Path $includePlatform "android_gles.h"))) {
    throw "missing android_gles.h under $includePlatform"
}
$obj = Join-Path $outDir "pk_ui.o"
& $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
    -I $gfxDir -I $includeEngine -I $includePlatform -I $scaffold `
    $src -o $obj
if ($LASTEXITCODE -ne 0) { throw "compile failed: pk_ui.c (exit $LASTEXITCODE)" }
Write-Host "OK pk_ui.c -> $obj"

# No VitaSDK / vitaGL symbols may remain in the object.
$syms = @(& $nm $obj)
if ($LASTEXITCODE -ne 0) { throw "llvm-nm failed: $obj" }
$forbidden = @($syms | Where-Object { $_ -match '\b(vgl|sce)[A-Za-z0-9_]*' })
if ($forbidden.Count -gt 0) {
    Write-Host "FORBIDDEN in pk_ui.o: $($forbidden -join ', ')"
    throw "$($forbidden.Count) forbidden Vita symbol(s) found"
}
Write-Host "NM OK pk_ui.o (no vgl*/sce* symbols)"
Write-Host "Built pk_ui.o into $outDir"
