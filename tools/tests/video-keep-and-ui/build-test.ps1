# Host test suite for "video keep + Android UI/settings":
#  - pk_video.c state machine (pk_video_keep / stale clip switch) on WSL gcc with a fake JNI
#  - pk_settings.c compiled with -D__ANDROID__ (no 960x544 / 720x408)
#  - existing VideoLoopTest and VideoClockTest
#  - existing save-android-readback
#  - NDK clang -fsyntax-only for the changed C files, javac --release 17 for AndroidVideoPlayer.java
# All temporary files live in build\tmp-test and are removed afterwards. Nothing is written to %TEMP%.
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path
$cpp = Join-Path $root "app\src\main\cpp"
$tmpTest = Join-Path $root "build\tmp-test"
$out = Join-Path $tmpTest "video-keep-and-ui"

if (-not (Test-Path -LiteralPath (Join-Path $cpp "CMakeLists.txt"))) { throw "repo root not found from $scriptDir" }
if (Test-Path -LiteralPath $out) { Remove-Item -Recurse -Force -LiteralPath $out }
New-Item -ItemType Directory -Force -Path $out | Out-Null

$failed = $false
try {
    # ---------------------------------------------------------------- 1) WSL host C tests
    $wslRoot = (wsl -d Ubuntu-24.04 -- wslpath -a -u ($root -replace '\\', '/')).Trim()
    if (-not $wslRoot) { throw "wslpath failed" }
    $runHost = "$wslRoot/tools/tests/video-keep-and-ui/run-host.sh"
    wsl -d Ubuntu-24.04 -- bash $runHost
    if ($LASTEXITCODE -ne 0) { throw "host C tests failed (exit $LASTEXITCODE)" }

    # ---------------------------------------------------------------- 2) source invariants (Android)
    $settings = Get-Content -Raw -LiteralPath (Join-Path $cpp "engine\core\pk_settings.c")
    $androidBlock = [regex]::Match($settings, '(?s)if \(item == PK_SET_RESOLUTION\) \{(.*?)t = b;')
    if (-not $androidBlock.Success) { throw "pk_settings.c: refresh_item(PK_SET_RESOLUTION) block not found" }
    $blk = $androidBlock.Groups[1].Value
    $iIf = $blk.IndexOf("#ifdef __ANDROID__")
    $i1920 = $blk.IndexOf('"1920\xC3\x97" "1080"')
    $iElse = $blk.IndexOf("#else")
    $i960 = $blk.IndexOf('v ? 720 : 960')
    $i720 = $blk.IndexOf('v ? 408 : 544')
    if (-not ($iIf -ge 0 -and $i1920 -gt $iIf -and $iElse -gt $i1920 -and $i960 -gt $iElse -and $i720 -gt $iElse)) {
        throw "pk_settings.c: Android resolution text is not 1920x1080 / Vita 960x544/720x408 not behind #else"
    }
    if ($settings -notmatch '(?s)#ifdef __ANDROID__\s*\n\s*return item == PK_SET_RESOLUTION \|\| item == PK_SET_CURSOR;') {
        throw "pk_settings.c: PK_SET_RESOLUTION/PK_SET_CURSOR is not hidden on Android"
    }
    if ($settings -notmatch '(?s)#ifdef __ANDROID__\s*\n(?:[^\n]*\n)*?\s*\[PK_SET_FRAME_RATE\]\s*=\s*\{ "Row_FrameRate", 0, 0, 3, \{ "SYS_05BTN_SET_081", "SYS_05BTN_SET_082", "SYS_05BTN_SET_083" \}') {
        throw "pk_settings.c: Android PK_SET_FRAME_RATE is not 3 options SET_081/082/083"
    }
    if ($settings -notmatch '(?s)int pk_settings_target_fps\(void\)\s*\{\s*switch \(s_frame_rate_idx\)\s*\{\s*case 0: return 30;\s*case 2: return 120;\s*default: return 60;') {
        throw "pk_settings.c: pk_settings_target_fps is not 0->30 / 1->60 / 2->120"
    }
    if ($settings -notmatch 'u->v\[PK_SET_FRAME_RATE\] = 1;') {
        throw "pk_settings.c: default FrameRate is not 1 (60 FPS)"
    }
    if ($settings -notmatch 'if \(item_hidden\(it\)\) continue;') { throw "pk_settings.c: hidden row still focusable in set_tab" }
    if ($settings -notmatch '(?s)if \(!item_hidden\(i\)\) continue;\s*\n\s*PkWNode \*r = row_node\(m, i\);\s*\n\s*if \(r\) r->vis = 1;') {
        throw "pk_settings.c: hidden row not collapsed in pk_settings_menu_open"
    }
    if ($settings -notmatch 'if \(item_hidden\(i\)\) u->v\[i\] = d\.v\[i\];') {
        throw "pk_settings.c: pk_settings_load does not force the hidden Android item back to its default"
    }
    Write-Host "PASS: pk_settings.c Android invariants (no 960x544/720x408, Resolution+Cursor rows hidden, FrameRate 30/60/120)"

    $uiw = Get-Content -Raw -LiteralPath (Join-Path $cpp "engine\gfx\pk_uiw.c")
    # UI art stays at 2048 (1920x1080 native). T2DArray slices stay at 960 (k=2): at 2048 a
    # 1920x1080 source is k=1 and pk_dxt_reduce re-encodes every DXT block on the CPU
    # (pk_texture.c:659-663) -> 866..2519 ms per array and 7773 ms for the 33 warm screens (v1.3 log).
    if ($uiw -notmatch '(?s)#ifdef __ANDROID__\s*\n\s*#define UIW_TEX_MAX_DIM\s+2048\s*\n\s*#define UIW_ARR_MAX_DIM\s+960\s*\n#else') {
        throw "pk_uiw.c: Android max_dim is not TEX 2048 / ARR 960"
    }
    if ($uiw -notmatch 'pk_texture_load_ex\(g_ios, ip, UIW_TEX_MAX_DIM, 1, &e->tex\)') { throw "pk_uiw.c: get_tex does not use UIW_TEX_MAX_DIM" }
    if ($uiw -notmatch 'pk_texture_load_array\(g_ios, ip, UIW_ARR_MAX_DIM, e->sl, ARR_SLICES\)') { throw "pk_uiw.c: get_arr_slice does not use UIW_ARR_MAX_DIM" }
    Write-Host "PASS: pk_uiw.c Android max_dim TEX 2048 (crisp UI art) / ARR 960 (fast T2DArray preload)"

    $glyphH = Get-Content -Raw -LiteralPath (Join-Path $cpp "engine\include\pk_glyph.h")
    if ($glyphH -notmatch '(?s)#ifdef __ANDROID__\s*\n#define PK_GLYPH_ATLAS\s+2048') { throw "pk_glyph.h: Android atlas is not 2048" }
    $glyphC = Get-Content -Raw -LiteralPath (Join-Path $cpp "engine\core\pk_glyph.c")
    if ($glyphC -notmatch '(?s)#ifdef __ANDROID__\s*\n\s*static const int k\[\] = \{ 32, 38, 45, 54, 64, 76, 91, 108, 128, 152, 181, 215, 256, 304, 362, 431, 512 \};') {
        throw "pk_glyph.c: Android raster buckets not extended to 128 px"
    }
    $uiC = Get-Content -Raw -LiteralPath (Join-Path $cpp "engine\gfx\pk_ui.c")
    if ($uiC -notmatch '(?s)int exact = draw && px4 == \(int\)\(px \* 4\.0f \+ 0\.5f\);\s*\n\s*int snap = exact && !g_has_persp;') {
        throw "pk_ui.c: glyph pixel-snap does not cover skewed (subtitle) text"
    }
    Write-Host "PASS: glyph atlas/buckets + subtitle pixel-snap invariants"

    # ---------------------------------------------------------------- 3) VideoLoopTest (existing)
    & (Join-Path $root "tools\tests\video-loop\build-test.ps1")
    if ($LASTEXITCODE -ne 0) { throw "VideoLoopTest failed (exit $LASTEXITCODE)" }

    # ---------------------------------------------------------------- 4) VideoClockTest (existing, tmpdir inside build\tmp-test)
    $javac = if ($env:JAVA_HOME) {
        Join-Path $env:JAVA_HOME "bin\javac.exe"
    } else {
        (Get-Command javac.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
    }
    if (-not $javac -or -not (Test-Path -LiteralPath $javac -PathType Leaf)) {
        throw "javac not found; set JAVA_HOME to a JDK 17+ or put javac.exe on PATH"
    }
    $java = Join-Path (Split-Path -Parent $javac) "java.exe"

    $clockClasses = Join-Path $out "clock-classes"
    $clockTmp = Join-Path $out "clock-tmp"
    New-Item -ItemType Directory -Force -Path $clockClasses, $clockTmp | Out-Null
    & $javac --release 17 -d $clockClasses `
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\VideoClock.java") `
        (Join-Path $root "tools\tests\video-clock\com\nativeruntimetest\VideoClockTest.java")
    if ($LASTEXITCODE -ne 0) { throw "VideoClockTest javac failed" }
    & $java "-Djava.io.tmpdir=$clockTmp" -cp $clockClasses com.nativeruntimetest.VideoClockTest
    if ($LASTEXITCODE -ne 0) { throw "VideoClockTest failed" }

    # ---------------------------------------------------------------- 5) AndroidVideoPlayer.java compiles against android-35 jar
    $sdk = $env:ANDROID_HOME
    if (-not $sdk) { $sdk = $env:ANDROID_SDK_ROOT }
    if (-not $sdk) { $sdk = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
    $androidJar = Join-Path $sdk "platforms\android-35\android.jar"
    if (-not (Test-Path -LiteralPath $androidJar)) { throw "android-35/android.jar not found: $androidJar" }
    $jcOut = Join-Path $out "javac-classes"
    New-Item -ItemType Directory -Force -Path $jcOut | Out-Null
    & $javac --release 17 -cp $androidJar -d $jcOut -Xlint:all `
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\AndroidVideoPlayer.java") `
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\VideoClock.java") `
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\VideoLoopGate.java")
    if ($LASTEXITCODE -ne 0) { throw "AndroidVideoPlayer.java javac failed" }
    Write-Host "PASS: AndroidVideoPlayer.java compiles against android-35 (release 17)"

    # ---------------------------------------------------------------- 6) NDK clang syntax check for changed C files
    $clang = Join-Path $sdk "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
    if (-not (Test-Path -LiteralPath $clang)) { throw "NDK clang not found: $clang" }
    $ndkInc = @(
        "-I$cpp",
        "-I$cpp\platform",
        "-I$cpp\engine",
        "-I$cpp\engine\include",
        "-I$cpp\engine\core",
        "-I$cpp\engine\gfx",
        "-I$cpp\engine\audio",
        "-I$cpp\third_party\ooz",
        "-I$cpp\third_party\binkaudio",
        "-I$cpp\third_party\stb"
    )
    $ndkSrc = @(
        (Join-Path $cpp "engine\gfx\pk_video.c"),
        (Join-Path $cpp "engine\core\pk_settings.c"),
        (Join-Path $cpp "engine\gfx\pk_ui.c"),
        (Join-Path $cpp "engine\gfx\pk_uiw.c"),
        (Join-Path $cpp "engine\core\pk_glyph.c"),
        (Join-Path $cpp "engine\pk_main.c"),
        (Join-Path $cpp "engine\android_engine_jni.c")
    )
    foreach ($src in $ndkSrc) {
        & $clang --target=aarch64-linux-android26 -std=gnu11 -Wall -Wextra @ndkInc -fsyntax-only $src
        if ($LASTEXITCODE -ne 0) { throw "NDK syntax check failed: $src" }
    }
    Write-Host "PASS: NDK clang -fsyntax-only (-Wall -Wextra) on pk_video.c pk_settings.c pk_ui.c pk_uiw.c pk_glyph.c pk_main.c android_engine_jni.c"

    # ---------------------------------------------------------------- 7) save-android-readback (existing)
    # Redirect BOTH the Windows TEMP used by its NDK step and the WSL TMPDIR used by run-host.sh
    # into build\tmp-test so nothing lands in %TEMP% or /tmp.
    $saveOut = Join-Path $out "save-tmp"
    New-Item -ItemType Directory -Force -Path $saveOut | Out-Null
    $oldTemp = $env:TEMP
    $oldTmp = $env:TMP
    $oldWslEnv = $env:WSLENV
    $oldWslTmp = $env:TMPDIR
    try {
        $env:TEMP = $saveOut
        $env:TMP = $saveOut
        $env:TMPDIR = $saveOut
        if ($env:WSLENV) { $env:WSLENV = "$($env:WSLENV):TMPDIR/p" } else { $env:WSLENV = "TMPDIR/p" }
        $saveHost = Join-Path $saveOut "save-host"
        New-Item -ItemType Directory -Force -Path $saveHost | Out-Null
        & (Join-Path $root "tools\tests\save-android-readback\build-test.ps1")
        $saveRc = $LASTEXITCODE
    } finally {
        $env:TEMP = $oldTemp
        $env:TMP = $oldTmp
        $env:WSLENV = $oldWslEnv
        $env:TMPDIR = $oldWslTmp
    }
    if ($saveRc -ne 0) { throw "save-android-readback failed (exit $saveRc)" }

    Write-Host "VIDEO_KEEP_AND_UI_OK"
} catch {
    $failed = $true
    Write-Host "FAILED: $_"
    throw
} finally {
    if (Test-Path -LiteralPath $out) { Remove-Item -Recurse -Force -LiteralPath $out }
    if ((Test-Path -LiteralPath $tmpTest) -and -not (Get-ChildItem -LiteralPath $tmpTest -Force)) {
        Remove-Item -Force -LiteralPath $tmpTest
    }
}
if ($failed) { exit 1 }
