/* Minimal host-test stand-in for the Orbis libkernel header. */
#ifndef PT_FAKE_LIBKERNEL_H
#define PT_FAKE_LIBKERNEL_H

#include <stddef.h>
#include <stdint.h>

typedef unsigned long OrbisPthread;
typedef struct
{
    int reserved;
} OrbisPthreadAttr;

/* TCC used by the host tests does not expose the GCC atomic builtins.  The
 * test is single-threaded, so plain assignments are sufficient there. */
#ifdef __TINYC__
static int pt_fake_test_and_set(volatile int *p, int v)
{
    int old = *p;
    *p = v;
    return old;
}
#define __sync_lock_test_and_set(p, v) pt_fake_test_and_set((p), (v))
#define __sync_lock_release(p) ((*(p)) = 0)
#endif

int scePthreadAttrInit(OrbisPthreadAttr *attr);
int scePthreadAttrSetstacksize(OrbisPthreadAttr *attr, size_t size);
int scePthreadAttrDestroy(OrbisPthreadAttr *attr);
int scePthreadCreate(OrbisPthread *tid, const void *attr, void *(*fn)(void *), void *arg,
                     const char *name);
int scePthreadDetach(OrbisPthread tid);
int sceKernelUsleep(uint32_t usec);
int sceKernelSleep(uint32_t seconds);
int sceKernelRename(const char *from, const char *to);

#endif
