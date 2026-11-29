# Changelog

## 1.5 — 2026-11-29

- **Root cause of the post-name-fix breakage:** after libjbc elevated the
  viewer to root, the PRX, plugins.ini and playtime files were created
  root-owned with a restrictive umask. The viewer could still see them
  (`PRX ON`), but the game process could not read the PRX, so GoldHEN silently
  failed to load it. It also could not read/write the stats.
- Viewer now runs `pt_repair_permissions()` after elevation, after recovery and
  after install: chmod 0777 on the PRX/plugins dir, 0644 on plugins.ini, 0666
  on stats/journal/backup files. This also repairs an already broken 1.1–1.4
  install on the next viewer launch.

## 1.4 — 2026-11-29

- The plugin now sends `OrbisPlaytime: plugin loaded` immediately at the top of
  `plugin_load`, before touching files or proc info. If that notification is
  missing, GoldHEN never loaded the PRX; if it appears but the session one does
  not, the failure is inside session start.
- Backup system from 1.3 retained.

## 1.3 — 2026-11-29

- Journal checkpoint default back to **1 minute**; the viewer merges it on the
  next open, so at most one minute is lost after a hard power cut.
- 30-second backup rotation: `playtime.bin.bak` and `session.bin.bak` keep the
  previous complete generation. Backups are written through a temp file and
  rename, never in place.
- On load, a CRC/format failure in the main file automatically falls back to
  the `.bak` and restores it. The journal path has the same fallback.
- Backups are removed together with the normal journal when a session is
  committed, so a stale backup cannot be merged twice.

## 1.2 — 2026-11-29

- Session-start and resume notifications use ASCII text again
  (`OrbisPlaytime: hello, I am working (...)`). The Cyrillic notification was
  not displayed on this console.
- Logs `sceKernelSendNotificationRequest` result to klog as
  `[playtime] notify rc=...`.

## 1.1 — 2026-11-29

- Viewer elevates with libjbc (`jbc_set_cred`) before opening stats, so it can
  read `/system_data/priv/appmeta` and `/system_data/priv/mms/app.db` without
  the game/SFO paths failing. Tracking code and timing are unchanged.
- This is the selected name solution: resolve metadata in the viewer after the
  session; the plugin only records title id + time.

## 1.0 — 2026-11-29

Первый релиз, которым можно пользоваться повседневно.

- Точный подсчёт времени по `sceKernelGetProcessTime()`; чекпоинт каждые
  6 минут, сон не считается.
- Сессия не теряется ни при закрытии игры, ни при крэше: журнал
  `session.bin` дочитывается при следующем запуске.
- Один экземпляр трекера на игру (`flock`), поэтому время не удваивается
  из-за локальных процессов.
- Вьюер: TOTAL / LAST / SESSIONS / LAST PLAYED, выбор строки и удаление
  записи (CROSS дважды), экспорт JSON (TRIANGLE), установка плагина
  (SQUARE), индикатор PRX справа снизу.
- Уведомления: старт сессии и возврат из режима сна
  (`OrbisPlaytime: привет-привет, я работаю`).
- Названия: `param.sfo` из `/app0`, `/appmeta`, `/user/patch`, sandbox,
  плюс ручной `names.ini`. У некоторых игр название пока остаётся Title ID.

## 0.13 — experimental - 2026-11-29

- Name lookup now also tries the raw kernel file API when libc `fopen` cannot
  open `/app0` or `/system_data`; adds sandbox `-app0-patch0-union` paths.
- Writes `/data/GoldHEN/playtime/names.txt` with the title id, resolved name and
  the path that succeeded (`none` if nothing worked).
- Viewer: UP/DOWN selects a game (accent bar), CROSS twice deletes the selected
  record and saves the table. Footer updated.

## 0.12 — experimental - 2026-11-29

- Name lookup now checks the real system metadata paths first:
  `/user/patch/<id>/sce_sys/param.sfo`,
  `/system_data/priv/appmeta/<id>/param.sfo`,
  `/user/appmeta/<id>/param.sfo`, external and sandbox paths.
