$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../..").Path
$src = "$root/app/src/main/java/com/nativeruntimetest"
$work = "$root/build/work/steam-saf-import"
$classes = "$work/test-classes"
$sdk = if ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT }
    elseif ($env:ANDROID_HOME) { $env:ANDROID_HOME }
    else { "$env:LOCALAPPDATA/Android/Sdk" }
$androidJar = "$sdk/platforms/android-35/android.jar"
if (-not (Test-Path -LiteralPath $androidJar)) { throw 'Android 35 android.jar not found' }
New-Item -ItemType Directory -Force $classes | Out-Null

& javac -encoding UTF-8 --release 17 -cp $androidJar -d $classes `
    "$src/DataLayout.java" "$src/SafImportValidation.java" "$src/SafDataImporter.java" `
    "$PSScriptRoot/SteamSafImportTest.java"
if ($LASTEXITCODE -ne 0) { throw 'Steam SAF javac failed' }
& java -cp "$classes;$androidJar" com.nativeruntimetest.SteamSafImportTest $work
if ($LASTEXITCODE -ne 0) { throw 'Steam SAF test failed' }
