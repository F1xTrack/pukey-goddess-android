$ErrorActionPreference = "Stop"

$ndkRoot = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$clang = Join-Path $ndkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) { throw "clang not found: $clang" }

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$src = Join-Path $root "app\src\main\cpp\third_party\binkaudio\pk_binka.c"
$test = Join-Path $PSScriptRoot "binkaudio_test.c"
$outDir = Join-Path $root "build\checks\binkaudio"
$out = Join-Path $outDir "binkaudio_test"

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
if (-not (Test-Path -LiteralPath $test)) { throw "missing test: $test" }

$include = Join-Path $root "app\src\main\cpp\third_party\binkaudio"

$pkObj = Join-Path $outDir "pk_binka.o"
$testObj = Join-Path $outDir "binkaudio_test.o"

& $clang --target=aarch64-linux-android26 -std=c11 -O0 -g -Wall -Wextra `
    -I $include -c $src -o $pkObj
if ($LASTEXITCODE -ne 0) { throw "pk_binka compile failed with exit code $LASTEXITCODE" }

& $clang --target=aarch64-linux-android26 -std=c11 -O0 -g -Wall -Wextra -Werror `
    -I $include -c $test -o $testObj
if ($LASTEXITCODE -ne 0) { throw "binkaudio_test compile failed with exit code $LASTEXITCODE" }

& $clang --target=aarch64-linux-android26 -O0 -g $pkObj $testObj -o $out -lm
if ($LASTEXITCODE -ne 0) { throw "link failed with exit code $LASTEXITCODE" }
Write-Host "Built $out"