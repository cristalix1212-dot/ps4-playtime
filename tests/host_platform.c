/* Host-side fake platform used only by tests/test_storage.c. */
#include "pt_platform.h"

#include <string.h>

unsigned char g_host_file[65536];
size_t g_host_len;
int g_host_exists;

int pt_file_read(const char *path, void *buf, size_t cap, size_t *out_len)
{
    (void)path;
    if (out_len)
        *out_len = 0;
    if (!g_host_exists)
        return 1;
    if (g_host_len > cap)
        return -1;
    memcpy(buf, g_host_file, g_host_len);
    if (out_len)
        *out_len = g_host_len;
    return 0;
}

int pt_file_write_atomic(const char *path, const char *tmp, const void *buf, size_t len)
{
    (void)path;
    (void)tmp;
    if (len > sizeof(g_host_file))
        return -1;
    memcpy(g_host_file, buf, len);
    g_host_len = len;
    g_host_exists = 1;
    return 0;
}

int pt_dir_ensure(const char *path)
{
    (void)path;
    return 0;
}

int pt_file_unlink(const char *path)
{
    (void)path;
    g_host_exists = 0;
    g_host_len = 0;
    return 0;
}

uint64_t pt_wall_seconds(void) { return 1700000000ull; }
uint64_t pt_mono_ns(void) { return 0; }
uint64_t pt_boot_ns(void) { return 0; }
uint64_t pt_process_id(void) { return 42; }
