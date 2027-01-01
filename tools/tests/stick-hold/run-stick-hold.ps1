param(
    [ValidateSet("before", "after")]
    [string]$Mode = "after",
    [string]$Base = "",
    [string]$WslDistro = "Ubuntu-24.04"
)
$ErrorActionPreference = "Stop"

function To-WslPath([string]$p) {
    $full = [System.IO.Path]::GetFullPath($p)
    $drive = $full.Substring(0, 1).ToLower()
    return "/mnt/$drive" + ($full.Substring(2) -replace '\\', '/')
}

$scriptDir = $PSScriptRoot
$currentRoot = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path
if ($Mode -eq "before") {
    if ([string]::IsNullOrWhiteSpace($Base)) {
        throw "-Mode before requires an explicitly specified base tree: -Base <path>"
    }
    $root = (Resolve-Path -LiteralPath $Base).Path
} else {
    # after runs on the current clean build copy (integrated sources/tests).
    $root = $currentRoot
}
$javaSrc = Join-Path $root "app\src\main\java\com\nativeruntimetest"
if (-not (Test-Path -LiteralPath (Join-Path $javaSrc "AnalogStick.java"))) {
    throw "Not a build tree (missing AnalogStick.java): $root"
}
$androidJar = Join-Path $env:LOCALAPPDATA "Android\Sdk\platforms\android-35\android.jar"
$work = Join-Path $env:TEMP ("stick-hold-" + $Mode)
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
New-Item -ItemType Directory -Force -Path $work | Out-Null
$classes = Join-Path $work "classes"
New-Item -ItemType Directory -Force -Path $classes | Out-Null
$wslRoot = To-WslPath $root
$wslWork = "/tmp/stick-hold-$Mode"
$failure = $false

function Run-Java([string[]]$sources, [string]$main, [string[]]$runArgs = @()) {
    $srcArgs = @()
    foreach ($s in $sources) { $srcArgs += $s }
    & javac --release 17 -cp $androidJar -d $classes @srcArgs
    if ($LASTEXITCODE -ne 0) { throw "javac failed: $($sources -join ', ')" }
    & java -cp "$classes;$androidJar" $main @runArgs
    if ($LASTEXITCODE -ne 0) { $script:failure = $true }
}

# Existing analog tests (original production AnalogStick/AnalogLayout; overlay does not change them).
Write-Host "== existing AnalogStickTest + AnalogLayoutTest =="
Run-Java @(
    (Join-Path $javaSrc "AnalogStick.java"),
    (Join-Path $javaSrc "AnalogLayout.java"),
    (Join-Path $root "tools\tests\analog\AnalogStickTest.java"),
    (Join-Path $root "tools\tests\analog\AnalogLayoutTest.java"),
    (Join-Path $scriptDir "LegacyPathProbe.java")
) "AnalogStickTest"
& java -cp "$classes;$androidJar" AnalogLayoutTest
if ($LASTEXITCODE -ne 0) { $failure = $true }
Write-Host "== legacy path probe (BEFORE routing semantics) =="
& java -cp "$classes;$androidJar" LegacyPathProbe
if ($LASTEXITCODE -ne 0) { $failure = $true }

