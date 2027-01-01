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
$platformDir = Join-Path $cpp "platform"
$stbDir = Join-Path $cpp "third_party\stb"
$outDir = Join-Path $root "build\checks\core-g3b"
$scaffold = Join-Path $outDir "upstream-include"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $scaffold | Out-Null

# Headers owned by other groups (G1/G2/G3a) or third-party that G3b includes.
# If one is not present in the working tree yet, fetch the pinned upstream header into
# build/ (gitignored) without touching other engine directories.
$externalHeaders = @(
    "pk_bpclass.h", "pk_cardburn.h", "pk_check.h", "pk_chobi.h", "pk_collide.h",
    "pk_file.h", "pk_glass.h", "pk_iostore.h", "pk_linebreak.h", "pk_log.h",
    "pk_maingame.h", "pk_oodle.h", "pk_scene.h", "pk_save.h", "pk_smesh.h",
    "pk_text.h", "pk_trophy.h", "pk_uprops.h", "pk_zen.h"
)
foreach ($h in $externalHeaders) {
    if ((Test-Path -LiteralPath (Join-Path $includeDir $h)) -or (Test-Path -LiteralPath (Join-Path $coreDir $h))) { continue }
    $dst = Join-Path $scaffold $h
    if (-not (Test-Path -LiteralPath $dst)) {
        $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/include/$h"
        & curl.exe -fsSL $url -o $dst
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dst)) {
            throw "missing G1/G2/G3a header $h (curl failed: $url)"
        }
    }
}
# pk_mg_int.h lives in upstream src/core/ (G2/G3a).
if (-not (Test-Path -LiteralPath (Join-Path $coreDir "pk_mg_int.h"))) {
    $dst = Join-Path $scaffold "pk_mg_int.h"
    if (-not (Test-Path -LiteralPath $dst)) {
        $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/src/core/pk_mg_int.h"
        & curl.exe -fsSL $url -o $dst
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dst)) { throw "missing G2/G3a header pk_mg_int.h" }
    }
}

$sources = @(
    "pk_mp4.c", "pk_notice.c", "pk_overlay.c", "pk_player.c", "pk_progress.c",
    "pk_proof.c", "pk_puke.c", "pk_rabbit.c", "pk_resume.c", "pk_run.c",
    "pk_searchui.c", "pk_shot.c", "pk_soul.c", "pk_soulrow.c", "pk_tipslist.c",
    "pk_tour.c", "pk_trick.c", "pk_trickfade.c", "pk_tricklist.c", "pk_trickui.c",
    "pk_uimask.c", "pk_widget.c"
)
foreach ($name in $sources) {
    $src = Join-Path $coreDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $scaffold -I $includeDir -I $coreDir -I $audioDir -I $platformDir -I $stbDir `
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
