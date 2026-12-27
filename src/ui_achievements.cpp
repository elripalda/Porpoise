/* Porpoise UI - reading a kept list of achievements (ui_achievements.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui_achievements.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace porpoise::ui
{
namespace
{
std::vector<std::string> split_tabs(const std::string &line)
{
    std::vector<std::string> out;
    std::size_t at = 0;
    for (;;)
    {
        const std::size_t tab = line.find('\t', at);
        out.push_back(line.substr(at, tab == std::string::npos ? std::string::npos : tab - at));
        if (tab == std::string::npos)
            break;
        at = tab + 1;
    }
    return out;
}

} // namespace

bool parse_achievements(const std::string &text, AchievementSet &out)
{
    out = AchievementSet{};
    std::size_t at = 0;
    while (at < text.size())
    {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        const std::vector<std::string> f = split_tabs(text.substr(at, end - at));
        at = end + 1;
        if (f.empty())
            continue;
        if (f[0] == "G" && f.size() >= 8)
        {
            out.game_id = unsigned(std::strtoul(f[1].c_str(), nullptr, 10));
            out.title = f[2];
            out.badge_url = f[3];
            out.unlocked = std::atoi(f[4].c_str());
            out.total = std::atoi(f[5].c_str());
            out.points = std::atoi(f[6].c_str());
            out.points_total = std::atoi(f[7].c_str());
        }
        else if (f[0] == "A" && f.size() >= 12)
        {
            Achievement a;
            a.id = unsigned(std::strtoul(f[1].c_str(), nullptr, 10));
            a.points = std::atoi(f[2].c_str());
            a.unlocked = f[3] == "1";
            a.unlock_time = std::atoll(f[4].c_str());
            a.type = std::atoi(f[5].c_str());
            a.rarity = float(std::atof(f[6].c_str()));
            a.progress = f[7];
            a.title = f[8];
            a.description = f[9];
            a.badge_url = f[10];
            a.badge_locked_url = f[11];
            out.list.push_back(a);
        }
    }
    /* Unlocked first, newest first; then the rest in the set's own order. */
    std::stable_sort(out.list.begin(), out.list.end(), [](const Achievement &a, const Achievement &b) {
        if (a.unlocked != b.unlocked)
            return a.unlocked;
        return a.unlocked && a.unlock_time > b.unlock_time;
    });
    return out.valid();
}

std::string badge_file(const std::string &url)
{
    const std::size_t slash = url.rfind('/');
    std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
    for (char &c : name)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'))
            c = '_';
    return name.empty() || name.size() > 64 ? std::string() : name;
}
} // namespace porpoise::ui