$edgeFile = Join-Path $work "axes-edge.txt"
$bothFile = Join-Path $work "axes-both.txt"
if ($Mode -eq "after") {
    Write-Host "== compile overlay StickInputState + GamepadOverlayView + TouchRouterLayout =="
    Run-Java @(
        (Join-Path $javaSrc "NativeInput.java"),
        (Join-Path $javaSrc "NativeBridge.java"),
        (Join-Path $javaSrc "NativeEngine.java"),
        (Join-Path $javaSrc "UiContext.java"),
        (Join-Path $javaSrc "AnalogStick.java"),
        (Join-Path $javaSrc "AnalogLayout.java"),
        (Join-Path $javaSrc "StickInputState.java"),
        (Join-Path $javaSrc "TouchLookState.java"),
        (Join-Path $javaSrc "TouchGLSurfaceView.java"),
        (Join-Path $javaSrc "GamepadOverlayView.java"),
        (Join-Path $javaSrc "TouchRouterLayout.java"),
        (Join-Path $scriptDir "StickHoldTest.java"),
        (Join-Path $scriptDir "StickDiagTest.java")
    ) "StickHoldTest" @($edgeFile, $bothFile)
    Write-Host "== StickDiagTest =="
    & java -cp "$classes;$androidJar" StickDiagTest
    if ($LASTEXITCODE -ne 0) { $failure = $true }

    Write-Host "== overlay wiring checks (no ticker, diag, visibility/focus/cancel) =="
    $ov = Get-Content -Raw (Join-Path $javaSrc "GamepadOverlayView.java")
    $rt = Get-Content -Raw (Join-Path $javaSrc "TouchRouterLayout.java")
    $stSrc = Get-Content -Raw (Join-Path $javaSrc "StickInputState.java")
    $asSrc = Get-Content -Raw (Join-Path $javaSrc "AnalogStick.java")
    $alSrc = Get-Content -Raw (Join-Path $javaSrc "AnalogLayout.java")
    $checks = @(
        @{ N = "diag tag STICK"; S = $ov; Needle = 'STICK_LOG_TAG = "STICK"' },
        @{ N = "diag wired to Log.i"; S = $ov; Needle = "Log.i(STICK_LOG_TAG, line)" },
        @{ N = "diag sink set"; S = $ov; Needle = "state.setDiag(" },
        @{ N = "no postOnAnimation ticker"; S = $ov; Needle = "postOnAnimation" ; Absent = $true },
        @{ N = "no axisTicker"; S = $ov; Needle = "axisTicker" ; Absent = $true },
        @{ N = "no shouldEmitFrameAxes in view"; S = $ov; Needle = "shouldEmitFrameAxes" ; Absent = $true },
        @{ N = "no shouldEmitFrameAxes in state"; S = $stSrc; Needle = "shouldEmitFrameAxes" ; Absent = $true },
        @{ N = "single NativeInput.setAxes call"; S = $ov; Needle = "NativeInput.setAxes(" ; Count = 1 },
        @{ N = "state has no JNI/NativeInput"; S = $stSrc; Needle = "NativeInput" ; Absent = $true },
        @{ N = "resetMask reason RESET_MASK"; S = $ov; Needle = 'stopAndResetInput("RESET_MASK")' },
        @{ N = "detach reason DETACH"; S = $ov; Needle = 'stopAndResetInput("DETACH")' },
        @{ N = "focus reason FOCUS"; S = $ov; Needle = 'stopAndResetInput("FOCUS")' },
        @{ N = "visibility reason VISIBILITY"; S = $ov; Needle = 'stopAndResetInput("VISIBILITY")' },
        @{ N = "cancel calls onCancel"; S = $ov; Needle = "state.onCancel();" },
        @{ N = "visibility handler"; S = $ov; Needle = "onVisibilityChanged(View changedView, int visibility)" },
        @{ N = "window visibility handler"; S = $ov; Needle = "onWindowVisibilityChanged(int visibility)" },
        @{ N = "absolute DOWN (immediate deflection)"; S = $stSrc; Needle = "stick.start(pointerId, x, y)" },
        @{ N = "diag transitions in state"; S = $stSrc; Needle = "updateDeflectDiag(pointerId, left)" },
        @{ N = "diag has no coordinates in format"; S = $stSrc; Needle = " x=" ; Absent = $true },
        @{ N = "soft hit radius factor 1.35"; S = $asSrc; Needle = "HIT_RADIUS_FACTOR = 1.35f" },
        @{ N = "visible circle keeps radius"; S = $asSrc; Needle = "return within(x, y, radius)" },
        @{ N = "hitTest uses hitRadius"; S = $asSrc; Needle = "return within(x, y, hitRadius)" },
        @{ N = "stick routing uses hitTest"; S = $stSrc; Needle = "hitTest(x, y)" ; Count = 2 },
        @{ N = "overlay uses shared menu buttons layout"; S = $ov; Needle = "AnalogLayout.MenuButtons menu = AnalogLayout.menuButtons(d);" },
        @{ N = "overlay Select uses shared menu rect"; S = $ov; Needle = "rect(menu.select.left, menu.select.top, menu.select.width, menu.select.height)" },
        @{ N = "overlay Start uses shared menu rect"; S = $ov; Needle = "rect(menu.start.left, menu.start.top, menu.start.width, menu.start.height)" },
        @{ N = "overlay Select/Start no longer centred on subtitles"; S = $ov; Needle = "w / 2f - gap / 2f - startWidth" ; Absent = $true },
        @{ N = "menu buttons geometry in AnalogLayout"; S = $alSrc; Needle = "MENU_BUTTON_WIDTH_DP = 74f" },
        @{ N = "overlay has no MotionEvent handling (router owns touches)"; S = $ov; Needle = "MotionEvent" ; Absent = $true },
        @{ N = "overlay has no onTouchEvent (router owns touches)"; S = $ov; Needle = "onTouchEvent" ; Absent = $true },
        @{ N = "overlay stick survives button-only context change (UiContext policy)"; S = $ov; Needle = "UiContext.contextChangeReset(oldActions, newActions)" },
        @{ N = "overlay releases only gone buttons on RESET_BUTTONS_ONLY"; S = $ov; Needle = "releaseButtonsOutside(newActions)" },
        @{ N = "overlay full reset path on RESET_ALL"; S = $ov; Needle = 'stopAndResetInput("CTX")' },
        @{ N = "router dispatchTouchEvent uses RouterCore"; S = $rt; Needle = "public static final class RouterCore" },
        @{ N = "router owns dispatchTouchEvent(MotionEvent)"; S = $rt; Needle = "public boolean dispatchTouchEvent(MotionEvent ev)" },
        @{ N = "router lane constants"; S = $rt; Needle = "public static final int LANE_OVERLAY = 1" },
        @{ N = "router DOWN goes through core.down"; S = $rt; Needle = "core.down(sink, " },
        @{ N = "router MOVE goes through core.move"; S = $rt; Needle = "core.move(sink, " },
        @{ N = "router UP goes through core.up"; S = $rt; Needle = "core.up(sink, " },
        @{ N = "router ACTION_CANCEL cancels pointers"; S = $rt; Needle = "(action == MotionEvent.ACTION_CANCEL)" },
        @{ N = "router overlay DOWN delegates to overlay capture"; S = $rt; Needle = "overlay.tryCapturePointerDown(pointerId, x, y)" },
        @{ N = "router overlay MOVE delegates"; S = $rt; Needle = "overlay.routeMove(pointerId, x, y)" },
        @{ N = "router overlay UP delegates"; S = $rt; Needle = "overlay.routeUp(pointerId, x, y)" },
        @{ N = "router cancel delegates to overlay routeCancel"; S = $rt; Needle = "overlay.routeCancel()" },
        @{ N = "router world lane delegates to glView routes"; S = $rt; Needle = "glView.routeWorld" ; Count = 4 },
        @{ N = "router pause/shutdown cancels active touches"; S = $rt; Needle = "public void cancelActiveTouches()" }
    )
    foreach ($c in $checks) {
        if ($c.ContainsKey("Absent")) {
            if (-not $c.S.Contains($c.Needle)) { Write-Host "PASS: $($c.N)" }
            else { Write-Host "FAIL: $($c.N)"; $failure = $true }
        } elseif ($c.ContainsKey("Count")) {
            $n = ([regex]::Matches($c.S, [regex]::Escape($c.Needle))).Count
            if ($n -eq $c.Count) { Write-Host "PASS: $($c.N)" }
            else { Write-Host "FAIL: $($c.N) (count=$n)"; $failure = $true }
        } elseif ($c.S.Contains($c.Needle)) { Write-Host "PASS: $($c.N)" }
        else { Write-Host "FAIL: $($c.N)"; $failure = $true }
    }
    if ($ov.Contains('stopAndResetInput("DETACH")')) {
        Write-Host "PASS: onDetachedFromWindow body resets"
    } else { Write-Host "FAIL: onDetachedFromWindow body resets"; $failure = $true }
    if (-not ($ov -match "(?s)public void routeCancel\(\)\s*\{[^}]*state\.onCancel\(\);")) {
        Write-Host "FAIL: routeCancel logs cancel/reset"; $failure = $true
    } else { Write-Host "PASS: routeCancel logs cancel/reset" }
}

