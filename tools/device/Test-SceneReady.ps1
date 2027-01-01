<#
.SYNOPSIS
Fail-closed проверка готовности тестовой сцены по адресно отфильтрованному тексту диагностики.

.DESCRIPTION
Возвращает $true только при одновременных маркерах: один однозначный
mCurrentFocus собственного окна MainActivity; состояние resumed собственного
ActivityRecord (topResumedActivity или иной реальный формат resumed);
mVisibleRequested/mVisible/mClientVisible true; отсутствие блокировки;
mWakefulness=Awake; основной дисплей ON. Никакие строки не исполняются.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [AllowEmptyString()]
    [string]$DiagnosticText
)

if ([string]::IsNullOrWhiteSpace($DiagnosticText)) { return $false }

$text = $DiagnosticText

# Конфликтующие/неизвестные маркеры -> fail-closed.
$conflicting = @('NotificationShade', 'null', 'DOZE', 'SUSPEND', 'PAUSED', 'STOPPED', 'unknown', 'overlay')
foreach ($token in $conflicting) {
    if ($text -match [regex]::Escape($token)) { return $false }
}

# 1) Однозначный mCurrentFocus собственного окна MainActivity (ровно один).
$mcLines = @($text -split "`r?`n" | Where-Object { $_ -match 'mCurrentFocus' })
if ($mcLines.Count -ne 1) { return $false }
$focusValue = ''
if ($mcLines[0] -match 'mCurrentFocus\s*=\s*(.+)$') {
    $focusValue = $Matches[1].Trim()
}
$focusOk = $false
if ($focusValue -match 'com\.nativeruntimetest/com\.nativeruntimetest\.MainActivity') {
    $focusOk = $true
} elseif (($focusValue -match '\.MainActivity$') -and ($focusValue -notmatch 'com\.')) {
    $focusOk = $true
}
if (-not $focusOk) { return $false }
if ($focusValue -match 'com\.(?!nativeruntimetest)') { return $false }

# 2) Состояние resumed собственного ActivityRecord (topResumedActivity или resumed=true).
$trLines = @($text -split "`r?`n" | Where-Object { $_ -match 'topResumedActivity' })
$hasTopResumed = $false
foreach ($tl in $trLines) {
    if ($tl -match 'com\.nativeruntimetest/\.?MainActivity|com\.nativeruntimetest/com\.nativeruntimetest\.MainActivity') {
        $hasTopResumed = $true
    }
    if ($tl -match 'com\.(?!nativeruntimetest)') { $hasTopResumed = $false }
}
$resumedCount = ([regex]::Matches($text, 'resumed\s*=\s*true')).Count
if (-not ($hasTopResumed -or ($resumedCount -ge 1))) { return $false }
if ($resumedCount -gt 1) { return $false }

# 3) mVisibleRequested/mVisible/mClientVisible true для текущего ActivityRecord.
if ($text -notmatch 'mVisibleRequested\s*=\s*true') { return $false }
if ($text -notmatch 'mVisible\s*=\s*true') { return $false }
if ($text -notmatch 'mClientVisible\s*=\s*true') { return $false }
if ($text -match 'mVisible(Requested|Client)?\s*=\s*false') { return $false }
# Явные противоположные факты reported*.
if ($text -match 'reportedDrawn\s*=\s*false') { return $false }
if ($text -match 'reportedVisible\s*=\s*false') { return $false }

# 4) Отсутствие блокировки.
$keyguardOk = $false
if ($text -match 'mIsShowing\s*=\s*false') { $keyguardOk = $true }
if ($text -match 'keyguardShowing\s*=\s*false') { $keyguardOk = $true }
if ($text -match 'KeyguardState\s*=\s*KEYGUARD_STATE_NONE') { $keyguardOk = $true }
if (-not $keyguardOk) { return $false }
if ($text -match 'mIsShowing\s*=\s*true') { return $false }

# Wakefulness.
if ($text -notmatch 'mWakefulness\s*=\s*Awake') { return $false }
if ($text -match 'mWakefulness\s*=\s*(?!Awake)') { return $false }

# Основной дисплей ON.
$displayOk = $false
if ($text -match 'mState\s*=\s*ON') { $displayOk = $true }
if ($text -match 'state\s*=\s*ON') { $displayOk = $true }
if ($text -match 'displayState\s*=\s*ON') { $displayOk = $true }
if ($text -match 'DisplayPowerState\s*=\s*ON') { $displayOk = $true }
if (-not $displayOk) { return $false }

return $true