#ifndef PT_UI_H
#define PT_UI_H

#include "gfx.h"
#include "pt_format.h"

#include <stddef.h>

void ui_draw(pt_gfx *g, const pt_stats *stats, int scroll, int selected,
             const char *toast, int plugin_status);
int ui_record_index(const pt_stats *stats, int visible);
int ui_game_count(const pt_stats *stats);
void ui_format_duration(uint64_t seconds, char *out, size_t out_size);
void ui_format_date(uint64_t unix_seconds, char *out, size_t out_size);
int ui_export_json(const pt_stats *stats, char *msg, size_t msg_size);

#endif
