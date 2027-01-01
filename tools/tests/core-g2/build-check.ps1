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
$coreDir = Join-Path $cpp "engine\core"
$includeDir = Join-Path $cpp "engine\include"
$audioDir = Join-Path $cpp "engine\audio"
$gfxDir = Join-Path $cpp "engine\gfx"
$platformDir = Join-Path $cpp "platform"
$outDir = Join-Path $root "build\checks\core-g2"
$scaffold = Join-Path $outDir "upstream-include"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $scaffold | Out-Null

# G3 headers referenced by pk_chobi.h/.c and pk_scenefx.h: not in G2's scope, fetched into
# build/ (gitignored) only for compilation, without touching tracked engine directories.
$g3Headers = @("pk_chooser.h", "pk_searchui.h", "pk_tipslist.h", "pk_widget.h", "pk_comickey.h", "pk_confirm.h", "pk_overlay.h", "pk_glass.h", "pk_rabbit.h")
foreach ($h in $g3Headers) {
    $dst = Join-Path $scaffold $h
    if (-not (Test-Path -LiteralPath $dst)) {
        $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/include/$h"
        & curl.exe -fsSL $url -o $dst
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dst)) {
            throw "missing G3 header $h (curl failed: $url)"
        }
    }
}

$sources = @(
    "pk_bpclass.c", "pk_camfx.c", "pk_cammix.c", "pk_chobi.c", "pk_dirty.c", "pk_dxt.c",
    "pk_fx.c", "pk_glow.c", "pk_light.c", "pk_liquid.c", "pk_lookdata.c", "pk_material.c",
    "pk_prefetch.c", "pk_scene.c", "pk_scenefx.c", "pk_smesh.c", "pk_texlz.c", "pk_uprops.c",
    "pk_vis.c", "pk_zen.c"
)
foreach ($name in $sources) {
    $src = Join-Path $coreDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $scaffold -I $includeDir -I $coreDir -I $gfxDir -I $audioDir -I $platformDir `
        $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $name (exit $LASTEXITCODE)" }
    Write-Host "OK $name -> $obj"
}

# No VitaSDK / vitaGL symbols may remain in the objects.
$bad = 0
foreach ($name in $sources) {
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    $syms = @(& $nm -u $obj)
    if ($LASTEXITCODE -ne 0) { throw "llvm-nm failed: $obj" }
    $forbidden = @($syms | Where-Object { $_ -match '\b(vgl|sce)[A-Za-z0-9_]*' })
    if ($forbidden.Count -gt 0) {
        $bad += $forbidden.Count
        Write-Host "FORBIDDEN in ${name}: $($forbidden -join ', ')"
    } else {
        Write-Host "NM OK $name (no vgl*/sce* symbols)"
    }
}
if ($bad -gt 0) { throw "$bad forbidden Vita symbol(s) found" }

Write-Host "Built $($sources.Count) object(s) into $outDir"
