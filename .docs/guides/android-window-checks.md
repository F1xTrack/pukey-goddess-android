# Android window / touch click checks

## Backup policy (API 26-31+)
- `android:allowBackup="false"` remains unchanged.
- API 31+: `data_extraction_rules.xml` excludes root/file/database/sharedpref/external for cloud-backup and device-transfer.
- API 26-30: `backup_rules.xml` mirrors the same exclusions via `fullBackupContent`.
- No new backup is enabled; no personal or imported game files are backed up/restored.

## Touch click contract (`TouchGLSurfaceView`)
- `performClick()` calls `super.performClick()` and does not inject synthetic native touches.
- Native touch is sent only by `onTouchEvent` paths (ACTION_DOWN/MOVE/UP/CANCEL).
- Click is reported only for a single completed tap: ACTION_UP, no movement beyond touch slop, no cancel, no multitouch, no hold beyond `ViewConfiguration.getTapTimeout()`.
- Multitouch (ACTION_POINTER_DOWN or multiple active pointers) cancels the pending tap.
- `performClick()` is invoked from `onTouchEvent` after helper methods set `clickPending`, so Lint sees the call directly in `onTouchEvent`.
