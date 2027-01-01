$ErrorActionPreference = "Stop"

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME }
       elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
       else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }

$ndkRoot = if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME }
           elseif ($env:ANDROID_NDK_ROOT) { $env:ANDROID_NDK_ROOT }
           else { Join-Path $sdk "ndk" }
if (-not (Test-Path -LiteralPath $ndkRoot)) {
    throw "Android NDK not found under $ndkRoot"
}

$ndk = if (Test-Path -LiteralPath (Join-Path $ndkRoot "toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe")) {
    Get-Item -LiteralPath $ndkRoot
} else {
    Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
}
$clang = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) {
    throw "clang not found: $clang"
}

$gfxDir = Join-Path $repoRoot "app\src\main\cpp\engine\gfx"
$src = Join-Path $PSScriptRoot "shader_catalog_check.c"
$outDir = Join-Path $repoRoot "build\checks\shaders"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$androidOut = Join-Path $outDir "shader_catalog_check"

if (-not (Test-Path -LiteralPath (Join-Path $gfxDir "android_shaders_ui.h"))) {
    throw "missing android_shaders_ui.h under $gfxDir"
}
if (-not (Test-Path -LiteralPath (Join-Path $gfxDir "android_shaders_world.h"))) {
    throw "missing android_shaders_world.h under $gfxDir"
}

& $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror `
    -I $gfxDir $src -o $androidOut
if ($LASTEXITCODE -ne 0) {
    throw "shader catalog NDK build failed with exit code $LASTEXITCODE"
}
Write-Host "NDK build OK: $androidOut"

# Optional host compile/run so the catalog assertions execute on this PC.
$vswhere = Join-Path ${env:ProgramFiles(x86)} "Microsoft Visual Studio\Installer\vswhere.exe"
$vcvars = $null
if (Test-Path -LiteralPath $vswhere) {
    $vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($vsPath) {
        $candidate = Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
        if (Test-Path -LiteralPath $candidate) { $vcvars = $candidate }
    }
}
if (-not $vcvars) {
    $candidates = @()
    foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
        foreach ($edition in @("BuildTools", "Community", "Professional", "Enterprise")) {
            foreach ($year in @("2022", "2019")) {
                $candidates += Join-Path $base "Microsoft Visual Studio\$year\$edition\VC\Auxiliary\Build\vcvars64.bat"
            }
        }
    }
    $vcvars = $candidates | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}

$hostOut = Join-Path $outDir "shader_catalog_check.exe"
if ($vcvars) {
    Push-Location $outDir
    try {
        & cmd.exe /c "call `"$vcvars`" >nul && cl /nologo /std:c11 /W4 /WX /D_CRT_SECURE_NO_WARNINGS /I `"$gfxDir`" /Fe`"$hostOut`" `"$src`""
        if ($LASTEXITCODE -ne 0) {
            throw "shader catalog host build failed with exit code $LASTEXITCODE"
        }
    } finally {
        Pop-Location
    }
    & $hostOut
    if ($LASTEXITCODE -ne 0) {
        throw "shader catalog check failed with exit code $LASTEXITCODE"
    }
} else {
    Write-Host "Host C compiler not found (vcvars64.bat); catalog assertions not executed on host."
}

$glslang = Get-Command glslangValidator -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $glslang) {
    Write-Host "glslangValidator not installed; GLSL compile validation pending on SM-G988B device."
} elseif (-not $vcvars) {
    Write-Host "glslangValidator found but no host check binary was built to dump shaders; skipped."
} else {
    $dumpDir = Join-Path $outDir "glsl"
    New-Item -ItemType Directory -Force -Path $dumpDir | Out-Null
    & $hostOut --dump $dumpDir
    if ($LASTEXITCODE -ne 0) {
        throw "shader dump failed with exit code $LASTEXITCODE"
    }
    $files = Get-ChildItem -Path $dumpDir -File | Where-Object { $_.Extension -in @(".vert", ".frag") }
    foreach ($f in $files) {
        $stage = if ($f.Extension -eq ".vert") { "vert" } else { "frag" }
        & $glslang.Source -S $stage $f.FullName | Out-Null
        if ($LASTEXITCODE -ne 0) {
            throw "glslangValidator failed: $($f.Name)"
        }
    }
    Write-Host "glslangValidator OK: $($files.Count) shaders"
}
