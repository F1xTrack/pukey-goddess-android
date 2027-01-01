$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..\..")).Path

$sdk = $env:ANDROID_HOME
if (-not $sdk) { $sdk = $env:ANDROID_SDK_ROOT }
if (-not $sdk) { $sdk = Join-Path $env:LOCALAPPDATA "Android\Sdk" }

$ndkRoot = $env:ANDROID_NDK_HOME
if (-not $ndkRoot) { $ndkRoot = $env:ANDROID_NDK_ROOT }
if (-not $ndkRoot) { $ndkRoot = Join-Path $sdk "ndk" }
if (-not (Test-Path -LiteralPath $ndkRoot)) {
    throw "Android NDK not found under $ndkRoot"
}

$clang = $null
$pinned = Join-Path $ndkRoot "29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (Test-Path -LiteralPath $pinned) {
    $clang = $pinned
} else {
    $ndk = Get-ChildItem -LiteralPath $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
    if ($ndk) {
        $candidate = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
        if (Test-Path -LiteralPath $candidate) { $clang = $candidate }
    }
}
if (-not $clang) {
    throw "clang not found under $ndkRoot"
}

$outDir = Join-Path $repoRoot "build\checks\shaders"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$headerDir = Join-Path $repoRoot "app\src\main\cpp\engine\gfx"
$testSrc = Join-Path $repoRoot "tools\tests\shaders\post_shader_check.c"
$ndkOut = Join-Path $outDir "post_shader_check"

# Mandatory NDK cross-compile check: -Wall -Wextra -Werror must stay clean.
& $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror `
    -I $headerDir $testSrc -o $ndkOut
if ($LASTEXITCODE -ne 0) {
    throw "NDK compile failed with exit code $LASTEXITCODE"
}
Write-Host "NDK build OK: $ndkOut"

# Locate glslangValidator (GLSLANG_VALIDATOR override, PATH, or SDK emulator).
$validator = $null
if ($env:GLSLANG_VALIDATOR -and (Test-Path -LiteralPath $env:GLSLANG_VALIDATOR)) {
    $validator = (Resolve-Path -LiteralPath $env:GLSLANG_VALIDATOR).Path
}
if (-not $validator) {
    $cmd = Get-Command glslangValidator -ErrorAction SilentlyContinue
    if ($cmd) { $validator = $cmd.Source }
}
if (-not $validator) {
    foreach ($rel in @("emulator\lib64\vulkan\glslangValidator.exe", "emulator\lib64\vulkan\glslangValidator")) {
        $candidate = Join-Path $sdk $rel
        if (Test-Path -LiteralPath $candidate) {
            $validator = $candidate
            break
        }
    }
}

# Host run: validate registry rules and, when available, compile/link every pair
# with glslangValidator. If no host C compiler is available only the NDK build
# is reported; GPU compilation stays deferred to SM-G988B.
$vcvars = $null
$vsEditions = @("BuildTools", "Community", "Professional", "Enterprise")
foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
    if (-not $base) { continue }
    foreach ($year in @("2022", "2019")) {
        foreach ($edition in $vsEditions) {
            $candidate = Join-Path $base "Microsoft Visual Studio\$year\$edition\VC\Auxiliary\Build\vcvars64.bat"
            if (-not $vcvars -and (Test-Path -LiteralPath $candidate)) { $vcvars = $candidate }
        }
    }
}

if ($vcvars) {
    $hostExe = Join-Path $outDir "post_shader_check_host.exe"
    $hostObj = Join-Path $outDir "post_shader_check_host.obj"
    $clCmd = @(
        "call `"$vcvars`" >nul",
        "cl /nologo /std:c11 /W4 /WX /I`"$headerDir`" `"$testSrc`" /Fo`"$hostObj`" /Fe`"$hostExe`""
    ) -join " && "
    & cmd.exe /d /s /c $clCmd
    if ($LASTEXITCODE -ne 0) {
        throw "host compile failed with exit code $LASTEXITCODE"
    }

    $env:POST_SHADER_TMPDIR = $outDir
    if ($validator) {
        $env:GLSLANG_VALIDATOR = $validator
        Write-Host "Using glslangValidator: $validator"
    } else {
        Remove-Item Env:\GLSLANG_VALIDATOR -ErrorAction SilentlyContinue
        Write-Host "glslangValidator not found: GPU compilation deferred to SM-G988B"
    }
    & $hostExe
    if ($LASTEXITCODE -ne 0) {
        throw "post_shader_check failed with exit code $LASTEXITCODE"
    }
} else {
    Write-Host "SKIP host run: no MSVC vcvars64.bat found; run $ndkOut on device to execute the static checks"
    if ($validator) {
        Write-Host "glslangValidator available: $validator (host run skipped)"
    }
}
