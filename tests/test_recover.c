#include "pt_format.h"
#include "pt_recover.h"
#include "pt_session.h"

#include <stdio.h>
#include <string.h>

extern uint64_t g_now_mono;
extern void host_reset(void);
extern int host_journal_exists(void);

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

int main(void)
{
    pt_config cfg = {10, 30};
    pt_stats s;
    int rc;

    host_reset();
    CHECK(pt_session_start(&cfg, "CUSA55555", "Recovered") == 1);
    g_now_mono += 60ull * 1000000000ull;
    pt_session_checkpoint();
    CHECK(host_journal_exists() == 1);

    memset(&s, 0, sizeof(s));
    /* Simulate opening the viewer after the game process was killed. */
    rc = pt_stats_load(&s);
    CHECK(rc == 1 || rc == 0);
    CHECK(pt_recover_pending(&s, 30) == 1);
    CHECK(s.header.count == 1);
    CHECK(strcmp(s.records[0].title_id, "CUSA55555") == 0);
    CHECK(s.records[0].total_seconds == 60);
    CHECK(s.records[0].sessions == 1);
    CHECK(host_journal_exists() == 0);

    if (failures)
    {
        printf("%d recover failure(s)\n", failures);
        return 1;
    }
    printf("all recovery tests passed\n");
    return 0;
}
