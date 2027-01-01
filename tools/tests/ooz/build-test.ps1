$ErrorActionPreference = "Stop"

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..\..")
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME }
       elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
       else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }

$ndkRoot = Join-Path $sdk "ndk"
if (-not (Test-Path $ndkRoot)) {
    throw "Android NDK not found under $ndkRoot"
}

$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$bin = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $bin "clang.exe"
$clangpp = Join-Path $bin "clang++.exe"
$nm = Join-Path $bin "llvm-nm.exe"
foreach ($tool in @($clang, $clangpp, $nm)) {
    if (-not (Test-Path $tool)) { throw "tool not found: $tool" }
}

$inc = Join-Path $repoRoot "app\src\main\cpp\third_party\ooz"
$src = Join-Path $repoRoot "app\src\main\cpp\third_party\ooz"
$outDir = Join-Path $repoRoot "build\checks\ooz"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$common = @("--target=aarch64-linux-android26", "-O2", "-I$inc")
$cxxFlags = $common + @("-std=c++14", "-fno-exceptions", "-fno-rtti")
$cFlags = $common + @("-std=c11")

& $clangpp @cxxFlags -c (Join-Path $src "kraken_port.cpp") -o (Join-Path $outDir "kraken_port.o")
if ($LASTEXITCODE -ne 0) { throw "kraken_port compile failed: $LASTEXITCODE" }

& $clangpp @cxxFlags -c (Join-Path $src "pk_oodle.cpp") -o (Join-Path $outDir "pk_oodle.o")
if ($LASTEXITCODE -ne 0) { throw "pk_oodle compile failed: $LASTEXITCODE" }

& $clang @cFlags -c (Join-Path $repoRoot "tools\tests\ooz\ooz_test.c") -o (Join-Path $outDir "ooz_test.o")
if ($LASTEXITCODE -ne 0) { throw "ooz_test compile failed: $LASTEXITCODE" }

$out = Join-Path $outDir "ooz_test"
& $clangpp @common (Join-Path $outDir "ooz_test.o") (Join-Path $outDir "kraken_port.o") (Join-Path $outDir "pk_oodle.o") -o $out
if ($LASTEXITCODE -ne 0) { throw "ooz link failed: $LASTEXITCODE" }

& $nm $out | Select-String -Pattern "pk_oodle_decompress" | ForEach-Object { $_.Line }
Write-Host "Built $out"