/*
 * OrbisPlaytime - resident GoldHEN plugin.
 *
 * Loaded by GoldHEN's plugin_loader into the game process.  It derives the
 * title id from the GoldHEN SDK (no polling), opens one session, and closes it
 * from atexit/plugin_unload/module_stop.  A detached helper thread wakes only
 * every checkpoint_minutes to refresh the 128-byte journal.
 */
#include "Common.h"

#include "pt_config.h"
#include "pt_format.h"
#include "pt_platform.h"
#include "pt_session.h"

#include <stdlib.h>
#include <string.h>

#define attr_module_hidden __attribute__((weak)) __attribute__((visibility("hidden")))
#define attr_public __attribute__((visibility("default")))
typedef int32_t s32;
typedef int64_t s64;

attr_public const char *g_pluginName = "playtime_tracker";
attr_public const char *g_pluginDesc = "Minimal per-title playtime tracker";
attr_public const char *g_pluginAuth = "OrbisPlaytime contributors";
attr_public uint32_t g_pluginVersion = 0x00000100; /* 1.00 */

static int g_atexit_registered;
static int g_started;
static OrbisNotificationRequest g_notify;

/* Temporary development indicator: a normal PS4 notification when the
 * plugin actually starts a session.  It proves the PRX was loaded into the
 * game process.  A persistent in-game dot would require a flip/render hook. */
static void plugin_notify(const char *text)
{
    int rc;
    memset(&g_notify, 0, sizeof(g_notify));
    g_notify.type = NotificationRequest;
    g_notify.useIconImageUri = 1;
    g_notify.targetId = -1;
    strncpy(g_notify.message, text, sizeof(g_notify.message) - 1);
    strncpy(g_notify.iconUri, "cxml://psnotification/tex_icon_system",
            sizeof(g_notify.iconUri) - 1);
    rc = sceKernelSendNotificationRequest(0, &g_notify, sizeof(g_notify), 0);
    klog("[playtime] notify rc=%x\n", rc);
}

static int is_tracked_title(const char *id)
{
    size_t len = 0;
    size_t i;

    if (!id || !id[0])
        return 0;

    /* Bound the scan: proc_info gives a 16-byte field and unsigned/fake
     * packages sometimes do not NUL-terminate it exactly where we expect. */
    while (len < PT_TITLE_ID_MAX && id[len])
        len++;
    if (len < 4 || len >= PT_TITLE_ID_MAX)
        return 0;

    /* System applications are not games.  NPX* covers the shell and daemons;
     * PLYT is this viewer.  Everything else is tracked, including unsigned
     * packages with custom title ids (TEST..., BREW..., etc.). */
    if (strncmp(id, "NPX", 3) == 0)
        return 0;
    if (strncmp(id, "PLYT", 4) == 0)
        return 0;

    for (i = 0; i < len; i++)
    {
        char c = id[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return 0;
    }
    return 1;
}

static void on_process_exit(void)
{
    pt_session_end();
}

int32_t attr_public plugin_load(int32_t argc, const char *argv[])
{
    struct proc_info info;
    pt_config cfg;
    char name[PT_NAME_MAX];
    char title_id[PT_TITLE_ID_MAX];

    (void)argc;
    (void)argv;

    klog("[playtime] plugin_load enter\n");
    plugin_notify("OrbisPlaytime: plugin loaded");
    memset(&info, 0, sizeof(info));
    memset(name, 0, sizeof(name));
    memset(title_id, 0, sizeof(title_id));

    if (sys_sdk_proc_info(&info) != 0)
    {
        klog("[playtime] proc_info failed\n");
        return 1; /* not a GoldHEN host: leave immediately */
    }

    strncpy(title_id, info.titleid, sizeof(title_id) - 1);
    klog("[playtime] title=%s path=%s\n", title_id, info.path);
    if (!is_tracked_title(title_id))
        return 1;

    pt_config_load(&cfg);
    if (!pt_read_title_name(title_id, name, sizeof(name)))
    {
        strncpy(name, title_id, sizeof(name) - 1);
        name[sizeof(name) - 1] = '\0';
    }
    klog("[playtime] name=%s source=%s\n", name, pt_last_name_path());
    {
        char nbuf[256];
        int n = snprintf(nbuf, sizeof(nbuf), "title=%s\nname=%s\nsource=%s\n",
                         title_id, name, pt_last_name_path());
        if (n > 0)
            pt_file_write_atomic(PT_DIR "/names.txt", PT_DIR "/.names.tmp",
                                 nbuf, (size_t)n < sizeof(nbuf) ? (size_t)n
                                                               : sizeof(nbuf) - 1);
    }

    {
        int started = pt_session_start(&cfg, title_id, name);
        klog("[playtime] session_start=%d\n", started);
        if (!started)
            return 1;
    }
    {
        char note[128];
        snprintf(note, sizeof(note), "OrbisPlaytime: hello, I am working (%s)", title_id);
        plugin_notify(note);
    }

    if (!g_atexit_registered)
    {
        if (atexit(on_process_exit) == 0)
            g_atexit_registered = 1;
        else
            g_atexit_registered = 0;
    }
    g_started = 1;
    return 0;
}

int32_t attr_public plugin_unload(int32_t argc, const char *argv[])
{
    (void)argc;
    (void)argv;
    if (g_started)
    {
        klog("[playtime] plugin_unload finalize\n");
        pt_session_end();
        g_started = 0;
    }
    return 0;
}

s32 attr_module_hidden module_start(s64 argc, const void *args)
{
    (void)argc;
    (void)args;
    return 0;
}

s32 attr_module_hidden module_stop(s64 argc, const void *args)
{
    (void)argc;
    (void)args;
    if (g_started)
    {
        pt_session_end();
        g_started = 0;
    }
    return 0;
}
