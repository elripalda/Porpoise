/* The console's uninstall, for the test: the title's rows go from the made-up database, one of them a time when
 * it's there twice; a title that "won't" stays. SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "sqlite3.h"

int uninstall(const char *id);
int uninstall(const char *id)
{
    if (strcmp(id, "PPSA98666") == 0)
        return -2136997886;
    sqlite3 *db = NULL;
    char sql[400];
    int rc = sqlite3_open(TILE_HELPER_ROOT "/system_data/priv/mms/app.db", &db);
    sqlite3_busy_timeout(db, 5000);
    snprintf(sql, sizeof sql, "DELETE FROM tbl_conceptmetadata WHERE localConceptId = (SELECT localConceptId FROM tbl_contentinfo WHERE titleId = '%s');"
                              "DELETE FROM tbl_contentinfo WHERE titleId = '%s';", id, id);
    if (rc == SQLITE_OK)
        rc = sqlite3_exec(db, sql, NULL, NULL, NULL);
    sqlite3_close(db);
    return rc;
}
