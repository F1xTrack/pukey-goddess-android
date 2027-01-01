<#
.SYNOPSIS
Выполняет блок команд одним владельцем устройства SM-G988B с атомарным резервированием lock-файла.

.DESCRIPTION
Захватывает общий lock-файл только через [System.IO.FileMode]::CreateNew.
Существующий lock не изменяется и не удаляется. Пока действие выполняется,
открытый FileStream удерживает файл; DeleteOnClose гарантирует удаление только
своего lock даже при аварийном завершении. Ожидание/опрос не используются.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateNotNullOrEmpty()]
    [string]$LeadSessionId,

    [Parameter(Mandatory = $true)]
    [scriptblock]$Action
)

$lockPath = Join-Path $env:LOCALAPPDATA 'Temp\opencode\sm-g988b.adb.lock'
$lockDir = Split-Path -Parent $lockPath

if (-not (Test-Path -LiteralPath $lockDir -PathType Container)) {
    throw "Каталог lock-файла не существует: $lockDir"
}

$stream = $null
try {
    # Атомарный захват: CreateNew падает, если файл уже есть.
    $stream = [System.IO.FileStream]::new(
        $lockPath,
        [System.IO.FileMode]::CreateNew,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::Read,
        4096,
        [System.IO.FileOptions]::DeleteOnClose
    )

    $utc = [DateTime]::UtcNow.ToString('o')
    $nonce = [guid]::NewGuid().ToString('N')
    $payload = "$LeadSessionId`r`n$utc`r`n$nonce"
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($payload)
    $stream.Write($bytes, 0, $bytes.Length)
    $stream.Flush()

    # Выполняем действие без Invoke-Expression; исключения пробрасываем.
    & $Action
}
catch {
    # Не поглощаем исключение (в т.ч. чужой/существующий lock).
    throw
}
finally {
    if ($null -ne $stream) {
        $stream.Dispose()
    }
}
