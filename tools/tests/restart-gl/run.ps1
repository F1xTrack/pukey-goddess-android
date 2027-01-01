$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/../../..").Path
$out = "$root/build/work/restart-gl"
New-Item -ItemType Directory -Force $out | Out-Null
$env:TMP = $env:TEMP = $out
if (!$env:VCToolsInstallDir) {
    $vs = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools"
    & cmd.exe /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
        if ($_ -match '^(INCLUDE|LIB|PATH|VCToolsInstallDir)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] }
    }
}
$sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { "$env:LOCALAPPDATA/Android/Sdk" }
$llvm = "$sdk/ndk/29.0.14206865/toolchains/llvm/prebuilt/windows-x86_64"
$cc = "$llvm/bin/clang.exe"
$cpp = "$root/app/src/main/cpp"
$flags = @('-std=c11','-O2',"-I$cpp/engine/gfx","-I$cpp/engine/include","-I$cpp/platform")
foreach ($module in 'uiw','world','post','trophyui') {
    & $cc --target=aarch64-linux-android26 @flags -Wall -Wextra -c "$cpp/engine/gfx/pk_$module.c" -o "$out/$module.o"
    if ($LASTEXITCODE) { throw "ARM64: $module" }
    Write-Host "ARM64 pk_$module.o OK"
    & $cc --target=x86_64-pc-windows-msvc @flags -D_CRT_SECURE_NO_WARNINGS -idirafter "$llvm/sysroot/usr/include" `
        "-DTEST_$module" -S -emit-llvm "$PSScriptRoot/session.c" -o "$out/$module.ll"
    if ($LASTEXITCODE) { throw "Host: $module" }
    # Internalize functions other than main so LLVM drops unrelated drawing paths.
    (Get-Content -Raw "$out/$module.ll") -replace '(?m)^define dso_local (?!.*@main\()', 'define internal ' |
        Set-Content -Encoding utf8NoBOM "$out/$module-local.ll"
    & $cc --target=x86_64-pc-windows-msvc -O2 -c "$out/$module-local.ll" -o "$out/$module.obj"
    if ($LASTEXITCODE) { throw "Codegen: $module" }
    & link.exe /nologo /opt:ref "$out/$module.obj" "/out:$out/$module.exe" libcmt.lib
    if ($LASTEXITCODE) { throw "Link: $module" }
    & "$out/$module.exe"
    if ($LASTEXITCODE) { throw "Session: $module" }
}
