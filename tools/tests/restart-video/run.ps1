#requires -Version 7.4
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
Push-Location "$PSScriptRoot/../../.."
$oldTemp, $oldTmp = $env:TEMP, $env:TMP
try {
    $out = 'build/work/restart-video'
    New-Item -Force -ItemType Directory $out | Out-Null
    $env:TEMP = $env:TMP = (Resolve-Path $out).Path
    $sdk = "$env:LOCALAPPDATA/Android/Sdk"
    $jar = "$sdk/platforms/android-35/android.jar"
    $clang = "$sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    $engine = 'app/src/main/cpp/engine'
    & $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror `
        "-I$engine/include" -c "$engine/gfx/pk_video.c" -o "$out/pk_video.o"
    $hostTests = @'
export TMPDIR="$PWD/build/work/restart-video"
for test in video-keep-and-ui/video_keep_test restart-video/restart; do
    gcc -std=c11 -Wall -Wextra -Werror -Itools/tests/video-keep-and-ui/fake_include \
        -Iapp/src/main/cpp/engine/{include,gfx} "tools/tests/$test.c" \
        app/src/main/cpp/engine/gfx/pk_video.c -o "$TMPDIR/${test##*/}"
    "$TMPDIR/${test##*/}"
done
'@
    wsl -d Ubuntu-24.04 --exec bash -ec $hostTests.Replace("`r", "")
    $pkg = 'com/nativeruntimetest'
    $src = "app/src/main/java/$pkg"
    $tests = 'tools/tests/restart-video'
    javac --release 17 -cp $jar -d $out "$src/AndroidVideoPlayer.java" `
        "$src/VideoClock.java" "$src/VideoLoopGate.java" `
        "tools/tests/video-clock/$pkg/VideoClockTest.java" "tools/tests/video-loop/$pkg/VideoLoopTest.java"
    javac --release 17 -cp "$out;$jar" -d $out "$tests/MediaExtractor.java" `
        "$tests/MediaCodec.java" "$tests/RestartTest.java"
    foreach ($test in 'VideoClockTest','VideoLoopTest','RestartTest') {
        java -ea "-Djava.io.tmpdir=$env:TEMP" -cp "$out;$jar" "com.nativeruntimetest.$test"
    }
} finally {
    $env:TEMP, $env:TMP = $oldTemp, $oldTmp
    Pop-Location
}
