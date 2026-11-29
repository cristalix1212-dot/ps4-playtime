#include "pt_recover.h"
#include "pt_platform.h"

#include <orbis/libkernel.h>
#include <string.h>

static int title_ok(const char *id)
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

int pt_recover_pending(pt_stats *stats, uint32_t min_seconds)
{
    pt_journal j;
    pt_record *rec;
    size_t len = 0;
    int rc;

    if (!stats)
        return 0;
    rc = pt_file_read(PT_JOURNAL_PATH, &j, sizeof(j), &len);
    if (rc != 0 || len != sizeof(j) || j.magic != PT_JOURNAL_MAGIC ||
        j.version != PT_FORMAT_VERSION || journal_crc(&j) != j.crc)
    {
        size_t blen = 0;
        int brc;
        if (rc == 0)
            sceKernelRename(PT_JOURNAL_PATH, PT_DIR "/session.bin.bad");
        memset(&j, 0, sizeof(j));
        brc = pt_file_read(PT_JOURNAL_BAK, &j, sizeof(j), &blen);
        if (brc != 0 || blen != sizeof(j) || j.magic != PT_JOURNAL_MAGIC ||
            j.version != PT_FORMAT_VERSION || journal_crc(&j) != j.crc)
            return 0;
        pt_file_copy_atomic(PT_JOURNAL_BAK, PT_JOURNAL_PATH, PT_DIR "/.restore.tmp");
    }

    j.title_id[PT_TITLE_ID_MAX - 1] = '\0';
    j.name[PT_NAME_MAX - 1] = '\0';

    if (j.id == 0 || j.id == stats->header.last_merged_id || !title_ok(j.title_id))
    {
        pt_file_unlink(PT_JOURNAL_PATH);
        pt_file_unlink(PT_JOURNAL_BAK);
        return 0;
    }

    if (j.active_seconds < min_seconds || j.active_seconds == 0)
    {
        pt_file_unlink(PT_JOURNAL_PATH);
        pt_file_unlink(PT_JOURNAL_BAK);
        return 0;
    }

    rec = pt_stats_get(stats, j.title_id, j.name);
    if (!rec)
        return 0;
    rec->total_seconds += j.active_seconds;
    rec->last_session_seconds = j.active_seconds > 0xFFFFFFFFu
                                    ? 0xFFFFFFFFu
                                    : (uint32_t)j.active_seconds;
    if (rec->sessions < 0xFFFFFFFFu)
        rec->sessions++;
    if (j.start_wall > rec->last_played)
        rec->last_played = j.start_wall;
    stats->header.last_merged_id = j.id;

    if (pt_stats_save(stats) != 0)
        return -1; /* keep the journal for the next attempt */
    pt_file_unlink(PT_JOURNAL_PATH);
    pt_file_unlink(PT_JOURNAL_BAK);
    return 1;
}
