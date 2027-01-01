$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../../..')).Path
$out = New-Item -ItemType Directory -Force (Join-Path $root 'build/work/video-pak-range')
$env:TEMP = $env:TMP = $out.FullName
$sdk = Join-Path $env:LOCALAPPDATA 'Android/Sdk'
$engine = Join-Path $root 'app/src/main/cpp/engine'
$javaSrc = Join-Path $root 'app/src/main/java/com/nativeruntimetest'
$androidJar = Join-Path $sdk 'platforms/android-35/android.jar'
$javac = Join-Path $env:JAVA_HOME 'bin/javac.exe'
$java = Join-Path $env:JAVA_HOME 'bin/java.exe'
$clang = Join-Path $sdk 'ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe'

function Run($exe, $arguments) {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { throw "$exe failed ($LASTEXITCODE)" }
}

$pak = Join-Path $out 'v11.pak'
New-Item -ItemType File -Force -Path $pak | Out-Null
try {
    # DrvFS-backed NTFS files are not sparse by default; don't allocate over 4 GiB.
    Run fsutil.exe @('sparse', 'setflag', $pak)
    $wslRoot = (wsl -d Ubuntu-24.04 -- wslpath -a -u ($root -replace '\\', '/')).Trim()
    if ($LASTEXITCODE -ne 0 -or -not $wslRoot) { throw 'wslpath failed' }
    Run wsl @('-d', 'Ubuntu-24.04', '--', 'bash', "$wslRoot/tools/tests/video-pak-range/run-host.sh")
} finally {
    if (Test-Path -LiteralPath $pak) { Remove-Item -LiteralPath $pak }
}

foreach ($file in @('core/pk_pak.c', 'gfx/pk_video.c')) {
    $obj = Join-Path $out ([IO.Path]::GetFileNameWithoutExtension($file) + '.o')
    Run $clang @('--target=aarch64-linux-android26', '-std=c11', '-Wall', '-Wextra', '-Werror',
        "-I$engine/include", "-I$engine/core", "-I$engine/gfx", '-c', (Join-Path $engine $file), '-o', $obj)
}
Write-Host 'PASS: NDK ARM64 API 26 pk_pak.c + pk_video.c'

$classes = New-Item -ItemType Directory -Force (Join-Path $out 'classes')
$mockClasses = New-Item -ItemType Directory -Force (Join-Path $out 'mock-classes')
Run $javac @('--release', '17', '-encoding', 'UTF-8', '-cp', $androidJar, '-d', $classes.FullName,
    (Join-Path $javaSrc 'AndroidVideoPlayer.java'), (Join-Path $javaSrc 'VideoClock.java'),
    (Join-Path $javaSrc 'VideoLoopGate.java'))
Write-Host 'PASS: javac --release 17 Android SDK 35'
Run $javac @('--release', '17', '-cp', "$classes;$androidJar", '-d', $mockClasses.FullName,
    (Join-Path $PSScriptRoot 'VideoSourceTest.java'),
    (Join-Path $PSScriptRoot 'fake-java/android/media/MediaExtractor.java'))
Run $java @('-cp', "$mockClasses;$classes;$androidJar", 'com.nativeruntimetest.VideoSourceTest',
    (Join-Path $out 'java-range.bin'))
