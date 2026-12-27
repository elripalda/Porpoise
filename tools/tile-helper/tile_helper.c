/* Porpoise - what a home screen tile needs done on the home screen itself: the logo on its page, in place of its
 * name in plain text, and taking the tile away.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The home screen draws the picture its own database names for a title: logoImageInfo, in tbl_conceptmetadata
 * of /system_data/priv/mms/app.db. Store games' comes from PlayStation Network; homebrew has none. The way to
 * give one (a PNG beside the title's art in /user/appmeta, the database pointed at it) is Art Swap's (Gary
 * Riches, helper/src/logo.c and appdb.c, GPL-3.0-or-later), found by ensamvarg360's Spela.
 *
 * An app can't reach either, so Porpoise hands this program to the jailbreak's ELF loader. It reads which
 * tiles have a logo from <data>/home-art/logos.txt ("PPSA98001<tab>/data/porpoise/home-art/GZLE01-logo.png", or
 * "-" for one taken off), and only ever touches Porpoise's own: its tiles, PPSA98001 to PPSA98999, and for a logo
 * Porpoise itself, PPSA99764 (which it never takes off the home screen). A tile just made
 * isn't on the home screen until it's installed: it's waited for. Installing it again drops the logo, so
 * Porpoise runs this each time it starts, and it ends at once when all of them show.
 *
 * What it did is in <data>/home-art/logos-log.txt; the database as it was before the first change in
 * <data>/home-art/app.db.before-logos. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "sqlite3.h"

#ifndef TILE_HELPER_TEST
#include <dlfcn.h>
#include <ps5/kernel.h>
#include <sys/mount.h>
#include <sys/param.h>
#endif
#include <dirent.h>
#include <stdint.h>

/* Porpoise writes over this: its data folder, a line break, and how many seconds to wait for tiles that
 * aren't on the home screen yet. */
#define ROOM 1024
__attribute__((used)) volatile char g_ask[ROOM] = "PORPOISE-TILE-HELPER-ASK-V1";

#ifndef TILE_HELPER_ROOT /* (the PC test's own copy of the console's folders) */
#define TILE_HELPER_ROOT ""
#endif
#define APP_DB TILE_HELPER_ROOT "/system_data/priv/mms/app.db"
#define MAX_TILES 1000

struct tile
{
    char id[12];
    char png[600]; /* "" : no logo */
    bool done;
};
static struct tile g_tiles[MAX_TILES];
static int g_count;
static char g_art[600]; /* <data>/home-art */

static void say(const char *format, ...)
{
    char path[700], when[32] = "";
    snprintf(path, sizeof path, "%s/logos-log.txt", g_art);
    struct stat st;
    FILE *f = fopen(path, stat(path, &st) == 0 && st.st_size > 64 * 1024 ? "w" : "a");
    if (!f)
        return;
    const time_t now = time(NULL);
    struct tm tm;
    if (gmtime_r(&now, &tm))
        strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(f, "%s ", when);
    va_list args;
    va_start(args, format);
    vfprintf(f, format, args);
    va_end(args);
    fputc('\n', f);
    fclose(f);
}

/* PPSA98001..PPSA98999 and nothing else. */
static bool ours(const char *id)
{
    if (strlen(id) != 9 || strncmp(id, "PPSA98", 6) != 0)
        return false;
    for (int i = 6; i < 9; ++i)
        if (id[i] < '0' || id[i] > '9')
            return false;
    return strcmp(id, "PPSA98000") != 0;
}

static bool can_have_logo(const char *id) { return ours(id) || strcmp(id, "PPSA99764") == 0; }

