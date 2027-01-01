$ErrorActionPreference = "Stop"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) { $sdkRoot = $env:ANDROID_SDK_ROOT }
if (-not $sdkRoot) { $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$ndk = Join-Path $sdkRoot "ndk\29.0.14206865"
$bin = Join-Path $ndk "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $bin "clang.exe"
$nm = Join-Path $bin "llvm-nm.exe"
foreach ($tool in @($clang, $nm)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "tool not found: $tool" }
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$engine = Join-Path $cpp "engine"
$src = Join-Path $engine "pk_main.c"
$outDir = Join-Path $root "build\checks\engine-main"
$obj = Join-Path $outDir "pk_main.o"
# Temporary fallback for headers still landing in parallel (G2/G3). Local headers win.
$upstreamInc = Join-Path $outDir "upstream-include"
if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$includes = @(
    $engine,
    (Join-Path $engine "include"),
    (Join-Path $engine "gfx"),
    (Join-Path $engine "core"),
    (Join-Path $engine "audio"),
    (Join-Path $cpp "platform"),
    $cpp
)
if (Test-Path -LiteralPath $upstreamInc) { $includes += $upstreamInc }
$incArgs = @()
foreach ($dir in $includes) { $incArgs += @("-I", $dir) }

& $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c @incArgs $src -o $obj
if ($LASTEXITCODE -ne 0) { throw "compile failed: $src (clang exit $LASTEXITCODE)" }

$bad = & $nm -u $obj | Select-String -CaseSensitive -Pattern '\b(vgl[A-Za-z0-9_]*|sce[A-Z][A-Za-z0-9_]*|Sce[A-Z][A-Za-z0-9_]*)\b'
if ($bad) {
    Write-Host "FAILED pk_main.c (forbidden Vita undefined symbols):"
    $bad | ForEach-Object { $_.Line }
    throw "forbidden symbols found"
}
Write-Host "OK pk_main.c -> $obj (0 vgl*/sce* undefined)"
Write-Host "Compiled pk_main.c into $outDir"
