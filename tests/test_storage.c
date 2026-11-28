#include "pt_format.h"

#include <stdio.h>
#include <string.h>

extern unsigned char g_host_file[65536];
extern size_t g_host_len;
extern int g_host_exists;

static int failures;

#define CHECK(cond)                                                                    \
    do                                                                                 \
    {                                                                                  \
        if (!(cond))                                                                   \
        {                                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                     \
            failures++;                                                                \
        }                                                                              \
    } while (0)

static uint32_t crc_update(uint32_t crc, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;
    size_t i;
    int bit;
    for (i = 0; i < len; i++)
    {
        crc ^= p[i];
        for (bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int)(crc & 1u)));
    }
    return crc;
}

static void test_roundtrip(void)
{
    pt_stats s;
    pt_stats in;
    pt_record *r;
    int rc;

    memset(&s, 0, sizeof(s));
    r = pt_stats_get(&s, "CUSA12345", "Test Game");
    CHECK(r != NULL);
    if (!r)
        return;
    r->total_seconds = 3661;
    r->sessions = 3;
    r->last_played = 1700000000;
    r = pt_stats_get(&s, "PPSA00001", "Second");
    CHECK(r != NULL);
    if (r)
    {
        r->total_seconds = 60;
        r->sessions = 1;
        r->last_played = 1700000100;
    }

    CHECK(pt_stats_save(&s) == 0);
    CHECK(g_host_exists == 1);
    CHECK(g_host_len == PT_STATS_HEADER_SIZE + 2 * PT_RECORD_SIZE);

    memset(&in, 0, sizeof(in));
    rc = pt_stats_load(&in);
    CHECK(rc == 0);
    CHECK(in.header.count == 2);
    CHECK(strcmp(in.records[0].title_id, "CUSA12345") == 0);
    CHECK(strcmp(in.records[0].name, "Test Game") == 0);
    CHECK(in.records[0].total_seconds == 3661);
    CHECK(in.records[1].sessions == 1);
    CHECK(pt_stats_total_seconds(&in) == 3721);

    g_host_file[40] ^= 0x40;
    memset(&in, 0, sizeof(in));
    CHECK(pt_stats_load(&in) == -1);
}

static void test_v0_migration(void)
{
    struct
    {
        uint32_t magic;
        uint16_t version;
        uint16_t header_size;
        uint16_t record_size;
        uint16_t count;
        uint32_t flags;
        uint32_t reserved;
        uint32_t crc;
    } __attribute__((packed)) h;
    struct
    {
        char title_id[16];
        uint64_t total_seconds;
        uint32_t sessions;
        uint32_t reserved;
        uint64_t last_played;
    } __attribute__((packed)) rec;
    uint32_t crc;
    pt_stats s;

    memset(&h, 0, sizeof(h));
    memset(&rec, 0, sizeof(rec));
    h.magic = PT_STATS_MAGIC;
    h.version = 0;
    h.header_size = 24;
    h.record_size = 40;
    h.count = 1;
    strcpy(rec.title_id, "CUSA99999");
    rec.total_seconds = 1234;
    rec.sessions = 7;
    rec.last_played = 1600000000;

    crc = 0xFFFFFFFFu;
    h.crc = 0;
    crc = crc_update(crc, &h, sizeof(h));
    crc = crc_update(crc, &rec, sizeof(rec));
    h.crc = ~crc;

    memcpy(g_host_file, &h, sizeof(h));
    memcpy(g_host_file + sizeof(h), &rec, sizeof(rec));
    g_host_len = sizeof(h) + sizeof(rec);
    g_host_exists = 1;

    memset(&s, 0, sizeof(s));
    CHECK(pt_stats_load(&s) == 0);
    CHECK(s.header.version == PT_FORMAT_VERSION);
    CHECK(s.header.count == 1);
    CHECK(strcmp(s.records[0].title_id, "CUSA99999") == 0);
    CHECK(strcmp(s.records[0].name, "CUSA99999") == 0);
    CHECK(s.records[0].total_seconds == 1234);
    CHECK(s.records[0].sessions == 7);
}

static void test_eviction(void)
{
    pt_stats s;
    int i;
    char id[16];
    pt_record *r;

    memset(&s, 0, sizeof(s));
    for (i = 0; i <= (int)PT_MAX_RECORDS; i++)
    {
        snprintf(id, sizeof(id), "CUSA%05d", i);
        r = pt_stats_get(&s, id, "x");
        CHECK(r != NULL);
        if (r)
            r->last_played = (uint64_t)(1000 + i);
    }
    CHECK(s.header.count == PT_MAX_RECORDS);
    CHECK(pt_stats_find(&s, "CUSA00000") == NULL);
    CHECK(pt_stats_find(&s, "CUSA00256") != NULL);
}

static void test_sfo(void)
{
    unsigned char sfo[64];
    char title[64];
    unsigned char *p = sfo;

    memset(sfo, 0, sizeof(sfo));
    /* header */
    p[0] = 0x00;
    p[1] = 0x50;
    p[2] = 0x53;
    p[3] = 0x46;
    p[4] = 0x01;
    p[5] = 0x01;
    p[6] = 0x00;
    p[7] = 0x00;
    /* key table offset 36, data table offset 42, count 1 */
    p[8] = 36;
    p[12] = 42;
    p[16] = 1;
    /* entry: key 0, fmt 0x0204, len 6, max 6, data 0 */
    p[20] = 0;
    p[22] = 0x04;
    p[23] = 0x02;
    p[24] = 6;
    p[28] = 6;
    p[32] = 0;
    memcpy(sfo + 36, "TITLE\0", 6);
    memcpy(sfo + 42, "Test\0", 5);

    title[0] = '\0';
    CHECK(pt_sfo_title(sfo, sizeof(sfo), title, sizeof(title)) == 1);
    CHECK(strcmp(title, "Test") == 0);
    CHECK(pt_sfo_title(sfo, 10, title, sizeof(title)) == 0);
}

int main(void)
{
    CHECK(sizeof(pt_stats_header) == PT_STATS_HEADER_SIZE);
    CHECK(sizeof(pt_record) == PT_RECORD_SIZE);
    CHECK(sizeof(pt_journal) == PT_JOURNAL_SIZE);
    test_roundtrip();
    test_v0_migration();
    test_eviction();
    test_sfo();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("all storage/format tests passed\n");
    return 0;
}
