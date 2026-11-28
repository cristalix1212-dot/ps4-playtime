#ifndef PT_APPDB_H
#define PT_APPDB_H

#include <stddef.h>

/* Read TITLE for a title id directly from the PS4 application database
 * /system_data/priv/mms/app.db.  This is the same source Apollo uses
 * (tbl_appinfo.key='TITLE'); it works for fake/unsigned packages whose
 * param.sfo has no TITLE.  Returns 1 on success. */
int pt_appdb_title(const char *title_id, char *out, size_t out_size);

#endif
