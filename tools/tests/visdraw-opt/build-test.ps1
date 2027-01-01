param(
    [string]$DataDir = ""
)
$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path

# repo root = first parent that has app/src/main/cpp/engine/gfx/pk_visdraw.c
$root = $null
$p = $scriptDir
for ($i = 0; $i -lt 8 -and $p; $i++) {
    if (Test-Path -LiteralPath (Join-Path $p "app\src\main\cpp\engine\gfx\pk_visdraw.c")) { $root = $p; break }
    $parent = Split-Path -Parent $p
    if (-not $parent -or $parent -eq $p) { break }
    $p = $parent
}
if (-not $root) { throw "repo root not found" }

# real vis data (read-only) if present
if (-not $DataDir) {
    $cand = Join-Path $root "build\local-pukey-data"
    if (Test-Path -LiteralPath (Join-Path $cand "vis.bin")) { $DataDir = $cand }
}

$vcvars = $null
foreach ($base in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
    if (-not $base) { continue }
    foreach ($year in @("2022", "2019")) {
        foreach ($edition in @("BuildTools", "Community", "Professional", "Enterprise")) {
            $cand2 = Join-Path $base "Microsoft Visual Studio\$year\$edition\VC\Auxiliary\Build\vcvars64.bat"
            if (-not $vcvars -and (Test-Path -LiteralPath $cand2)) { $vcvars = $cand2 }
        }
    }
}
if (-not $vcvars) { throw "vcvars64.bat not found" }

$outDir = Join-Path $root "build\tmp-test\visdraw-opt"
if (Test-Path -LiteralPath $outDir) { Remove-Item -Recurse -Force -LiteralPath $outDir }
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$cpp = Join-Path $root "app\src\main\cpp"
$gfx = Join-Path $cpp "engine\gfx"
$core = Join-Path $cpp "engine\core"
$inc = Join-Path $cpp "engine\include"
$plat = Join-Path $cpp "platform"

$sources = @(
    (Join-Path $scriptDir "host_file.c"),
    (Join-Path $scriptDir "host_gl.c"),
    (Join-Path $scriptDir "visdraw_host_test.c"),
    (Join-Path $core "pk_vis.c"),
    (Join-Path $gfx "pk_visdraw.c")
)
# testDir first: stub GLES3/gl3.h and pk_log.h
$includeArgs = "/I`"$scriptDir`" /I`"$inc`" /I`"$gfx`" /I`"$core`" /I`"$plat`""
$objs = @()
foreach ($src in $sources) {
    if (-not (Test-Path -LiteralPath $src)) { throw "missing source: $src" }
    $obj = Join-Path $outDir ((Split-Path -Leaf $src) + ".obj")
    $cmd = "call `"$vcvars`" >nul && cl /nologo /std:c11 /W3 /TC $includeArgs /c `"$src`" /Fo`"$obj`""
    & cmd.exe /d /s /c $cmd
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $src (exit $LASTEXITCODE)" }
    $objs += $obj
}
$exe = Join-Path $outDir "visdraw_host_test.exe"
$objList = $objs -join " "
$cmd = "call `"$vcvars`" >nul && link /nologo /OPT:REF /OPT:ICF $objList /OUT:`"$exe`""
& cmd.exe /d /s /c $cmd
if ($LASTEXITCODE -ne 0) { throw "link failed (exit $LASTEXITCODE)" }

$rc = 1
try {
    if ($DataDir) { & $exe $root $outDir $DataDir } else { & $exe $root $outDir }
    $rc = $LASTEXITCODE
} finally {
    if (Test-Path -LiteralPath $outDir) { Remove-Item -Recurse -Force -LiteralPath $outDir }
    $tmpTest = Join-Path $root "build\tmp-test"
    if ((Test-Path -LiteralPath $tmpTest) -and -not (Get-ChildItem -LiteralPath $tmpTest -Force)) {
        Remove-Item -Force -LiteralPath $tmpTest
    }
}
exit $rc
