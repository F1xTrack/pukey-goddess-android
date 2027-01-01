# Build and run the SAF depth host tests without Gradle/CMake/device.
# Compiles overlay production files (if present) or repo files, the original
# DataLayout, the existing SAF safety test and the new saf-depth test.
param(
    [string]$OutDir = "",
    [string]$ManifestPath = "",
    [switch]$Keep
)
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$overlayRoot = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path

# Fixtures live inside the project (build/ is gitignored), never in %TEMP%.
if (-not $OutDir) {
    $OutDir = Join-Path $overlayRoot "build\tmp-test\saf-depth-test"
}

$sdk = if ($env:ANDROID_SDK_ROOT) {
    $env:ANDROID_SDK_ROOT
} elseif ($env:ANDROID_HOME) {
    $env:ANDROID_HOME
} else {
    Join-Path $env:LOCALAPPDATA "Android\Sdk"
}
$androidJar = Join-Path $sdk "platforms\android-35\android.jar"

function Find-RepoRoot([string]$start) {
    $dir = (Resolve-Path $start).Path
    while ($true) {
        if ((Test-Path (Join-Path $dir "app\src\main\java\com\nativeruntimetest\DataLayout.java")) -and
            (Test-Path (Join-Path $dir "tools\tests\saf-import-safety\SafImportSafetyTest.java"))) {
            return $dir
        }
        $parent = Split-Path -Parent $dir
        if ([string]::IsNullOrEmpty($parent) -or $parent -eq $dir) {
            throw "Cannot find repository root from $start"
        }
        $dir = $parent
    }
}

$repoRoot = Find-RepoRoot $scriptDir

function Resolve-ProductionSource([string]$rel) {
    $overlayCandidate = Join-Path $overlayRoot $rel
    if (Test-Path $overlayCandidate) {
        return (Resolve-Path $overlayCandidate).Path
    }
    $repoCandidate = Join-Path $repoRoot $rel
    if (Test-Path $repoCandidate) {
        return (Resolve-Path $repoCandidate).Path
    }
    throw "Missing source file: $rel"
}

$validationSource = Resolve-ProductionSource "app\src\main\java\com\nativeruntimetest\SafImportValidation.java"
$importerSource = Resolve-ProductionSource "app\src\main\java\com\nativeruntimetest\SafDataImporter.java"
$dataLayoutSource = Join-Path $repoRoot "app\src\main\java\com\nativeruntimetest\DataLayout.java"
$existingTest = Join-Path $repoRoot "tools\tests\saf-import-safety\SafImportSafetyTest.java"
$depthTest = Join-Path $scriptDir "SafDepthTest.java"

# Pass an external manifest explicitly to run the 150-path comparison.
# With no manifest, run the synthetic filter checks only.
$manifest = $null
if (-not [string]::IsNullOrWhiteSpace($ManifestPath)) {
    $candidate = if ([System.IO.Path]::IsPathRooted($ManifestPath)) {
        $ManifestPath
    } else {
        Join-Path (Get-Location).Path $ManifestPath
    }
    if (-not (Test-Path -LiteralPath $candidate)) {
        throw "Missing manifest: $candidate"
    }
    $manifest = (Resolve-Path -LiteralPath $candidate).Path
}

foreach ($required in @($androidJar, $validationSource, $importerSource,
        $dataLayoutSource, $existingTest, $depthTest)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Missing required file: $required"
    }
}

$classes = Join-Path $OutDir "classes"
$data = Join-Path $OutDir "data"
if (Test-Path $OutDir) {
    Remove-Item -Recurse -Force $OutDir
}
New-Item -ItemType Directory -Force -Path $classes | Out-Null

try {
    Write-Host "production validation: $validationSource"
    Write-Host "production importer:   $importerSource"
    Write-Host "work dir:              $OutDir"
    if ($manifest) {
        Write-Host "manifest:              $manifest"
    } else {
        Write-Host "manifest:              (not provided; synthetic depth checks only)"
    }

    $sources = @($dataLayoutSource, $validationSource, $importerSource,
            $existingTest, $depthTest)
    & javac --release 17 -cp $androidJar -d $classes @sources
    if ($LASTEXITCODE -ne 0) {
        throw "javac failed with exit code $LASTEXITCODE"
    }

    & java -cp "$classes;$androidJar" com.nativeruntimetest.SafImportSafetyTest $data
    if ($LASTEXITCODE -ne 0) {
        throw "SAF import safety test failed with exit code $LASTEXITCODE"
    }

    if ($manifest) {
        & java -cp "$classes;$androidJar" com.nativeruntimetest.SafDepthTest $manifest
    } else {
        Write-Host "NOTE: 150-path manifest scenario skipped (pass -ManifestPath for it)"
        & java -cp "$classes;$androidJar" com.nativeruntimetest.SafDepthTest
    }
    if ($LASTEXITCODE -ne 0) {
        throw "SAF depth test failed with exit code $LASTEXITCODE"
    }
} finally {
    # Always remove the generated fixtures, even on failure (unless -Keep).
    if (-not $Keep -and (Test-Path -LiteralPath $OutDir)) {
        Remove-Item -LiteralPath $OutDir -Recurse -Force -ErrorAction SilentlyContinue
    }
    $tmpTestParent = Split-Path -Parent $OutDir
    if (-not $Keep -and (Split-Path -Leaf $tmpTestParent) -eq 'tmp-test' -and
        (Test-Path -LiteralPath $tmpTestParent) -and
        @(Get-ChildItem -LiteralPath $tmpTestParent -Force -ErrorAction SilentlyContinue).Count -eq 0) {
        Remove-Item -LiteralPath $tmpTestParent -Force -ErrorAction SilentlyContinue
    }
}

Write-Host "SAF_DEPTH_TEST_OK"
