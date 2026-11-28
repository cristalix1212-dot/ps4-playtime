#include "pt_format.h"
#include "pt_platform.h"

#include <errno.h>
#include <fcntl.h>
#include <orbis/libkernel.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef CLOCK_BOOTTIME
#define CLOCK_BOOTTIME 7
#endif

int pt_file_read(const char *path, void *buf, size_t cap, size_t *out_len)
{
    int fd;
    size_t total = 0;

    if (out_len)
        *out_len = 0;
    if (!path || !buf || cap == 0)
        return -1;

    fd = sceKernelOpen(path, O_RDONLY, 0);
    if (fd < 0)
        return 1; /* absent, unreadable, or sandboxed: all mean "no data" */

    while (total < cap)
    {
        ssize_t got = (ssize_t)sceKernelRead(fd, (uint8_t *)buf + total, cap - total);
        if (got < 0)
        {
            sceKernelClose(fd);
            return -1;
        }
        if (got == 0)
            break;
        total += (size_t)got;
    }

    sceKernelClose(fd);

    if (total == cap)
    {
        /* Probe one byte to distinguish exact fit from truncation. */
        uint8_t probe;
        fd = sceKernelOpen(path, O_RDONLY, 0);
        if (fd >= 0)
        {
            size_t got = sceKernelRead(fd, &probe, 1);
            sceKernelClose(fd);
            if (got != 0)
                return -1;
        }
    }

    if (out_len)
        *out_len = total;
    return 0;
}

int pt_dir_ensure(const char *path)
{
    if (!path)
        return -1;
    /* EEXIST is normal; the subsequent open/write is the real test. */
    sceKernelMkdir(path, 0777);
    return 0;
}

int pt_file_unlink(const char *path)
{
    if (!path)
        return -1;
    return sceKernelUnlink(path) == 0 ? 0 : -1;
}

int pt_file_exists(const char *path)
{
    int fd;
    if (!path)
        return 0;
    fd = sceKernelOpen(path, O_RDONLY, 0);
    if (fd < 0)
        return 0;
    sceKernelClose(fd);
    return 1;
}

int pt_file_write_atomic(const char *path, const char *tmp, const void *buf, size_t len)
{
    int fd;
    size_t done = 0;
    const uint8_t *p = (const uint8_t *)buf;

    if (!path || !tmp || (!buf && len))
        return -1;
    sceKernelMkdir("/data/GoldHEN", 0777); /* GoldHEN normally already made it */
    if (pt_dir_ensure(PT_DIR) != 0)
        return -1;

    sceKernelUnlink(tmp);
    fd = sceKernelOpen(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (fd < 0)
        return -1;

    while (done < len)
    {
        ssize_t put = (ssize_t)sceKernelWrite(fd, p + done, len - done);
        if (put <= 0)
        {
            sceKernelClose(fd);
            sceKernelUnlink(tmp);
            return -1;
        }
        done += (size_t)put;
    }

    /* fsync is best effort: some Orbis filesystems return ENOTSUP even though
     * the data is already in the page cache.  Treating that as a fatal error
     * would silently disable all tracking. */
    sceKernelFsync(fd);
    sceKernelClose(fd);

    if (sceKernelRename(tmp, path) != 0)
    {
        /* Some Orbis rename implementations refuse to replace an existing
         * target.  Remove it and retry once; this is only a fallback, so a
         * power loss in this tiny window can lose the previous generation. */
        sceKernelUnlink(path);
        if (sceKernelRename(tmp, path) != 0)
        {
            sceKernelUnlink(tmp);
            return -1;
        }
    }
    return 0;
}

uint64_t pt_wall_seconds(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) == 0)
        return (uint64_t)ts.tv_sec;

    {
        struct timeval tv;
        if (gettimeofday(&tv, NULL) == 0)
            return (uint64_t)tv.tv_sec;
    }
    return 0;
}

uint64_t pt_mono_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0;
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t pt_boot_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_BOOTTIME, &ts) != 0)
        return pt_mono_ns();
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t pt_process_id(void)
{
    return (uint64_t)(uint32_t)getpid();
}