/* The list, tiles already seen to left out. */
static void read_list(void)
{
    static struct tile now[MAX_TILES];
    char path[700], line[700];
    int n = 0;
    snprintf(path, sizeof path, "%s/logos.txt", g_art);
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    while (n < MAX_TILES && fgets(line, sizeof line, f))
    {
        line[strcspn(line, "\r\n")] = 0;
        char *tab = strchr(line, '\t');
        if (!tab)
            continue;
        *tab = 0;
        if (!can_have_logo(line) || tab[1] == 0)
            continue;
        struct tile *t = &now[n++];
        memset(t, 0, sizeof *t);
        snprintf(t->id, sizeof t->id, "%s", line);
        if (strcmp(tab + 1, "-") != 0)
            snprintf(t->png, sizeof t->png, "%s", tab + 1);
        for (int i = 0; i < g_count; ++i)
            if (strcmp(g_tiles[i].id, t->id) == 0 && strcmp(g_tiles[i].png, t->png) == 0)
                t->done = g_tiles[i].done;
    }
    fclose(f);
    memcpy(g_tiles, now, sizeof now);
    g_count = n;
}

static bool copy_file(const char *from, const char *to)
{
    char part[720];
    snprintf(part, sizeof part, "%s.new", to);
    FILE *in = fopen(from, "rb"), *out = in ? fopen(part, "wb") : NULL;
    bool ok = out != NULL;
    static char buf[65536];
    unsigned char head[8] = {0};
    size_t n, total = 0;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0)
    {
        if (total == 0)
            memcpy(head, buf, n < 8 ? n : 8);
        total += n;
        ok = fwrite(buf, 1, n, out) == n;
    }
    if (in)
        fclose(in);
    if (out)
        ok = fclose(out) == 0 && ok;
    ok = ok && memcmp(head, "\x89PNG\r\n\x1a\n", 8) == 0;
    if (ok)
        chmod(part, 0777);
    ok = ok && rename(part, to) == 0;
    if (!ok)
        unlink(part);
    return ok;
}

static bool same_file(const char *a, const char *b)
{
    struct stat x, y;
    if (stat(a, &x) != 0 || stat(b, &y) != 0 || x.st_size != y.st_size)
        return false;
    FILE *f = fopen(a, "rb"), *g = fopen(b, "rb");
    bool same = f && g;
    static char p[32768], q[32768];
    while (same)
    {
        const size_t n = fread(p, 1, sizeof p, f), m = fread(q, 1, sizeof q, g);
        same = n == m && memcmp(p, q, n) == 0;
        if (n == 0)
            break;
    }
    if (f)
        fclose(f);
    if (g)
        fclose(g);
    return same;
}

/* The whole database as it was, once ever. */
static bool keep_first(sqlite3 *db)
{
    char path[700], part[720];
    snprintf(path, sizeof path, "%s/app.db.before-logos", g_art);
    if (access(path, F_OK) == 0)
        return true;
    snprintf(part, sizeof part, "%s.new", path);
    unlink(part);
    sqlite3 *out = NULL;
    bool ok = sqlite3_open(part, &out) == SQLITE_OK;
    sqlite3_backup *b = ok ? sqlite3_backup_init(out, "main", db, "main") : NULL;
    int rc = SQLITE_ERROR;
    for (int tries = 0; b && tries < 100; ++tries)
    {
        rc = sqlite3_backup_step(b, -1);
        if (rc != SQLITE_BUSY && rc != SQLITE_LOCKED)
            break;
        sqlite3_sleep(100);
    }
    if (b)
        sqlite3_backup_finish(b);
    sqlite3_close(out);
    ok = rc == SQLITE_DONE && rename(part, path) == 0;
    if (!ok)
        unlink(part);
    return ok;
}

