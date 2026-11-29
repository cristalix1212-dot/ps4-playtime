#include "ui.h"
#include "pt_appdb.h"
#include "pt_platform.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define ROWS 8
#define ROW_H 66

static const uint32_t C_BG = 0x800D1117u;
static const uint32_t C_PANEL = 0x80161B22u;
static const uint32_t C_BORDER = 0x8030363Du;
static const uint32_t C_TEXT = 0x80E6EDF3u;
static const uint32_t C_MUTED = 0x808B949Eu;
static const uint32_t C_ACCENT = 0x8058A6FFu;
static const uint32_t C_GREEN = 0x803FB950u;
static const uint32_t C_GOLD = 0x80D29922u;

static uint16_t g_order[PT_MAX_RECORDS];

typedef struct
{
    char id[PT_TITLE_ID_MAX];
    char name[PT_NAME_MAX];
} name_cache_t;

static name_cache_t g_name_cache[PT_MAX_RECORDS];
static int g_name_cache_count;

static const char *display_name(const pt_record *r)
{
    char meta[PT_NAME_MAX];
    int i;

    if (r->name[0] && strcmp(r->name, r->title_id) != 0)
        return r->name;

    for (i = 0; i < g_name_cache_count; i++)
    {
        if (strcmp(g_name_cache[i].id, r->title_id) == 0)
            return g_name_cache[i].name;
    }

    meta[0] = '\0';
    if (!pt_read_meta_title_name(r->title_id, meta, sizeof(meta)) &&
        !pt_appdb_title(r->title_id, meta, sizeof(meta)))
    {
        snprintf(meta, sizeof(meta), "%s", r->title_id);
    }

    if (g_name_cache_count < (int)(sizeof(g_name_cache) / sizeof(g_name_cache[0])))
    {
        name_cache_t *c = &g_name_cache[g_name_cache_count++];
        snprintf(c->id, sizeof(c->id), "%s", r->title_id);
        snprintf(c->name, sizeof(c->name), "%s", meta);
        return c->name;
    }
    return r->title_id;
}

static int has_record(const pt_record *r)
{
    return r->title_id[0] != '\0';
}

int ui_game_count(const pt_stats *stats)
{
    int n = 0;
    uint32_t i;
    if (!stats)
        return 0;
    for (i = 0; i < stats->header.count && i < PT_MAX_RECORDS; i++)
        if (has_record(&stats->records[i]))
            n++;
    return n;
}

void ui_format_duration(uint64_t seconds, char *out, size_t out_size)
{
    uint64_t hours, minutes;
    if (!out || out_size == 0)
        return;
    hours = seconds / 3600u;
    minutes = (seconds % 3600u) / 60u;
    if (hours > 0)
        snprintf(out, out_size, "%lluh %llum", (unsigned long long)hours,
                 (unsigned long long)minutes);
    else
        snprintf(out, out_size, "%llum", (unsigned long long)minutes);
}

