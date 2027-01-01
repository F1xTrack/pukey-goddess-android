# Build and run the isolated STANDBY repair host test in a private temp dir.
# No Gradle/CMake/device; compiles only the pure-Java StandbyRepair core.
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$overlay = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

$javac = if ($env:JAVA_HOME) {
    Join-Path $env:JAVA_HOME "bin\javac.exe"
} else {
    (Get-Command javac.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
}
if (-not $javac -or -not (Test-Path -LiteralPath $javac -PathType Leaf)) {
    throw "javac not found; set JAVA_HOME to a JDK 17+ or put javac.exe on PATH"
}
$java = Join-Path (Split-Path -Parent $javac) "java.exe"

$output = Join-Path $env:TEMP "opencode\standby-repair-test"
$classes = Join-Path $output "classes"
$data = Join-Path $output "data"
if (Test-Path $output) { Remove-Item -Recurse -Force $output }
New-Item -ItemType Directory -Force -Path $classes | Out-Null

$sources = @(
    (Join-Path $overlay "app\src\main\java\com\nativeruntimetest\StandbyRepair.java"),
    (Join-Path $scriptDir "StandbyRepairTest.java")
)
foreach ($s in $sources) {
    if (-not (Test-Path $s)) { throw "Missing source: $s" }
}

& $javac --release 17 -d $classes @sources
if ($LASTEXITCODE -ne 0) { throw "javac failed with exit code $LASTEXITCODE" }

& $java -cp $classes com.nativeruntimetest.StandbyRepairTest $data
if ($LASTEXITCODE -ne 0) { throw "STANDBY repair test failed with exit code $LASTEXITCODE" }

Write-Host "STANDBY_REPAIR_TEST_OK"
