# Build and run the isolated video-loop host test (pure Java, no Gradle/Android).
# Temporary classes live in build\tmp-test\video-loop and are removed afterwards.
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

$javac = if ($env:JAVA_HOME) {
    Join-Path $env:JAVA_HOME "bin\javac.exe"
} else {
    (Get-Command javac.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1).Source
}
if (-not $javac -or -not (Test-Path -LiteralPath $javac -PathType Leaf)) {
    throw "javac not found; set JAVA_HOME to a JDK 17+ or put javac.exe on PATH"
}
$java = Join-Path (Split-Path -Parent $javac) "java.exe"

$output = Join-Path $repo "build\tmp-test\video-loop"
$classes = Join-Path $output "classes"
if (Test-Path $output) { Remove-Item -Recurse -Force $output }
New-Item -ItemType Directory -Force -Path $classes | Out-Null

$sources = @(
    (Join-Path $repo "app\src\main\java\com\nativeruntimetest\VideoClock.java"),
    (Join-Path $repo "app\src\main\java\com\nativeruntimetest\VideoLoopGate.java"),
    (Join-Path $scriptDir "com\nativeruntimetest\VideoLoopTest.java")
)
foreach ($s in $sources) {
    if (-not (Test-Path $s)) { throw "Missing source: $s" }
}

& $javac --release 17 -d $classes @sources
if ($LASTEXITCODE -ne 0) { throw "javac failed with exit code $LASTEXITCODE" }

& $java -cp $classes com.nativeruntimetest.VideoLoopTest
$testExit = $LASTEXITCODE
Remove-Item -Recurse -Force $output
if ($testExit -ne 0) { throw "video loop test failed with exit code $testExit" }

Write-Host "VIDEO_LOOP_TEST_OK"