- param.sfo parser prefers `TITLE_08` (Russian) and falls back to `TITLE`.
- The plugin stores the resolved name at session start, so the viewer does not
  need permission to read `/system_data` for new sessions.

## 0.11 — experimental - 2026-11-29

- Session time now prefers `sceKernelGetProcessTime()` over libc
  `CLOCK_MONOTONIC`. The latter was producing 32 minutes for a 6–8 minute
  session on this console.
- Rest-mode detection now also listens for
  `sceSystemServiceReceiveEvent` type `0x10000000` (ON_RESUME), not only the
  boottime/monotonic gap.
- Writes `/data/GoldHEN/playtime/debug.txt` at start/checkpoint/end with
  active, mono, process-time, boottime, wall and start_mono values.

## 0.10.1 — experimental - 2026-11-29

- Resume notification now says the requested greeting:
  `OrbisPlaytime: привет-привет, я работаю (resume)`.
- On resume, if MONOTONIC also advanced during rest, the session start is
  shifted forward by that gap so rest time is not counted as play time.
- Session-start notification uses the same greeting.

## 0.10 — experimental - 2026-11-29

- Viewer shows a LAST column (last session duration) next to total playtime and
  session count. Old records show `--`. This makes it obvious whether a large
  number is cumulative or was produced by one session.
- Resume detection: the plugin wakes once a second (disk checkpoint still every
  6 minutes) and compares CLOCK_BOOTTIME against CLOCK_MONOTONIC. After a rest
  mode resume it shows `OrbisPlaytime: resumed from rest mode`.
- If GoldHEN reloads the PRX, the existing `OrbisPlaytime: tracking ...`
  notification appears again, confirming the plugin is active.

## 0.9 — experimental - 2026-11-28

- Viewer resolves game names from `/system_data/priv/mms/app.db`
  (`tbl_appinfo.key='TITLE'`), the same source Apollo uses. This covers fake /
  unsigned packages whose `param.sfo` has no usable TITLE.
- Read-only minimal SQLite B-tree reader in `shared/pt_appdb.c`; no SQLite
  dependency and no extra plugin size.
- Resolution order in the viewer: stored name -> names.ini -> appmeta SFO ->
  app.db -> title id. Results are cached per viewer run.

## 0.8.1 — experimental - 2026-11-28

- Single-instance `flock` on `/data/GoldHEN/playtime/tracker.lock`. GoldHEN
  can inject `[default]` plugins into local game processes as well as the main
  `eboot.bin`; each instance used to add its own time. Only the first process
  now owns the tracker.
- Optional name override `/data/GoldHEN/playtime/names.ini`:
  `CUSA00557=The Last of Us Remastered`.
- Viewer name fallback for sessions whose stored name is just the title id.

## 0.8 — experimental - 2026-11-28

- Default checkpoint restored to 6 minutes (config `checkpoint_minutes`).
- Game name is resolved from `/app0/sce_sys/param.sfo`; the viewer also
  re-tries `/user/appmeta/<titleid>/param.sfo` and
  `/user/app/<titleid>/sce_sys/param.sfo` for rows whose stored name is only
  the title id.
- The viewer shows cumulative per-title time, not "last session" time; use the
  SESSIONS column to see whether a value came from more than one launch.

## 0.7.1 — experimental - 2026-11-28

- File I/O switched from raw `sceKernelOpen` to libc `fopen/fwrite/rename`,
  matching frame_logger/VCFG. The raw kernel path is unreliable from a
  sandboxed game process and could silently fail while the notification still
  appeared.
- Checkpoint thread now uses default pthread attributes (like VCFG), not a
  custom reduced stack; the custom attr path could fail on the GoldHEN loader.
- Logs `[playtime] checkpoint thread started/failed`.

## 0.7 — experimental - 2026-11-28

