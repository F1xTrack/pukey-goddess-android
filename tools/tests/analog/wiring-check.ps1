$ErrorActionPreference = "Stop"
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$pkMain = Join-Path $root "app/src/main/cpp/engine/pk_main.c"
$text = Get-Content -Raw $pkMain

$required = @(
    "pad.lx = snap.lx;",
    "pad.ly = snap.ly;",
    "pad.rx = snap.rx;",
    "pad.ry = snap.ry;"
)
foreach ($needle in $required) {
    if (-not $text.Contains($needle)) {
        throw "Missing wiring in pk_main.c: $needle"
    }
}
if ($text.Contains("pad.lx = pad.ly = pad.rx = pad.ry = 128;")) {
    throw "Forced neutral analog assignment is still present in pk_main.c"
}
Write-Host "pk_main analog wiring: PASS"