#ifndef PT_RECOVER_H
#define PT_RECOVER_H

#include "pt_format.h"

/* Merge an orphaned session.bin into stats and save.  Used by the viewer so a
 * session is visible immediately after the game is killed/exited, even if the
 * plugin's atexit did not run.  Returns 1 if a session was merged, 0 if there
 * was nothing to do, -1 if the aggregate could not be saved. */
int pt_recover_pending(pt_stats *stats, uint32_t min_seconds);

#endif
