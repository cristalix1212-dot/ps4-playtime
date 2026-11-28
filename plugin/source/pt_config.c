#include "pt_config.h"
#include "pt_format.h"
#include "pt_platform.h"

#include <string.h>

#define CONFIG_MAX 2048u

static char g_cfg_buf[CONFIG_MAX];

static uint32_t parse_u32(const char *s, uint32_t fallback)
{
    uint32_t v = 0;
    int digits = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    while (*s >= '0' && *s <= '9')
    {
        uint32_t d = (uint32_t)(*s - '0');
        if (v > 1000000u)
            return fallback;
        v = v * 10u + d;
        digits = 1;
        s++;
    }
    return digits ? v : fallback;
}

static const char *skip_space(const char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    return s;
}

void pt_config_defaults(pt_config *cfg)
{
    if (!cfg)
        return;
    cfg->checkpoint_minutes = PT_DEFAULT_CHECKPOINT_MIN;
    cfg->min_session_seconds = PT_DEFAULT_MIN_SESSION;
}

void pt_config_load(pt_config *cfg)
{
    size_t len = 0;
    char *line;
    char *end;

    if (!cfg)
        return;
    pt_config_defaults(cfg);
    if (pt_file_read(PT_CONFIG_PATH, g_cfg_buf, sizeof(g_cfg_buf) - 1, &len) != 0)
        return;
    g_cfg_buf[len] = '\0';

    line = g_cfg_buf;
    while (line && *line)
    {
        char *eq;
        const char *key;
        const char *val;
        size_t klen;

        end = strchr(line, '\n');
        if (end)
            *end++ = '\0';

        key = skip_space(line);
        if (*key == ';' || *key == '#' || *key == '\0')
        {
            line = end;
            continue;
        }
        eq = strchr(key, '=');
        if (!eq)
        {
            line = end;
            continue;
        }
        *eq = '\0';
        val = skip_space(eq + 1);
        klen = strlen(key);
        while (klen && (key[klen - 1] == ' ' || key[klen - 1] == '\t'))
            klen--;

        if (klen == 18 && strncmp(key, "checkpoint_minutes", 18) == 0)
        {
            uint32_t v = parse_u32(val, cfg->checkpoint_minutes);
            if (v < PT_MIN_CHECKPOINT_MIN)
                v = PT_MIN_CHECKPOINT_MIN;
            if (v > PT_MAX_CHECKPOINT_MIN)
                v = PT_MAX_CHECKPOINT_MIN;
            cfg->checkpoint_minutes = v;
        }
        else if (klen == 19 && strncmp(key, "min_session_seconds", 19) == 0)
        {
            uint32_t v = parse_u32(val, cfg->min_session_seconds);
            if (v > PT_MAX_MIN_SESSION)
                v = PT_MAX_MIN_SESSION;
            cfg->min_session_seconds = v;
        }
        line = end;
    }
}
