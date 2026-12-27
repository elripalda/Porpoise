/* Porpoise - home screen forwarders: a tile of its own for one game.
 * A game's settings > Add to home screen writes a small app folder in
 * /data/homebrew (tools/forwarder/forwarder.cpp as its eboot.bin, a
 * forward.txt naming the game, the tile's icon and background); the player
 * registers it like any homebrew, and opening it opens Porpoise on that game
 * (--rom, docs/FORWARDER.md).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <string>
#include <vector>

#include "porpoise_tile_art.hpp"

namespace porpoise::forwarders
{
struct Options
{
    std::string title;      /* the tile's name */
    std::string game_id;    /* the disc ID: its art and choices go by it */
    std::string game_path;  /* the game's file */
    std::string cover_path; /* its cover, "" when it has none */
    porpoise::tileart::Spec art; /* the icon and background (the tile art editor's) */
    bool exit_after_game = true;
    bool vrr = false; /* Settings > Video > Refresh Rate: VRR (the tile's own declaration) */
};
struct Result
{
    bool ok = false;
    std::string title_id, folder, error;
    int logo = 0; /* 1: it shows once the tile is installed; 2: the ELF loader didn't answer (tried again when Porpoise starts) */
};
/* Where the player's own art goes: <data>/home-art, as <ID>-icon and
 * <ID>-background (.png or .jpg). */
std::string art_dir(const std::string &data_dir);
/* The title ID of the forwarder already made for this game, or "". */
std::string existing(const std::string &data_dir, const std::string &game_path);
/* Makes (or remakes) the game's forwarder. Slow-ish (its art): a second or two. */
Result make(const std::string &data_dir, const Options &options);
/* Brings the tiles already made up to date: this Porpoise's tile program and
 * launcher, and the file modes the console starts an app with. */
void repair(const std::string &data_dir);
/* 5.5: the tiles there are: the ones in /data/homebrew, and any whose folder has gone but that are still on the
 * home screen. */
struct Tile
{
    std::string title_id, title, game_path;
    bool folder = false; /* its folder is there: ShadowMountPlus puts it back when only the tile is deleted */
};
std::vector<Tile> all();
struct Removal
{
    bool ok = false;     /* its folder is gone */
    bool sent = false;   /* and the ELF loader is taking the tile off the home screen */
    std::string error;
};
/* A tile taken away: its folder, then the tile itself (tools/tile-helper). Only ever one of Porpoise's own. */
Removal remove(const std::string &data_dir, const std::string &title_id);
/* 5.5: a picture (home-art, as a PNG) in place of the name on a tile's page; "" for the name again. */
void set_logo(const std::string &data_dir, const std::string &title_id, const std::string &png);
/* The tiles' logos put on the home screen (tools/tile-helper, through the ELF loader), which are gone after a
 * tile is installed again. wait_s: how long it stays for a tile that's about to be installed. False: the loader
 * didn't answer. Nothing is sent when no tile has one. Tiles taken away while the loader didn't answer
 * (<data>/home-art/remove.txt) go then too. */
bool show_logos(const std::string &data_dir, int wait_s);
/* Porpoise's own logo in place of its name on its page, and then show_logos, on a thread of its own: at each start,
 * as an update puts the name back. */
void show_own_logo(const std::string &data_dir);
} // namespace porpoise::forwarders
