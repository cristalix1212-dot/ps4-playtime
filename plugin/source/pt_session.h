#ifndef PT_SESSION_H
#define PT_SESSION_H

#include "pt_config.h"
#include "pt_format.h"

/* Returns 1 when a session was started, 0 when tracking is intentionally
 * skipped (unsupported/newer data, no permission, short/ignored title). */
int pt_session_start(const pt_config *cfg, const char *title_id, const char *name);
void pt_session_checkpoint(void);
void pt_session_end(void);
int pt_session_is_active(void);

#endif
