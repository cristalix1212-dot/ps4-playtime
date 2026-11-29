/* Host-side platform with separate stats/journal files and a controllable clock. */
#include "pt_platform.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    unsigned char data[65536];
    size_t len;
    int exists;
} HostFile;

static HostFile g_stats;
static HostFile g_journal;

uint64_t g_now_wall = 1700000000ull;
uint64_t g_now_mono = 1000000000ull;
uint64_t g_now_boot = 1000000000ull;

static HostFile *pick(const char *path)
{
    if (strstr(path, "session") != NULL)
        return &g_journal;
    return &g_stats;
}

void host_reset(void)
{
    memset(&g_stats, 0, sizeof(g_stats));
    memset(&g_journal, 0, sizeof(g_journal));
    g_now_wall = 1700000000ull;
    g_now_mono = 1000000000ull;
    g_now_boot = 1000000000ull;
}

int host_journal_exists(void)
{
    return g_journal.exists;
}

int pt_file_read(const char *path, void *buf, size_t cap, size_t *out_len)
{
    HostFile *f = pick(path);
    if (out_len)
        *out_len = 0;
    if (!f->exists)
        return 1;
    if (f->len > cap)
        return -1;
    memcpy(buf, f->data, f->len);
    if (out_len)
        *out_len = f->len;
    return 0;
}

int pt_file_write_atomic(const char *path, const char *tmp, const void *buf, size_t len)
{
    HostFile *f = pick(path);
    (void)tmp;
    if (len > sizeof(f->data))
        return -1;
    memcpy(f->data, buf, len);
    f->len = len;
    f->exists = 1;
    return 0;
}

int pt_dir_ensure(const char *path)
{
    (void)path;
    return 0;
}

int pt_file_unlink(const char *path)
{
    HostFile *f = pick(path);
    f->exists = 0;
    f->len = 0;
    return 0;
}

int pt_file_exists(const char *path)
{
    return pick(path)->exists;
}

int pt_file_copy_atomic(const char *src, const char *dst, const char *dst_tmp)
{
    HostFile *s = pick(src);
    HostFile *d = pick(dst);
    (void)dst_tmp;
    if (!s->exists)
        return -1;
    *d = *s;
    return 0;
}

uint64_t pt_wall_seconds(void) { return g_now_wall; }
uint64_t pt_mono_ns(void) { return g_now_mono; }
uint64_t pt_boot_ns(void) { return g_now_boot; }
uint64_t pt_process_id(void) { return 42; }

int scePthreadAttrInit(void *attr)
{
    (void)attr;
    return 0;
}
int scePthreadAttrSetstacksize(void *attr, size_t size)
{
    (void)attr;
    (void)size;
    return 0;
}
int scePthreadAttrDestroy(void *attr)
{
    (void)attr;
    return 0;
}
int scePthreadCreate(unsigned long *tid, const void *attr, void *fn, void *arg,
                     const char *name)
{
    (void)attr;
    (void)fn;
    (void)arg;
    (void)name;
    if (tid)
        *tid = 1;
    return -1; /* no thread in the host test */
}
int scePthreadDetach(unsigned long tid)
{
    (void)tid;
    return 0;
}
int sceKernelUsleep(uint32_t usec)
{
    (void)usec;
    return 0;
}
int sceKernelSleep(uint32_t seconds)
{
    (void)seconds;
    return 0;
}
int sceKernelRename(const char *from, const char *to)
{
    (void)from;
    (void)to;
    return 0;
}
