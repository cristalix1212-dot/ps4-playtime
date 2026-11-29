#include "pt_format.h"
#include "pt_platform.h"

#include <stdio.h>
#include <string.h>

#define SFO_MAX_IMAGE 8192u
#define SFO_HEADER_SIZE 20u
#define SFO_ENTRY_SIZE 16u
#define SFO_MAX_ENTRIES 512u

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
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

int pt_sfo_title(const uint8_t *data, size_t len, char *out, size_t out_size)
{
    uint32_t key_table, data_table, count, i;
    uint8_t hdr[SFO_HEADER_SIZE];
    char ru[PT_NAME_MAX];
    int have_ru = 0;

    if (!data || !out || out_size == 0 || len < SFO_HEADER_SIZE)
        return 0;
    out[0] = '\0';
    ru[0] = '\0';

    memcpy(hdr, data, sizeof(hdr));
    if (rd32(hdr) != 0x46535000u) /* "\0PSF" */
        return 0;

    key_table = rd32(hdr + 8);
    data_table = rd32(hdr + 12);
    count = rd32(hdr + 16);

    if (count > SFO_MAX_ENTRIES || key_table >= len || data_table >= len ||
        key_table < SFO_HEADER_SIZE || data_table < SFO_HEADER_SIZE)
        return 0;
    if ((uint64_t)SFO_HEADER_SIZE + (uint64_t)count * SFO_ENTRY_SIZE > len)
        return 0;

    for (i = 0; i < count; i++)
    {
        const uint8_t *ent = data + SFO_HEADER_SIZE + i * SFO_ENTRY_SIZE;
        uint16_t key_off = rd16(ent);
        uint32_t data_len = rd32(ent + 4);
        uint32_t data_off = rd32(ent + 12);
        size_t key_pos = (size_t)key_table + key_off;
        size_t data_pos = (size_t)data_table + data_off;
        const char *key;
        size_t n;

        if (key_pos >= len || data_pos > len || data_len > len - data_pos)
            continue;
        key = (const char *)(data + key_pos);
        n = 0;
        while (key_pos + n < len && key[n])
            n++;
        if (strcmp(key, "TITLE_08") == 0) /* Russian localization, if present */
        {
            n = data_len;
            while (n > 0 && (data[data_pos + n - 1] == '\0' || data[data_pos + n - 1] == ' '))
                n--;
            if (n >= sizeof(ru))
                n = sizeof(ru) - 1;
            memcpy(ru, data + data_pos, n);
            ru[n] = '\0';
            have_ru = ru[0] != '\0';
            continue;
        }
        if (strcmp(key, "TITLE") != 0)
            continue;

        n = data_len;
        while (n > 0 && (data[data_pos + n - 1] == '\0' || data[data_pos + n - 1] == ' '))
            n--;
        if (n >= out_size)
            n = out_size - 1;
        memcpy(out, data + data_pos, n);
        out[n] = '\0';
    }
    if (have_ru)
    {
        size_t n = strlen(ru);
        if (n >= out_size)
            n = out_size - 1;
        memcpy(out, ru, n);
        out[n] = '\0';
        return 1;
    }
    return out[0] ? 1 : 0;
}

static char g_sfo_buf[SFO_MAX_IMAGE];
static char g_last_name_path[160] = "none";

const char *pt_last_name_path(void)
{
    return g_last_name_path;
}

static int try_sfo_path(const char *path, char *out, size_t out_size)
{
    size_t len = 0;
    if (pt_file_read(path, g_sfo_buf, sizeof(g_sfo_buf), &len) != 0)
        return 0;
    if (!pt_sfo_title((const uint8_t *)g_sfo_buf, len, out, out_size))
        return 0;
    snprintf(g_last_name_path, sizeof(g_last_name_path), "%s", path);
    return 1;
}

int pt_read_name_override(const char *title_id, char *out, size_t out_size)
{
    FILE *f;
    char line[256];

    if (!title_id || !out || out_size == 0)
        return 0;
    out[0] = '\0';
    f = fopen(PT_DIR "/names.ini", "rb");
    if (!f)
        return 0;

    while (fgets(line, sizeof(line), f))
    {
        char *p = line;
        char *eq;
        char *end;
        size_t n;

        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == ';' || *p == '#' || *p == '\0')
            continue;
        eq = strchr(p, '=');
        if (!eq || eq == p)
            continue;
        *eq = '\0';
        end = eq - 1;
        while (end >= p && (*end == ' ' || *end == '\t'))
            *end-- = '\0';
        if (strcmp(p, title_id) != 0)
            continue;

        p = eq + 1;
        while (*p == ' ' || *p == '\t')
            p++;
        end = p + strlen(p);
        while (end > p && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' ' ||
                           end[-1] == '\t'))
            end--;
        *end = '\0';
        n = strlen(p);
        if (n >= out_size)
            n = out_size - 1;
        memcpy(out, p, n);
        out[n] = '\0';
        fclose(f);
        if (out[0])
        {
            snprintf(g_last_name_path, sizeof(g_last_name_path), "%s", "names.ini");
            return 1;
        }
        return 0;
    }
    fclose(f);
    return 0;
}

int pt_read_meta_title_name(const char *title_id, char *out, size_t out_size)
{
    static const char *const patterns[] = {
        "/user/patch/%s/sce_sys/param.sfo",
        "/system_data/priv/appmeta/%s/param.sfo",
        "/user/appmeta/%s/param.sfo",
        "/mnt/ext0/user/appmeta/%s/param.sfo",
        "/user/app/%s/sce_sys/param.sfo",
        "/mnt/sandbox/pfsmnt/%s-app0/sce_sys/param.sfo",
        "/mnt/sandbox/pfsmnt/%s-app0-patch0-union/sce_sys/param.sfo",
    };
    char path[160];
    size_t i;

    if (!out || out_size == 0)
        return 0;
    out[0] = '\0';
    g_last_name_path[0] = '\0';
    snprintf(g_last_name_path, sizeof(g_last_name_path), "none");
    if (!valid_title_id(title_id))
        return 0;
    if (pt_read_name_override(title_id, out, out_size))
        return 1;

    for (i = 0; i < sizeof(patterns) / sizeof(patterns[0]); i++)
    {
        snprintf(path, sizeof(path), patterns[i], title_id);
        if (try_sfo_path(path, out, out_size))
            return 1;
    }
    out[0] = '\0';
    return 0;
}

int pt_read_title_name(const char *title_id, char *out, size_t out_size)
{
    if (!out || out_size == 0)
        return 0;
    out[0] = '\0';
    g_last_name_path[0] = '\0';
    snprintf(g_last_name_path, sizeof(g_last_name_path), "none");
    if (!valid_title_id(title_id))
        return 0;
    if (pt_read_name_override(title_id, out, out_size))
        return 1;

    /* /app0 is the correct app root inside the game process. */
    if (try_sfo_path("/app0/sce_sys/param.sfo", out, out_size))
        return 1;

    return pt_read_meta_title_name(title_id, out, out_size);
}
