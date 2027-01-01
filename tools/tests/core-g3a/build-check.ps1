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
$outDir = Join-Path $root "build\checks\core-g3a"
$scaffold = Join-Path $outDir "upstream-include"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $scaffold | Out-Null

# G2/G3b headers not yet imported into engine/ (or needed in their upstream form):
# fetched into build/ (gitignored) without touching other engine directories.
$neededHeaders = @(
    "pk_bpclass.h", "pk_chobi.h", "pk_overlay.h", "pk_post.h", "pk_progress.h",
    "pk_rabbit.h", "pk_scene.h", "pk_smesh.h", "pk_soul.h", "pk_soulrow.h",
    "pk_trick.h", "pk_trickfade.h", "pk_tricklist.h", "pk_uprops.h",
    "pk_widget.h", "pk_zen.h", "pk_settings.h"
)
foreach ($h in $neededHeaders) {
    $dst = Join-Path $scaffold $h
    if (-not (Test-Path -LiteralPath $dst)) {
        $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/include/$h"
        & curl.exe -fsSL $url -o $dst
        if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $dst)) {
            throw "missing G2/G3b header $h (curl failed: $url)"
        }
    }
}

# G3a headers are copied into the scaffold (gitignored) so that quoted includes between
# them resolve there first (e.g. pk_gamemenu.h -> upstream pk_settings.h with PkSettingsMenu,
# while the tracked Android pk_settings.h intentionally omits the settings menu stack).
$g3aHeaders = @(
    "pk_board.h", "pk_cardburn.h", "pk_check.h", "pk_chooser.h", "pk_collide.h",
    "pk_comickey.h", "pk_confirm.h", "pk_credits.h", "pk_cursor.h", "pk_difficulty.h",
    "pk_fammouth.h", "pk_gamemenu.h", "pk_glass.h", "pk_growth.h", "pk_help.h",
    "pk_hitch.h", "pk_hud.h", "pk_interact.h", "pk_maingame.h", "pk_mgext.h"
)
foreach ($h in $g3aHeaders) {
    $src = Join-Path $includeDir $h
    if (-not (Test-Path -LiteralPath $src)) { throw "missing header: $src" }
    Copy-Item -LiteralPath $src -Destination (Join-Path $scaffold $h) -Force
}

$sources = @(
    "pk_board.c", "pk_cardburn.c", "pk_check.c", "pk_chooser.c", "pk_collide.c",
    "pk_comickey.c", "pk_confirm.c", "pk_credits.c", "pk_cursor.c", "pk_difficulty.c",
    "pk_fammouth.c", "pk_gamemenu.c", "pk_glass.c", "pk_growth.c", "pk_help.c",
    "pk_hitch.c", "pk_hud.c", "pk_interact.c", "pk_maingame.c", "pk_mgext.c"
)
foreach ($name in $sources) {
    $src = Join-Path $coreDir $name
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ([System.IO.Path]::GetFileNameWithoutExtension($name) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $scaffold -I $includeDir -I $audioDir -I $platformDir -I $coreDir `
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
    $forbidden = @($syms | Where-Object { $_ -match '(^|\s)(vgl|sce)[A-Za-z0-9_]*' })
    if ($forbidden.Count -gt 0) {
        $bad += $forbidden.Count
        Write-Host "FORBIDDEN in ${name}: $($forbidden -join ', ')"
    } else {
        Write-Host "NM OK $name (no vgl*/sce* symbols)"
    }
}
if ($bad -gt 0) { throw "$bad forbidden Vita symbol(s) found" }

Write-Host "Built $($sources.Count) object(s) into $outDir"
