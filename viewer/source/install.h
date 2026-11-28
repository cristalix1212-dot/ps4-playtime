#ifndef PT_INSTALL_H
#define PT_INSTALL_H

#include <stddef.h>

/* Copies the bundled PRX to /data/GoldHEN/plugins and makes sure
 * /data/GoldHEN/plugins.ini loads it in [default].
 * Returns 0 on success, -1 on failure; msg always receives a short status. */
int pt_install_plugin(char *msg, size_t msg_size);

/* 0 = PRX missing, 1 = PRX present but not enabled, 2 = enabled. */
int pt_plugin_status(void);

#endif
