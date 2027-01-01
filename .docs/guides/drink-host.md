# Host-стенд игровой логики распития (pk_glass)

- Статус: проверено на host (MSVC/clang), без устройства
- Источники: `app/src/main/cpp/engine/core/pk_glass.c`, `pk_iostore.c`, `pk_zen.c`, `pk_uprops.c`, `pk_smesh.c`, `pk_bpclass.c`, `third_party/ooz/*`
- Стенд: `tools/tests/drink/build-test.ps1`, `tools/tests/drink/drink_test.c`, `tools/tests/drink/host_file.c`
- Артефакт: `build/host-drink/drink_test.exe`
- Память: `mem-drinkhost.nbmem`, ключ `proj:pukey:drinkhost-stand`

## Что проверяется
- Реальная инициализация `PkGlassSys` из локальных данных игры: `pk_ios_open` (`PUKEY...Windows.utoc`, `global.utoc`), `pk_schema_load(..., &gios)`, `pk_glass_init`.
- Реальные функции: `pk_glass_add`, `pk_glass_open`, `pk_glass_wait_select`, `pk_glass_input`, `pk_glass_select`, `pk_glass_tap`, `pk_glass_value`, `pk_glass_hide_after_pick`, `pk_glass_fx`, `pk_glass_board_init/show/hide/focus/count/offset`, `pk_glass_shuffle_play`, `pk_glass_permute`, `pk_glass_take_selected`, `pk_glass_reset`, `pk_glass_remove_all`, `pk_glass_update`.
- Синтетические входные контроллеры: направления/confirm tap, без пользовательских данных.

## Сборка и запуск
```powershell
powershell -ExecutionPolicy Bypass -File tools\tests\drink\build-test.ps1
.\build\host-drink\drink_test.exe
```

## Проверенные сценарии и числа
- Инициализация: `INIT_OK ndrinks=12 nglass=0 board_ok=0`; напиток 0: `id=10 alcohol=1`.
- Добавление/открытие/выбор: `ADD glass idx=0 value=1 alcohol=1`; `WAIT_SELECT waiting=1 picked=-1`; после `INPUT +1` picked остаётся `-1`; `CONFIRM picked=0 waiting=0 fb=3 fb_done=0`; `PICK_DUR=0.375000`.
- Тап: `TAP after: waiting=0 picked=1`.
- Значение/порог: `value with mult 2 = 2`; `VALUE_CLAMP high=99`, `VALUE_CLAMP low=-99`.
- Скрытие после выбора: `HIDE_PICK set hidden=0`; после обновления `hidden=1`.
- Доска: после `0.250` с `a=1.000000 count=3 focused=-1 offset=-150.000`; фокус 1 -> `focused=1`; `BOARD_HIDE dir=-1`.
- Перемешивание: `SHUFFLE_PLAY rc=0 sh_active=1 sh_done=0 sh_len=1.167`; `SHUFFLE_DONE t=1.170 sh_done=1 sh_ev=7`.
- `pk_glass_permute` identity сохраняет `drink_id`: 10, 60, 30.
- Забор выбранных: после `pk_glass_select(...,1/2)` `TAKE by1 rc=1 drink_id=10 alcohol=1 n=1`, `TAKE by2 rc=1 drink_id=60 alcohol=1 n=0`, повторный `TAKE by1 again rc=0`.
- Сброс: `RESET n=0`.
- Детерминизм `pk_glass_update` за 1.0 с: ring_rot по 30/60/90/120/240 тиков: `3.041940451`, `3.041945696`, `3.041934490`, `3.041935205`, `3.041956425`; irregular `3.041942358`; `MAX_RING_DIFF=0.000015974`. `wob0` практически одинаков (`1.430571198` и вариации ~2.5e-6).

## Фактическое распитие (production counters)
- Проверены реальные `pkt_drink_player` (`pk_trick.c:690`), `pkt_drink_fam` (`pk_trick.c:673`), `pkt_would_bust_player` (`pk_trick.c:682`) на синтетическом `PkMainGame` (без assets/UI).
- Проверки: dry-run не меняет счётчик; commit `2+2` -> `player_alcohol=4`, return 4; порог `3+2>=5` -> `would_bust=1`, bust; Fam `2+2` при max 5 -> `fam_alcohol=5`, bust; отрицательный глоток `-3` при 4 -> 1, без bust.
- Assertions в `drink_test.c` и ненулевой exit при ошибке (`FAILURES=0`).

## Непокрытые ветки
- `st_selected_both` (`pk_maingame.c:3287`) и другие `st_*`: требуют `PkChobi`, `PkHud`, `PkWidgetSys`, assets и module link; host-попытка include-original упёрлась в 129 неразрешённых внешних символов (pk_glass_*, pk_widget_*, pk_chobi_*, pk_hud_*, pk_progress_*, pk_soul_*, pk_rabbit_*, pk_text_*, pk_board_*, pk_trophy_* и др.).
- Доказанный путь заканчивается на `pkt_drink_player`/`pkt_drink_fam` commit (`pk_trick.c:690`/`673`); внешний недоступный сигнал — результат `st_selected_both`/`pk_maingame_update` с реальным `PkChobi`/host callbacks.
- Причина: требуется runtime-хост (текст, Chobi, виджеты, сохранения, callbacks `PkMainGameHost`/`PkWHost`) и asset-сцена; без устройства/Android runtime не запускается в host-стенде.
- `pk_glass_init_step` покрыт через полный `pk_glass_init`, но частичная загрузка по кадрам не тестируется отдельно.
- Сетевой/adb/Gradle/CMake не использовались.

## Ограничения
- Стенд использует локальные данные `build/local-pukey-data` (read-only), ничего не распаковывает и не скачивает.
- Результаты host не равны сценарию на телефоне; визуальные/эффекты не проверялись.