/* The title's logoImageInfo: 1 (in value), 0 not on the home screen, -1 the database didn't answer. */
static int get(sqlite3 *db, const char *id, char *value, size_t size)
{
    sqlite3_stmt *st = NULL;
    int found = -1;
    value[0] = 0;
    if (sqlite3_prepare_v2(db, "SELECT m.logoImageInfo FROM tbl_contentinfo c JOIN tbl_conceptmetadata m "
                               "ON m.localConceptId = c.localConceptId WHERE c.titleId = ?1", -1, &st, NULL) == SQLITE_OK)
    {
        sqlite3_bind_text(st, 1, id, -1, SQLITE_STATIC);
        const int rc = sqlite3_step(st);
        if (rc == SQLITE_ROW)
        {
            const char *text = (const char *)sqlite3_column_text(st, 0);
            snprintf(value, size, "%s", text ? text : "");
            found = 1;
        }
        else if (rc == SQLITE_DONE)
            found = 0;
    }
    if (found < 0)
        say("the home screen's database can't be read: %s", sqlite3_errmsg(db));
    sqlite3_finalize(st);
    return found;
}

/* A concept can hold several titles; a tile's is its own (there twice, with ShadowMountPlus), and only such a one
 * is changed. */
static bool put(sqlite3 *db, const char *id, const char *value)
{
    if (!keep_first(db))
    {
        say("%s: the database couldn't be copied aside first, so it wasn't changed", id);
        return false;
    }
    sqlite3_stmt *st = NULL;
    bool ok = sqlite3_prepare_v2(db, "UPDATE tbl_conceptmetadata SET logoImageInfo = ?1 WHERE localConceptId = "
                                     "(SELECT localConceptId FROM tbl_contentinfo WHERE titleId = ?2) AND "
                                     "(SELECT count(*) FROM tbl_contentinfo c WHERE c.localConceptId = "
                                     "tbl_conceptmetadata.localConceptId AND c.titleId <> ?2) = 0", -1, &st, NULL) == SQLITE_OK;
    if (ok)
    {
        if (value[0])
            sqlite3_bind_text(st, 1, value, -1, SQLITE_STATIC);
        else
            sqlite3_bind_null(st, 1);
        sqlite3_bind_text(st, 2, id, -1, SQLITE_STATIC);
        ok = sqlite3_step(st) == SQLITE_DONE && sqlite3_changes(db) == 1;
    }
    if (!ok)
        say("%s: the database wasn't changed: %s", id, sqlite3_errmsg(db));
    sqlite3_finalize(st);
    return ok;
}

/* ---- a tile taken away ------------------------------------------------------------------- */

/* A folder and what's in it. Links aren't followed. */
static void remove_tree(const char *path, int depth)
{
    struct stat st;
    if (lstat(path, &st) != 0)
        return;
    if (!S_ISDIR(st.st_mode))
    {
        unlink(path);
        return;
    }
    DIR *d = depth < 4 ? opendir(path) : NULL;
    if (d)
    {
        for (struct dirent *e; (e = readdir(d));)
        {
            char inside[1200];
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 ||
                snprintf(inside, sizeof inside, "%s/%s", path, e->d_name) >= (int)sizeof inside)
                continue;
            remove_tree(inside, depth + 1);
        }
        closedir(d);
    }
    rmdir(path);
}

/* What the console says it is: 1 one of Porpoise's tiles, 0 something else's, -1 there's nothing to go by. */
static int whose(const char *id)
{
    static char text[65537];
    char path[400];
    snprintf(path, sizeof path, TILE_HELPER_ROOT "/user/appmeta/%s/param.json", id);
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    const size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    return strstr(text, "PORPOISEFWD") != NULL;
}

/* The system's own uninstall, as Delete on the home screen. It's the console's shell that may ask for it, so
 * this program goes by the shell's ID for that call (as PS5 Upload does). */
