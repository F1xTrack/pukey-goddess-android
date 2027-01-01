param(
    [string]$RepoRoot = '',
    [string]$OutDir = ''
)

$ErrorActionPreference = 'Stop'

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $RepoRoot) {
    $RepoRoot = (Resolve-Path (Join-Path $scriptDir '..\..\..')).Path
}
$prod = $RepoRoot
if (-not (Test-Path -LiteralPath (Join-Path $prod 'app\src\main\cpp\platform\android_audio.c'))) {
    throw "production audio sources not found under $RepoRoot"
}
$tests = $scriptDir
if (-not (Test-Path -LiteralPath (Join-Path $tests 'audio_reconnect_test.c'))) {
    throw "audio_reconnect_test.c not found next to run-host-test.ps1"
}
if (-not $OutDir) { $OutDir = Join-Path $env:TEMP 'opencode\audio-reconnect-test' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$pf86 = ${env:ProgramFiles(x86)}
if (-not $pf86) { $pf86 = $env:ProgramFiles }
$vs = if ($env:VS110COMNTOOLS) {
    Split-Path -Parent (Split-Path -Parent $env:VS110COMNTOOLS.TrimEnd('\'))
} else {
    Join-Path $pf86 'Microsoft Visual Studio 11.0'
}
$k = Join-Path $pf86 'Windows Kits\10'
$v = '10.0.26100.0'
$cl = Join-Path $vs 'VC\bin\cl.exe'
if (-not (Test-Path $cl)) { throw "cl.exe not found: $cl" }

$env:INCLUDE = "$vs\VC\include;$k\Include\$v\ucrt;$k\Include\$v\shared;$k\Include\$v\um"
$env:LIB = "$vs\VC\lib;$k\Lib\$v\ucrt\x86;$k\Lib\$v\um\x86"
$env:PATH = "$vs\Common7\IDE;$vs\VC\bin;$env:PATH"

$sources = @(
    (Join-Path $prod 'app\src\main\cpp\platform\android_audio.c'),
    (Join-Path $prod 'app\src\main\cpp\engine\audio\pk_audio.c'),
    (Join-Path $tests 'host_pthread.c'),
    (Join-Path $tests 'fake_platform.c'),
    (Join-Path $tests 'fake_ueba.c'),
    (Join-Path $tests 'fake_voicefx.c'),
    (Join-Path $tests 'fake_aaudio.c'),
    (Join-Path $tests 'audio_reconnect_test.c')
)

$includes = @(
    '/I', (Join-Path $tests 'host_include'),
    '/I', (Join-Path $tests 'host_aaudio'),
    '/I', (Join-Path $prod 'app\src\main\cpp\platform'),
    '/I', (Join-Path $RepoRoot 'app\src\main\cpp\platform'),
    '/I', (Join-Path $RepoRoot 'app\src\main\cpp\engine\audio'),
    '/I', (Join-Path $RepoRoot 'app\src\main\cpp\engine\include'),
    '/I', (Join-Path $RepoRoot 'app\src\main\cpp\third_party\binkaudio')
)

$exe = Join-Path $OutDir 'audio_reconnect_test.exe'
$clArgs = @('/nologo', '/TP', '/MT', '/W3', '/D_CRT_SECURE_NO_WARNINGS',
            '/FI', 'host_compat.h', "/Fe$exe") + $includes + $sources
Push-Location -LiteralPath $OutDir
try {
    & $cl @clArgs
    $compileCode = $LASTEXITCODE
} finally {
    Pop-Location
}
if ($compileCode -ne 0) { throw "compile failed: $compileCode" }
if (-not (Test-Path -LiteralPath $exe)) { throw "exe missing: $exe" }
& $exe
$code = $LASTEXITCODE
Write-Host "HOST_TEST_EXIT=$code"
exit $code
