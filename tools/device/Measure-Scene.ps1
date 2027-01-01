<#
.SYNOPSIS
Пассивный замер уже открытого com.nativeruntimetest/.MainActivity (12-16 с).

.DESCRIPTION
Только наблюдение: без input/am start/stop/screencap. Все adb-вызовы выполняются
внутри Invoke-WithDeviceLease.ps1. Возвращает нормализованные строки GLES_STATS.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateNotNullOrEmpty()]
    [string]$LeadSessionId,

    [switch]$SlotGranted,

    [ValidateRange(12, 16)]
    [int]$DurationSeconds = 14
)

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$leaseScript = Join-Path $scriptDir 'Invoke-WithDeviceLease.ps1'
$sceneReadyScript = Join-Path $scriptDir 'Test-SceneReady.ps1'

function Get-FreshGlesStats {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]
        [AllowEmptyCollection()]
        [string[]]$Lines,

        [Parameter(Mandatory = $true)]
        [double]$StartEpoch
    )

    $result = [System.Collections.Generic.List[string]]::new()
    foreach ($line in $Lines) {
        if ([string]::IsNullOrWhiteSpace($line)) { continue }
        if ($line -notmatch 'GLES_STATS') { continue }
        if ($line -notmatch '^\s*(\d+(?:\.\d+)?)\s') { continue }
        try { $epoch = [double]$Matches[1] } catch { continue }
        if ($epoch -lt $StartEpoch) { continue }
        $idx = $line.IndexOf('GLES_STATS')
        if ($idx -lt 0) { continue }
        $normalized = $line.Substring($idx).Trim()
        if (-not [string]::IsNullOrWhiteSpace($normalized)) {
            $result.Add($normalized)
        }
    }
    return $result.ToArray()
}

function Test-FreshGlesStats {
    [CmdletBinding()]
    param(
        [Parameter(Mandatory = $true)]
        [AllowEmptyCollection()]
        [string[]]$Lines
    )
    return ($Lines.Count -gt 0)
}

# Основной исполнительный блок запускается только при прямом вызове.
if ($MyInvocation.InvocationName -ne '.') {
    if (-not $SlotGranted) { throw 'Slot not granted (-SlotGranted required)' }

    $adb = Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe'
    if (-not (Test-Path -LiteralPath $adb)) { throw 'adb.exe not found' }

    & $leaseScript -LeadSessionId $LeadSessionId -Action {
        # Проверка одного подключённого устройства без вывода serial.
        $devices = & $adb devices 2>$null
        $deviceLines = @($devices | Where-Object { $_ -match '\sdevice\s*$' })
        if ($deviceLines.Count -ne 1) { throw 'expected exactly one allowed device' }

        # Готовность до замера: окно/фокус из window windows, активность, keyguard policy.
        $windowWindowsOut = & $adb shell dumpsys window windows 2>$null
        $windowPolicyOut = & $adb shell dumpsys window policy 2>$null
        $activityOut = & $adb shell dumpsys activity activities 2>$null
        $powerOut = & $adb shell dumpsys power 2>$null
        $displayOut = & $adb shell dumpsys display 2>$null
        $winLines = $windowWindowsOut -split "`r?`n" | Where-Object { $_ -match 'mCurrentFocus|mVisibleRequested|mVisible=|mClientVisible|reportedDrawn|reportedVisible' }
        $actLines = $activityOut -split "`r?`n" | Where-Object { $_ -match 'topResumedActivity|resumed' }
        $keyLines = $windowPolicyOut -split "`r?`n" | Where-Object { $_ -match 'KeyguardStateMonitor|mIsShowing' }
        $powerLines = $powerOut -split "`r?`n" | Where-Object { $_ -match 'mWakefulness=' }
        $displayLines = $displayOut -split "`r?`n" | Where-Object { $_ -match 'mState=|state\s*=\s*(ON|OFF|DOZE)' }
        $diag = ($winLines + $actLines + $keyLines + $powerLines + $displayLines) -join "`n"
        $ready = & $sceneReadyScript -DiagnosticText $diag
        if (-not $ready) { throw 'scene not ready before measurement' }

        # pid только своего пакета.
        $pidOut = (& $adb shell pidof com.nativeruntimetest 2>$null).Trim()
        if ([string]::IsNullOrWhiteSpace($pidOut)) { throw 'package pid not found' }
        $targetPid = ($pidOut -split '\s+')[0]

        # Отсечка начала окна по часам устройства.
        $startEpoch = [double]((& $adb shell date +%s 2>$null).Trim())
        if ($startEpoch -le 0) { throw 'invalid device clock' }

        Start-Sleep -Seconds $DurationSeconds

        $logcat = & $adb logcat -v epoch -d --pid $targetPid 2>$null
        $fresh = Get-FreshGlesStats -Lines $logcat -StartEpoch $startEpoch

        # Повторная проверка готовности в конце.
        $ww2 = & $adb shell dumpsys window windows 2>$null
        $wp2 = & $adb shell dumpsys window policy 2>$null
        $aa2 = & $adb shell dumpsys activity activities 2>$null
        $pw2 = & $adb shell dumpsys power 2>$null
        $dd2 = & $adb shell dumpsys display 2>$null
        $winLines2 = $ww2 -split "`r?`n" | Where-Object { $_ -match 'mCurrentFocus|mVisibleRequested|mVisible=|mClientVisible|reportedDrawn|reportedVisible' }
        $actLines2 = $aa2 -split "`r?`n" | Where-Object { $_ -match 'topResumedActivity|resumed' }
        $keyLines2 = $wp2 -split "`r?`n" | Where-Object { $_ -match 'KeyguardStateMonitor|mIsShowing' }
        $powerLines2 = $pw2 -split "`r?`n" | Where-Object { $_ -match 'mWakefulness=' }
        $displayLines2 = $dd2 -split "`r?`n" | Where-Object { $_ -match 'mState=|state\s*=\s*(ON|OFF|DOZE)' }
        $diag2 = ($winLines2 + $actLines2 + $keyLines2 + $powerLines2 + $displayLines2) -join "`n"
        $ready2 = & $sceneReadyScript -DiagnosticText $diag2
        if (-not $ready2) { throw 'scene lost during measurement' }

        if (-not (Test-FreshGlesStats -Lines $fresh)) {
            throw 'no fresh GLES_STATS captured'
        }

        $fresh | ForEach-Object { Write-Output $_ }
    }
}
