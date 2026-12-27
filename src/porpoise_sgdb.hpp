/* Porpoise - art from SteamGridDB (steamgriddb.com) and the LaunchBox Games Database
 * (gamesdb.launchbox-app.com) for home screen tiles.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * With the player's own API key (free, from their SteamGridDB account): games found by name, and each one's
 * icons, covers, banners, backdrops and logos, made and shared by SteamGridDB's community. The requests and
 * the sizes asked for follow Art Swap (Gary Riches, GPL-3.0-or-later). The key is kept in
 * <data>/steamgriddb.ini and sent to SteamGridDB only; the small pictures are kept in <data>/cache/
 * steamgriddb.
 *
 * LaunchBox has no key and no published API: what its own site asks is asked here, only when the player looks
 * for a game, one game at a time. It has what SteamGridDB doesn't: 16:9 backgrounds, screenshots, boxes. */
#pragma once

#include <string>
#include <vector>

namespace porpoise::sgdb
{
enum Kind
{
    Icons = 0,
    Covers,
    Banners,
    Backdrops,
    Logos,
    Screenshots, /* LaunchBox only */
    kKinds,
};
enum Source
{
    SteamGrid = 0,
    LaunchBox,
};
enum State
{
    Idle = 0,
    Loading,
    Ready,
    Empty,   /* nothing there */
    NoKey,
    BadKey,  /* SteamGridDB doesn't take it */
    Busy,    /* too many requests just now */
    Offline, /* no answer */
};
struct Hit
{
    long long id = 0;
    std::string name;
    int year = 0;
    std::string platform; /* LaunchBox: a game is there once for each */
};
struct Pic
{
    long long id = 0;
    std::string url, thumb, author, style;
    int w = 0, h = 0;
};
struct Listing
{
    State state = Idle;
    std::vector<Pic> pics;
    int pages = 0;     /* read so far */
    bool more = false; /* there's another */
};
void init(const std::string &data_dir);
bool have_key();
/* Its last four characters, for a settings row. */
std::string key_tail();
/* Tried with SteamGridDB, and kept if it's good: key_state() says Loading, then Ready, BadKey, Offline... */
void try_key(const std::string &key);
State key_state();
void forget_key();

/* One more each time any of the answers below changed. */
unsigned changes();
/* Whose art: what was found is forgotten when it changes. */
void set_source(Source source);
Source source();
bool has_kind(Source source, int kind);
void search(const std::string &name, bool wii = false);
State search_state(std::vector<Hit> &hits);
/* A game's pictures of one kind; more: the page after those read. */
void list(long long game, Kind kind, bool more = false);
Listing listing(long long game, Kind kind);
/* A small picture's file, or "" while it isn't here (it's asked for). */
std::string small(const Pic &pic);
/* The picture itself, into base + ".png" or ".jpg": Loading, then Ready (file) or why not. One at a time. */
void fetch(const Pic &pic, const std::string &base);
State fetch_state(std::string &file);
/* The pages are closed: what's still waiting isn't needed. */
void close();

/* ---- for the tests ---- */
std::vector<Hit> read_hits(const std::string &json);
bool read_pics(const std::string &json, int smallest, std::vector<Pic> &out, long long &total, long long &limit);
bool read_launchbox_hits(const std::string &text, const std::string &name, bool wii, std::vector<Hit> &out);
std::vector<Pic> read_launchbox_pics(const std::string &json, Kind kind);
bool allowed(const std::string &url);
} // namespace porpoise::sgdb
