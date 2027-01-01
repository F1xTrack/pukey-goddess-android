# Диагностика длинных кадров мира (`[WMUNDO]`)

- Статус: проверено на хосте, на устройстве не проверялось.
- Область/источник: `app/src/main/cpp/engine/pk_main.c`, `app/src/main/cpp/engine/gfx/pk_world.c`, `app/src/main/cpp/engine/include/pk_wundo.h`
- Проверка: синтаксис — NDK clang `-fsyntax-only`; логика — `tools/tests/world-hitch/wundo_test.c` (MSVC `/W4 /WX`, 78 проверок, 0 ошибок)

## Назначение

Минимальные диагностические таймеры только на Android, чтобы по телефонному логу отделить в фазе `mundo` вклад группы тиков, `pk_world_draw`, `pk_visdraw_*`, сцены/постобработки, квадов и медленных `get_tex`. Поведение игры, разрешение и качество не меняются; `glFinish` и новые синхронизации не добавляются; перенос `get_tex` и предзагрузка не делаются.

## Что и где измеряется

Все времена — `android_time_us()` (`CLOCK_MONOTONIC`, `platform/android_platform.c:10-14`).

| Поле | Где снимается | Что покрывает |
|---|---|---|
| `mundo_us` | `pk_main.c:4978` | `t0` до конца `apply_viewport` (та же граница, что у `draw_us_sum`, `pk_main.c:4979`) |
| `ticks_us` | `pk_main.c:4953-4960` | `sw_light_tick` + `sw_glow_tick` + `sw_post_tick` |
| `world_us` | `pk_main.c:4969-4971` | вызов `pk_world_draw` целиком (включая ранние `return`) |
| `viewport_us` | `pk_main.c:4973-4976` | `apply_viewport` |
| `init_us` | `pk_world.c:1794-1802` | `init_progs` + `glGetIntegerv(GL_VIEWPORT)` (включая ранний выход) |
| `vis_frame_us` | `pk_world.c:1808-1810` | `pk_visdraw_frame` |
| `vis_sec_us` | `pk_world.c:1032-1034` | `pk_visdraw_section` в `draw_pass` (только при активной `cell`) |
| `scene_raw_us` | `pk_world.c:1885-1895`, `1917-1919` | `pk_post_static_begin`+`draw_pass`+`emi_rects` и `draw_scene` |
| `post_us` | `pk_world.c:1911-1913`, `1929-1931` | `pk_post_begin` + `pk_post_end` |
| `quads_us` | `pk_world.c:1168`, `1236` | `draw_quads` (оба вызова из `draw_scene`, без ранних `return`) |
| `gettex_n`, `gettex_slow_n`, `slow_us`, `slow_max_us` | `pk_world.c:1177-1179` | только ветка `!tex && q->tex`: число вызовов `get_tex`, из них `>= 2000 мкс` — счётчик, сумма и максимум; без путей |

## Вложенность и сброс

- Иерархия: `mundo` = `ticks` + `world` + `viewport` (+ мелкий остаток); `world` = `init` + `vis` + `scene` + `post` + `rest`.
- `quads_us` и `vis_sec_us` снимаются ВНУТРИ `scene_raw_us`; в строке они не считаются дважды: `vis = vis_frame + vis_sec`, `scene = scene_raw - vis_sec - quads`, `rest = world - (init + vis + scene + post)` (насыщение нулём при перекрытии/выбросе, `pk_wundo_view`, `pk_wundo.h:66-87`).
- `pk_wundo_reset()` вызывается первым оператором `pk_android_frame` (`pk_main.c:3547`) до любых ранних выходов; `pk_world_draw` может выйти рано (`!init_progs`, `!vis`, `covered`) — это учтено в `mundo`/`world` как разница wall-time, а частичные суммы остаются нулевыми.
- `pk_wundo_maybe_log()` вызывается после `pk_uiw_tick()` (`pk_main.c:5078`), после метки `PK_HP_SWAP`, поэтому стоимость `pk_logf` не попадает в `mundo` этого кадра (уходит в `logica` следующего).

## Лог, порог и анти-спам

