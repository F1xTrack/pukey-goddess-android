$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../..").Path
$src = "$root/app/src/main/java/com/nativeruntimetest"
$work = "$root/build/work/v14-egl-quit"
$out = "$work/classes"
New-Item -ItemType Directory -Force $out | Out-Null

# Source contract for the Android session: one owned game frame per request,
# Quit closes on the owning GL thread, and only a completed frame-thread Quit
# may allow a fresh init. A failed/incomplete shutdown must refuse reuse.
function Assert-LiveQuitContract([string]$ma, [string]$pk, [string]$jni) {
    if ($jni -notmatch '(?s)result = pk_android_init.*?if \(!result\) return JNI_FALSE;\s*publish_target_fps\(result\);' -or
        $jni -notmatch 'if \(pk_android_is_ready\(\) == 0\) \{\s*return;\s*\}\s*pk_android_frame\(\);\s*publish_target_fps\(1\);' -or
        $jni -notmatch 'publish_target_fps\(0\);\s*pk_android_shutdown\(\);' -or
        $jni -match 'pk_android_shutdown\(\);\s*publish_target_fps\(' -or
        $jni -notmatch 'return \(jint\)atomic_load_explicit\(&g_target_fps') {
        throw 'UI must read a published session FPS, not mutable engine settings'
    }
    if ($ma -notmatch '(?s)if \(!presentScheduler\.renderPendingFrame\(NativeEngine::frame\)\) \{\s*return;\s*\}\s*if \(NativeEngine\.isQuitRequested\(\)\) \{\s*if \(quitGate\.close\(currentContextHandle\(\), \(\) -> \{\s*NativeEngine\.shutdown\(\);\s*AndroidVideoPlayer\.releaseSharedGl\(\);.*?runOnUiThread\(MainActivity\.this::handleQuitRequested\)') {
        throw 'Quit must close on the frame thread before posting finish'
    }
    if ($ma -notmatch '(?s)public void onDrawFrame\(GL10 gl\) \{\s*if \(quitGate != null && quitGate\.started\(\)\) \{\s*return;\s*\}') {
        throw 'Frame thread must stop drawing once Quit cleanup started'
    }
    if ($ma -notmatch 'if \(quitGate\.complete\(\)\) handleQuitRequested\(\);' -or
        $ma -notmatch 'if \(quitGate != null && !quitGate\.started\(\)\)' -or
        $ma -notmatch '(?s)private void pollUiContext\(\).*?if \(quitGate == null\) \{\s*return;\s*\}\s*if \(NativeEngine\.isQuitRequested\(\)\)' -or
        $ma -notmatch '(?s)if \(NativeEngine\.init\(w, h\)\).*?quitGate = new NativeEngine\.QuitGate\(context\);.*?applyTargetFps\(NativeEngine\.getTargetFps\(\)\);') {
        throw 'UI poll/destroy must respect GL shutdown'
    }
    if ($pk -notmatch 'int pk_engine_is_quit_requested\(void\)\s*\{\s*return atomic_load\(&g_quit_requested\);\s*\}' -or
        $pk -notmatch 'int pk_android_is_ready\(void\)\s*\{\s*return atomic_load\(&g_session\) == SESSION_RUNNING && !pk_engine_is_quit_requested\(\);\s*\}' -or
        $pk -notmatch 'void pk_android_frame\(void\)\s*\{\s*if \(pk_android_is_ready\(\) && !g_paused\) run_frame\(\);\s*\}' -or
        $pk -notmatch '(?s)int pk_android_init\(int fb_w, int fb_h\)\s*\{\s*int expected = SESSION_IDLE;\s*if \(!atomic_compare_exchange_strong\(&g_session, &expected, SESSION_STARTING\)\) \{.*?return 0;\s*\}\s*atomic_store\(&g_quit_requested, 0\);' -or
        $pk -notmatch '(?s)if \(!start_engine\(fb_w, fb_h\)\) \{\s*atomic_store\(&g_session, SESSION_STOPPING\);\s*finish_session\(1, 0\);\s*return 0;\s*\}\s*atomic_store\(&g_session, SESSION_RUNNING\);\s*return 1;\s*\}' -or
        $pk -notmatch '(?s)void pk_android_shutdown\(void\)\s*\{\s*int expected = SESSION_RUNNING;\s*if \(!atomic_compare_exchange_strong\(&g_session, &expected, SESSION_STOPPING\)\) return;.*?int quit = pk_engine_is_quit_requested\(\);\s*finish_session\(quit, quit\);\s*\}') {
        throw 'Native session must serialize init/start/shutdown and reset session state'
    }
    if ($pk -notmatch '(?s)static void finish_session\(int on_gl, int allow_restart\)\s*\{\s*atomic_store\(&g_ui_context_mask, 0u\);\s*/\*[^*]*\*/\s*int watch = pk_watch_stop\(\);\s*int saved = pk_saver_finish_session\(\);\s*pk_audio_shutdown\(\);\s*pk_pf_stop\(\);\s*/\*[^*]*\*/\s*int video = on_gl && pk_video_shutdown\(\);\s*if \(on_gl\) reset_frame_state\(\);\s*int stopped = watch && saved && video;' -or
        $pk -notmatch '(?s)static void release_session\(void\)\s*\{.*?pk_uiw_shutdown\(\);\s*pk_world_destroy\(world\);\s*world = NULL;\s*pk_world_reset_gl\(\);\s*pk_post_shutdown\(\);\s*pk_ui_shutdown\(\);') {
        throw 'Quit must stop workers and video before releasing GL in owner order'
    }
    if ($pk -notmatch 'if \(on_gl && watch && saved\) release_session\(\);' -or
        $pk -notmatch 'int restart = allow_restart && stopped && g_settings_saved;' -or
        $pk -notmatch 'atomic_store\(&g_session, restart \? SESSION_IDLE : SESSION_FAILED\);') {
        throw 'Incomplete shutdown must refuse reuse; release only after watch/saver stopped'
    }
}

