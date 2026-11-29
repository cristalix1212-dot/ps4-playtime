#ifndef PT_PLATFORM_H
#define PT_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

/* All functions are non-throwing and never allocate. */

/* 1 = file absent, 0 = success, -1 = error/too large. */
int pt_file_read(const char *path, void *buf, size_t cap, size_t *out_len);
/* Write to tmp, fsync, close, rename(tmp, path). 0 on success. */
int pt_file_write_atomic(const char *path, const char *tmp, const void *buf, size_t len);
int pt_dir_ensure(const char *path);
int pt_file_unlink(const char *path);
/* 1 if the path can be opened for reading, 0 otherwise. */
int pt_file_exists(const char *path);
/* Copy src to dst through dst_tmp + rename.  Returns 0 on success. */
int pt_file_copy_atomic(const char *src, const char *dst, const char *dst_tmp);

uint64_t pt_wall_seconds(void);
uint64_t pt_mono_ns(void);   /* CLOCK_MONOTONIC: does not advance in rest mode */
uint64_t pt_boot_ns(void);   /* CLOCK_BOOTTIME: advances in rest mode, if available */
uint64_t pt_process_id(void);

#endif
