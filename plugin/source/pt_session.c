/*
 * Session accounting.
 *
 * The hot path is event driven: plugin_load starts one interval, the optional
 * helper thread wakes every checkpoint_minutes and rewrites only the 128-byte
 * journal, and process exit finalizes once.  There is no polling of the game
 * and no disk I/O while the game is running apart from that rare checkpoint.
 *
 * Rest mode: CLOCK_MONOTONIC on Orbis/FreeBSD stops while the system is in
 * standby, so "mono now - mono start" is exactly the awake/play time.  We also
 * sample CLOCK_BOOTTIME at start up for diagnostics, but never add it to the
 * total.  If a future firmware changes that clock domain, CLOCK_BOOTTIME is
 * available for a migration; the journal keeps the wall-clock start so no
 * data is lost either way.
 */
#include "pt_session.h"
#include "pt_platform.h"

#include <fcntl.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

#define LOCK_TIMEOUT_US 2000000
#define LOCK_POLL_US    1000

typedef struct pt_session
{
    int active;
    int finalized;
    int thread_started;
    uint64_t id;
    char title_id[PT_TITLE_ID_MAX];
    char name[PT_NAME_MAX];
    uint64_t start_wall;
    uint64_t start_mono;
    uint64_t start_boot;
} pt_session;

static pt_stats g_stats;
static pt_session g_session;
static pt_config g_cfg;
static volatile int g_lock;
static int g_instance_fd = -1;
static volatile uint64_t g_last_mono_ns;

/* System service event used by the rest-mode watcher.  The type layout is
 * documented by the PS4 SDK: int32 eventType followed by an 8 KiB payload. */
typedef struct
{
    int32_t event_type;
    uint32_t pad;
    uint8_t payload[8192];
} SystemServiceEvent;

extern int sceSystemServiceReceiveEvent(SystemServiceEvent *event);
static char g_bad_path[96];

/* GoldHEN can inject [default] plugins into more than the main game process.
 * Without this, several local processes would each add their own session to
 * the same title.  Keep one exclusive flock for the lifetime of the tracker;
 * the kernel drops it automatically when the process dies. */
static int instance_lock_take(void)
{
    int fd;

    pt_dir_ensure(PT_DIR);
    fd = open(PT_DIR "/tracker.lock", O_RDWR | O_CREAT, 0666);
    if (fd < 0)
    {
        sceKernelDebugOutText(0, "[playtime] instance lock open failed\n");
        return 0;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0)
    {
        close(fd);
        sceKernelDebugOutText(0, "[playtime] instance lock busy or unsupported\n");
        return 0;
    }
    g_instance_fd = fd;
    return 1;
}

static void instance_lock_drop(void)
{
    if (g_instance_fd >= 0)
    {
        close(g_instance_fd);
        g_instance_fd = -1;
    }
}

static int lock_take(uint32_t timeout_us)
{
    uint32_t waited = 0;
    while (__sync_lock_test_and_set(&g_lock, 1))
    {
        if (waited >= timeout_us)
            return 0;
        sceKernelUsleep(LOCK_POLL_US);
        waited += LOCK_POLL_US;
    }
    return 1;
}

static void lock_drop(void)
{
    __sync_lock_release(&g_lock);
}

