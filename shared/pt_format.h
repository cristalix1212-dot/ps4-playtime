/*
 * OrbisPlaytime - on-disk format shared by the resident plugin and the viewer.
 *
 * Everything is little-endian, fixed width and fixed size.  The plugin never
 * trusts the file: magic, version, sizes and CRC32 are checked before use.
 *
 * Size accounting (v1):
 *   stats header   32 bytes
 *   stats record  104 bytes  (16 + 64 + 8 + 4 + 4 + 8)
 *   journal       128 bytes
 *
 * The record array is statically capped at PT_MAX_RECORDS.  When it is full,
 * the least recently played entry is evicted.  This keeps the on-disk and
 * resident footprint bounded without a heap.
 */
#ifndef PT_FORMAT_H
#define PT_FORMAT_H

#include <stddef.h>
#include <stdint.h>

#define PT_STATS_MAGIC   0x31535450u /* "PTS1" */
#define PT_JOURNAL_MAGIC 0x4A535450u /* "PTSJ" */
#define PT_FORMAT_VERSION 1u

#define PT_MAX_RECORDS       256u
#define PT_TITLE_ID_MAX      16u
#define PT_NAME_MAX          64u
#define PT_STATS_HEADER_SIZE 32u
#define PT_RECORD_SIZE       104u
#define PT_JOURNAL_SIZE      128u
#define PT_STATS_MAX_SIZE    (PT_STATS_HEADER_SIZE + PT_MAX_RECORDS * PT_RECORD_SIZE)

#define PT_FLAG_NONE 0u

/* Data directory.  GoldHEN already owns /data/GoldHEN, so keeping our two
 * small files there avoids creating another top-level directory and makes
 * FTP/FileZilla workflows obvious. */
#define PT_DIR          "/data/GoldHEN/playtime"
#define PT_STATS_PATH   PT_DIR "/playtime.bin"
#define PT_STATS_TMP    PT_DIR "/.playtime.tmp"
#define PT_STATS_BAK    PT_DIR "/playtime.bin.bak"
#define PT_STATS_BAK_TMP PT_DIR "/.playtime.bak.tmp"
#define PT_JOURNAL_PATH PT_DIR "/session.bin"
#define PT_JOURNAL_TMP  PT_DIR "/.session.tmp"
#define PT_JOURNAL_BAK  PT_DIR "/session.bin.bak"
#define PT_JOURNAL_BAK_TMP PT_DIR "/.session.bak.tmp"
#define PT_CONFIG_PATH  PT_DIR "/config.ini"
#define PT_JSON_PATH    PT_DIR "/playtime.json"

/* Defaults; config.ini may override checkpoint_minutes, max_records and
 * min_session_seconds.  The parser clamps all of them. */
/* Requested release profile: refresh the journal every minute, with a
 * 30-second copy of the previous generation in *.bak. */
#define PT_DEFAULT_CHECKPOINT_MIN 1u
#define PT_MIN_CHECKPOINT_MIN      1u
#define PT_MAX_CHECKPOINT_MIN     60u
#define PT_DEFAULT_MIN_SESSION    30u
#define PT_MAX_MIN_SESSION       600u

typedef struct __attribute__((packed)) pt_stats_header
{
    uint32_t magic;
    uint16_t version;
    uint16_t header_size;
    uint16_t record_size;
    uint16_t count;
    uint32_t flags;
    uint64_t last_merged_id; /* idempotency guard for crash recovery */
    uint32_t reserved;
    uint32_t crc; /* CRC32 over header with this field zero, then records */
} pt_stats_header;

typedef struct __attribute__((packed)) pt_record
{
    char title_id[PT_TITLE_ID_MAX];
    char name[PT_NAME_MAX];
    uint64_t total_seconds;
    uint32_t sessions;
    uint32_t last_session_seconds; /* 0 = unknown (old record) */
    uint64_t last_played; /* Unix seconds, start of the most recent session */
} pt_record;

typedef struct __attribute__((packed)) pt_journal
{
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint64_t id;
    char title_id[PT_TITLE_ID_MAX];
    char name[PT_NAME_MAX];
    uint64_t start_wall;
    uint64_t last_wall;
    uint64_t active_seconds; /* checkpointed play time, suspends excluded */
    uint32_t reserved;
    uint32_t crc; /* CRC32 over all preceding bytes */
} pt_journal;

typedef struct pt_stats
{
    pt_stats_header header;
    pt_record records[PT_MAX_RECORDS];
} pt_stats;

#if defined(__cplusplus)
extern "C" {
#endif

/* CRC32 (IEEE 802.3, polynomial 0xEDB88320), table-less to keep the PRX tiny. */
uint32_t pt_crc32(const void *data, size_t len);

/* Parse an SFO image in memory and copy its TITLE value as UTF-8. */
int pt_sfo_title(const uint8_t *data, size_t len, char *out, size_t out_size);

/* Load / save the aggregate file.  Returns 0 on success.
 * pt_stats_load returns 1 when the file does not exist (clean first run),
 * 0 on success and -1 on I/O or validation failure. */
int pt_stats_load(pt_stats *stats);
int pt_stats_save(pt_stats *stats);

/* Find or create a record.  On a full table the oldest last_played entry is
 * replaced.  Returns NULL only for invalid arguments. */
pt_record *pt_stats_find(pt_stats *stats, const char *title_id);
pt_record *pt_stats_get(pt_stats *stats, const char *title_id, const char *name);
/* Remove one record and save the table.  Returns 0 on success, -1 otherwise. */
int pt_stats_remove(pt_stats *stats, const char *title_id);
uint64_t pt_stats_total_seconds(const pt_stats *stats);

/* Read a title name from one of the usual SFO locations.  Returns 1 on
 * success and 0 on any failure; out is always NUL terminated on success. */
int pt_read_title_name(const char *title_id, char *out, size_t out_size);
/* Same, but only the installed-app metadata paths (safe inside the viewer,
 * where /app0 belongs to the viewer itself). */
int pt_read_meta_title_name(const char *title_id, char *out, size_t out_size);
/* Optional human-edited /data/GoldHEN/playtime/names.ini:
 *   CUSA00557=The Last of Us Remastered */
int pt_read_name_override(const char *title_id, char *out, size_t out_size);
/* Last successful SFO/name override path, for diagnostics. */
const char *pt_last_name_path(void);

#if defined(__cplusplus)
}
#endif

#if defined(__cplusplus)
static_assert(sizeof(pt_stats_header) == PT_STATS_HEADER_SIZE, "stats header layout");
static_assert(sizeof(pt_record) == PT_RECORD_SIZE, "record layout");
static_assert(sizeof(pt_journal) == PT_JOURNAL_SIZE, "journal layout");
static_assert(offsetof(pt_stats, records) == PT_STATS_HEADER_SIZE, "stats layout");
#elif !defined(__TINYC__)
_Static_assert(sizeof(pt_stats_header) == PT_STATS_HEADER_SIZE, "stats header layout");
_Static_assert(sizeof(pt_record) == PT_RECORD_SIZE, "record layout");
_Static_assert(sizeof(pt_journal) == PT_JOURNAL_SIZE, "journal layout");
_Static_assert(offsetof(pt_stats, records) == PT_STATS_HEADER_SIZE, "stats layout");
#endif

#endif /* PT_FORMAT_H */