# C host harness: production android_platform.c + pk_player.c + test.
Write-Host "== C host test (production android_platform.c + pk_player.c) =="
$testWsl = To-WslPath (Join-Path $scriptDir "stick_hold_host_test.c")
$gcc = "gcc -std=c11 -Wall -Wextra -Werror -I'$wslRoot/app/src/main/cpp' -I'$wslRoot/app/src/main/cpp/platform' -I'$wslRoot/app/src/main/cpp/engine/include' '$wslRoot/app/src/main/cpp/platform/android_platform.c' '$wslRoot/app/src/main/cpp/engine/core/pk_player.c' '$testWsl' -o '$wslWork-host' -lm -pthread"
wsl -d $WslDistro -- sh -c $gcc
if ($LASTEXITCODE -ne 0) { throw "C host build failed" }

$runs = @()
if ($Mode -eq "after" -and (Test-Path $bothFile)) {
    $runs += @{ Name = "edge-DOWN axes"; Vals = (Get-Content -Raw $edgeFile).Trim() }
    $runs += @{ Name = "both-sticks axes"; Vals = (Get-Content -Raw $bothFile).Trim() }
} else {
    $runs += @{ Name = "default 0 -0.8 0.8 0"; Vals = "" }
}
foreach ($r in $runs) {
    Write-Host "-- C host run ($($r.Name)): $($r.Vals)"
    $argsStr = if ($r.Vals) { " " + $r.Vals } else { "" }
    wsl -d $WslDistro -- sh -c "'$wslWork-host'$argsStr"
    if ($LASTEXITCODE -ne 0) { $failure = $true }
}

# Existing C tests, host build+run via WSL gcc (production platform unchanged).
Write-Host "== existing analog_platform_test + input_edge_test (host) =="
foreach ($pair in @(
    @{ Name = "analog_platform_test"; Test = "tools/tests/analog/analog_platform_test.c" },
    @{ Name = "input_edge_test"; Test = "tools/tests/input-edge/input_edge_test.c" })) {
    $src = $pair.Test
    $cmd = "gcc -std=c11 -Wall -Wextra -Werror -pthread -I'$wslRoot/app/src/main/cpp' -I'$wslRoot/app/src/main/cpp/platform' '$wslRoot/app/src/main/cpp/platform/android_platform.c' '$wslRoot/$src' -o '$wslWork-$($pair.Name)' -lm && '$wslWork-$($pair.Name)'"
    wsl -d $WslDistro -- sh -c $cmd
    if ($LASTEXITCODE -ne 0) { $failure = $true }
}

if ($failure) {
    Write-Host "RESULT ($Mode): FAILURES"
    exit 1
}
Write-Host "RESULT ($Mode): PASS"
