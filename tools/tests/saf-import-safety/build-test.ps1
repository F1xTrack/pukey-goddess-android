# Build and run the isolated SAF import safety host test without Gradle/CMake/device.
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
# Fixtures live inside the project (build/ is gitignored), never in %TEMP%.
$output = Join-Path $root "build\tmp-test\saf-import-safety"
$classes = Join-Path $output "classes"
$data = Join-Path $output "data"

foreach ($required in @($androidJar)) {
    if (-not (Test-Path $required)) {
        throw "Missing required SDK file: $required"
    }
}

if (Test-Path $output) {
    Remove-Item -Recurse -Force $output
}
New-Item -ItemType Directory -Force -Path $classes | Out-Null

try {
    $sources = @(
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\DataLayout.java"),
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\SafImportValidation.java"),
        (Join-Path $root "app\src\main\java\com\nativeruntimetest\SafDataImporter.java"),
        (Join-Path $scriptDir "SafImportSafetyTest.java")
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

    & java -cp "$classes;$androidJar" com.nativeruntimetest.SafImportSafetyTest $data
    if ($LASTEXITCODE -ne 0) {
        throw "SAF import safety test failed with exit code $LASTEXITCODE"
    }
} finally {
    # Always remove the generated fixtures, even on failure.
    if (Test-Path -LiteralPath $output) {
        Remove-Item -LiteralPath $output -Recurse -Force -ErrorAction SilentlyContinue
    }
    $tmpTestParent = Split-Path -Parent $output
    if ((Split-Path -Leaf $tmpTestParent) -eq 'tmp-test' -and
        (Test-Path -LiteralPath $tmpTestParent) -and
        @(Get-ChildItem -LiteralPath $tmpTestParent -Force -ErrorAction SilentlyContinue).Count -eq 0) {
        Remove-Item -LiteralPath $tmpTestParent -Force -ErrorAction SilentlyContinue
    }
}

Write-Host "SAF_IMPORT_SAFETY_TEST_OK"