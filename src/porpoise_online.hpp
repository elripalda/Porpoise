/* Porpoise - what the menus ask of the internet for the player: one worker, the newest ask first.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * RetroAchievements' lists (porpoise_racat) and SteamGridDB's art (porpoise_sgdb) queue their requests here.
 * The connection is made for the first and closed when there's nothing left, or a game starts. The console's
 * HTTPS comes from the host (set_web), so the PC preview and the tests can stand in for it. */
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace porpoise::online
{
class Web
{
public:
    virtual ~Web() = default;
    virtual bool open() = 0;
    /* The HTTP status with whatever came back in out, or -1 with no answer. form: a POST. bearer: an API key, or "". */
    virtual int request(const std::string &url, const std::string *form, const std::string &bearer,
                        std::vector<std::uint8_t> &out, std::size_t limit) = 0;
};
void set_web(std::function<std::unique_ptr<Web>()> make);
bool available();
/* key: a second ask with the same one while the first still waits replaces it (and goes first). The job is given
 * null when the console is offline. */
using Job = std::function<void(Web *)>;
void post(const std::string &key, Job job, bool first = true);
/* Asks whose key starts with prefix, not begun yet, are dropped. */
void forget(const std::string &prefix);
/* Nothing more is started, what waits is dropped, and the connection closes after the request in hand (a game is
 * starting); go() again after it. */
void stop();
void go();
bool idle();

std::string url_encode(const std::string &s);
/* A whole file, in place of the old one once it's written. */
bool save_file(const std::string &path, const void *data, std::size_t size, int mode = 0666);
bool read_file(const std::string &path, std::string &out);
bool have_file(const std::string &path);
bool is_picture(const std::vector<std::uint8_t> &data); /* a PNG or a JPEG */
} // namespace porpoise::online
