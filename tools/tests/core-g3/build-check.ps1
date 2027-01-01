$ErrorActionPreference = "Stop"

# Upstream pinned commit (Jenova776/pukey-goddess-vita, GPL-3.0-or-later).
$upstreamSha = "363415f6fb0090e865e8eb30593229742457296f"

$sdkRoot = $env:ANDROID_HOME
if (-not $sdkRoot) {
    $sdkRoot = $env:ANDROID_SDK_ROOT
}
if (-not $sdkRoot) {
    $sdkRoot = Join-Path $env:LOCALAPPDATA "Android\Sdk"
}
$ndkRoot = Join-Path $sdkRoot "ndk"
if (-not (Test-Path -LiteralPath $ndkRoot)) { throw "Android NDK not found under $ndkRoot" }
$ndk = Get-ChildItem -Path $ndkRoot -Directory | Sort-Object Name | Select-Object -Last 1
$ndkBin = Join-Path $ndk.FullName "toolchains\llvm\prebuilt\windows-x86_64\bin"
$clang = Join-Path $ndkBin "clang.exe"
$nm = Join-Path $ndkBin "llvm-nm.exe"
foreach ($tool in @($clang, $nm)) {
    if (-not (Test-Path -LiteralPath $tool)) { throw "tool not found: $tool" }
}

$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$cpp = Join-Path $root "app\src\main\cpp"
$platformDir = Join-Path $cpp "platform"
$coreDir = Join-Path $cpp "engine\core"
$includeDir = Join-Path $cpp "engine\include"
$outDir = Join-Path $root "build\checks\core-g3"
$upDir = Join-Path $outDir "upstream"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
New-Item -ItemType Directory -Force -Path $upDir | Out-Null

# G3 = the only src/core/*.c file left after G1/G2/G3a/G3b: pk_file.c (upstream SHA above).
# On Android its contract is already provided by the platform layer, so engine/core/pk_file.c
# is intentionally NOT created (it would duplicate pk_file_open/... with platform/android_files.c).
$g3CoreSources = @("pk_file.c")
$ucp = Join-Path $upDir "pk_file.c"
if (-not (Test-Path -LiteralPath $ucp)) {
    $url = "https://raw.githubusercontent.com/Jenova776/pukey-goddess-vita/$upstreamSha/src/core/pk_file.c"
    & curl.exe -fsSL $url -o $ucp
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $ucp)) {
        throw "cannot fetch upstream pk_file.c: $url"
    }
}
$upLines = Get-Content -LiteralPath $ucp
$vitaStart = [Array]::IndexOf($upLines, "#ifdef __vita__")
$elseAt = [Array]::IndexOf($upLines, "#else /* PC (gcc do MSYS2) */")
$psp2Lines = @()
for ($i = 0; $i -lt $upLines.Count; $i++) {
    if ($upLines[$i] -match '#include\s*<psp2/') { $psp2Lines += ($i + 1) }
}
$outsideVita = @($psp2Lines | Where-Object { $_ -le $vitaStart -or ($elseAt -gt 0 -and $_ -ge $elseAt) })
if ($outsideVita.Count -gt 0) {
    throw "upstream pk_file.c has psp2 includes outside #ifdef __vita__: $($outsideVita -join ',')"
}
Write-Host "Upstream pk_file.c: $($upLines.Count) lines; psp2 includes at lines $($psp2Lines -join ',') are all inside #ifdef __vita__ (Vita branch, not built for Android)"

$corePkFile = Join-Path $coreDir "pk_file.c"
if (Test-Path -LiteralPath $corePkFile) {
    Write-Host "NOTE: engine/core/pk_file.c exists (unexpected for Android: duplicates platform/android_files.c symbols)"
} else {
    Write-Host "G3 pk_file.c: not copied to engine/core (replaced on Android by platform/android_files.c + android_saves.c + android_pk_compat.c)"
}

# Build the Android providers of the pk_file.h contract as objects.
$providers = @(
    @{ Src = (Join-Path $platformDir "android_files.c");       Obj = "android_files.o";       Defines = @("pk_file_open", "pk_file_size", "pk_file_read_at", "pk_file_close") },
    @{ Src = (Join-Path $platformDir "android_saves.c");       Obj = "android_saves.o";       Defines = @("pk_file_replace") },
    @{ Src = (Join-Path $coreDir "android_pk_compat.c");       Obj = "android_pk_compat.o";   Defines = @("pk_android_file_replace") }
)
foreach ($p in $providers) {
    if (-not (Test-Path -LiteralPath $p.Src)) { throw "missing source: $($p.Src)" }
    $obj = Join-Path $outDir $p.Obj
    & $clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -c `
        -I $cpp -I $platformDir -I $includeDir -I $coreDir -I $upDir `
        $p.Src -o $obj
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $($p.Src) (exit $LASTEXITCODE)" }
    Write-Host "OK $(Split-Path -Leaf $p.Src) -> $obj"
}

# No VitaSDK / vitaGL symbols and the expected pk_file_* contract symbols must be defined.
$bad = 0
foreach ($p in $providers) {
    $obj = Join-Path $outDir $p.Obj
    $undef = @(& $nm -u $obj)
    if ($LASTEXITCODE -ne 0) { throw "llvm-nm -u failed: $obj" }
    $forbidden = @($undef | Where-Object { $_ -match '(^|\s)(vgl|sce)[A-Za-z0-9_]*' })
    if ($forbidden.Count -gt 0) {
        $bad += $forbidden.Count
        Write-Host "FORBIDDEN in $($p.Obj): $($forbidden -join ', ')"
    } else {
        Write-Host "NM OK $($p.Obj) (no vgl*/sce* symbols)"
    }
    $defined = @(& $nm -g --defined-only $obj | ForEach-Object { ($_ -split '\s+')[-1] })
    foreach ($sym in $p.Defines) {
        if ($defined -notcontains $sym) {
            $bad++
            Write-Host "MISSING symbol $sym in $($p.Obj)"
        } else {
            Write-Host "SYM OK $sym in $($p.Obj)"
        }
    }
}
if ($bad -gt 0) { throw "$bad problem(s) in the G3 pk_file.c providers" }

Write-Host "G3 check passed: upstream pk_file.c ($($g3CoreSources -join ', ')) is provided by 3 Android objects (no pk_file.c copy needed)"
