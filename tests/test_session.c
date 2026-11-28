#include "pt_format.h"
#include "pt_session.h"

#include <stdio.h>
#include <string.h>

extern uint64_t g_now_mono;
extern uint64_t g_now_boot;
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

static void advance(uint64_t play_seconds, uint64_t sleep_seconds)
{
    g_now_mono += play_seconds * 1000000000ull;
    g_now_boot += (play_seconds + sleep_seconds) * 1000000000ull;
}

static void test_clean_session(void)
{
    pt_config cfg = {10, 30};
    pt_stats s;

    host_reset();
    CHECK(pt_session_start(&cfg, "CUSA11111", "Clean") == 1);
    CHECK(pt_session_is_active() == 1);
    advance(120, 0);
    pt_session_end();
    CHECK(pt_session_is_active() == 0);
    CHECK(host_journal_exists() == 0);
    CHECK(pt_stats_load(&s) == 0);
    CHECK(s.header.count == 1);
    CHECK(strcmp(s.records[0].title_id, "CUSA11111") == 0);
    CHECK(s.records[0].total_seconds == 120);
    CHECK(s.records[0].sessions == 1);
}

static void test_crash_and_recovery(void)
{
    pt_config cfg = {10, 30};
    pt_stats s;

    host_reset();
    CHECK(pt_session_start(&cfg, "CUSA22222", "Crash") == 1);
    advance(60, 0);
    pt_session_checkpoint();
    CHECK(host_journal_exists() == 1);
    /* Deliberately do not end: simulate a killed process.  A new start must
     * merge exactly the checkpointed amount once. */
    CHECK(pt_stats_load(&s) == 1);
    CHECK(s.header.count == 0);

    CHECK(pt_session_start(&cfg, "CUSA22222", "Crash") == 1);
    CHECK(pt_stats_load(&s) == 0);
    CHECK(s.header.count == 1);
    CHECK(s.records[0].total_seconds == 60);
    CHECK(s.records[0].sessions == 1);

    advance(30, 0);
    pt_session_end();
    CHECK(pt_stats_load(&s) == 0);
    CHECK(s.records[0].total_seconds == 90);
    CHECK(s.records[0].sessions == 2);
}

static void test_suspend_excluded(void)
{
    pt_config cfg = {10, 30};
    pt_stats s;

    host_reset();
    CHECK(pt_session_start(&cfg, "CUSA33333", "Sleep") == 1);
    advance(60, 600); /* 10 minutes in rest mode */
    pt_session_end();
    CHECK(pt_stats_load(&s) == 0);
    CHECK(s.records[0].total_seconds == 60);
    CHECK(s.records[0].sessions == 1);
}

static void test_short_session_ignored(void)
{
    pt_config cfg = {10, 30};
    pt_stats s;

    host_reset();
    CHECK(pt_session_start(&cfg, "CUSA44444", "Short") == 1);
    advance(10, 0);
    pt_session_end();
    CHECK(pt_stats_load(&s) == 1); /* no file was ever written */
    CHECK(host_journal_exists() == 0);
}

int main(void)
{
    test_clean_session();
    test_crash_and_recovery();
    test_suspend_excluded();
    test_short_session_ignored();
    if (failures)
    {
        printf("%d session failure(s)\n", failures);
        return 1;
    }
    printf("all session tests passed\n");
    return 0;
}
