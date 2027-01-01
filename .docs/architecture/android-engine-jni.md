# JNI-мост движка: NativeEngine

Статус: реализовано и проверено компиляцией Debug/Release `.o`; на устройстве и в CMake/JNI-регистрации ещё не подключено.

## Источник и файлы

- [NativeEngine.java](../../app/src/main/java/com/nativeruntimetest/NativeEngine.java) — пакет `com.nativeruntimetest`, загрузка `nativeruntime`, 8 нативных методов: `init`, `resize`, `frame`, `pause`, `resume`, `shutdown`, `isReady`, `lastError`.
- [android_engine_jni.c](../../app/src/main/cpp/engine/android_engine_jni.c) — 8 экспортов `Java_com_nativeruntimetest_NativeEngine_*`.
- Контракт движка: `pk_engine_android.h` (`pk_android_init/resize/frame/pause/resume/shutdown/is_ready/last_error`). Пока заголовка нет, используются `#if __has_include("pk_engine_android.h")` и точные fallback-прототипы.
- Формат телеметрии совпадает с [renderer.c](../../app/src/main/cpp/renderer.c) и разбирается [engine_stats.py](../../tools/perf/engine_stats.py).

## Поведение

- `init(fbW, fbH)` вызывает `pk_android_init`; в Debug перед ним пишет `GLES_CAPS: version=...; glsl=...; maxTex=...; maxUnits=...; s3tc_dxt1=...; s3tc_dxt5=...; etc1=...; astc_ldr=...` в лог `PukeyEngine`.
- `frame()` вызывает `pk_android_frame()` только при `pk_android_is_ready() != 0` на GL-потоке; учитывает кадр после успешного вызова.
- Debug Engine FPS: `CLOCK_MONOTONIC`, окно ≥5 с, счёт `frames = intervals + 1`, лог `GLES_STATS: frames=%lu intervals=%lu elapsed_ns=%llu render_fps=%.3f max_frame_ms=%.3f` (тег `PukeyEngine`). `render_fps = intervals * 1e9 / elapsed_ns`.
- Сброс окна: `_Atomic int g_stats_reset_req` выставляется в `init/resize/pause/resume` и потребляется `atomic_exchange` на GL-потоке, поэтому пауза/ресайз не попадают в интервалы.
- `lastError()` возвращает `NewStringUTF` результата `pk_android_last_error()`; при `NULL` — пустую строку, при `NULL` env — `NULL`.
- В `-DNDEBUG` блоки статистики и `GLES_CAPS` исключены; `llvm-strings` release-объекта не содержит `GLES_STATS`.

## Проверка

- `javac --release 17 -cp android-35/android.jar -h build/checks/engine-jni ...` → сгенерирован `com_nativeruntimetest_NativeEngine.h`.
- NDK `clang --target=aarch64-linux-android26 -std=c11 -O2 -Wall -Wextra -Werror -I app/src/main/cpp/engine -include <header> -c` — Debug и `-DNDEBUG` Release без предупреждений; `llvm-nm` показал 8 экспортов `T Java_com_nativeruntimetest_NativeEngine_*`.
- `llvm-strings` Debug содержит строку `GLES_STATS`, Release — 0 вхождений.

## Ограничения

- `android_engine_jni.c` ещё не добавлен в `CMakeLists.txt`, а `pk_engine_android.h`/`pk_main.c` дописываются отдельно; линковка с движком и запуск на SM-G988B не выполнялись.
- Проверка счётчика на устройстве и фильтрация логов `logcat` не проводились; `GLES_CAPS` использует `glGetString(GL_EXTENSIONS)` как в `renderer.c`.
