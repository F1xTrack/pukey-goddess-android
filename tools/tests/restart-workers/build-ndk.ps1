param(
    [string]$Ndk = (Join-Path $env:LOCALAPPDATA 'Android/Sdk/ndk/29.0.14206865')
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../../..')).Path
$bin = Join-Path $Ndk 'toolchains/llvm/prebuilt/windows-x86_64/bin'
$clang = Join-Path $bin 'clang.exe'
$readelf = Join-Path $bin 'llvm-readelf.exe'
$out = Join-Path $root 'build/work/restart-workers'
$null = New-Item -ItemType Directory -Force -Path $out
$previousTemp = $env:TEMP
$previousTmp = $env:TMP
try {
    $env:TEMP = $env:TMP = $out
    $src = Join-Path $root 'app/src/main/cpp'
    $includes = foreach ($dir in 'platform', 'engine/include', 'engine/gfx', 'engine/audio',
                                  'engine/core', 'third_party/binkaudio') {
        '-I'
        Join-Path $src $dir
    }
    foreach ($unit in 'gfx/pk_watch', 'gfx/pk_saver', 'audio/pk_audio') {
        $object = Join-Path $out "$(Split-Path -Leaf $unit).o"
        & $clang '--target=aarch64-linux-android26' '-std=gnu11' '-Wall' '-Wextra' '-Werror' `
            @includes '-c' (Join-Path $src "engine/$unit.c") '-o' $object
        if ($LASTEXITCODE -ne 0) { throw "compile failed: $unit" }
        $header = & $readelf '-h' $object
        if ($LASTEXITCODE -ne 0 -or -not ($header -match 'Machine:\s+AArch64')) {
            throw "expected AArch64: $object"
        }
        Write-Output "NDK AArch64 API 26: $unit.o"
    }
} finally {
    $env:TEMP = $previousTemp
    $env:TMP = $previousTmp
}