static void copy_str(char *dst, size_t dst_size, const char *src)
{
    size_t i = 0;
    if (!dst || dst_size == 0)
        return;
    if (src)
    {
        while (src[i] && i + 1 < dst_size)
        {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static int valid_title_id(const char *id)
{
    size_t i;
    if (!id)
        return 0;
    for (i = 0; i < PT_TITLE_ID_MAX && id[i]; i++)
    {
        char c = id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return i >= 4 && i < PT_TITLE_ID_MAX;
}

static uint32_t journal_crc(const pt_journal *j)
{
    pt_journal tmp = *j;
    tmp.crc = 0;
    return pt_crc32(&tmp, sizeof(tmp));
}

static int journal_load_path(const char *path, pt_journal *out)
{
    size_t len = 0;
    int rc = pt_file_read(path, out, sizeof(*out), &len);
    if (rc != 0)
        return rc;
    if (len != sizeof(*out) || out->magic != PT_JOURNAL_MAGIC ||
        out->version != PT_FORMAT_VERSION)
        return -1;
    if (journal_crc(out) != out->crc)
        return -1;
    out->title_id[PT_TITLE_ID_MAX - 1] = '\0';
    out->name[PT_NAME_MAX - 1] = '\0';
    return 0;
}

static void journal_clear(void)
{
    pt_file_unlink(PT_JOURNAL_PATH);
    pt_file_unlink(PT_JOURNAL_BAK);
}

static int journal_load(pt_journal *out)
{
    int rc = journal_load_path(PT_JOURNAL_PATH, out);
    if (rc == 0)
        return 0;
    rc = journal_load_path(PT_JOURNAL_BAK, out);
    if (rc == 0)
    {
        pt_file_copy_atomic(PT_JOURNAL_BAK, PT_JOURNAL_PATH, PT_DIR "/.restore.tmp");
        return 0;
    }
    return rc == 1 ? 1 : -1;
}

static int journal_store(const pt_session *s, uint64_t active_seconds)
{
    pt_journal j;
    memset(&j, 0, sizeof(j));
    j.magic = PT_JOURNAL_MAGIC;
    j.version = PT_FORMAT_VERSION;
    j.id = s->id;
    copy_str(j.title_id, sizeof(j.title_id), s->title_id);
    copy_str(j.name, sizeof(j.name), s->name);
    j.start_wall = s->start_wall;
    j.last_wall = pt_wall_seconds();
    j.active_seconds = active_seconds;
    j.crc = journal_crc(&j);
    if (pt_file_exists(PT_JOURNAL_PATH))
        pt_file_copy_atomic(PT_JOURNAL_PATH, PT_JOURNAL_BAK, PT_JOURNAL_BAK_TMP);
    return pt_file_write_atomic(PT_JOURNAL_PATH, PT_JOURNAL_TMP, &j, sizeof(j));
}

static uint64_t session_active_seconds(const pt_session *s)
{
    uint64_t now, wall;
    if (!s)
        return 0;

    now = pt_mono_ns();
    if (now && s->start_mono && now >= s->start_mono)
        return (now - s->start_mono) / 1000000000ull;

    /* CLOCK_MONOTONIC unavailable: wall time is the only fallback.  In that
     * case a rest-mode interval can be overcounted; this path is not expected
     * on Orbis, but it keeps the plugin alive if a firmware stubs the clock. */
    wall = pt_wall_seconds();
    if (wall >= s->start_wall)
        return wall - s->start_wall;
    return 0;
}

static uint64_t make_id(uint64_t wall, uint64_t mono)
{
    uint64_t id = (wall * 1000000000ull) ^ (pt_process_id() << 32) ^ (mono & 0xffffffffull);
    return id ? id : 1;
}

static void preserve_bad_stats(void)
{
    snprintf(g_bad_path, sizeof(g_bad_path), "%s", PT_DIR "/playtime.bin.bad");
    sceKernelRename(PT_STATS_PATH, g_bad_path);
}

static int add_session_to_stats(pt_stats *stats, const char *title_id, const char *name,
                                uint64_t seconds, uint64_t start_wall, uint64_t id,
                                uint32_t min_seconds)
{
    pt_record *rec;

    if (seconds < min_seconds || seconds == 0)
        return 0; /* nothing worth persisting; the journal can be dropped */

    stats->header.last_merged_id = id;
    rec = pt_stats_get(stats, title_id, name);
    if (!rec)
        return -1;
    rec->total_seconds += seconds;
    rec->last_session_seconds = seconds > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)seconds;
    if (rec->sessions < 0xFFFFFFFFu)
        rec->sessions++;
    if (start_wall > rec->last_played)
        rec->last_played = start_wall;
    return pt_stats_save(stats);
}

static int recover_journal(void)
{
    pt_journal j;
    int rc;
    int saved;

    rc = journal_load(&j);
    if (rc == 1)
        return 0;
    if (rc != 0)
    {
        /* Corrupt journal: keep it for inspection, never let it block play. */
        sceKernelRename(PT_JOURNAL_PATH, PT_DIR "/session.bin.bad");
        return 0;
    }

    if (j.id == 0 || j.id == g_stats.header.last_merged_id)
    {
        journal_clear();
        return 0;
    }

    if (!valid_title_id(j.title_id))
    {
        journal_clear();
        return 0;
    }

    saved = add_session_to_stats(&g_stats, j.title_id, j.name, j.active_seconds, j.start_wall,
                                 j.id, g_cfg.min_session_seconds);
    if (saved != 0)
    {
        /* Keep the journal: the next launch can retry instead of losing it. */
        return -1;
    }
    journal_clear();
    return 0;
}

static void notify_resume(void)
{
    static OrbisNotificationRequest req;
    memset(&req, 0, sizeof(req));
    req.type = NotificationRequest;
    req.useIconImageUri = 1;
    req.targetId = -1;
    strncpy(req.message, "OrbisPlaytime: hello, I am working (resume)",
            sizeof(req.message) - 1);
    strncpy(req.iconUri, "cxml://psnotification/tex_icon_system",
            sizeof(req.iconUri) - 1);
    sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static void debug_log(const char *tag, uint64_t active)
{
    char buf[256];
    int n = snprintf(buf, sizeof(buf),
                     "%s active=%llu mono=%llu proc=%llu boot=%llu wall=%llu start_mono=%llu\n",
                     tag, (unsigned long long)active,
                     (unsigned long long)pt_mono_ns(),
                     (unsigned long long)sceKernelGetProcessTime(),
                     (unsigned long long)pt_boot_ns(),
                     (unsigned long long)pt_wall_seconds(),
                     (unsigned long long)g_session.start_mono);
    if (n > 0)
        pt_file_write_atomic(PT_DIR "/debug.txt", PT_DIR "/.debug.tmp", buf,
                             (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1);
}

static void backup_tick(void)
{
    if (pt_file_exists(PT_STATS_PATH))
        pt_file_copy_atomic(PT_STATS_PATH, PT_STATS_BAK, PT_STATS_BAK_TMP);
    if (pt_file_exists(PT_JOURNAL_PATH))
        pt_file_copy_atomic(PT_JOURNAL_PATH, PT_JOURNAL_BAK, PT_JOURNAL_BAK_TMP);
}

static void *checkpoint_thread(void *arg)
{
    uint32_t elapsed = 0;
    uint32_t backup_elapsed = 0;
    uint64_t prev_boot = pt_boot_ns();
    uint64_t prev_mono = pt_mono_ns();

    (void)arg;
    for (;;)
    {
        uint64_t boot, mono;
        uint32_t period = g_cfg.checkpoint_minutes * 60u;
        if (period == 0)
            period = 360;

        /* Wake once a second so a resume from rest mode is visible promptly.
         * The disk checkpoint itself still happens only every period. */
        sceKernelSleep(1);
        if (!g_session.active || g_session.finalized)
            break;

        boot = pt_boot_ns();
        mono = pt_mono_ns();
        if (boot > prev_boot && mono > prev_mono)
        {
            uint64_t boot_gap = boot - prev_boot;
            uint64_t mono_gap = mono - prev_mono;

            /* If BOOTTIME advanced much more than MONOTONIC, the console was
             * in rest mode.  If MONOTONIC also advanced, it includes rest
             * time, so shift the session start forward to exclude it. */
            if (boot_gap > mono_gap + 2000000000ull)
            {
                if (mono_gap > 2000000000ull)
                    g_session.start_mono += mono_gap;
                notify_resume();
            }
        }
        prev_boot = boot;
        prev_mono = mono;
        g_last_mono_ns = mono;

        if (++backup_elapsed >= 30)
        {
            backup_elapsed = 0;
            backup_tick();
        }

        if (++elapsed >= period)
        {
            elapsed = 0;
            pt_session_checkpoint();
        }
    }
    return NULL;
}

static void *resume_thread(void *arg)
{
    static SystemServiceEvent ev;

    (void)arg;
    for (;;)
    {
        int rc;
        memset(&ev, 0, sizeof(ev));
        rc = sceSystemServiceReceiveEvent(&ev);
        if (!g_session.active || g_session.finalized)
            break;
        if (rc == 0 && ev.event_type == 0x10000000 /* ON_RESUME */)
        {
            uint64_t now = pt_mono_ns();
            if (g_last_mono_ns && now > g_last_mono_ns + 5000000000ull)
                g_session.start_mono += now - g_last_mono_ns;
            g_last_mono_ns = now;
            notify_resume();
        }
        else
        {
            sceKernelSleep(1);
        }
    }
    return NULL;
}

int pt_session_start(const pt_config *cfg, const char *title_id, const char *name)
{
    int rc;
    OrbisPthread tid;

    if (!cfg || !valid_title_id(title_id))
        return 0;

    memset(&g_session, 0, sizeof(g_session));
    g_cfg = *cfg;

    rc = pt_stats_load(&g_stats);
    if (rc == -2)
        return 0; /* file from a newer version: do not overwrite it */
    if (rc == 1)
        memset(&g_stats, 0, sizeof(g_stats));
    else if (rc != 0)
    {
        preserve_bad_stats();
        memset(&g_stats, 0, sizeof(g_stats));
    }

    g_stats.header.magic = PT_STATS_MAGIC;
    g_stats.header.version = PT_FORMAT_VERSION;
    g_stats.header.header_size = PT_STATS_HEADER_SIZE;
    g_stats.header.record_size = PT_RECORD_SIZE;

    if (!instance_lock_take())
        return 0;

    if (!lock_take(LOCK_TIMEOUT_US))
    {
        instance_lock_drop();
        return 0;
    }
    if (recover_journal() != 0)
    {
        lock_drop();
        instance_lock_drop();
        return 0;
    }
    lock_drop();

    g_session.active = 1;
    g_session.finalized = 0;
    g_session.start_wall = pt_wall_seconds();
    g_session.start_mono = pt_mono_ns();
    g_session.start_boot = pt_boot_ns();
    g_session.id = make_id(g_session.start_wall, g_session.start_mono);
    copy_str(g_session.title_id, sizeof(g_session.title_id), title_id);
    copy_str(g_session.name, sizeof(g_session.name), name && name[0] ? name : title_id);

    /* A crash between here and the first checkpoint loses at most this
     * zero-length session, not the previous history. */
    if (journal_store(&g_session, 0) != 0)
        sceKernelDebugOutText(0, "[playtime] journal write failed at start\n");

    /* Use the default thread attributes, like VCFG/frame_logger.  A custom
     * attr with a reduced stack was not portable on the GoldHEN loader. */
    if (scePthreadCreate(&tid, NULL, checkpoint_thread, NULL, "playtime_ckpt") == 0)
    {
        g_session.thread_started = 1;
        scePthreadDetach(tid);
        sceKernelDebugOutText(0, "[playtime] checkpoint thread started\n");
    }
    else
    {
        sceKernelDebugOutText(0, "[playtime] checkpoint thread failed\n");
    }

    g_last_mono_ns = pt_mono_ns();
    if (scePthreadCreate(&tid, NULL, resume_thread, NULL, "playtime_resume") == 0)
    {
        scePthreadDetach(tid);
        sceKernelDebugOutText(0, "[playtime] resume thread started\n");
    }
    else
    {
        sceKernelDebugOutText(0, "[playtime] resume thread failed\n");
    }

    debug_log("start", 0);
    return 1;
}

void pt_session_checkpoint(void)
{
    uint64_t active;
    if (!lock_take(LOCK_TIMEOUT_US))
        return;
    if (!g_session.active || g_session.finalized)
    {
        lock_drop();
        return;
    }
    active = session_active_seconds(&g_session);
    journal_store(&g_session, active);
    debug_log("checkpoint", active);
    lock_drop();
}

void pt_session_end(void)
{
    uint64_t active;
    int saved;

    if (!g_session.active)
        return;
    if (!lock_take(LOCK_TIMEOUT_US))
        return; /* leave the journal for the next launch */
    if (g_session.finalized)
    {
        lock_drop();
        return;
    }
    g_session.finalized = 1;
    active = session_active_seconds(&g_session);
    /* Make the final value durable first.  If the aggregate save then fails,
     * the next launch recovers this exact duration. */
    journal_store(&g_session, active);
    debug_log("end", active);

    saved = add_session_to_stats(&g_stats, g_session.title_id, g_session.name, active,
                                 g_session.start_wall, g_session.id,
                                 g_cfg.min_session_seconds);
    sceKernelDebugOutText(0, saved == 0 ? "[playtime] session saved\n"
                                        : "[playtime] session save failed\n");
    if (saved == 0)
        journal_clear();
    /* If saving failed, session.bin stays and is recovered on the next start. */
    g_session.active = 0;
    lock_drop();
    instance_lock_drop();
}

int pt_session_is_active(void)
{
    return g_session.active && !g_session.finalized;
}
