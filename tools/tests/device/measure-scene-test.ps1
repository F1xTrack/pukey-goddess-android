<#
.SYNOPSIS
Офлайн-тест чистых функций разбора Measure-Scene.ps1.
#>
$ErrorActionPreference = 'Stop'

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$projectRoot = (Resolve-Path (Join-Path $scriptDir '..\..\..')).Path
$measureScript = Join-Path $projectRoot 'tools\device\Measure-Scene.ps1'

# Загрузка чистых функций без запуска main.
. $measureScript -LeadSessionId 'TEST-LEAD' -SlotGranted

function Assert-Equal {
    param($Actual, $Expected, [string]$Name)
    if ($Actual -ne $Expected) { throw "Case '$Name': expected '$Expected', got '$Actual'" }
    Write-Host "PASS: $Name"
}

# Положительный: свежие GLES_STATS.
$positiveLines = @(
    '1000.0 123 456 I NativeRuntimeTest: GLES_STATS: frames=10 intervals=9 elapsed_ns=5000000000 render_fps=1.800 max_frame_ms=16.000',
    '1001.0 123 456 I NativeRuntimeTest: GLES_STATS: frames=12 intervals=11 elapsed_ns=6000000000 render_fps=1.833 max_frame_ms=15.000'
)
$got = Get-FreshGlesStats -Lines $positiveLines -StartEpoch 999.0
Assert-Equal -Actual $got.Count -Expected 2 -Name 'positive-fresh-count'
if ($got[0] -notmatch '^GLES_STATS:') { throw 'positive: bad normalization' }
Write-Host 'PASS: positive-normalization'

# Устаревшие логи (epoch < start) -> пусто.
$staleLines = @(
    '998.0 123 456 I NativeRuntimeTest: GLES_STATS: frames=5 intervals=4 elapsed_ns=2000000000 render_fps=2.000 max_frame_ms=10.000'
)
$got2 = Get-FreshGlesStats -Lines $staleLines -StartEpoch 999.0
Assert-Equal -Actual $got2.Count -Expected 0 -Name 'stale-logs'

# 138 строк без меток -> пусто.
$noMarkers = 1..138 | ForEach-Object { "1000.$_ 123 456 I NativeRuntimeTest: some other log $_" }
$got3 = Get-FreshGlesStats -Lines $noMarkers -StartEpoch 999.0
Assert-Equal -Actual $got3.Count -Expected 0 -Name 'no-markers-138'

# Смешанный logcat -> только GLES_STATS.
$mixed = @(
    '1000.0 123 456 I NativeRuntimeTest: unrelated line',
    '1000.5 123 456 I NativeRuntimeTest: GLES_STATS: frames=7 intervals=6 elapsed_ns=3000000000 render_fps=2.000 max_frame_ms=12.000',
    '1000.6 789 012 I OtherTag: GLES_STATS: fake'
)
$got4 = Get-FreshGlesStats -Lines $mixed -StartEpoch 999.0
Assert-Equal -Actual $got4.Count -Expected 2 -Name 'mixed-logcat'
Write-Host 'PASS: mixed-keeps-gles'

# Пустой ввод -> пусто.
$got5 = Get-FreshGlesStats -Lines @() -StartEpoch 999.0
Assert-Equal -Actual $got5.Count -Expected 0 -Name 'empty-input'

# Неверный вывод (без epoch) -> пусто.
$bad = @('GLES_STATS: frames=1 intervals=0 elapsed_ns=100 render_fps=0 max_frame_ms=0')
$got6 = Get-FreshGlesStats -Lines $bad -StartEpoch 999.0
Assert-Equal -Actual $got6.Count -Expected 0 -Name 'no-epoch'

Write-Host 'ALL MEASURE-SCENE TESTS PASSED'