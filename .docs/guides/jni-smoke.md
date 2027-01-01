# JNI smoke-тест NativeFiles (DEX, без устройства)

- Статус: предложено
- Источники: [NativeFiles.java](../../app/src/main/java/com/nativeruntimetest/NativeFiles.java), [android_files.c](../../app/src/main/cpp/platform/android_files.c), [NativeFilesSmoke.java](../../tools/tests/jni/com/nativeruntimetest/NativeFilesSmoke.java), [build-test.ps1](../../tools/tests/jni/build-test.ps1)
- Проверка: сборка DEX через javac/d8; запуск на устройстве ещё не выполнялся.

## Назначение

Изолированный smoke-тест проверяет реальный JNI `NativeFiles.mount/unmount` на Android runtime без Gradle, CMake, adb и реальных игровых файлов. В DEX входят production-класс `NativeFiles` и тестовый класс `NativeFilesSmoke` из пакета `com.nativeruntimetest`.

## Сборка

```powershell
.\tools\tests\jni\build-test.ps1
```

Выход: `build/checks/jni-smoke/classes.dex`. Точка входа: `com.nativeruntimetest.NativeFilesSmoke`.

## Что проверяется

- успешный mount на собственном синтетическом коротком файле;
- закрытие оригинального descriptor без владения им нативным кодом;
- повторный mount и двойной unmount без падения;
- отрицательные случаи: null-массивы, разная длина, пустые массивы, дубли путей, абсолютный путь, traversal, пустой путь, отрицательный FD, закрытый FD.

## Запуск позже, по разрешению

Библиотеку `libnativeruntime.so` нужно извлечь из свежего тестового APK во временную папку без root. Затем выполнить app_process с classpath на DEX и `-Djava.library.path` на папку библиотеки, передав рабочий каталог. Само устройство сейчас не используется.

## Ограничения

- Тест не запускался на SM-G988B.
- Не проверяются pk_file read_at, SAF, Gradle/CMake и release-сборка.
- При отсутствии `libnativeruntime.so` smoke-тест завершится с ошибкой загрузки библиотеки.