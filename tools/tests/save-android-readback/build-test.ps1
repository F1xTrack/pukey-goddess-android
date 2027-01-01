param(
    [string]$WslDistro = "Ubuntu-24.04"
)
$ErrorActionPreference = "Stop"

$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$root = (Resolve-Path (Join-Path $scriptDir "..\..\..")).Path
if (-not (Test-Path -LiteralPath (Join-Path $root "app\src\main\cpp\CMakeLists.txt"))) {
    throw "repo root not found from $scriptDir (got $root)"
}

$wslRoot = (wsl -d $WslDistro -- wslpath -a -u ($root -replace '\\','/')).Trim()
if (-not $wslRoot) { throw "wslpath failed" }
$script = "$wslRoot/tools/tests/save-android-readback/run-host.sh"
$cmd = "bash '$script'"
wsl -d $WslDistro -- bash -c $cmd
if ($LASTEXITCODE -ne 0) { throw "host tests failed (exit $LASTEXITCODE)" }

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) { $sdkRoot = $env:ANDROID_SDK_ROOT }
if (-not $sdkRoot) { $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
$clang = Join-Path $sdkRoot "ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
if (-not (Test-Path -LiteralPath $clang)) { throw "NDK clang not found: $clang" }
$tmpOut = Join-Path $env:TEMP "pukey-save-readback-ndk"
New-Item -ItemType Directory -Force -Path $tmpOut | Out-Null
$inc = @(
    "-I$root\app\src\main\cpp\platform",
    "-I$root\app\src\main\cpp",
    "-I$root\app\src\main\cpp\engine\include",
    "-I$root\app\src\main\cpp\engine\core",
    "-I$root\app\src\main\cpp\engine\gfx",
    "-I$root\app\src\main\cpp\platform"
)
$sources = @(
    (Join-Path $root "app\src\main\cpp\platform\android_saves.c"),
    (Join-Path $root "app\src\main\cpp\engine\core\pk_save.c"),
    (Join-Path $root "app\src\main\cpp\engine\core\pk_settings.c"),
    (Join-Path $root "app\src\main\cpp\engine\core\pk_trophy.c")
)
foreach ($src in $sources) {
    $obj = Join-Path $tmpOut ((Split-Path -Leaf $src) + ".o")
    & $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror @inc -c $src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "NDK compile failed: $src" }
}
$oldSaves = Join-Path $root "tools\tests\saves\saves_test.c"
& $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror @inc $oldSaves (Join-Path $root "app\src\main\cpp\platform\android_saves.c") -o (Join-Path $tmpOut "saves_test_arm64")
if ($LASTEXITCODE -ne 0) { throw "NDK compile failed: old saves_test" }
$oldCore = Join-Path $root "tools\tests\core\core_test.c"
& $clang --target=aarch64-linux-android26 -std=c11 -Wall -Wextra -Werror @inc -fsyntax-only $oldCore
if ($LASTEXITCODE -ne 0) { throw "NDK syntax failed: old core_test" }
Write-Host "OK: save-android-readback host tests + NDK compile passed"
