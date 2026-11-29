#include "pt_format.h"
#include "pt_platform.h"

#include <fcntl.h>
#include <orbis/libkernel.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef CLOCK_BOOTTIME
#define CLOCK_BOOTTIME 7
#endif

/* Use the libc/Fios path here, not raw sceKernelOpen.  GoldHEN plugins that
 * write /data (frame_logger, VCFG, ...) use fopen; the raw kernel file API is
 * not reliable from a sandboxed game process. */
int pt_file_read(const char *path, void *buf, size_t cap, size_t *out_len)
{
    FILE *f;
    size_t got;

    if (out_len)
        *out_len = 0;
    if (!path || !buf || cap == 0)
        return -1;

    f = fopen(path, "rb");
    if (!f)
    {
        /* /app0 and /system_data are sometimes visible only through the raw
         * kernel file API from a game process, while /data needs libc. */
        int fd = sceKernelOpen(path, O_RDONLY, 0);
        if (fd < 0)
            return 1;
        got = (size_t)sceKernelRead(fd, buf, cap);
        if ((long)got < 0)
        {
            sceKernelClose(fd);
            return -1;
        }
        if (got == cap)
        {
            char one;
            if (sceKernelRead(fd, &one, 1) > 0)
            {
                sceKernelClose(fd);
                return -1;
            }
        }
        sceKernelClose(fd);
        if (out_len)
            *out_len = got;
        return 0;
    }

    got = fread(buf, 1, cap, f);
    if (ferror(f))
    {
        fclose(f);
        return -1;
    }
    if (got == cap && fgetc(f) != EOF)
    {
        fclose(f);
        return -1; /* file is larger than the caller's buffer */
    }
    fclose(f);
    if (out_len)
        *out_len = got;
    return 0;
}

int pt_dir_ensure(const char *path)
{
    if (!path)
        return -1;
    /* EEXIST is normal; the subsequent fopen is the real test. */
    sceKernelMkdir(path, 0777);
    return 0;
}

int pt_file_unlink(const char *path)
{
    if (!path)
        return -1;
    return remove(path) == 0 ? 0 : -1;
}

int pt_file_write_atomic(const char *path, const char *tmp, const void *buf, size_t len)
{
    FILE *f;
    int ok = 0;

    if (!path || !tmp || (!buf && len))
        return -1;
    sceKernelMkdir("/data/GoldHEN", 0777); /* GoldHEN normally already made it */
    if (pt_dir_ensure(PT_DIR) != 0)
        return -1;

    remove(tmp);
    f = fopen(tmp, "wb");
    if (!f)
        return -1;

    if (len == 0 || fwrite(buf, 1, len, f) == len)
        ok = 1;
    if (fflush(f) != 0)
        ok = 0;
    if (fclose(f) != 0)
        ok = 0;
    if (!ok)
    {
        remove(tmp);
        return -1;
    }

    if (rename(tmp, path) != 0)
    {
        /* Some Orbis rename implementations refuse to replace an existing
         * target.  Remove it and retry once; this fallback is not atomic. */
        remove(path);
        if (rename(tmp, path) != 0)
        {
            remove(tmp);
            return -1;
        }
    }
    return 0;
}

int pt_file_copy_atomic(const char *src, const char *dst, const char *dst_tmp)
{
    FILE *in;
    FILE *out;
    unsigned char buf[4096];
    size_t n;
    int ok = 1;

    if (!src || !dst || !dst_tmp)
        return -1;
    in = fopen(src, "rb");
    if (!in)
        return -1;
    remove(dst_tmp);
    out = fopen(dst_tmp, "wb");
    if (!out)
    {
        fclose(in);
        return -1;
    }

    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
    {
        if (fwrite(buf, 1, n, out) != n)
        {
            ok = 0;
            break;
        }
    }
    if (ferror(in))
        ok = 0;
    if (fflush(out) != 0 || fclose(out) != 0)
        ok = 0;
    fclose(in);
    if (!ok)
    {
        remove(dst_tmp);
        return -1;
    }

    if (rename(dst_tmp, dst) != 0)
    {
        remove(dst);
        if (rename(dst_tmp, dst) != 0)
        {
            remove(dst_tmp);
            return -1;
        }
    }
    return 0;
}

int pt_file_exists(const char *path)
{
    FILE *f;
    int fd;
    if (!path)
        return 0;
    f = fopen(path, "rb");
    if (f)
    {
        fclose(f);
        return 1;
    }
    fd = sceKernelOpen(path, O_RDONLY, 0);
    if (fd < 0)
        return 0;
    sceKernelClose(fd);
    return 1;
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

    /* Prefer the kernel process-time counter.  On some PS4 firmware the
     * libc CLOCK_MONOTONIC mapping advances at a different rate (or includes
     * rest time), which made a short session look several times longer. */
    {
        uint64_t us = sceKernelGetProcessTime();
        if (us > 0 && us < 0x0020000000000000ull)
            return us * 1000ull;
    }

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
