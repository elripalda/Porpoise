/* Porpoise - a game's RetroAchievements before it was ever played here.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RetroAchievements names a game by a hash of its disc, which a compressed one (RVZ) is slow to give. For the
 * library it's found by its name instead, in RetroAchievements' own list of GameCube or Wii games; its set and
 * what the player has unlocked are then kept as the core's own list is (<data>/achievements/<disc ID>.txt), and
 * the first time it's played the core's list, found by hash, takes over. Every request is the player's, with
 * their account; nothing is asked for while signed out, and nothing goes anywhere but this console. */
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace porpoise::racat
{
enum State
{
    Unknown = 0, /* not asked for */
    Loading,
    Ready,     /* its list is kept */
    NoSet,     /* RetroAchievements has none for it */
    SignedOut,
    Failed,    /* no answer: what was kept before, if anything, still shows */
};
struct Game
{
    std::string id;                  /* the disc ID */
    std::vector<std::string> titles; /* its names: GameTDB's, the disc's, the file's */
    bool wii = false;
};
/* account: the player's name and token, false when signed out. */
void init(const std::string &data_dir, std::function<bool(std::string &user, std::string &token)> account);
/* Its list, asked for when it's not kept or not looked at yet since Porpoise started. */
State want(const Game &game);
State state(const std::string &disc_id);
/* The badges of a kept list that aren't here yet: the first few for a game's page, all for the list's own. */
void want_badges(const std::string &disc_id, std::size_t most);
/* A list was written since the last call: this game's. */
bool take_changed(std::string &disc_id);
/* Every game of the library at once, for the page of all achievements: which have a set, and how much of it is
 * unlocked (two requests for each console, not one a game). */
struct Summary
{
    std::string disc_id, title, badge_url;
    int unlocked = 0, total = 0, points_total = 0;
};
void want_library(const std::vector<Game> &games);
State library(std::vector<Summary> &out);
/* These badges (their addresses), when they aren't here yet. */
void want_pictures(const std::vector<std::string> &urls);
/* Signed in or out: everything is looked at again. */
void account_changed();

/* ---- for the tests ---- */
/* A name as it's compared: "The Legend of Zelda: Twilight Princess" and "Legend of Zelda, The - Twilight
 * Princess" are the same. "" for none. */
std::string plain_name(const std::string &title);
struct Listed
{
    unsigned id = 0;
    std::string title;
    int achievements = -1; /* -1: not said */
    int points = 0;
    std::string badge;
};
/* The set for a game with these names, 0 for none. */
unsigned match(const std::vector<Listed> &list, const std::vector<std::string> &titles);
/* RetroAchievements' answers, as text the library reads. old: the list kept before (its dates and progress). */
std::string list_text(const std::string &patch_json, const std::string &unlocks_json, const std::string &old);
std::vector<Listed> read_games(const std::string &json);
struct Progress
{
    unsigned id = 0;
    int unlocked = 0, total = 0;
};
std::vector<Progress> read_progress(const std::string &json);
} // namespace porpoise::racat
