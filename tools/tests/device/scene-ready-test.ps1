<#
.SYNOPSIS
Офлайн-тест fail-closed helper Test-SceneReady.ps1.
#>
$ErrorActionPreference = 'Stop'

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectRoot = (Resolve-Path (Join-Path $scriptDir '..\..\..')).Path
$helper = Join-Path $projectRoot 'tools\device\Test-SceneReady.ps1'

function Invoke-Case {
    param([string]$Name, [string]$Text, [bool]$Expected)
    $actual = & $helper -DiagnosticText $Text
    if ($actual -ne $Expected) {
        throw "Case '$Name': expected $Expected, got $actual"
    }
    Write-Host "PASS: $Name"
}

$positive = @'
mCurrentFocus=Window{1234 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
KeyguardStateMonitor: mIsShowing=false
mWakefulness=Awake
mState=ON
'@

Invoke-Case -Name 'positive' -Text $positive -Expected $true

# 1. NotificationShade + пакет в mFocusedApp
$neg1 = @'
mCurrentFocus=Window{1234 u0 NotificationShade}
mFocusedApp=com.nativeruntimetest/com.nativeruntimetest.MainActivity
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'notification-shade' -Text $neg1 -Expected $false

# 2. Скрытый paused/stopped
$neg2 = @'
mCurrentFocus=Window{1234 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
resumed=false
mVisibleRequested=false
mVisible=false
mClientVisible=false
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'hidden-paused' -Text $neg2 -Expected $false

# 3. Устаревшие/противоречивые совпадения (два mCurrentFocus, два resumed)
$neg3 = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
mCurrentFocus=Window{2 u0 NotificationShade}
resumed=true
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'stale-conflicting' -Text $neg3 -Expected $false

# 4. Другой пакет/overlay
$neg4 = @'
mCurrentFocus=Window{1 u0 com.otherapp/com.otherapp.MainActivity}
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'other-package' -Text $neg4 -Expected $false

# 5. Похожий префикс
$neg5 = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest2/com.nativeruntimetest2.MainActivity}
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'similar-prefix' -Text $neg5 -Expected $false

# 6. Сервис keyguard не найден
$neg6 = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'no-keyguard' -Text $neg6 -Expected $false

# 7. DOZE_SUSPEND
$neg7 = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
resumed=true
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=DOZE_SUSPEND
mState=ON
'@
Invoke-Case -Name 'doze-suspend' -Text $neg7 -Expected $false

# 8. null/неполные
$neg8 = ''
Invoke-Case -Name 'null-empty' -Text $neg8 -Expected $false

$neg9 = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
resumed=true
'@
Invoke-Case -Name 'incomplete' -Text $neg9 -Expected $false

# 9. Android 13 позитивная обезличенная выдержка (topResumedActivity + reported*).
$pos13 = @'
mCurrentFocus=Window{123 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
topResumedActivity=ActivityRecord{123 u0 com.nativeruntimetest/.MainActivity t45}
mVisibleRequested=true
mVisible=true
mClientVisible=true
reportedDrawn=true
reportedVisible=true
KeyguardStateMonitor: mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'android13-positive' -Text $pos13 -Expected $true

# 10. null / отсутствующий фокус.
$negNull = @'
topResumedActivity=null
reportedDrawn=true
reportedVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'null-focus' -Text $negNull -Expected $false

$negMissing = @'
reportedDrawn=true
reportedVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'missing-focus' -Text $negMissing -Expected $false

# 11. Чужой фокус.
$negForeign = @'
topResumedActivity=ActivityRecord{1 u0 com.otherapp/.MainActivity t1}
reportedDrawn=true
reportedVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'foreign-focus' -Text $negForeign -Expected $false

# 12. Только topResumedActivity нашего пакета, mCurrentFocus отсутствует -> false.
$onlyTop = @'
topResumedActivity=ActivityRecord{1 u0 com.nativeruntimetest/.MainActivity t1}
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'only-topresumed-no-focus' -Text $onlyTop -Expected $false

# 13. mCurrentFocus наш, но нет реального признака resumed -> false.
$noResumed = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
mVisibleRequested=true
mVisible=true
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'focus-without-resumed' -Text $noResumed -Expected $false

# 14. Свои reported* true, но mVisible=false -> false.
$reportedButHidden = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
topResumedActivity=ActivityRecord{1 u0 com.nativeruntimetest/.MainActivity t1}
reportedDrawn=true
reportedVisible=true
mVisibleRequested=true
mVisible=false
mClientVisible=true
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'reported-true-but-mvisible-false' -Text $reportedButHidden -Expected $false

# 15. Явный конфликт (reportedVisible=false) -> false.
$conflict = @'
mCurrentFocus=Window{1 u0 com.nativeruntimetest/com.nativeruntimetest.MainActivity}
topResumedActivity=ActivityRecord{1 u0 com.nativeruntimetest/.MainActivity t1}
mVisibleRequested=true
mVisible=true
mClientVisible=true
reportedVisible=false
mIsShowing=false
mWakefulness=Awake
mState=ON
'@
Invoke-Case -Name 'explicit-conflict' -Text $conflict -Expected $false

Write-Host 'ALL SCENE-READY TESTS PASSED'