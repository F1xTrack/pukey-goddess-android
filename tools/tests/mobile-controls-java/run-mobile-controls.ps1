$ErrorActionPreference = "Stop"

# Host test for the new-generation Java UI controls. Compiles into build/tmp-test and
# removes it afterwards (no %TEMP% usage).
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$javaSrc = Join-Path $root "app\src\main\java\com\nativeruntimetest"
$tmp = Join-Path $root "build\tmp-test\mobile-controls-java"
$classes = Join-Path $tmp "classes"
$androidJar = Join-Path $env:LOCALAPPDATA "Android\Sdk\platforms\android-35\android.jar"
if (-not (Test-Path $androidJar)) {
    throw "android-35 android.jar not found: $androidJar"
}

try {
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
    New-Item -ItemType Directory -Force -Path $classes | Out-Null

    & javac --release 17 -cp $androidJar -d $classes `
        (Join-Path $javaSrc "UiContext.java") `
        (Join-Path $javaSrc "NativeInput.java") `
        (Join-Path $javaSrc "TouchLookState.java") `
        (Join-Path $javaSrc "StickInputState.java") `
        (Join-Path $javaSrc "AnalogStick.java") `
        (Join-Path $javaSrc "AnalogLayout.java") `
        (Join-Path $javaSrc "TouchRouterLayout.java") `
        (Join-Path $javaSrc "GamepadOverlayView.java") `
        (Join-Path $javaSrc "NativeBridge.java") `
        (Join-Path $javaSrc "TouchGLSurfaceView.java") `
        (Join-Path $PSScriptRoot "MobileControlsJavaTest.java")
    if ($LASTEXITCODE -ne 0) { throw "javac failed" }

    & java -cp "$classes;$androidJar" MobileControlsJavaTest
    if ($LASTEXITCODE -ne 0) { throw "MobileControlsJavaTest failed" }

    # Regression guard for the real pollUiContext() call path: a button-only context
    # change (WALK -> WALK|CONFIRM) must not call resetMask() and drop the active left
    # stick. setUiContext() handles it. Also checks quit + target FPS polling.
    $mainSrc = Get-Content -Raw (Join-Path $javaSrc "MainActivity.java")
    $pollMatch = [regex]::Match($mainSrc, '(?s)private void pollUiContext\(\)\s*\{(?<body>.*?)\n    \}')
    if (-not $pollMatch.Success) { throw "pollUiContext not found in MainActivity.java" }
    $pollBody = [regex]::Replace($pollMatch.Groups['body'].Value, '//[^\n]*', '')
    if ($pollBody -match 'resetMask\s*\(') {
        throw "pollUiContext still calls resetMask() (kills held stick)"
    }
    if ($pollBody -notmatch 'overlayView\.setUiContext\(ctx\)') {
        throw "pollUiContext lost overlayView.setUiContext(ctx)"
    }
    if ($pollBody -notmatch 'NativeEngine\.isQuitRequested\(\)' -or $pollBody -notmatch 'handleQuitRequested') {
        throw "pollUiContext must handle NativeEngine.isQuitRequested()"
    }
    if ($pollBody -notmatch 'NativeEngine\.getTargetFps\(\)') {
        throw "pollUiContext must poll NativeEngine.getTargetFps()"
    }
    if ($mainSrc -match 'look_sensitivity' -or $mainSrc -match 'overlay_toggle' -or $mainSrc -match 'overlayToggle') {
        throw "MainActivity still references removed look_sensitivity/overlay_toggle"
    }
    if ($mainSrc -notmatch 'finishAndRemoveTask\(\)') {
        throw "MainActivity must finishAndRemoveTask() on engine quit"
    }

    # The same guard on the overlay side: setUiContext() must decide via the shared
    # UiContext.contextChangeReset policy and release only buttons that disappeared.
    $overlaySrc = Get-Content -Raw (Join-Path $javaSrc "GamepadOverlayView.java")
    $ctxMatch = [regex]::Match($overlaySrc, '(?s)public void setUiContext\(int ctx\)\s*\{(?<body>.*?)\n    \}')
    if (-not $ctxMatch.Success) { throw "setUiContext not found in GamepadOverlayView.java" }
    $ctxBody = $ctxMatch.Groups['body'].Value
    if ($ctxBody -notmatch 'contextChangeReset' -or $ctxBody -notmatch 'releaseButtonsOutside') {
        throw "setUiContext must use contextChangeReset + releaseButtonsOutside"
    }
    if ($overlaySrc -match 'sensitivityLabel|ACT_LOOK_SENS|onToggleSensitivity') {
        throw "GamepadOverlayView still exposes the Look/Camera button"
    }

    # Collapsed mini-button styling + router single-owner checks.
    if ($overlaySrc -notmatch '0x8818121B' -or $overlaySrc -notmatch '0x99E82870') {
        throw "collapsed mini-button must use #8818121B fill and #99E82870 frame"
    }
    if ($overlaySrc -match 'MotionEvent|onTouchEvent') {
        throw "overlay must not handle MotionEvent directly (router owns touches)"
    }
    $routerSrc = Get-Content -Raw (Join-Path $javaSrc "TouchRouterLayout.java")
    if ($routerSrc -notmatch 'class RouterCore' -or $routerSrc -notmatch 'dispatchTouchEvent\(MotionEvent') {
        throw "TouchRouterLayout must own dispatchTouchEvent via RouterCore"
    }
    $lookSrc = Get-Content -Raw (Join-Path $javaSrc "TouchLookState.java")
    if ($lookSrc -notmatch 'TAP_TIMEOUT_MS\s*=\s*1[0-7][0-9]L') {
        throw "TouchLookState TAP_TIMEOUT_MS must be < 180 ms"
    }
    $xmlSrc = Get-Content -Raw (Join-Path $root "app\src\main\res\layout\activity_main.xml")
    if ($xmlSrc -match 'overlay_toggle') {
        throw "activity_main.xml still contains overlay_toggle button"
    }
    if ($xmlSrc -notmatch '<com\.nativeruntimetest\.TouchRouterLayout') {
        throw "activity_main.xml root must be TouchRouterLayout"
    }
    Write-Host "POLL_UI_CONTEXT_NO_RESET_MASK: PASS"
    Write-Host "MOBILE_CONTROLS_JAVA: PASS"
} finally {
    if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
}
