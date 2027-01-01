# Безопасные автономные тесты устройства
**Статус:** проверено на разрешённом SM-G988B; результаты в локальных отчётах.
**Источник:**
- [../../tools/tests/audio/audio_test.c](../../tools/tests/audio/audio_test.c)
- [../../tools/tests/audio/CMakeLists.txt](../../tools/tests/audio/CMakeLists.txt)
- [../../tools/tests/io/files_test.c](../../tools/tests/io/files_test.c)
- [../../tools/tests/io/build-test.ps1](../../tools/tests/io/build-test.ps1)
**Проверка:** Audio PCM16 48000 Гц, 2 канала, тишина, invalid args, 1024/512 frames, reopen/close. IO read-only synthetic FD, mount/open/read/pread/offset/EOF/traversal/rejects/remount.
## Предусловия
- SDK `$env:LOCALAPPDATA\Android\Sdk`; adb только полным путём.
- Один `SM_G988B`; serial не выводить/не сохранять.
- Не будить/разблокировать; не менять настройки, громкость, приложения, чужие данные.
- Только свой ELF и свой каталог `/data/local/tmp`.
## Сборка
```powershell
cmake -S tools/tests/audio -B build/checks/audio -G Ninja -DCMAKE_TOOLCHAIN_FILE="$env:LOCALAPPDATA\Android\Sdk\ndk\29.0.14206865\build\cmake\android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 -DCMAKE_BUILD_TYPE=Release
cmake --build build/checks/audio
& tools/tests/io/build-test.ps1
```
## Запуск на устройстве
```powershell
$adb = Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe"
$devices = & $adb devices -l
if (($devices | Select-String 'model:SM_G988B').Count -ne 1) { throw "expected exactly one SM-G988B" }
$serial = (($devices | Select-String 'model:SM_G988B') -split '\s+')[0]
$created = $false
$audioExit = -1
$ioExit = -1
$name = "pgd_test_" + [guid]::NewGuid().ToString("N")
$dir = "/data/local/tmp/$name"
try {
    & $adb -s $serial shell "mkdir $dir"
    if ($LASTEXITCODE -ne 0) { throw "mkdir failed: $LASTEXITCODE" }
    $created = $true
    & $adb -s $serial push build\checks\audio\audio_test "$dir/audio_test"
    if ($LASTEXITCODE -ne 0) { throw "audio push failed: $LASTEXITCODE" }
    & $adb -s $serial shell "chmod 700 $dir/audio_test"
    if ($LASTEXITCODE -ne 0) { throw "audio chmod failed: $LASTEXITCODE" }
    & $adb -s $serial shell "timeout 10 $dir/audio_test"
    $audioExit = $LASTEXITCODE
    if ($audioExit -ne 0) { throw "audio test failed: $audioExit" }
    & $adb -s $serial push build\checks\io\files_test "$dir/files_test"
    if ($LASTEXITCODE -ne 0) { throw "io push failed: $LASTEXITCODE" }
    & $adb -s $serial shell "chmod 700 $dir/files_test"
    if ($LASTEXITCODE -ne 0) { throw "io chmod failed: $LASTEXITCODE" }
    & $adb -s $serial shell "cd $dir && timeout 10 ./files_test"
    $ioExit = $LASTEXITCODE
    if ($ioExit -ne 0) { throw "io test failed: $ioExit" }
} finally {
    if ($created) {
        & $adb -s $serial shell "rm -f $dir/audio_test $dir/files_test"
        $rmExit = $LASTEXITCODE
        & $adb -s $serial shell "rmdir $dir"
        $rmdirExit = $LASTEXITCODE
        if ($rmExit -ne 0 -or $rmdirExit -ne 0) { throw "cleanup failed: rm=$rmExit rmdir=$rmdirExit" }
    }
}
```
## Проверка и ограничения
- Ожидаемые признаки: Audio `first write returned 1024`, `second write returned 512`, `SUMMARY: failures=0`, exit 0; IO `PASS: mount: valid table`, `SUMMARY: failures=0`, exit 0, stderr пусто; очистка `GONE`/`REMOVED`.
- Диагностика: нет adb/serial/unauthorized — проверить SDK, кабель, авторизацию; timeout exit 124 — зависание/AAudio; ошибка AAudio — не обходить и не менять настройки; compile errors — NDK, пути, CMake/clang.
- Уборка: только свой `$dir`, проверять `GONE/REMOVED`; без широкого `rm`; не запускать APK и не использовать реальный аудиоматериал.
- Проверен только синтаксис блоков текущей версии через `Parser::ParseInput`; команды не выполнялись, runtime-поведение и exit code не проверялись. Факты сверены с локальными отчётами.
- `analysis/` игнорируется Git: отчёты не ссылать в коммитах. Никаких подагентов, сети, G:\Steam, чужих индексов/БД.