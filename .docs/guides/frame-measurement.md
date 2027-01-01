# Измерение кадров через SurfaceFlinger latency

- Статус: черновик
- Источник: [../../tools/perf/frame_stats.py](../../tools/perf/frame_stats.py), [../../tools/tests/perf/test_frame_stats.py](../../tools/tests/perf/test_frame_stats.py)
- Проверка: `python -m unittest discover -s tools/tests/perf -p "test_frame_stats.py"` (10 тестов, OK); `python tools/perf/frame_stats.py <capture> --target-fps 120`

## Назначение

Офлайн-анализ сохранённого вывода `adb shell dumpsys SurfaceFlinger --latency` для конкретного слоя игры/`GLSurfaceView` на Android 13. Скрипт не вызывает adb и не требует сторонних пакетов.

## Захват обезличенных данных

Запускать только для своего пакета и своей тестовой сцены. Не публиковать URI, личные пути, серийные номера и реальные логи:

```powershell
$adb = Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe"
& $adb shell dumpsys SurfaceFlinger --latency "<package>/<layer>" > frame-capture.txt
```

Повторять захват несколько раз, чтобы перекрыть кольцевой буфер SurfaceFlinger. Сохранять только обезличенные фрагменты, нужные для воспроизведения.

## Применение

```powershell
python tools/perf/frame_stats.py frame-capture-1.txt frame-capture-2.txt --target-fps 120
python tools/perf/frame_stats.py frame-capture.txt --target-period-ns 8333333 --tolerance-ms 1.0
```

Скрипт:

- читает первую отдельную строку как период обновления в нс, а не как FPS;
- использует вторую колонку тройки timestamp как фактическое presentation time;
- отбрасывает `0` и `INT64_MAX` (pending);
- пропускает повреждённые строки;
- объединяет повторяющиеся выборки и удаляет дубликаты по presentation timestamp;
- считает `fps = (N - 1) / elapsed`;
- не удаляет длинные интервалы из median/p95/p99;
- оценивает пропуски относительно целевого периода с заданным допуском.

## Ограничения

- SurfaceFlinger показывает представленные кадры, а не время рендера приложения или логику игры.
- Кольцевой буфер обычно содержит около 128 последних кадров; один короткий захват нельзя считать доказательством стабильных 60/120 FPS.
- Синтетические и односекундные данные пригодны только для отладки парсера, но не для вывода о стабильности.
- Оценка пропусков эвристическая: `round(gap / target_period) - 1`.
- Percentiles считаются линейной интерполяцией.
- Не менять частоту/разрешение дисплея, энергосбережение или производительность ради FPS; основной FPS игры — счётчик кадров нативного рендерера за активное monotonic-время, отдельно от presented-кадров.

## Нативный счётчик GLES

Источник: [../../tools/perf/engine_stats.py](../../tools/perf/engine_stats.py), [../../tools/tests/perf/test_engine_stats.py](../../tools/tests/perf/test_engine_stats.py).

Поля `GLES_STATS`: `frames`, `intervals`, `elapsed_ns`, `render_fps`, `max_frame_ms`. Это отладочные callback-и рендерера, а не presented-кадры SurfaceFlinger и не скорость игры.

```powershell
python tools/perf/engine_stats.py gles-stats.txt
```

Агрегат считается как `sum(intervals) * 1e9 / sum(elapsed_ns)`, а не как среднее средних. Например, окна 5 с по 120 FPS и 10 с по 60 FPS дают 80 FPS. `max_frame_ms` берётся как максимум окон без процентилей и оценки пропусков.

Окна начинаются после сброса, логируются только после активного интервала и не покрывают паузы, ожидание и хвостовой неполный замер. Это диагностическая метрика демосцены, а не доказательство стабильной частоты.