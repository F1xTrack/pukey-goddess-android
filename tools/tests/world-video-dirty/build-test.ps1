param(
    [string]$BaseRoot = ""
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$ovRoot = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

if (-not $BaseRoot) {
    $p = $scriptDir
    for ($i = 0; $i -lt 12 -and $p; $i++) {
        if (Test-Path -LiteralPath (Join-Path $p "app\src\main\cpp\CMakeLists.txt")) { $BaseRoot = $p; break }
        $parent = Split-Path -Parent $p
        if (-not $parent -or $parent -eq $p) { break }
        $p = $parent
    }
}
if (-not $BaseRoot) { throw "repo root not found" }

# Locate MSVC
$vcvars = $null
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

$outDir = Join-Path $BaseRoot "build\tmp-test\world-video-dirty"
if (Test-Path -LiteralPath $outDir) { Remove-Item -Recurse -Force -LiteralPath $outDir }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$dirtyC = Join-Path $ovRoot "app\src\main\cpp\engine\core\pk_dirty.c"
$incDir = Join-Path $ovRoot "app\src\main\cpp\engine\include"
$testC = Join-Path $scriptDir "world_video_dirty_test.c"
$exe = Join-Path $outDir "world_video_dirty_test.exe"
$includeArgs = "/I`"$incDir`" /I`"$scriptDir`""
$objs = @()
foreach ($src in @($dirtyC, $testC)) {
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ((Split-Path -Leaf $src) + ".obj")
    $cmd = "call `"$vcvars`" >nul && cl /nologo /std:c11 /W3 /TC $includeArgs /c `"$src`" /Fo`"$obj`""
    & cmd.exe /d /s /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $src (exit $LASTEXITCODE)" }
    $objs += $obj
}
$objList = $objs -join " "
$cmd = "call `"$vcvars`" >nul && link /nologo /OPT:REF /OPT:ICF $objList /OUT:`"$exe`""
& cmd.exe /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "link failed (exit $LASTEXITCODE)" }

$rc = 1
try {
    & $exe $ovRoot
    $rc = $LASTEXITCODE
} finally {
    if (Test-Path -LiteralPath $outDir) { Remove-Item -Recurse -Force -LiteralPath $outDir }
    $tmpTest = Join-Path $BaseRoot "build\tmp-test"
    if ((Test-Path -LiteralPath $tmpTest) -and -not (Get-ChildItem -LiteralPath $tmpTest -Force)) {
        Remove-Item -Force -LiteralPath $tmpTest
    }
}
exit $rc
