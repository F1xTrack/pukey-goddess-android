param(
    [string]$WslDistro = "Ubuntu-24.04"
)
$ErrorActionPreference = "Stop"

function To-WslPath([string]$p) {
    $full = [System.IO.Path]::GetFullPath($p)
    $drive = $full.Substring(0, 1).ToLower()
    return "/mnt/$drive" + ($full.Substring(2) -replace '\\', '/')
}

$scriptDir = $PSScriptRoot
$root = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

# Wiring check: pk_main.c must call the tested predicate (pk_ui_walk.h) from
# ui_free_walk_now() and keep publishing PK_UICTX_WALK from ui_context_now().
$mainSrc = Get-Content -Raw -LiteralPath (Join-Path $root "app\src\main\cpp\engine\pk_main.c")
if ($mainSrc -notmatch '(?s)static int ui_free_walk_now\(const PkChobi \*c\)\s*\{.*?pk_ui_walk_allowed\(&s\);') {
    throw "pk_main.c: ui_free_walk_now does not call pk_ui_walk_allowed(&s)"
}
if ($mainSrc -notmatch '(?s)int walk = ui_free_walk_now\(c\);\s*\n\s*if \(walk\) m \|= PK_UICTX_WALK;') {
    throw "pk_main.c: ui_context_now does not publish PK_UICTX_WALK from ui_free_walk_now"
}
Write-Host "PASS: pk_main.c ui_free_walk_now -> pk_ui_walk_allowed -> PK_UICTX_WALK wiring"

# Clean smart-overlay context: only tap-backed buttons remain.
#  - ui_context_now must not publish CONFIRM / STATUS / LR / DIALOG / SKIP (direct tap works);
#  - BACK only for trophy list, credits and trick/challenge list; HOLD_SCROLL only credits/trophy;
#  - WALK branch publishes WALK (+MENU), TABLE branch publishes TABLE (+MENU).
$uiCtx = [regex]::Match($mainSrc, '(?s)static uint32_t ui_context_now\(void\)\s*\{.*?\n\}')
if (-not $uiCtx.Success) { throw "pk_main.c: ui_context_now not found" }
$uiCtxBody = $uiCtx.Value
foreach ($bit in @('PK_UICTX_CONFIRM', 'PK_UICTX_STATUS', 'PK_UICTX_LR', 'PK_UICTX_DIALOG', 'PK_UICTX_SKIP')) {
    if ($uiCtxBody -match $bit) { throw "pk_main.c: ui_context_now still publishes $bit (duplicate touch button)" }
}
if ($uiCtxBody -notmatch 'pk_trophyui_is_open\(\)\)\s*return PK_UICTX_BACK \| PK_UICTX_HOLD_SCROLL;') {
    throw "pk_main.c: trophy list must publish BACK|HOLD_SCROLL"
}
if ($uiCtxBody -notmatch 'cred_open\)\s*m \|= PK_UICTX_BACK \| PK_UICTX_HOLD_SCROLL;') {
    throw "pk_main.c: credits must publish BACK|HOLD_SCROLL"
}
if ($uiCtxBody -notmatch 'if \(gmenu\.tl_open\)\s*m \|= PK_UICTX_BACK;') {
    throw "pk_main.c: trick/challenge list must publish BACK"
}
if ($uiCtxBody -notmatch 'if \(walk\)\s*m \|= PK_UICTX_WALK;' -or $uiCtxBody -notmatch 'if \(g_sw\.main_game\)\s*m \|= PK_UICTX_TABLE;') {
    throw "pk_main.c: WALK/TABLE flags missing"
}
Write-Host "PASS: pk_main.c ui_context_now publishes no duplicate buttons (WALK/TABLE/TITLE/MENU/BACK-trophy-credits-tl/HOLD_SCROLL)"

