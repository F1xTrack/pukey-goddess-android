$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path
$outDir = Join-Path $root "build\host-drink"
if (Test-Path $outDir) { Remove-Item -Recurse -Force $outDir }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

# Locate MSVC
$vcvars = $null
$installer = ${env:ProgramFiles(x86)}
if ($installer) {
    $vswhere = Join-Path $installer "Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path -LiteralPath $vswhere) {
        $installPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
        if ($installPath) {
            $candidate = Join-Path $installPath "VC\Auxiliary\Build\vcvars64.bat"
            if (Test-Path -LiteralPath $candidate) { $vcvars = $candidate }
        }
    }
}
foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
    if (-not $base) { continue }
    foreach ($year in @("2022", "2019")) {
        foreach ($edition in @("BuildTools", "Community", "Professional", "Enterprise")) {
            $candidate = Join-Path $base "Microsoft Visual Studio\$year\$edition\VC\Auxiliary\Build\vcvars64.bat"
            if (-not $vcvars -and (Test-Path -LiteralPath $candidate)) { $vcvars = $candidate }
        }
    }
}
if (-not $vcvars) { throw "vcvars64.bat not found" }

$cpp = Join-Path $root "app\src\main\cpp"
$coreDir = Join-Path $cpp "engine\core"
$includeCpp = $cpp
$includeEngine = Join-Path $cpp "engine\include"
$includePlatform = Join-Path $cpp "platform"
$oozDir = Join-Path $cpp "third_party\ooz"
$stbDir = Join-Path $cpp "third_party\stb"
$testDir = $scriptDir

$cSources = @(
    (Join-Path $testDir "host_file.c"),
    (Join-Path $testDir "host_stubs.c"),
    (Join-Path $testDir "drink_test.c"),
    (Join-Path $coreDir "pk_glass.c"),
    (Join-Path $coreDir "pk_iostore.c"),
    (Join-Path $coreDir "pk_zen.c"),
    (Join-Path $coreDir "pk_uprops.c"),
    (Join-Path $coreDir "pk_smesh.c"),
    (Join-Path $coreDir "pk_bpclass.c"),
    (Join-Path $coreDir "pk_trick.c")
)
$cxxSources = @(
    (Join-Path $oozDir "pk_oodle.cpp"),
    (Join-Path $oozDir "kraken_port.cpp")
)

$includeArgs = "/I`"$includeCpp`" /I`"$includeEngine`" /I`"$coreDir`" /I`"$includePlatform`" /I`"$oozDir`" /I`"$stbDir`" /I`"$testDir`""

# Compile C
$objs = @()
foreach ($src in $cSources) {
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ((Split-Path -Leaf $src) + ".obj")
    $cmd = "call `"$vcvars`" >nul && cl /nologo /std:c11 /W3 /Gy /TC $includeArgs /c `"$src`" /Fo`"$obj`""
    & cmd.exe /d /s /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "C compile failed: $src (exit $LASTEXITCODE)" }
    $objs += $obj
    Write-Host "OK $src"
}

# Compile C++ with NDK clang (supports GCC attributes used by ooz)
$sdk = $env:ANDROID_HOME
if (-not $sdk) { $sdk = $env:ANDROID_SDK_ROOT }
if (-not $sdk -and $env:LOCALAPPDATA) { $sdk = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$clang = if ($sdk) {
    $candidate = Join-Path $sdk "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
    if (Test-Path -LiteralPath $candidate) { $candidate }
}
if (-not $clang) {
    $clang = (Get-Command clang.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
}
if (-not $clang) { throw "clang not found; install Android NDK 29.0.14206865 or put clang.exe on PATH" }
$clangIncludeArgs = ($includeCpp, $includeEngine, $coreDir, $includePlatform, $oozDir, $stbDir, $testDir |
    ForEach-Object { "-I`"$_`"" }) -join " "
foreach ($src in $cxxSources) {
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ((Split-Path -Leaf $src) + ".obj")
    $cmd = "call `"$vcvars`" >nul && `"$clang`" --target=x86_64-pc-windows-msvc -std=c++14 -O2 $clangIncludeArgs -c `"$src`" -o `"$obj`""
    & cmd.exe /d /s /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "C++ compile failed: $src (exit $LASTEXITCODE)" }
    $objs += $obj
    Write-Host "OK $src"
}

# Link
$exe = Join-Path $outDir "drink_test.exe"
$objList = ($objs | ForEach-Object { "`"$_`"" }) -join " "
$cmd = "call `"$vcvars`" >nul && link /nologo /OPT:REF /OPT:ICF $objList /OUT:`"$exe`""
& cmd.exe /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "link failed (exit $LASTEXITCODE)" }

Write-Host "BUILT $exe"
