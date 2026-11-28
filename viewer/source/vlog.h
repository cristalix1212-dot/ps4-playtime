#ifndef PT_VLOG_H
#define PT_VLOG_H

#include <stdio.h>

/* Viewer-side diagnostics.  printf goes to the GoldHEN klog in homebrew and
 * is safe to call from the main thread; it is not used by the resident PRX. */
#define VLOG(...)                                                                      \
    do                                                                                 \
    {                                                                                  \
        printf("[OrbisPlaytime] " __VA_ARGS__);                                        \
        fflush(stdout);                                                                \
    } while (0)

#endif