# JNI / lifecycle wiring: target FPS + quit requested (reset on init, persisted settings on quit).
if ($mainSrc -notmatch '(?s)int pk_engine_get_target_fps\(void\)\s*\{\s*return pk_settings_target_fps\(\);') {
    throw "pk_main.c: pk_engine_get_target_fps does not call pk_settings_target_fps()"
}
if ($mainSrc -notmatch '(?s)int pk_engine_is_quit_requested\(void\)\s*\{\s*return atomic_load\(&g_quit_requested\);\s*\}') {
    throw "pk_main.c: pk_engine_is_quit_requested does not read g_quit_requested"
}
if ($mainSrc -notmatch '(?s)int pk_android_init\(int fb_w, int fb_h\)\s*\{\s*int expected = SESSION_IDLE;\s*if \(!atomic_compare_exchange_strong\(&g_session, &expected, SESSION_STARTING\)\) \{.*?atomic_store\(&g_quit_requested, 0\);') {
    throw "pk_main.c: pk_android_init does not reset g_quit_requested after acquiring the session"
}
if ($mainSrc -notmatch 'static void quit_now\(void\)') { throw "pk_main.c: quit_now helper missing" }
$quitBody = [regex]::Match($mainSrc, '(?s)static void quit_now\(void\)\s*\{.*?\n\}').Value
if ($quitBody -notmatch 'pk_settings_save\(&g_user, PK_SETTINGS_FILE\)' -or $quitBody -notmatch 'atomic_store\(&g_quit_requested, 1\)') {
    throw "pk_main.c: quit_now must persist settings.ini before requesting quit"
}
# swipe camera gain: look_dx/look_dy already in degrees from Java; must not be multiplied by 0.12 again.
if ($mainSrc -match 'look_dx \* gain') { throw "pk_main.c: swipe camera still applies extra gain to look_dx" }
if ($mainSrc -notmatch '(?s)float sens = \(float\)g_user\.v\[PK_SET_LOOK_SENS\] / 5\.0f;\s*\n\s*g_sw\.pl\.yaw \+= look_dx \* sens;\s*\n\s*g_sw\.pl\.pitch \+= \(g_user\.v\[PK_SET_LOOK_INVERT\] \? look_dy : -look_dy\) \* sens;') {
    throw "pk_main.c: swipe camera formula (linear sensitivity + invert pitch) not found"
}

$hdr = Get-Content -Raw -LiteralPath (Join-Path $root "app\src\main\cpp\engine\pk_engine_android.h")
foreach ($fn in @('int pk_engine_get_target_fps(void);', 'int pk_engine_is_quit_requested(void);')) {
    if ($hdr -notmatch [regex]::Escape($fn)) { throw "pk_engine_android.h: missing $fn" }
}
$jni = Get-Content -Raw -LiteralPath (Join-Path $root "app\src\main\cpp\engine\android_engine_jni.c")
if ($jni -notmatch 'Java_com_nativeruntimetest_NativeEngine_nativeGetTargetFps') { throw "android_engine_jni.c: nativeGetTargetFps missing" }
if ($jni -notmatch 'Java_com_nativeruntimetest_NativeEngine_nativeIsQuitRequested') { throw "android_engine_jni.c: nativeIsQuitRequested missing" }
Write-Host "PASS: JNI target FPS + quit requested wiring, settings save on quit, swipe camera sensitivity formula"

$work = Join-Path $root "build\tmp-test\mobile-controls-native"
if (Test-Path -LiteralPath $work) { Remove-Item -Recurse -Force -LiteralPath $work }
New-Item -ItemType Directory -Force -Path $work | Out-Null
$wslRoot = To-WslPath $root
$wslWork = To-WslPath $work
$testWsl = "$wslRoot/tools/tests/mobile-controls-native/mobile_controls_native_test.c"
$setTestWsl = "$wslRoot/tools/tests/video-keep-and-ui/settings_android_test.c"
$cmd = "gcc -std=c11 -Wall -Wextra -Werror -pthread " +
       "-I'$wslRoot/app/src/main/cpp' -I'$wslRoot/app/src/main/cpp/platform' -I'$wslRoot/app/src/main/cpp/engine/include' " +
       "'$wslRoot/app/src/main/cpp/platform/android_platform.c' '$wslRoot/app/src/main/cpp/engine/core/pk_player.c' '$testWsl' " +
       "-o '$wslWork/test' -lm && '$wslWork/test' && " +
       "gcc -D_GNU_SOURCE -D__ANDROID__ -std=c11 -Wall -Wextra -Werror -Wno-format-truncation " +
       "-I'$wslRoot/app/src/main/cpp' -I'$wslRoot/app/src/main/cpp/platform' -I'$wslRoot/app/src/main/cpp/engine/include' -I'$wslRoot/app/src/main/cpp/engine/core' " +
       "'$setTestWsl' '$wslRoot/app/src/main/cpp/engine/core/pk_settings.c' " +
       "-ffunction-sections -fdata-sections -Wl,--gc-sections -o '$wslWork/settings_test' && '$wslWork/settings_test'"
try {
    wsl -d $WslDistro -- sh -c $cmd
    $code = $LASTEXITCODE
} finally {
    if (Test-Path -LiteralPath $work) { Remove-Item -Recurse -Force -LiteralPath $work }
    $parent = Split-Path -Parent $work
    if ((Test-Path -LiteralPath $parent) -and -not (Get-ChildItem -LiteralPath $parent -Force)) {
        Remove-Item -Force -LiteralPath $parent
    }
}
exit $code