- Development indicator: the plugin sends a PS4 notification
  `OrbisPlaytime: tracking <TITLEID>` when a session actually starts. This
  proves the PRX is loaded into the game process.
- Default checkpoint reduced to 1 minute for the experimental build, so a
  short game session killed without atexit still leaves a recoverable value.
  Set `checkpoint_minutes=10` in config.ini for the low-wear profile.
- Viewer keeps the visible PRX badge and orphaned-journal recovery.

## 0.6.2 — experimental - 2026-11-28

- Track unsigned/fake PKG builds with custom title ids. The old filter only
  accepted CUSA/PPSA/PCAS/... prefixes, so TEST..., BREW... and other custom
  ids were silently ignored. It now accepts any 4–15 character uppercase
  alphanumeric id, except NPX* system apps and the PLYT viewer.
- Visible version string bumped to v0.6.2.

## 0.6.1 — experimental - 2026-11-28

- Moved the PRX status badge from the overscan-clipped right edge to x=1268 and
  enlarged it to 24×24 with ON/SET/NO text, so it is obvious on a TV.
- Shortened the footer hint so the version/PRX/status block does not overlap.
- Logs the computed plugin status (`0=missing 1=installed 2=enabled`) and
  plugin journal/end save failures to klog.

## 0.6 — experimental - 2026-11-28

- Tracking reliability: fsync is now best-effort (some Orbis filesystems
  return an error even though the write succeeded), and rename has a fallback
  for targets that cannot be replaced.
- The viewer now recovers an orphaned `session.bin` on startup, so a session
  is visible immediately after the game exits even if the plugin's atexit was
  not called.
- The viewer footer has a small PRX status dot: green = installed + enabled,
  gold = installed but no `plugins.ini` line, red = missing.
- Plugin logs `plugin_load`, title id and `session_start` to klog.

## 0.5 — experimental (not recommended) - 2026-11-28

This GitHub release was relabeled from 1.0.5 to 0.5. Treat it as a test build.

- Fixed `SIGBUS`/general-protection fault at the first `movaps` in
  `plugin_load`: GoldHEN's loader calls plugin entry points with a stack that
  is not 16-byte aligned for this compiler, so the PRX is now built with
  `-mstackrealign`. This is a hard crash fix, not cosmetic.
- `plugin_load`/`plugin_unload` prologues now contain `and rsp, -16`.

## 1.0.4 - 2026-11-28

- Replaced the low-resolution generated font with the public-domain classic
  8x8 bitmap font, which is readable at TV distance.
- Increased header/row typography and switched to 8 rows per page.
- Kept startup diagnostics for the next device test.

## 1.0.3 - 2026-11-28

- Fixed `sceKernelAllocateDirectMemory` returning `0x80020016` (EINVAL): the
  16.6 MiB framebuffer size is now rounded up to the required 2 MiB alignment.
- Avoided the OpenOrbis libc exit path (`SIGSYS` on `return` from `main`):
  the viewer now keeps the process alive and is closed from the PS button menu.
- Added startup `[OrbisPlaytime]` klog diagnostics for the VideoOut/direct-memory
  and pad/user/stats stages.

## 1.0.1 - 2026-11-28

- Fixed viewer boot crash `PRX_SCE_MODULE_LOAD_ERROR` by bundling the required
  `sce_module/libc.prx` and `sce_module/libSceFios2.prx` stubs in the PKG.

## 1.0.0 - 2026-11-28

- Resident GoldHEN plugin with event-driven session start/stop.
- Atomic v1 binary format with CRC32, 256 fixed records and v0 migration.
- 128-byte session journal, 10-minute default checkpoint, crash recovery.
- Rest-mode exclusion through `CLOCK_MONOTONIC`.
- Separate lightweight viewer: direct VideoOut, 8x8 Latin/Cyrillic font,
  scrolling, JSON export, one-button plugin install.
- Host tests for format, CRC, migration, recovery and suspend accounting.
- Windows and Linux/OpenOrbis build scripts, GitHub Actions release workflow.
