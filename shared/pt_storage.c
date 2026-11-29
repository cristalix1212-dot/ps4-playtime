#include "pt_format.h"
#include "pt_platform.h"

#include <string.h>

#define PT_V0_HEADER_SIZE 24u
#define PT_V0_RECORD_SIZE 40u

typedef struct __attribute__((packed)) pt_v0_header
{
    uint32_t magic;
    uint16_t version;
    uint16_t header_size;
    uint16_t record_size;
    uint16_t count;
    uint32_t flags;
    uint32_t reserved;
    uint32_t crc;
} pt_v0_header;

typedef struct __attribute__((packed)) pt_v0_record
{
    char title_id[PT_TITLE_ID_MAX];
    uint64_t total_seconds;
    uint32_t sessions;
    uint32_t reserved;
    uint64_t last_played;
} pt_v0_record;

/* Migration scratch: v0 records are 40 bytes and v1 records 104 bytes, so an
 * in-place widening would overwrite unread input.  This is only touched when
 * a v0 file is actually found, but the 10 KiB is statically reserved. */
static pt_v0_record g_v0_records[PT_MAX_RECORDS];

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

static uint32_t crc32_update(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t i;
    int bit;
    for (i = 0; i < len; i++)
    {
        crc ^= p[i];
        for (bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return crc;
}

static uint32_t stats_crc(const pt_stats_header *h, const void *records, size_t record_size)
{
    pt_stats_header tmp = *h;
    uint32_t crc = 0xFFFFFFFFu;
    tmp.crc = 0;
    crc = crc32_update(crc, &tmp, sizeof(tmp));
    if (h->count)
        crc = crc32_update(crc, records, (size_t)h->count * record_size);
    return ~crc;
}

static uint32_t legacy_crc(const pt_v0_header *h, const void *records)
{
    pt_v0_header tmp = *h;
    uint32_t crc = 0xFFFFFFFFu;
    tmp.crc = 0;
    crc = crc32_update(crc, &tmp, sizeof(tmp));
    if (h->count)
        crc = crc32_update(crc, records, (size_t)h->count * PT_V0_RECORD_SIZE);
    return ~crc;
}

static int load_stats_file(const char *path, pt_stats *stats)
{
    pt_stats_header h;
    size_t len = 0;
    int rc;

    if (!stats)
        return -1;
    memset(stats, 0, sizeof(*stats));

    /* The in-memory layout is byte-identical to v1 on disk, so we can read
     * straight into the resident structure: no second 26 KiB scratch buffer. */
    rc = pt_file_read(path, stats, sizeof(*stats), &len);
    if (rc == 1)
        return 1;
    if (rc != 0)
        return -1;
    if (len < PT_V0_HEADER_SIZE)
        return -1;

    h = stats->header;
    if (h.magic != PT_STATS_MAGIC)
        return -1;

    if (h.version == PT_FORMAT_VERSION)
    {
        if (len < PT_STATS_HEADER_SIZE)
            return -1;
        if (h.header_size != PT_STATS_HEADER_SIZE || h.record_size != PT_RECORD_SIZE ||
            h.count > PT_MAX_RECORDS)
            return -1;
        if ((uint64_t)PT_STATS_HEADER_SIZE + (uint64_t)h.count * PT_RECORD_SIZE > len)
            return -1;
        if (stats_crc(&h, stats->records, PT_RECORD_SIZE) != h.crc)
            return -1;
        /* Never let a malformed-but-CRC-valid record run off its string
         * fields when the viewer renders it. */
        {
            uint32_t i;
            for (i = 0; i < h.count; i++)
            {
                stats->records[i].title_id[PT_TITLE_ID_MAX - 1] = '\0';
                stats->records[i].name[PT_NAME_MAX - 1] = '\0';
            }
        }
        return 0;
    }

    /* v0 -> v1 migration: v0 had no display name.  Keep the title id as a
     * fallback name and preserve all counters.  Convert back-to-front so the
     * wider v1 records never clobber unread v0 records. */
    if (h.version == 0)
    {
        pt_v0_header v0;
        uint32_t i;
        uint8_t *base = (uint8_t *)stats;

        memcpy(&v0, base, sizeof(v0));
        if (v0.header_size != PT_V0_HEADER_SIZE || v0.record_size != PT_V0_RECORD_SIZE ||
            v0.count > PT_MAX_RECORDS)
            return -1;
        if ((uint64_t)PT_V0_HEADER_SIZE + (uint64_t)v0.count * PT_V0_RECORD_SIZE > len)
            return -1;
        if (legacy_crc(&v0, base + PT_V0_HEADER_SIZE) != v0.crc)
            return -1;

        if (v0.count)
            memcpy(g_v0_records, base + PT_V0_HEADER_SIZE,
                   (size_t)v0.count * PT_V0_RECORD_SIZE);
        for (i = 0; i < v0.count; i++)
        {
            const pt_v0_record *old = &g_v0_records[i];
            pt_record *dst = &stats->records[i];
            memset(dst, 0, sizeof(*dst));
            copy_str(dst->title_id, sizeof(dst->title_id), old->title_id);
            copy_str(dst->name, sizeof(dst->name), old->title_id);
            dst->total_seconds = old->total_seconds;
            dst->sessions = old->sessions;
            dst->last_played = old->last_played;
        }
        if (v0.count < PT_MAX_RECORDS)
        {
            memset(&stats->records[v0.count], 0,
                   (PT_MAX_RECORDS - v0.count) * sizeof(pt_record));
        }

        memset(&stats->header, 0, sizeof(stats->header));
        stats->header.magic = PT_STATS_MAGIC;
        stats->header.version = PT_FORMAT_VERSION;
        stats->header.header_size = PT_STATS_HEADER_SIZE;
        stats->header.record_size = PT_RECORD_SIZE;
        stats->header.count = v0.count;
        stats->header.flags = v0.flags;
        stats->header.last_merged_id = 0;
        return 0;
    }

    /* Newer file: refuse to touch it so a downgrade cannot destroy history. */
    return -2;
}

int pt_stats_load(pt_stats *stats)
{
    int rc = load_stats_file(PT_STATS_PATH, stats);

    if (rc == 0 || rc == 1 || rc == -2)
        return rc;

    /* A power cut can leave a truncated main file.  The 30-second backup is
     * the previous complete generation; restore it and use that. */
    rc = load_stats_file(PT_STATS_BAK, stats);
    if (rc == 0)
    {
        pt_file_copy_atomic(PT_STATS_BAK, PT_STATS_PATH, PT_DIR "/.restore.tmp");
        return 0;
    }
    return -1;
}

int pt_stats_save(pt_stats *stats)
{
    pt_stats_header h;
    size_t len;

    if (!stats || stats->header.count > PT_MAX_RECORDS)
        return -1;

    h = stats->header;
    h.magic = PT_STATS_MAGIC;
    h.version = PT_FORMAT_VERSION;
    h.header_size = PT_STATS_HEADER_SIZE;
    h.record_size = PT_RECORD_SIZE;
    h.reserved = 0;
    h.crc = stats_crc(&h, stats->records, PT_RECORD_SIZE);
    stats->header = h;
    len = PT_STATS_HEADER_SIZE + (size_t)h.count * PT_RECORD_SIZE;

    if (pt_file_exists(PT_STATS_PATH))
        pt_file_copy_atomic(PT_STATS_PATH, PT_STATS_BAK, PT_STATS_BAK_TMP);
    return pt_file_write_atomic(PT_STATS_PATH, PT_STATS_TMP, stats, len);
}

pt_record *pt_stats_find(pt_stats *stats, const char *title_id)
{
    uint32_t i;
    if (!stats || !title_id)
        return NULL;
    for (i = 0; i < stats->header.count && i < PT_MAX_RECORDS; i++)
    {
        if (strncmp(stats->records[i].title_id, title_id, PT_TITLE_ID_MAX - 1) == 0)
            return &stats->records[i];
    }
    return NULL;
}

int pt_stats_remove(pt_stats *stats, const char *title_id)
{
    uint32_t i;

    if (!stats || !title_id || !title_id[0])
        return -1;
    for (i = 0; i < stats->header.count && i < PT_MAX_RECORDS; i++)
    {
        if (strncmp(stats->records[i].title_id, title_id, PT_TITLE_ID_MAX - 1) == 0)
        {
            uint32_t left = stats->header.count - i - 1;
            if (left)
                memmove(&stats->records[i], &stats->records[i + 1],
                        (size_t)left * sizeof(pt_record));
            memset(&stats->records[stats->header.count - 1], 0, sizeof(pt_record));
            stats->header.count--;
            return pt_stats_save(stats);
        }
    }
    return -1;
}

pt_record *pt_stats_get(pt_stats *stats, const char *title_id, const char *name)
{
    pt_record *rec;
    uint32_t i;
    uint32_t idx;

    if (!stats || !title_id || !title_id[0])
        return NULL;
    rec = pt_stats_find(stats, title_id);
    if (rec)
    {
        if (name && name[0])
            copy_str(rec->name, sizeof(rec->name), name);
        return rec;
    }

    if (stats->header.count < PT_MAX_RECORDS)
    {
        idx = stats->header.count++;
    }
    else
    {
        idx = 0;
        for (i = 1; i < PT_MAX_RECORDS; i++)
        {
            if (stats->records[i].last_played < stats->records[idx].last_played)
                idx = i;
        }
    }

    rec = &stats->records[idx];
    memset(rec, 0, sizeof(*rec));
    copy_str(rec->title_id, sizeof(rec->title_id), title_id);
    copy_str(rec->name, sizeof(rec->name), name && name[0] ? name : title_id);
    return rec;
}

uint64_t pt_stats_total_seconds(const pt_stats *stats)
{
    uint64_t total = 0;
    uint32_t i;
    if (!stats)
        return 0;
    for (i = 0; i < stats->header.count && i < PT_MAX_RECORDS; i++)
        total += stats->records[i].total_seconds;
    return total;
}
