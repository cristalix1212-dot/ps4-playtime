# Architecture notes

## Trust boundaries

```
game process (untrusted, can be killed at any time)
  └── playtime_tracker.prx
        ├── GoldHEN SDK syscall 500 -> proc_info (title id, path)
        ├── /app0 or /user/appmeta param.sfo -> display name
        ├── /data/GoldHEN/playtime/session.bin  (pending truth)
        └── /data/GoldHEN/playtime/playtime.bin (aggregate truth)

viewer process (separate)
  └── reads playtime.bin + session.bin, writes JSON only
```

The plugin never trusts the aggregate blindly: magic, version, sizes, count and
CRC32 are checked before use. A corrupt aggregate is preserved as `.bad`; a
newer version is never overwritten.

## Session state machine

```
IDLE
  | plugin_load + valid title
  v
ACTIVE --checkpoint timer--> ACTIVE (journal rewritten)
  | atexit / plugin_unload / module_stop
  v
FINALIZED (journal merged once, then unlinked)

ACTIVE --process killed--> ORPHAN journal
  | next plugin_load
  v
RECOVERED (merged once via journal id) --> ACTIVE (new session)
```

`last_merged_id` is the idempotency token. The merge order is:

1. write final journal (durable pending value),
2. update aggregate and `last_merged_id`,
3. atomic save aggregate,
4. unlink journal.

If step 3 or 4 fails, the journal remains. On the next start the same id is
recognized or retried; the aggregate is not double-counted.

## Time domains

| Clock | Suspend | Use |
|---|---|---|
| `CLOCK_REALTIME` | continues | `last_played`, journal timestamps |
| `CLOCK_MONOTONIC` | stops | **play time**, checkpoints |
| `CLOCK_BOOTTIME` | continues | diagnostics/future migration only |

`active = (mono_now - mono_start) / 1e9`. If `CLOCK_MONOTONIC` is unavailable,
the fallback is wall time; this is documented as a degraded path.

## Concurrency

- One `volatile int` spin lock guards session finalization/journal writes.
- The checkpoint thread sleeps in `sceKernelSleep`; it does not spin.
- `pt_session_end` takes the lock with a 2-second timeout. If it cannot acquire
  it (e.g., disk hang), it leaves the journal and returns instead of hanging the
  game process.

## Size strategy

- No STL, exceptions, RTTI, heap allocation in the plugin.
- Static `pt_stats` array (256 × 104 bytes) is the largest object.
- The aggregate is read directly into the in-memory struct; there is no second
  26 KiB scratch copy.
- The v0 migration scratch is 10 KiB and is used only for old files.
- SFO is parsed from an 8 KiB static buffer; normal `param.sfo` is ~1–4 KiB.
- `--gc-sections`, `-Os`, `--strip-debug`; PRX is ~54 KB, mostly the OpenOrbis
  CRT/fself baseline (~52 KB for an empty PRX).