- Порог: `mundo_us >= 80000` (80 мс; `PK_WUNDO_LONG_US`).
- Частота: не чаще 1 строки в 1 с (`PK_WUNDO_MIN_GAP_US`); пропущенные длинные кадры считаются в `sup`.
- Потолок: 40 строк за сессию (`PK_WUNDO_MAX_LINES`), дальше тишина.
- Формат (одна строка, только числа, без путей/идентификаторов):
  `[WMUNDO] mundo_us=... ticks_us=... world_us=... viewport_us=... vis_us=... scene_us=... post_us=... quads_us=... rest_us=... init_us=... gettex_n=... gettex_slow_n=... slow_us=... slow_max_us=... sup=...`
- Если `gettex_n`/`gettex_slow_n` нулевые и `scene_us` мал, а `post_us`/`vis_us` велики — смотреть соответственно пост/виздроу; если `slow_us` сопоставим с `world_us` — подтверждается ленивая загрузка текстур в `draw_quads`.

## Проверка (без Gradle/CMake/ADB)

Синтаксис (реальный компилятор, NDK clang 29):
```powershell
$clang="$env:LOCALAPPDATA\Android\Sdk\ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"
$sys="$env:LOCALAPPDATA\Android\Sdk\ndk\29.0.14206865\toolchains\llvm\prebuilt\windows-x86_64\sysroot"
$inc=@("app/src/main/cpp/engine/include","app/src/main/cpp","app/src/main/cpp/platform","app/src/main/cpp/engine","app/src/main/cpp/engine/include","app/src/main/cpp/engine/core","app/src/main/cpp/engine/gfx","app/src/main/cpp/engine/audio","app/src/main/cpp/third_party/ooz","app/src/main/cpp/third_party/binkaudio","app/src/main/cpp/third_party/stb")
$a=@("--target=aarch64-linux-android26","--sysroot=$sys","-fsyntax-only","-std=gnu11","-Wall","-Wextra","-Wno-unused-parameter","-Wno-unused-function","-Wno-sign-compare"); foreach($d in $inc){ $a+="-I$d" }
& $clang @a "app/src/main/cpp/engine/pk_main.c"
& $clang @a "app/src/main/cpp/engine/gfx/pk_world.c"
```
Результат на 2026-12-31: оба файла `exit=0`.

Тест логики (MSVC x64): запустить PowerShell из **x64 Native Tools Command Prompt for Visual Studio** (компилятор `cl.exe` ищется в `PATH`).
```powershell
$tmp = Join-Path (Get-Location) "build\wundo-test"
New-Item -ItemType Directory -Force -Path $tmp | Out-Null
cl.exe /nologo /W4 /WX /I "app\src\main\cpp\engine\include" "tools\tests\world-hitch\wundo_test.c" "/Fo:$tmp\wundo_test.obj" "/Fe:$tmp\wundo_test.exe"
if ($LASTEXITCODE -ne 0) { throw "wundo_test build failed" }
& "$tmp\wundo_test.exe"
```
Результат: `wundo_test: 78 checks, 0 failures` (проверяются сброс, порог 79 999/80 000 мкс, частота 1 с, `sup`, потолок 40 строк, вложенность/насыщение, учёт медленных `get_tex` с порогом 2 мс, формат без `/` и без усечения на максимумах).

## Проверка с телефона (после отдельного согласия)

1. Собрать debug APK штатным способом (`.\gradlew.bat :app:assembleDebug --offline`) и установить на тестовое устройство.
2. Пройти маршрут: поиск в баре → туалет пешком → возвращение в бар.
3. Снять `adb logcat -s PukeyEngine | Select-String '\[WMUNDO\]'` (adb вызывать явно из `%LOCALAPPDATA%\Android\Sdk\platform-tools`). Ожидаемо ≤1 строки/с и ≤40 строк; поля — как в формате выше.

## Ограничения

- Не собран в APK и не проверен на устройстве (Gradle/ADB/CMake в этой задаче запрещены); проверены только синтаксис NDK clang и host-тест логики.
- Таймеры добавляют 2 вызова `android_time_us()` на кадр для `world`/`apply_viewport`, по 2 на каждый ленивый quad-`get_tex` (ветка `!tex && q->tex`), по 2 на секцию при активной `cell` и по 2 на `draw_quads`; на обычных кадрах без cell-секций и квадов это единицы микросекунд.
- `pk_wundo` не логирует пути; `[TEX]`-строки движка, как и раньше, могут содержать пути — их фильтрует вызывающая сторона.
