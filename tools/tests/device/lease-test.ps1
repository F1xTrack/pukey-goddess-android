<#
.SYNOPSIS
Изолированный тест взаимного исключения lock-файла устройства.
#>
$ErrorActionPreference = 'Stop'

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectRoot = (Resolve-Path (Join-Path $scriptDir '..\..\..')).Path
$leaseScript = Join-Path $projectRoot 'tools\device\Invoke-WithDeviceLease.ps1'
$checksRoot = Join-Path $projectRoot 'build\checks'

if (-not (Test-Path -LiteralPath $checksRoot -PathType Container)) {
    New-Item -ItemType Directory -Path $checksRoot -Force | Out-Null
}

$guid = [guid]::NewGuid().ToString()
$root = Join-Path $checksRoot "lease-$guid"
$oldLocalAppData = $env:LOCALAPPDATA

try {
    New-Item -ItemType Directory -Path (Join-Path $root 'Temp\opencode') -Force | Out-Null
    $env:LOCALAPPDATA = $root
    $lockPath = Join-Path $root 'Temp\opencode\sm-g988b.adb.lock'

    # 1. Нормальный захват и освобождение.
    $r1 = & $leaseScript -LeadSessionId 'TEST-LEAD-A' -Action { 'action-ok' }
    if ($r1 -ne 'action-ok') { throw 'Test1: результат действия неверен' }
    if (Test-Path -LiteralPath $lockPath) { throw 'Test1: lock не освобождён' }

    # 2. Взаимное исключение второго вызова.
    $job = Start-Job -ScriptBlock {
        param($sp, $r)
        $env:LOCALAPPDATA = $r
        & $sp -LeadSessionId 'HOLDER' -Action { Start-Sleep -Seconds 3; 'held' }
    } -ArgumentList $leaseScript, $root
    Start-Sleep -Milliseconds 600
    $ex2 = $null
    try { & $leaseScript -LeadSessionId 'INTRUDER' -Action { 'should-not-run' } } catch { $ex2 = $_ }
    if ($null -eq $ex2) { throw 'Test2: второй вызов не отклонён' }
    $job | Wait-Job | Out-Null
    $jobOut = Receive-Job $job
    Remove-Job $job
    if ($jobOut -notcontains 'held') { throw 'Test2: владелец не завершил действие' }
    if (Test-Path -LiteralPath $lockPath) { throw 'Test2: lock не освобождён после владельца' }

    # 3. Сохранность чужой метки.
    $foreign = "FOREIGN-SESSION`r`n2020-01-01T00:00:00.0000000+00:00`r`nnonce123"
    [System.IO.File]::WriteAllText($lockPath, $foreign, [System.Text.Encoding]::UTF8)
    $ex3 = $null
    try { & $leaseScript -LeadSessionId 'INTRUDER2' -Action { 'no' } } catch { $ex3 = $_ }
    if ($null -eq $ex3) { throw 'Test3: чужой lock не отклонён' }
    $after = [System.IO.File]::ReadAllText($lockPath, [System.Text.Encoding]::UTF8)
    if ($after -ne $foreign) { throw 'Test3: чужая метка изменена' }
    Remove-Item -LiteralPath $lockPath -Force

    # 4. Освобождение после исключения.
    $ex4 = $null
    try { & $leaseScript -LeadSessionId 'EXC-LEAD' -Action { throw 'boom' } } catch { $ex4 = $_ }
    if ($null -eq $ex4) { throw 'Test4: исключение не проброшено' }
    if (Test-Path -LiteralPath $lockPath) { throw 'Test4: lock утёк после исключения' }

    # 5. Повторный вход.
    $r5 = & $leaseScript -LeadSessionId 'REENTRY' -Action { 'reentry-ok' }
    if ($r5 -ne 'reentry-ok') { throw 'Test5: повторный вход не удался' }
    if (Test-Path -LiteralPath $lockPath) { throw 'Test5: lock утёк' }

    # 6. Отсутствующий каталог -> ошибка без побочных эффектов.
    $noDirRoot = Join-Path $checksRoot "lease-$guid-nodir"
    $env:LOCALAPPDATA = $noDirRoot
    $ex6 = $null
    try { & $leaseScript -LeadSessionId 'X' -Action { 'no' } } catch { $ex6 = $_ }
    if ($null -eq $ex6) { throw 'Test6: отсутствующий каталог не отклонён' }
    if (Test-Path -LiteralPath (Join-Path $noDirRoot 'Temp\opencode\sm-g988b.adb.lock')) {
        throw 'Test6: lock создан при отсутствующем каталоге'
    }

    Write-Host 'ALL LEASE TESTS PASSED'
}
finally {
    $env:LOCALAPPDATA = $oldLocalAppData
    if (Test-Path -LiteralPath $root) { Remove-Item -LiteralPath $root -Recurse -Force }
    $noDirRoot = Join-Path $checksRoot "lease-$guid-nodir"
    if (Test-Path -LiteralPath $noDirRoot) { Remove-Item -LiteralPath $noDirRoot -Recurse -Force }
}