#ifndef TILE_HELPER_TEST
static int uninstall(const char *id)
{
    char at[64];
    snprintf(at, sizeof at, "/system_ex/app/%s", id);
    struct statfs s;
    for (int i = 0; i < 4 && statfs(at, &s) == 0 && strcmp(s.f_mntonname, at) == 0 && strcmp(s.f_fstypename, "nullfs") == 0; ++i)
        if (unmount(at, MNT_FORCE) != 0)
        {
            say("%s: still in use (%s)", id, strerror(errno));
            break;
        }
    rmdir(at);
    void *lib = dlopen("libSceAppInstUtil.sprx", RTLD_LAZY);
    int (*start)(void) = lib ? (int (*)(void))dlsym(lib, "sceAppInstUtilInitialize") : NULL;
    int (*away)(const char *, void *, void *) = lib ? (int (*)(const char *, void *, void *))dlsym(lib, "sceAppInstUtilAppUnInstall") : NULL;
    if (!away)
        return -1;
    if (start)
        start();
    const pid_t me = getpid();
    const uint64_t was = kernel_get_ucred_authid(me);
    if (was)
        kernel_set_ucred_authid(me, 0x3800000000000010ull);
    const int rc = away(id, NULL, NULL);
    for (int i = 0; was && i < 3; ++i)
    {
        kernel_set_ucred_authid(me, was);
        if (kernel_get_ucred_authid(me) == was)
            break;
    }
    sleep(1);
    return rc;
}
#else
int uninstall(const char *id); /* (the test's: tests/tile-helper/console.c) */
#endif

