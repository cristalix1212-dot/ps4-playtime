#ifndef PT_CONFIG_H
#define PT_CONFIG_H

#include <stdint.h>

typedef struct pt_config
{
    uint32_t checkpoint_minutes;
    uint32_t min_session_seconds;
} pt_config;

void pt_config_defaults(pt_config *cfg);
void pt_config_load(pt_config *cfg);

#endif
