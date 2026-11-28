/*
 * Minimal read-only reader for the PS4 app.db (SQLite 3) table
 * tbl_appinfo(titleId, key, val).
 *
 * Apollo uses a full SQLite build for this.  The viewer only needs one table,
 * so this file walks the table B-tree directly and does not link SQLite.
 * It is intentionally read-only and bounded.
 */
#include "pt_appdb.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef APPDB_PATH
#define APPDB_PATH "/system_data/priv/mms/app.db"
#endif
#define APPDB_PAGE_MAX 65536

typedef struct
{
    int pgno;
    int cell_off;
    int types[32];
    int tcount;
    int hl;
    const unsigned char *rec;
} DbCell;

static FILE *g_db;
static int g_page_size;
static long g_file_size;
static unsigned char g_page[APPDB_PAGE_MAX];
static int g_root;

static int read_varint(const unsigned char *p, unsigned long long *out)
{
    unsigned long long v = 0;
    int i;
    for (i = 0; i < 8; i++)
    {
        v = (v << 7) | (p[i] & 0x7f);
        if (!(p[i] & 0x80))
        {
            *out = v;
            return i + 1;
        }
    }
    *out = (v << 8) | p[8];
    return 9;
}

static int col_size(int t)
{
    if (t >= 1 && t <= 4)
        return t;
    if (t == 5)
        return 6;
    if (t == 6 || t == 7)
        return 8;
    if (t >= 12)
        return (t - 12) / 2;
    return 0;
}

static int col_value_offset(const DbCell *c, int idx)
{
    int off = 0;
    int i;
    for (i = 0; i < idx && i < c->tcount; i++)
        off += col_size(c->types[i]);
    return off;
}

static int col_text(const DbCell *c, int idx, char *out, size_t out_size)
{
    int t, sz, voff;

    if (!out || out_size == 0 || idx >= c->tcount)
        return 0;
    out[0] = '\0';
    t = c->types[idx];
    if (t < 13)
        return 0;
    sz = (t - 12) / 2;
    voff = col_value_offset(c, idx);
    if (sz <= 0 || c->hl + voff + sz > APPDB_PAGE_MAX)
        return 0;
    if ((size_t)sz >= out_size)
        sz = (int)out_size - 1;
    memcpy(out, c->rec + c->hl + voff, (size_t)sz);
    out[sz] = '\0';
    return 1;
}

static unsigned long long col_int(const DbCell *c, int idx)
{
    int t, voff, i;
    unsigned long long v = 0;
    if (idx >= c->tcount)
        return 0;
    t = c->types[idx];
    if (t == 8)
        return 0;
    if (t == 9)
        return 1;
    if (t < 1 || t > 6)
        return 0;
    voff = col_value_offset(c, idx);
    for (i = 0; i < t; i++)
        v = (v << 8) | c->rec[c->hl + voff + i];
    return v;
}

static int read_page(int pgno)
{
    long off;
    size_t got;
    if (!g_db || pgno <= 0 || g_page_size <= 0)
        return 0;
    off = (long)(pgno - 1) * g_page_size;
    if (off < 0 || off + g_page_size > g_file_size)
        return 0;
    if (fseek(g_db, off, SEEK_SET) != 0)
        return 0;
    got = fread(g_page, 1, (size_t)g_page_size, g_db);
    return got == (size_t)g_page_size;
}

static void parse_cell(int pgno, int cell_off, DbCell *c)
{
    unsigned long long v, hlen;
    int p = 0, hp;

    memset(c, 0, sizeof(*c));
    c->pgno = pgno;
    c->cell_off = cell_off;
    p += read_varint(g_page + cell_off, &v);       /* payload length */
    p += read_varint(g_page + cell_off + p, &v);   /* rowid */
    c->rec = g_page + cell_off + p;
    hp = read_varint(c->rec, &hlen);
    c->hl = (int)hlen;
    c->tcount = 0;
    while (hp < (int)hlen && c->tcount < 32)
    {
        int w = read_varint(c->rec + hp, &v);
        c->types[c->tcount++] = (int)v;
        hp += w;
    }
}

typedef int (*VisitFn)(const DbCell *c);