$ma = Get-Content -Raw -Encoding utf8 "$src/MainActivity.java"
$pk = Get-Content -Raw -Encoding utf8 "$root/app/src/main/cpp/engine/pk_main.c"
$jni = Get-Content -Raw -Encoding utf8 "$root/app/src/main/cpp/engine/android_engine_jni.c"
Assert-LiveQuitContract $ma $pk $jni
Write-Host 'LIVE_QUIT_CONTRACT: PASS'

# The checks above must break on a temporary fixture when a guard is removed or
# the release/stop order is changed. Each mutation is exactly one regression.
$fixtures = Join-Path $work 'fixtures'
New-Item -ItemType Directory -Force $fixtures | Out-Null
$mutations = @(
    @{ Name = 'no-render-pending-guard'; File = 'ma'; Pattern = 'if \(!presentScheduler\.renderPendingFrame\(NativeEngine::frame\)\) \{\s*return;\s*\}' ; Replacement = '' ; Expect = 'Quit must close on the frame thread before posting finish' },
    @{ Name = 'draw-after-quit-started'; File = 'ma'; Pattern = 'if \(quitGate != null && quitGate\.started\(\)\)' ; Replacement = 'if (false)' ; Expect = 'Frame thread must stop drawing once Quit cleanup started' },
    @{ Name = 'jni-publishes-after-shutdown'; File = 'jni'; Pattern = 'publish_target_fps\(0\);\s*pk_android_shutdown\(\);' ; Replacement = 'pk_android_shutdown(); publish_target_fps(0);' ; Expect = 'UI must read a published session FPS, not mutable engine settings' },
    @{ Name = 'jni-rejected-init-overwrites-target'; File = 'jni'; Pattern = 'if \(!result\) return JNI_FALSE;\s*' ; Replacement = '' ; Expect = 'UI must read a published session FPS, not mutable engine settings' },
    @{ Name = 'shutdown-cas-accepts-idle'; File = 'pk'; Pattern = 'void pk_android_shutdown\(void\)\s*\{\s*int expected = SESSION_RUNNING;' ; Replacement = 'void pk_android_shutdown(void) { int expected = SESSION_IDLE;' ; Expect = 'Native session must serialize init/start/shutdown and reset session state' },
    @{ Name = 'init-runs-while-paused'; File = 'pk'; Pattern = 'if \(pk_android_is_ready\(\) && !g_paused\) run_frame\(\);' ; Replacement = 'if (pk_android_is_ready()) run_frame();' ; Expect = 'Native session must serialize init/start/shutdown and reset session state' },
    @{ Name = 'prefetch-stopped-before-audio'; File = 'pk'; Pattern = 'pk_audio_shutdown\(\);\s*pk_pf_stop\(\);' ; Replacement = 'pk_pf_stop(); pk_audio_shutdown();' ; Expect = 'Quit must stop workers and video before releasing GL in owner order' },
    @{ Name = 'ui-before-post-in-release'; File = 'pk'; Pattern = 'pk_post_shutdown\(\);\s*pk_ui_shutdown\(\);' ; Replacement = 'pk_ui_shutdown(); pk_post_shutdown();' ; Expect = 'Quit must stop workers and video before releasing GL in owner order' },
    @{ Name = 'release-while-saver-running'; File = 'pk'; Pattern = 'if \(on_gl && watch && saved\) release_session\(\);' ; Replacement = 'if (on_gl) release_session();' ; Expect = 'Incomplete shutdown must refuse reuse; release only after watch/saver stopped' },
    @{ Name = 'restart-after-incomplete-stop'; File = 'pk'; Pattern = 'int restart = allow_restart && stopped && g_settings_saved;' ; Replacement = 'int restart = allow_restart;' ; Expect = 'Incomplete shutdown must refuse reuse; release only after watch/saver stopped' },
    @{ Name = 'failed-shutdown-becomes-idle'; File = 'pk'; Pattern = 'atomic_store\(&g_session, restart \? SESSION_IDLE : SESSION_FAILED\);' ; Replacement = 'atomic_store(&g_session, SESSION_IDLE);' ; Expect = 'Incomplete shutdown must refuse reuse; release only after watch/saver stopped' }
)
try {
    foreach ($m in $mutations) {
        $source = if ($m.File -eq 'ma') { $ma } elseif ($m.File -eq 'pk') { $pk } else { $jni }
        $mutated = [regex]::Replace($source, $m.Pattern, $m.Replacement, 1)
        if ($mutated -eq $source) { throw "fixture mutation did not apply: $($m.Name)" }
        $path = Join-Path $fixtures "$($m.File)-$($m.Name).txt"
        Set-Content -LiteralPath $path -Value $mutated -Encoding utf8 -NoNewline
        $fixture = Get-Content -Raw -Encoding utf8 -LiteralPath $path
        $caught = $null
        try {
            if ($m.File -eq 'ma') { Assert-LiveQuitContract $fixture $pk $jni }
            elseif ($m.File -eq 'pk') { Assert-LiveQuitContract $ma $fixture $jni }
            else { Assert-LiveQuitContract $ma $pk $fixture }
        } catch {
            $caught = $_.Exception.Message
        }
        if ($caught -ne $m.Expect) {
            throw "fixture $($m.Name) was not rejected as expected (got: $caught)"
        }
    }
    Write-Host "LIVE_QUIT_FIXTURES: PASS ($($mutations.Count) regressions rejected)"
} finally {
    if (Test-Path -LiteralPath $fixtures) { Remove-Item -Recurse -Force -LiteralPath $fixtures }
}

& javac -encoding UTF-8 -d $out "$src/NativeEngine.java" "$PSScriptRoot/QuitTest.java"
if ($LASTEXITCODE) { throw 'javac failed' }
& java -cp $out com.nativeruntimetest.QuitTest
if ($LASTEXITCODE) { throw 'QuitTest failed' }
