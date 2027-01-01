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
$ndkBin = Join-Path $sdkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $ndkBin "clang.exe"
$nm = Join-Path $ndkBin "llvm-nm.exe"
if (-not (Test-Path -LiteralPath $clang)) { throw "clang not found: $clang" }

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$platform = Join-Path $cpp "platform"
$engineInclude = Join-Path $cpp "engine\include"
$gfxDir = Join-Path $cpp "engine\gfx"
$outDir = Join-Path $root "build\checks\gfx-tex"
$scaffold = Join-Path $outDir "upstream-include"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $scaffold | Out-Null

# Headers of other engine/gfx modules that pk_texture.c / pk_visdraw.c / pk_look.c include.
# They are owned by other import steps; if they are not in the repo yet they are taken from the pinned
# upstream SHA into build/checks/gfx-tex/upstream-include (build/ is gitignored, nothing is committed).
$neededHeaders = @(
    "pk_dirty.h", "pk_dxt.h", "pk_fx.h", "pk_glow.h", "pk_light.h", "pk_liquid.h",
    "pk_lookdata.h", "pk_material.h", "pk_post.h", "pk_prefetch.h", "pk_scene.h",
    "pk_smesh.h", "pk_shcache.h", "pk_shlab.h", "pk_texlz.h", "pk_texpack.h",
    "pk_uprops.h", "pk_vis.h", "pk_world.h", "pk_zen.h"
)
$repoIncludeDirs = @($engineInclude, $gfxDir)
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

$sources = @("pk_texture.c", "pk_visdraw.c", "pk_look.c")
foreach ($name in $sources) {
    $src = Join-Path $gfxDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ($name -replace '\.c$', '.o')
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $cpp -I $platform -I $engineInclude -I $gfxDir -I $scaffold `
        $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $name (exit $LASTEXITCODE)" }
    Write-Host "OK $name -> $obj"
}

# No VitaSDK / vitaGL symbols may remain in the objects.
if (-not (Test-Path -LiteralPath $nm)) { throw "llvm-nm not found: $nm" }
$bad = 0
foreach ($name in $sources) {
    $obj = Join-Path $outDir ($name -replace '\.c$', '.o')
    $syms = @(& $nm -u $obj)
    if ($LASTEXITCODE -ne 0) { throw "llvm-nm failed: $obj" }
    $forbidden = @($syms | Where-Object { $_ -match '(^|\s)(vgl|sce)[A-Za-z0-9_]*' })
    if ($forbidden.Count -gt 0) {
        $bad += $forbidden.Count
        Write-Host "FORBIDDEN in ${name}: $($forbidden -join ', ')"
    } else {
        Write-Host "NM OK $name (no vgl*/sce* symbols)"
    }
}
if ($bad -gt 0) { throw "$bad forbidden Vita symbol(s) found" }

Write-Host "Built 3 object(s) into $outDir"