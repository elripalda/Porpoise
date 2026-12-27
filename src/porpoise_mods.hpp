/* Porpoise - Riivolution mods: what's in the player's mods folder for a game,
 * the choices made, and what the core is told as the game starts.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A mod is what its maker says to copy to an SD card: a riivolution folder
 * with an XML, and the mod's own files beside it. It goes in <data>/mods, as
 * it is or in a folder of its own (<data>/mods/<any name>/riivolution/...).
 * Dolphin does the patching (DiscIO/Riivolution*); the disc image is never
 * changed. This file reads only the XML's options, to list them. */
#pragma once

#include <string>
#include <vector>

namespace porpoise::mods
{
struct Option
{
    std::string xml, root;    /* the XML, and the folder that stands for the SD card */
    std::string mod;          /* the mod's name: its folder's, else the XML's */
    std::string section, id, name;
    std::vector<std::string> choices;
    int choice = 0;           /* 0 off, else the choice (1 the first): the player's, or the mod's own default */
};
struct List
{
    bool on = true;           /* Use Mods: off, the game starts as it is on the disc */
    std::vector<Option> options;
};

/* The options for this game (its six-character ID) in dir (<data>/mods),
 * with the player's choices. */
List load(const std::string &dir, const std::string &game_id);
bool save(const std::string &dir, const std::string &game_id, const List &list);
/* Before a game starts: the file for the core (PORPOISE_MODS) naming what is
 * chosen, or "" when nothing is. */
std::string prepare(const std::string &dir, const std::string &game_id);

/* One XML's options when it is a Riivolution XML for the game (tests). */
bool parse_xml(const std::string &text, const std::string &game_id, std::vector<Option> &out);
} // namespace porpoise::mods
