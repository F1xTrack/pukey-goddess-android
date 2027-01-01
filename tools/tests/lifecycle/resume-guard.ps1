$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$ma = Join-Path $root 'app/src/main/java/com/nativeruntimetest/MainActivity.java'
$guard = Join-Path $root 'app/src/main/java/com/nativeruntimetest/EglLifecycleGuard.java'
$test = Join-Path $root 'tools/tests/lifecycle/EglLifecycleGuardTest.java'

function Assert-Contains {
    param([string]$Path, [string]$Pattern, [string]$Name)
    $text = Get-Content -Raw -Path $Path
    if ($text -notmatch [regex]::Escape($Pattern)) {
        throw "FAIL: $Name"
    }
    Write-Host "PASS: $Name"
}

# Integration markers in MainActivity.
Assert-Contains $ma 'new EglLifecycleGuard(' 'guard constructed'
Assert-Contains $ma 'eglGuard.onResume()' 'resume goes through guard'
Assert-Contains $ma 'eglGuard.onPause()' 'pause goes through guard'
Assert-Contains $ma 'eglGuard.onDestroy()' 'destroy goes through guard'
Assert-Contains $ma 'eglGuard.onSurfaceCreated()' 'surface creation goes through guard'
Assert-Contains $ma 'eglGuard.onDrawFrame' 'draw gating goes through guard'
Assert-Contains $ma 'handleEglContextLost' 'single context-lost notification path'

# Real host compilation + execution of the guard model.
$tmp = Join-Path $env:TEMP 'egl-guard-host'
if (Test-Path $tmp) { Remove-Item -Recurse -Force $tmp }
New-Item -ItemType Directory -Path $tmp | Out-Null
& javac -d $tmp $guard $test
if ($LASTEXITCODE -ne 0) { throw "FAIL: javac host compile" }
Write-Host "PASS: host compile"
& java -cp $tmp com.nativeruntimetest.EglLifecycleGuardTest
if ($LASTEXITCODE -ne 0) { throw "FAIL: host tests" }
Write-Host "ALL LIFECYCLE GUARD TESTS PASSED"