/* The tiles in remove.txt, whose folders Porpoise has deleted. How many are still there. */
static int take_away(void)
{
    char path[700], line[64];
    static char ids[MAX_TILES][12];
    static bool gone[MAX_TILES];
    int n = 0, left = 0;
    snprintf(path, sizeof path, "%s/remove.txt", g_art);
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    while (n < MAX_TILES && fgets(line, sizeof line, f))
    {
        line[strcspn(line, "\r\n")] = 0;
        if (ours(line))
            snprintf(ids[n++], sizeof ids[0], "%s", line);
    }
    fclose(f);
    for (int i = 0; i < n; ++i)
    {
        char folder[200], value[512];
        struct stat st;
        gone[i] = false;
        snprintf(folder, sizeof folder, TILE_HELPER_ROOT "/data/homebrew/%s", ids[i]);
        const int who = whose(ids[i]);
        if (stat(folder, &st) == 0 || who == 0)
        {
            say("%s: %s, so it stays", ids[i], who == 0 ? "it isn't Porpoise's" : "it has been made again");
            gone[i] = true;
            continue;
        }
        sqlite3 *db = NULL;
        int there = -1;
        if (sqlite3_open_v2(APP_DB, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK)
        {
            sqlite3_busy_timeout(db, 10000);
            there = get(db, ids[i], value, sizeof value);
        }
        if (there != 0)
        {
            const int rc = uninstall(ids[i]);
            say(rc == 0 ? "%s: taken off the home screen (0x%08x)" : "%s: the console didn't take it off (0x%08x)", ids[i], (unsigned)rc);
            /* (a title put on by ShadowMountPlus can be there twice) */
            if (rc == 0 && db && get(db, ids[i], value, sizeof value) == 1)
                uninstall(ids[i]);
            there = db ? get(db, ids[i], value, sizeof value) : rc == 0 ? 0 : -1;
        }
        sqlite3_close(db);
        if (there == 0)
        {
            char left_over[200];
            snprintf(left_over, sizeof left_over, TILE_HELPER_ROOT "/user/appmeta/%s", ids[i]);
            remove_tree(left_over, 0);
            snprintf(left_over, sizeof left_over, TILE_HELPER_ROOT "/user/app/%s", ids[i]);
            remove_tree(left_over, 0);
            gone[i] = true;
        }
        else
            ++left;
    }
    /* What's done comes off the list; one that came onto it meanwhile stays. */
    static char keep[MAX_TILES * 12];
    size_t size = 0;
    keep[0] = 0;
    if ((f = fopen(path, "r")))
    {
        while (fgets(line, sizeof line, f))
        {
            line[strcspn(line, "\r\n")] = 0;
            bool done = !ours(line);
            for (int i = 0; i < n; ++i)
                done |= gone[i] && strcmp(ids[i], line) == 0;
            if (!done && size + 12 < sizeof keep)
                size += (size_t)snprintf(keep + size, sizeof keep - size, "%s\n", line);
        }
        fclose(f);
        if (size == 0)
            unlink(path);
        else if ((f = fopen(path, "w")))
        {
            fwrite(keep, 1, size, f);
            fclose(f);
        }
    }
    return left;
}

/* True once there's nothing more to do for it. */
static bool see_to(sqlite3 *db, const struct tile *t)
{
    static const char *const roots[] = {TILE_HELPER_ROOT "/user/appmeta", TILE_HELPER_ROOT "/user/appmeta/external"};
    char folder[400] = "", logo[440], value[512], want[520];
    struct stat st;
    for (int i = 0; i < 2 && !folder[0]; ++i)
    {
        snprintf(folder, sizeof folder, "%s/%s", roots[i], t->id);
        if (stat(folder, &st) != 0 || !S_ISDIR(st.st_mode))
            folder[0] = 0;
    }
    const int found = get(db, t->id, value, sizeof value);
    if (found < 0 || !folder[0])
        return false;
    if (found == 0)
        return false; /* being installed */
    snprintf(logo, sizeof logo, "%s/logo.png", folder);
    const char *seen = logo + strlen(TILE_HELPER_ROOT); /* (as the console names it) */
    const bool shown = strncmp(value, seen, strlen(seen)) == 0;
    if (!t->png[0])
    {
        if (shown && !put(db, t->id, ""))
            return false;
        if (shown)
        {
            unlink(logo);
            say("%s: its logo is off", t->id);
        }
        return true;
    }
    if (shown && same_file(t->png, logo))
        return true;
    if (!copy_file(t->png, logo))
    {
        say("%s: %s couldn't be copied to %s (%s)", t->id, t->png, logo, strerror(errno));
        return true; /* trying again won't help */
    }
    /* (the time makes the home screen read the picture again) */
    snprintf(want, sizeof want, "%s?ts=%lld", seen, (long long)time(NULL));
    if (!put(db, t->id, want))
        return false;
    say("%s: its logo shows (%s)", t->id, t->png);
    return true;
}

int main(void)
{
    char ask[ROOM];
    for (int i = 0; i < ROOM; ++i)
        ask[i] = g_ask[i];
    ask[ROOM - 1] = 0;
    char *line = strchr(ask, '\n');
    if (ask[0] != '/' || !line)
        _exit(1);
    *line = 0;
    const int wait_s = atoi(line + 1);
    snprintf(g_art, sizeof g_art, "%s/home-art", ask);

    /* One at a time: the one running reads the list again as it goes. */
    char lock[700];
    snprintf(lock, sizeof lock, "%s/.logos-lock", g_art);
    const int held = open(lock, O_CREAT | O_RDWR, 0666);
    if (held < 0 || flock(held, LOCK_EX | LOCK_NB) != 0)
        _exit(0);

    const time_t until = time(NULL) + (wait_s > 0 && wait_s <= 1800 ? wait_s : 0);
    for (int tries = 0;; ++tries)
    {
        const int staying = tries < 3 ? take_away() : 0;
        read_list();
        int left = 0;
        for (int i = 0; i < g_count; ++i)
            left += !g_tiles[i].done;
        if (left)
        {
            sqlite3 *db = NULL;
            if (sqlite3_open_v2(APP_DB, &db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK)
            {
                sqlite3_busy_timeout(db, 10000); /* the home screen holds it only briefly */
                left = 0;
                for (int i = 0; i < g_count; ++i)
                {
                    if (!g_tiles[i].done)
                        g_tiles[i].done = see_to(db, &g_tiles[i]);
                    left += !g_tiles[i].done;
                }
            }
            else
                say("the home screen's database can't be opened: %s", db ? sqlite3_errmsg(db) : "no memory");
            sqlite3_close(db);
        }
        if ((left == 0 && staying == 0) || time(NULL) >= until)
            break;
        sleep(3);
    }
    close(held);
    _exit(0);
}
