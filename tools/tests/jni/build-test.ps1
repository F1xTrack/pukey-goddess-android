# Build the isolated JNI smoke-test DEX without Gradle, CMake or a device.
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

$sdk = if ($env:ANDROID_SDK_ROOT) {
    $env:ANDROID_SDK_ROOT
} elseif ($env:ANDROID_HOME) {
    $env:ANDROID_HOME
} else {
    Join-Path $env:LOCALAPPDATA "Android\Sdk"
}

$androidJar = Join-Path $sdk "platforms\android-35\android.jar"
$d8 = Join-Path $sdk "build-tools\35.0.0\d8.bat"
$output = Join-Path $root "build\checks\jni-smoke"
$classes = Join-Path $output "classes"

foreach ($required in @($androidJar, $d8)) {
    if (-not (Test-Path $required)) {
        throw "Missing required SDK file: $required"
    }
}

if (Test-Path $output) {
    Remove-Item -Recurse -Force $output
}
New-Item -ItemType Directory -Force -Path $classes | Out-Null

$sources = @(
    (Join-Path $root "app\src\main\java\com\nativeruntimetest\NativeFiles.java"),
    (Join-Path $root "tools\tests\jni\com\nativeruntimetest\NativeFilesSmoke.java")
)
foreach ($source in $sources) {
    if (-not (Test-Path $source)) {
        throw "Missing source file: $source"
    }
}

& javac --release 17 -cp $androidJar -d $classes @sources
if ($LASTEXITCODE -ne 0) {
    throw "javac failed with exit code $LASTEXITCODE"
}

$classFiles = Get-ChildItem -Path $classes -Recurse -Filter "*.class" |
    Select-Object -ExpandProperty FullName
if (-not $classFiles) {
    throw "No compiled classes found"
}

& $d8 --min-api 26 --output $output $classFiles
if ($LASTEXITCODE -ne 0) {
    throw "d8 failed with exit code $LASTEXITCODE"
}

$dex = Join-Path $output "classes.dex"
if (-not (Test-Path $dex)) {
    throw "DEX was not produced: $dex"
}

Write-Host "JNI smoke DEX: $dex"
Write-Host "Entry point: com.nativeruntimetest.NativeFilesSmoke"
Write-Host "BUILD_OK"