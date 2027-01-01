# Android video clock and lifecycle (AndroidVideoPlayer)

Статус: proposed/local fix in progress. Источник: `analysis/video-clock-audit/report.md`.

## Контракт

- `AndroidVideoPlayer` хранит timing в `VideoClock` (PTS -> `startTimeNs`, пауза, restart).
- `VideoClock.FrameGate` отклоняет stale SurfaceTexture timestamps после seek/restart.
- `setDataRootDir(String)` задаёт корень конвертированных данных (`conv/Movie/...`); если не вызван, resolver использует public `Environment.getDataDirectory()` и стандартные app-private пути. Минимальный контракт для MainActivity: вызывать `AndroidVideoPlayer.setDataRootDir(dataDir)` там же, где `NativeFiles.setDataRootDir(dataDir)`.
- `close()` не вызывает `glDelete*` при `glContextLost`; MediaCodec/extractor/Surface освобождаются.
- Аудио-поток хранит ссылку на свой `Player` и использует `Player.lastUpdateNs`, а не глобальный timestamp.

## Пределы

- A/V-синхронизация остаётся простой (audio не ждёт video PTS); масштабная переделка не выполнена.
- Поведение MediaCodec/SurfaceTexture/EGL подтверждается только на устройстве.
## Интеграция root
- Реальный путь: filesDir/pukey_data + conv/Movie/Event/T_PRERENDER_TITLE.mp4.
- Root передаётся из SafDataImporter.getDataDir(filesDir) или result.targetDir после успешного импорта.
- sDataRootDir остаётся в памяти процесса после паузы.
