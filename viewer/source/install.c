#include "install.h"

#include "pt_format.h"
#include "pt_platform.h"

#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define PRX_MAX 102400u /* matches the plugin's hard limit */
#define INI_MAX 32768u
#define PRX_PATH "/data/GoldHEN/plugins/playtime_tracker.prx"

static uint8_t g_prx[PRX_MAX];
static char g_ini[INI_MAX];

void pt_repair_permissions(void)
{
    chmod("/data/GoldHEN/plugins", 0777);
    chmod(PRX_PATH, 0777);
    chmod("/data/GoldHEN/plugins.ini", 0644);
    chmod(PT_DIR, 0777);
    chmod(PT_STATS_PATH, 0666);
    chmod(PT_JOURNAL_PATH, 0666);
    chmod(PT_STATS_BAK, 0666);
    chmod(PT_JOURNAL_BAK, 0666);
    chmod(PT_CONFIG_PATH, 0666);
}

static void set_msg(char *msg, size_t size, const char *text)
{
    if (!msg || size == 0)
        return;
    snprintf(msg, size, "%s", text);
}

static int read_prx(size_t *out_len)
{
    static const char *const paths[] = {
        "/app0/assets/playtime_tracker.prx",
        "/app0/playtime_tracker.prx",
        "/app0/sce_sys/playtime_tracker.prx",
    };
    size_t i;
    for (i = 0; i < sizeof(paths) / sizeof(paths[0]); i++)
    {
        if (pt_file_read(paths[i], g_prx, sizeof(g_prx), out_len) == 0 && *out_len > 1024)
            return 0;
    }
    return -1;
}

static char *find_default_section(char *ini)
{
    char *p = ini;
    while (p && *p)
    {
        char *line = p;
        while (*line == ' ' || *line == '\t')
            line++;
        if (*line == '[' && strncmp(line, "[default]", 9) == 0)
            return line;
        p = strchr(p, '\n');
        if (p)
            p++;
    }
    return NULL;
}

static char *section_end(char *header)
{
    char *p = strchr(header, '\n');
    if (!p)
        return header + strlen(header);
    p++;
    while (*p)
    {
        char *line = p;
        while (*line == ' ' || *line == '\t')
            line++;
        if (*line == '[')
            return p;
        p = strchr(p, '\n');
        if (!p)
            return line + strlen(line);
        p++;
    }
    return p;
}

static int update_ini(void)
{
    static const char entry[] = "/data/GoldHEN/plugins/playtime_tracker.prx\n";
    size_t len = 0;
    int rc;
    char *def;
    char *end;
    size_t insert_at;
    size_t add;

    rc = pt_file_read("/data/GoldHEN/plugins.ini", g_ini, sizeof(g_ini) - 1, &len);
    if (rc == 1)
    {
        g_ini[0] = '\0';
        len = 0;
    }
    else if (rc != 0)
    {
        return -1;
    }
    g_ini[len] = '\0';

    if (strstr(g_ini, "playtime_tracker.prx"))
        return 0;

    def = find_default_section(g_ini);
    if (def)
    {
        end = section_end(def);
        insert_at = (size_t)(end - g_ini);
        if (insert_at > 0 && g_ini[insert_at - 1] != '\n')
        {
            /* The buffer has room for the entry plus one newline. */
            if (len + 1 >= sizeof(g_ini))
                return -1;
            memmove(g_ini + insert_at + 1, g_ini + insert_at, len - insert_at + 1);
            g_ini[insert_at++] = '\n';
            len++;
        }
        add = sizeof(entry) - 1;
        if (len + add >= sizeof(g_ini))
            return -1;
        memmove(g_ini + insert_at + add, g_ini + insert_at, len - insert_at + 1);
        memcpy(g_ini + insert_at, entry, add);
        len += add;
    }
    else
    {
        static const char block[] = "\n[default]\n/data/GoldHEN/plugins/playtime_tracker.prx\n";
        add = sizeof(block) - 1;
        if (len + add >= sizeof(g_ini))
            return -1;
        memcpy(g_ini + len, block, add);
        len += add;
    }

    /* The loader accepts CRLF; keep the original bytes untouched. */
    return pt_file_write_atomic("/data/GoldHEN/plugins.ini", "/data/GoldHEN/plugins.ini.tmp",
                                g_ini, len);
}

int pt_plugin_status(void)
{
    size_t len = 0;
    if (!pt_file_exists(PRX_PATH))
        return 0;
    if (pt_file_read("/data/GoldHEN/plugins.ini", g_ini, sizeof(g_ini) - 1, &len) != 0)
        return 1;
    g_ini[len] = '\0';
    if (strstr(g_ini, "playtime_tracker.prx"))
        return 2;
    return 1;
}

int pt_install_plugin(char *msg, size_t msg_size)
{
    size_t prx_len = 0;

    if (read_prx(&prx_len) != 0)
    {
        set_msg(msg, msg_size, "PRX asset not found in /app0/assets; use FTP to copy it.");
        return -1;
    }

    pt_dir_ensure("/data/GoldHEN/plugins");
    if (pt_file_write_atomic("/data/GoldHEN/plugins/playtime_tracker.prx",
                             "/data/GoldHEN/plugins/.playtime_tracker.tmp", g_prx,
                             prx_len) != 0)
    {
        set_msg(msg, msg_size, "Cannot write /data/GoldHEN/plugins; copy the PRX by FTP.");
        return -1;
    }

    if (update_ini() != 0)
    {
        set_msg(msg, msg_size,
                "PRX installed, but plugins.ini could not be updated; add the [default] line.");
        return -1;
    }

    pt_repair_permissions();
    set_msg(msg, msg_size, "Plugin installed. Restart the game to begin tracking.");
    return 0;
}