static int walk(int pgno, int depth, VisitFn visit)
{
    int h, type, n_cells, i;

    if (depth > 64 || !read_page(pgno))
        return 0;
    h = (pgno == 1) ? 100 : 0;
    type = g_page[h];
    n_cells = (g_page[h + 3] << 8) | g_page[h + 4];

    if (type == 5) /* interior table page */
    {
        int rightmost = (g_page[h + 8] << 24) | (g_page[h + 9] << 16) |
                        (g_page[h + 10] << 8) | g_page[h + 11];
        for (i = 0; i < n_cells && i < 4000; i++)
        {
            int co = (g_page[h + 12 + i * 2] << 8) | g_page[h + 12 + i * 2 + 1];
            int child = (g_page[co] << 24) | (g_page[co + 1] << 16) |
                        (g_page[co + 2] << 8) | g_page[co + 3];
            if (child > 0)
            {
                if (walk(child, depth + 1, visit))
                    return 1;
                read_page(pgno); /* recursion overwrote g_page */
            }
        }
        if (rightmost > 0 && walk(rightmost, depth + 1, visit))
            return 1;
    }
    else if (type == 13) /* leaf table page */
    {
        for (i = 0; i < n_cells && i < 4000; i++)
        {
            int co = (g_page[h + 8 + i * 2] << 8) | g_page[h + 8 + i * 2 + 1];
            DbCell c;
            parse_cell(pgno, co, &c);
            if (visit(&c))
                return 1;
        }
    }
    return 0;
}

static int find_root_visit(const DbCell *c)
{
    char name[128];
    if (c->tcount > 4 && col_text(c, 1, name, sizeof(name)) &&
        strcmp(name, "tbl_appinfo") == 0)
    {
        unsigned long long rp = col_int(c, 3);
        if (rp > 0 && rp < 0x7fffffff)
            g_root = (int)rp;
    }
    return 0;
}

static char g_want_title[16];
static char *g_name_out;
static size_t g_name_size;
static int g_found;

static int title_visit(const DbCell *c)
{
    char title_id[32];
    char key[32];
    char value[128];

    if (c->tcount < 3)
        return 0;
    if (!col_text(c, 0, title_id, sizeof(title_id)) ||
        !col_text(c, 1, key, sizeof(key)) ||
        !col_text(c, 2, value, sizeof(value)))
        return 0;
    if (strcmp(title_id, g_want_title) != 0 || strcmp(key, "TITLE") != 0)
        return 0;

    if (g_name_out && g_name_size)
    {
        size_t n = strlen(value);
        if (n >= g_name_size)
            n = g_name_size - 1;
        memcpy(g_name_out, value, n);
        g_name_out[n] = '\0';
    }
    g_found = 1;
    return 1;
}

int pt_appdb_title(const char *title_id, char *out, size_t out_size)
{
    unsigned char hdr[18];
    size_t got;

    if (!title_id || !out || out_size == 0 || strlen(title_id) >= sizeof(g_want_title))
        return 0;
    out[0] = '\0';

    g_db = fopen(APPDB_PATH, "rb");
    if (!g_db)
        return 0;
    if (fseek(g_db, 0, SEEK_END) != 0)
        goto fail;
    g_file_size = ftell(g_db);
    if (g_file_size < 512 || fseek(g_db, 0, SEEK_SET) != 0)
        goto fail;
    got = fread(hdr, 1, sizeof(hdr), g_db);
    if (got != sizeof(hdr))
        goto fail;

    g_page_size = (hdr[16] << 8) | hdr[17];
    if (g_page_size == 1)
        g_page_size = 65536;
    if (g_page_size < 512 || g_page_size > APPDB_PAGE_MAX || g_file_size < g_page_size)
        goto fail;

    g_root = 0;
    walk(1, 0, find_root_visit); /* sqlite_master */
    if (g_root <= 0)
        goto fail;

    memcpy(g_want_title, title_id, strlen(title_id) + 1);
    g_name_out = out;
    g_name_size = out_size;
    g_found = 0;
    walk(g_root, 0, title_visit);
    fclose(g_db);
    g_db = NULL;
    return g_found;

fail:
    fclose(g_db);
    g_db = NULL;
    out[0] = '\0';
    return 0;
}