void ui_format_date(uint64_t unix_seconds, char *out, size_t out_size)
{
    time_t t;
    struct tm tmv;
    if (!out || out_size == 0)
        return;
    if (unix_seconds == 0)
    {
        snprintf(out, out_size, "never");
        return;
    }
    t = (time_t)unix_seconds;
    memset(&tmv, 0, sizeof(tmv));
    if (localtime_r(&t, &tmv) == NULL && gmtime_r(&t, &tmv) == NULL)
    {
        snprintf(out, out_size, "unknown");
        return;
    }
    snprintf(out, out_size, "%04d-%02d-%02d %02d:%02d", tmv.tm_year + 1900, tmv.tm_mon + 1,
             tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
}

static void sort_records(const pt_stats *stats)
{
    int n = 0;
    int i, j;
    for (i = 0; i < (int)stats->header.count && i < (int)PT_MAX_RECORDS; i++)
    {
        if (has_record(&stats->records[i]))
            g_order[n++] = (uint16_t)i;
    }
    for (i = 1; i < n; i++)
    {
        uint16_t v = g_order[i];
        j = i - 1;
        while (j >= 0)
        {
            const pt_record *a = &stats->records[g_order[j]];
            const pt_record *b = &stats->records[v];
            if (a->last_played > b->last_played ||
                (a->last_played == b->last_played && a->total_seconds >= b->total_seconds))
                break;
            g_order[j + 1] = g_order[j];
            j--;
        }
        g_order[j + 1] = v;
    }
}

static void panel(pt_gfx *g, int x, int y, int w, int h, uint32_t border)
{
    gfx_rect(g, x, y, w, h, C_PANEL);
    gfx_rect(g, x, y, w, 2, border);
}

static void draw_header(pt_gfx *g, const pt_stats *stats, int games, int scroll)
{
    char buf[64];
    gfx_text(g, 80, 42, 5, C_TEXT, "PLAYTIME TRACKER");
    gfx_text(g, 80, 104, 2, C_MUTED,
             "Resident GoldHEN plugin  /  data: /data/GoldHEN/playtime");

    panel(g, 80, 170, 520, 112, C_ACCENT);
    gfx_text(g, 104, 188, 2, C_MUTED, "TOTAL PLAYTIME");
    ui_format_duration(pt_stats_total_seconds(stats), buf, sizeof(buf));
    gfx_text(g, 104, 220, 5, C_TEXT, buf);

    panel(g, 620, 170, 520, 112, C_GREEN);
    gfx_text(g, 644, 188, 2, C_MUTED, "GAMES TRACKED");
    snprintf(buf, sizeof(buf), "%d / %u", games, PT_MAX_RECORDS);
    gfx_text(g, 644, 220, 5, C_TEXT, buf);

    {
        uint64_t sessions = 0;
        uint32_t i;
        for (i = 0; i < stats->header.count && i < PT_MAX_RECORDS; i++)
            if (has_record(&stats->records[i]))
                sessions += stats->records[i].sessions;
        panel(g, 1160, 170, 680, 112, C_GOLD);
        gfx_text(g, 1184, 188, 2, C_MUTED, "SESSIONS RECORDED");
        snprintf(buf, sizeof(buf), "%llu", (unsigned long long)sessions);
        gfx_text(g, 1184, 220, 5, C_TEXT, buf);
    }

    if (games > ROWS)
    {
        int page = scroll / ROWS + 1;
        int pages = (games + ROWS - 1) / ROWS;
        snprintf(buf, sizeof(buf), "%d / %d", page, pages);
        gfx_text(g, GFX_WIDTH - 80 - gfx_text_width(buf, 2), 112, 2, C_MUTED, buf);
    }
}

static void draw_table_header(pt_gfx *g)
{
    gfx_text(g, 104, 318, 2, C_MUTED, "GAME");
    gfx_text(g, 1120, 318, 2, C_MUTED, "PLAYTIME");
    gfx_text(g, 1260, 318, 2, C_MUTED, "LAST");
    gfx_text(g, 1420, 318, 2, C_MUTED, "SESSIONS");
    gfx_text(g, 1620, 318, 2, C_MUTED, "LAST PLAYED");
    gfx_rect(g, 80, 350, GFX_WIDTH - 160, 1, C_BORDER);
}

static void draw_rows(pt_gfx *g, const pt_stats *stats, int scroll, int games,
                      int selected)
{
    int row;
    if (games == 0)
    {
        const char *line1 = "No game sessions yet.";
        const char *line2 = "Install the plugin, start a game, then come back.";
        gfx_text(g, (GFX_WIDTH - gfx_text_width(line1, 5)) / 2, 480, 5, C_TEXT, line1);
        gfx_text(g, (GFX_WIDTH - gfx_text_width(line2, 3)) / 2, 555, 3, C_MUTED, line2);
        return;
    }

    for (row = 0; row < ROWS; row++)
    {
        int idx = scroll + row;
        int y = 372 + row * ROW_H;
        const pt_record *r;
        const char *display;
        char dur[32];
        char date[32];
        char sess[32];
        if (idx >= games)
            break;
        r = &stats->records[g_order[idx]];
        display = display_name(r);
        if (row & 1)
            gfx_rect(g, 80, y, GFX_WIDTH - 160, ROW_H, C_PANEL);
        if (idx == selected)
            gfx_rect(g, 80, y, 4, ROW_H, C_ACCENT);

        gfx_text_n(g, 104, y + 8, 3, C_TEXT, display, 40);
        gfx_text(g, 104, y + 38, 2, C_MUTED, r->title_id);

        ui_format_duration(r->total_seconds, dur, sizeof(dur));
        gfx_text(g, 1120, y + 18, 3, C_GREEN, dur);
        if (r->last_session_seconds)
        {
            ui_format_duration(r->last_session_seconds, dur, sizeof(dur));
            gfx_text(g, 1260, y + 18, 2, C_TEXT, dur);
        }
        else
        {
            gfx_text(g, 1260, y + 18, 2, C_MUTED, "--");
        }
        snprintf(sess, sizeof(sess), "%u", r->sessions);
        gfx_text(g, 1420, y + 18, 3, C_TEXT, sess);
        ui_format_date(r->last_played, date, sizeof(date));
        gfx_text(g, 1620, y + 18, 2, C_MUTED, date);
    }
}

static void draw_footer(pt_gfx *g, const char *toast, int plugin_status)
{
    const char *hint =
        "UP/DOWN select   CROSS delete   TRIANGLE JSON   SQUARE install";
    uint32_t dot = plugin_status == 2 ? C_GREEN : (plugin_status == 1 ? C_GOLD : 0x80F85149u);
    const char *dot_text = plugin_status == 2 ? "ON" : (plugin_status == 1 ? "SET" : "NO");
    gfx_rect(g, 80, 966, GFX_WIDTH - 160, 1, C_BORDER);
    gfx_text(g, 80, 992, 2, C_MUTED, hint);
    gfx_text(g, 1120, 992, 2, C_MUTED, "v1.5");
    gfx_text(g, 1240, 992, 2, C_MUTED, "PRX");
    /* Big, high-contrast badge inside the TV safe area. */
    gfx_rect(g, 1308, 988, 24, 24, dot);
    gfx_text(g, 1344, 992, 2, dot, dot_text);

    if (toast && toast[0])
    {
        int max_chars = 90;
        int w = gfx_text_width_n(toast, max_chars, 2) + 48;
        int x = (GFX_WIDTH - w) / 2;
        if (x < 24)
            x = 24;
        gfx_rect(g, x, 900, w, 44, C_PANEL);
        gfx_rect(g, x, 900, w, 2, C_ACCENT);
        gfx_text_n(g, x + 24, 912, 2, C_TEXT, toast, max_chars);
    }
}

int ui_record_index(const pt_stats *stats, int visible)
{
    int games = ui_game_count(stats);
    if (visible < 0 || visible >= games)
        return -1;
    return g_order[visible];
}

void ui_draw(pt_gfx *g, const pt_stats *stats, int scroll, int selected,
             const char *toast, int plugin_status)
{
    int games;
    int max_scroll;
    if (!g || !stats)
        return;
    games = ui_game_count(stats);
    max_scroll = games > ROWS ? games - ROWS : 0;
    if (scroll < 0)
        scroll = 0;
    if (scroll > max_scroll)
        scroll = max_scroll;

    sort_records(stats);
    gfx_clear(g, C_BG);
    gfx_rect(g, 0, 0, GFX_WIDTH, 6, C_ACCENT);
    draw_header(g, stats, games, scroll);
    draw_table_header(g);
    draw_rows(g, stats, scroll, games, selected);
    draw_footer(g, toast, plugin_status);
}

static int append(char *buf, size_t cap, size_t *used, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (*used >= cap)
        return -1;
    va_start(ap, fmt);
    n = vsnprintf(buf + *used, cap - *used, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *used)
        return -1;
    *used += (size_t)n;
    return 0;
}

static void json_escape(char *dst, size_t cap, const char *src)
{
    size_t o = 0;
    size_t i;
    if (!dst || cap == 0)
        return;
    for (i = 0; src && src[i] && o + 2 < cap; i++)
    {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\')
        {
            dst[o++] = '\\';
            dst[o++] = (char)c;
        }
        else if (c < 0x20)
        {
            if (o + 6 >= cap)
                break;
            snprintf(dst + o, cap - o, "\\u%04x", c);
            o += 6;
        }
        else
        {
            dst[o++] = (char)c;
        }
    }
    dst[o] = '\0';
}

int ui_export_json(const pt_stats *stats, char *msg, size_t msg_size)
{
    static char json[80000];
    size_t used = 0;
    int games;
    int i;

    if (!stats)
        return -1;
    games = ui_game_count(stats);
    sort_records(stats);

    if (append(json, sizeof(json), &used,
               "{\n  \"format\": 1,\n  \"exportedAt\": %llu,\n  \"totalSeconds\": %llu,\n"
               "  \"games\": [\n",
               (unsigned long long)pt_wall_seconds(),
               (unsigned long long)pt_stats_total_seconds(stats)) != 0)
        goto overflow;

    for (i = 0; i < games; i++)
    {
        const pt_record *r = &stats->records[g_order[i]];
        char name[256];
        char date[32];
        json_escape(name, sizeof(name), display_name(r));
        ui_format_date(r->last_played, date, sizeof(date));
        if (append(json, sizeof(json), &used,
                   "    {\"titleId\": \"%s\", \"name\": \"%s\", \"seconds\": %llu, "
                   "\"sessions\": %u, \"lastPlayed\": \"%s\"}%s\n",
                   r->title_id, name, (unsigned long long)r->total_seconds, r->sessions,
                   date, i + 1 < games ? "," : "") != 0)
            goto overflow;
    }

    if (append(json, sizeof(json), &used, "  ]\n}\n") != 0)
        goto overflow;

    if (pt_file_write_atomic(PT_JSON_PATH, PT_DIR "/.playtime.json.tmp", json, used) != 0)
    {
        snprintf(msg, msg_size, "JSON export failed (check /data permissions).");
        return -1;
    }
    snprintf(msg, msg_size, "Exported %d games to %s", games, PT_JSON_PATH);
    return 0;

overflow:
    snprintf(msg, msg_size, "JSON export too large.");
    return -1;
}


















