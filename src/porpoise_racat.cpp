/* Porpoise - RetroAchievements for games not played here yet (porpoise_racat.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The requests are the ones RetroAchievements' own clients make (dorequest.php; its answers as in RAWeb's
 * app/Connect/Actions): a console's games once a week, then a game's set and the player's unlocks when its page
 * is opened, once each time Porpoise starts. Starting a session isn't one of them: that would say it's being
 * played. */
#include "porpoise_racat.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>

#include "porpoise_json.hpp"
#include "porpoise_online.hpp"
#include "trace.hpp"
#include "ui_achievements.hpp"

namespace porpoise::racat
{
namespace
{
constexpr const char *kServer = "https://retroachievements.org/dorequest.php";
constexpr unsigned kWarningId = 101000001; /* "unknown emulator", not an achievement */
constexpr long long kListDays = 7;

std::mutex g_lock;
std::string g_dir; /* <data>/achievements */
std::function<bool(std::string &, std::string &)> g_account;
std::map<std::string, State> g_state;
std::vector<std::string> g_changed;
std::map<int, std::vector<Listed>> g_games; /* 16 the GameCube's, 19 the Wii's */
std::vector<Summary> g_library;
State g_library_state = Unknown;
std::atomic<unsigned> g_round{0};           /* one more each time the account changes: older answers are dropped */

std::string kept_path(const std::string &disc_id)
{
    std::string safe = disc_id;
    for (char &c : safe)
        if (!std::isalnum(static_cast<unsigned char>(c)))
            c = '_';
    return safe.empty() ? std::string() : g_dir + "/" + safe + ".txt";
}

std::string field(std::string s)
{
    for (char &c : s)
        if (c == '\t' || c == '\n' || c == '\r')
            c = ' ';
    return s;
}

void set_state(const std::string &id, State state, bool changed = false)
{
    std::lock_guard<std::mutex> lock(g_lock);
    g_state[id] = state;
    if (changed)
        g_changed.push_back(id);
}

/* The form's start: who asks. */
bool signed_form(const char *what, std::string &form)
{
    std::function<bool(std::string &, std::string &)> account;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        account = g_account;
    }
    std::string user, token;
    if (!account || !account(user, token))
        return false;
    form = std::string("r=") + what + "&u=" + online::url_encode(user) + "&t=" + online::url_encode(token);
    return true;
}

int ask(online::Web &web, const std::string &form, std::string &out, std::size_t limit)
{
    std::vector<std::uint8_t> body;
    const int status = web.request(kServer, &form, "", body, limit);
    out.assign(body.begin(), body.end());
    return status;
}

/* A console's games with achievements: this run's, the kept list, or RetroAchievements'. */
bool games_of(online::Web &web, int console, std::vector<Listed> &out)
{
    {
        std::lock_guard<std::mutex> lock(g_lock);
        const auto it = g_games.find(console);
        if (it != g_games.end())
        {
            out = it->second;
            return true;
        }
    }
    const std::string path = g_dir + "/games-" + std::to_string(console) + ".tsv";
    auto read_kept = [&] {
        std::string text;
        out.clear();
        if (!online::read_file(path, text))
            return false;
        for (std::size_t at = 0; at < text.size();)
        {
            std::size_t end = text.find('\n', at);
            if (end == std::string::npos)
                end = text.size();
            const std::string line = text.substr(at, end - at);
            at = end + 1;
            std::size_t tab[4] = {0, 0, 0, 0}; /* id, achievements, points, badge, name */
            bool whole = true;
            for (int i = 0; i < 4 && whole; ++i)
                whole = (tab[i] = line.find('\t', i ? tab[i - 1] + 1 : 0)) != std::string::npos;
            if (!whole)
                continue;
            Listed g;
            g.id = unsigned(std::strtoul(line.c_str(), nullptr, 10));
            g.achievements = std::atoi(line.c_str() + tab[0] + 1);
            g.points = std::atoi(line.c_str() + tab[1] + 1);
            g.badge = line.substr(tab[2] + 1, tab[3] - tab[2] - 1);
            g.title = line.substr(tab[3] + 1);
            if (g.id)
                out.push_back(std::move(g));
        }
        return !out.empty();
    };
    struct stat st{};
    const bool fresh = stat(path.c_str(), &st) == 0 && std::time(nullptr) - st.st_mtime < kListDays * 86400;
    bool ok = fresh && read_kept();
    if (!ok)
    {
        std::string form, json;
        /* The games with how many achievements each has; or, from a server without that, their names. */
        if (signed_form("systemgames", form) && ask(web, form + "&s=" + std::to_string(console), json, std::size_t(24) << 20) == 200)
            out = read_games(json);
        if (out.empty() && signed_form("officialgameslist", form) &&
            ask(web, form + "&c=" + std::to_string(console), json, std::size_t(8) << 20) == 200)
            out = read_games(json);
        ok = !out.empty();
        if (ok)
        {
            std::string text;
            for (const Listed &g : out)
                text += std::to_string(g.id) + "\t" + std::to_string(g.achievements) + "\t" + std::to_string(g.points) + "\t" +
                        field(g.badge) + "\t" + field(g.title) + "\n";
            mkdir(g_dir.c_str(), 0777);
            online::save_file(path, text.data(), text.size());
            ps5::debug::mark_value(console == 16 ? "racat: GameCube games with achievements" : "racat: Wii games with achievements",
                                   int(out.size()));
        }
        else
            ok = read_kept(); /* an older one does */
    }
    if (ok)
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_games[console] = out;
    }
    return ok;
}

void look_up(online::Web *web, const Game &game, unsigned round)
{
    auto finish = [&](State s, bool changed = false) {
        if (round == g_round.load())
            set_state(game.id, s, changed);
    };
    if (!web)
        return finish(Failed);
    /* The set the core found for this disc, when it has been played: surer than its name. */
    std::string old;
    ui::AchievementSet kept;
    online::read_file(kept_path(game.id), old);
    unsigned id = ui::parse_achievements(old, kept) ? kept.game_id : 0;
    if (id == 0)
    {
        std::vector<Listed> list;
        if (!games_of(*web, game.wii ? 19 : 16, list))
            return finish(Failed);
        id = match(list, game.titles);
        if (id == 0)
            return finish(NoSet);
    }
    std::string form, patch, unlocks;
    if (!signed_form("patch", form))
        return finish(SignedOut);
    if (ask(*web, form + "&g=" + std::to_string(id), patch, std::size_t(16) << 20) != 200)
        return finish(Failed);
    if (!signed_form("unlocks", form) || ask(*web, form + "&g=" + std::to_string(id) + "&h=0", unlocks, std::size_t(2) << 20) != 200)
        return finish(Failed);
    const std::string text = list_text(patch, unlocks, old);
    ui::AchievementSet set;
    if (!ui::parse_achievements(text, set))
        return finish(json::parse(patch)["Success"].truth() ? NoSet : Failed);
    if (round != g_round.load())
        return;
    mkdir(g_dir.c_str(), 0777);
    if (!online::save_file(kept_path(game.id), text.data(), text.size()))
        return finish(Failed);
    finish(Ready, true);
}
/* A few at a time: another page's asks go in between. */
void get_pictures(const std::string &key, const std::vector<std::pair<std::string, std::string>> &missing)
{
    online::forget("badges:");
    for (std::size_t from = 0; from < missing.size(); from += 6)
    {
        const std::vector<std::pair<std::string, std::string>> some(missing.begin() + long(from),
                                                                     missing.begin() + long(std::min(missing.size(), from + 6)));
        online::post(key + ":" + std::to_string(from), [some](online::Web *web) {
            for (const auto &b : some)
            {
                std::vector<std::uint8_t> png;
                if (web && web->request(b.first, nullptr, "", png, std::size_t(1) << 20) == 200 && online::is_picture(png))
                    online::save_file(b.second, png.data(), png.size());
            }
        }, false);
    }
}
} // namespace

std::string plain_name(const std::string &title)
{
    /* Letters and digits only, small; accents taken off; "&" as "and"; no "the"; nothing in brackets. */
    static const std::pair<const char *, char> kMarks[] = {
        {"\xC3\xA9", 'e'}, {"\xC3\x89", 'e'}, {"\xC3\xA8", 'e'}, {"\xC3\xAA", 'e'}, {"\xC3\xAB", 'e'}, {"\xC3\xA0", 'a'}, {"\xC3\xA1", 'a'},
        {"\xC3\xA2", 'a'}, {"\xC3\xA4", 'a'}, {"\xC3\xA3", 'a'}, {"\xC3\xB6", 'o'}, {"\xC3\x96", 'o'}, {"\xC3\xB3", 'o'}, {"\xC3\xB4", 'o'},
        {"\xC5\x8D", 'o'}, {"\xC5\x8C", 'o'}, {"\xC3\xBC", 'u'}, {"\xC3\x9C", 'u'}, {"\xC3\xBA", 'u'}, {"\xC5\xAB", 'u'}, {"\xC3\xAD", 'i'},
        {"\xC3\xAF", 'i'}, {"\xC3\xB1", 'n'}, {"\xC3\xA7", 'c'}};
    std::string out, word;
    auto end_word = [&] {
        if (word != "the")
            out += word;
        word.clear();
    };
    int deep = 0;
    for (std::size_t i = 0; i < title.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(title[i]);
        if (c == '(' || c == '[')
            ++deep;
        else if ((c == ')' || c == ']') && deep > 0)
        {
            --deep;
            continue;
        }
        if (deep > 0)
            continue;
        if (std::isalnum(c) && c < 0x80)
            word += char(std::tolower(c));
        else if (c == '&')
        {
            end_word();
            out += "and";
        }
        else if (c == '\'' || c == '.') /* "Luigi's", "Bros." */
            continue;
        else if (c >= 0x80)
        {
            for (const auto &m : kMarks)
                if (title.compare(i, 2, m.first) == 0)
                    word += m.second;
            while (i + 1 < title.size() && (static_cast<unsigned char>(title[i + 1]) & 0xC0) == 0x80)
                ++i;
        }
        else
            end_word();
    }
    end_word();
    return out;
}

unsigned match(const std::vector<Listed> &list, const std::vector<std::string> &titles)
{
    std::vector<std::string> names;
    for (const std::string &t : titles)
    {
        const std::string n = plain_name(t);
        if (n.size() >= 2 && std::find(names.begin(), names.end(), n) == names.end())
            names.push_back(n);
    }
    for (const std::string &want : names)
        for (const Listed &g : list)
        {
            if (g.achievements == 0 || g.title.find('~') != std::string::npos || g.title.find("[Subset") != std::string::npos)
                continue; /* nothing to unlock, a hack or homebrew, an extra set of another game */
            /* "Its name | its name in another country" */
            for (std::size_t at = 0; at <= g.title.size();)
            {
                std::size_t end = g.title.find('|', at);
                if (end == std::string::npos)
                    end = g.title.size();
                if (plain_name(g.title.substr(at, end - at)) == want)
                    return g.id;
                at = end + 1;
            }
        }
    return 0;
}

std::vector<Listed> read_games(const std::string &text)
{
    std::vector<Listed> out;
    const json::Value v = json::parse(text);
    const json::Value &list = v["Response"];
    for (std::size_t i = 0; i < list.items.size(); ++i)
    {
        const json::Value &g = list.items[i];
        if (i < list.keys.size()) /* id: name */
        {
            if (std::atoi(list.keys[i].c_str()) > 0)
                out.push_back({unsigned(std::atoi(list.keys[i].c_str())), g.str(), -1, 0, ""});
        }
        else if (g["ID"].integer() > 0)
        {
            std::string badge = g["ImageUrl"].str();
            if (badge.empty() && !g["ImageIcon"].str().empty())
                badge = "https://media.retroachievements.org" + g["ImageIcon"].str();
            out.push_back({unsigned(g["ID"].integer()), g["Title"].str(), int(g["NumAchievements"].integer(-1)),
                           int(g["Points"].integer()), badge});
        }
    }
    return out;
}

std::vector<Progress> read_progress(const std::string &text)
{
    std::vector<Progress> out;
    const json::Value v = json::parse(text);
    const json::Value &list = v["Response"];
    for (std::size_t i = 0; i < list.keys.size(); ++i)
    {
        const json::Value &g = list.items[i];
        Progress p;
        p.id = unsigned(std::atoi(list.keys[i].c_str()));
        p.total = int(g["Achievements"].integer());
        p.unlocked = int(std::max(g["Unlocked"].integer(), g["UnlockedHardcore"].integer()));
        if (p.id > 0 && p.total > 0)
            out.push_back(p);
    }
    return out;
}

std::string list_text(const std::string &patch_json, const std::string &unlocks_json, const std::string &old)
{
    const json::Value patch = json::parse(patch_json), unlocks = json::parse(unlocks_json);
    const json::Value &data = patch["PatchData"];
    const long long id = data["ID"].integer();
    if (!patch["Success"].truth() || !unlocks["Success"].truth() || id <= 0)
        return "";
    std::set<long long> mine;
    for (const json::Value &u : unlocks["UserUnlocks"].items)
        mine.insert(u.integer());
    ui::AchievementSet before;
    ui::parse_achievements(old, before);
    std::map<unsigned, const ui::Achievement *> known;
    for (const ui::Achievement &a : before.list)
        known[a.id] = &a;
    std::string lines;
    int total = 0, done = 0, points = 0, points_total = 0;
    for (const json::Value &a : data["Achievements"].items)
    {
        const unsigned aid = unsigned(a["ID"].integer());
        if (aid == 0 || aid == kWarningId || a["Flags"].integer() != 3) /* (3: published) */
            continue;
        const bool have = mine.count(aid) != 0;
        const int worth = int(a["Points"].integer());
        ++total;
        points_total += worth;
        done += have;
        points += have ? worth : 0;
        const auto it = known.find(aid);
        const std::string kind = a["Type"].str(), title = a["Title"].str();
        const int type = kind == "missable" || title.find("[m]") != std::string::npos ? 1 : kind == "progression" ? 2 : kind == "win_condition" ? 3 : 0;
        const std::string badge = a["BadgeName"].str(), base = "https://media.retroachievements.org/Badge/" + badge;
        const std::string url = a["BadgeURL"].str(), locked = a["BadgeLockedURL"].str();
        char rarity[16];
        std::snprintf(rarity, sizeof rarity, "%.2f", a["Rarity"].num());
        lines += "A\t" + std::to_string(aid) + "\t" + std::to_string(worth) + "\t" + (have ? "1" : "0") + "\t" +
                 std::to_string(have && it != known.end() ? it->second->unlock_time : 0) + "\t" + std::to_string(type) + "\t" + rarity + "\t" +
                 (!have && it != known.end() ? field(it->second->progress) : std::string()) + "\t" + field(title) + "\t" +
                 field(a["Description"].str()) + "\t" + field(!url.empty() || badge.empty() ? url : base + ".png") + "\t" +
                 field(!locked.empty() || badge.empty() ? locked : base + "_lock.png") + "\n";
    }
    if (total == 0)
        return "";
    std::string icon = data["ImageIconURL"].str();
    if (icon.empty() && !data["ImageIcon"].str().empty())
        icon = "https://media.retroachievements.org" + data["ImageIcon"].str();
    return "G\t" + std::to_string(id) + "\t" + field(data["Title"].str()) + "\t" + field(icon) + "\t" + std::to_string(done) + "\t" +
           std::to_string(total) + "\t" + std::to_string(points) + "\t" + std::to_string(points_total) + "\n" + lines;
}

void init(const std::string &data_dir, std::function<bool(std::string &, std::string &)> account)
{
    std::lock_guard<std::mutex> lock(g_lock);
    g_dir = data_dir + "/achievements";
    g_account = std::move(account);
}

State want(const Game &game)
{
    if (game.id.empty() || game.titles.empty() || !online::available())
        return Unknown;
    std::string user, token;
    std::function<bool(std::string &, std::string &)> account;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        const auto it = g_state.find(game.id);
        if (it != g_state.end() && it->second != SignedOut)
            return it->second;
        account = g_account;
    }
    if (!account || !account(user, token))
    {
        set_state(game.id, SignedOut);
        return SignedOut;
    }
    set_state(game.id, Loading);
    const unsigned round = g_round.load();
    online::post("ra:" + game.id, [game, round](online::Web *web) { look_up(web, game, round); });
    return Loading;
}

State state(const std::string &disc_id)
{
    std::lock_guard<std::mutex> lock(g_lock);
    const auto it = g_state.find(disc_id);
    return it == g_state.end() ? Unknown : it->second;
}

void want_badges(const std::string &disc_id, std::size_t most)
{
    std::string text;
    ui::AchievementSet set;
    if (!online::available() || !online::read_file(kept_path(disc_id), text) || !ui::parse_achievements(text, set))
        return;
    const std::string dir = g_dir + "/badges";
    std::vector<std::pair<std::string, std::string>> missing;
    auto need = [&](const std::string &url) {
        const std::string name = ui::badge_file(url);
        if (missing.size() < most && !name.empty() && url.rfind("https://", 0) == 0 && !online::have_file(dir + "/" + name))
            missing.emplace_back(url, dir + "/" + name);
    };
    need(set.badge_url);
    for (const ui::Achievement &a : set.list)
        need(a.unlocked || a.badge_locked_url.empty() ? a.badge_url : a.badge_locked_url);
    if (missing.empty())
        return;
    mkdir(g_dir.c_str(), 0777);
    mkdir(dir.c_str(), 0777);
    get_pictures("badges:" + disc_id, missing);
}

void want_pictures(const std::vector<std::string> &urls)
{
    const std::string dir = g_dir + "/badges";
    std::vector<std::pair<std::string, std::string>> missing;
    for (const std::string &url : urls)
    {
        const std::string name = ui::badge_file(url);
        if (!name.empty() && url.rfind("https://", 0) == 0 && !online::have_file(dir + "/" + name))
            missing.emplace_back(url, dir + "/" + name);
    }
    if (missing.empty())
        return;
    mkdir(g_dir.c_str(), 0777);
    mkdir(dir.c_str(), 0777);
    get_pictures("badges:library", missing);
}

void want_library(const std::vector<Game> &games)
{
    std::string user, token;
    std::function<bool(std::string &, std::string &)> account;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        if (g_library_state == Loading || !online::available())
            return;
        account = g_account;
    }
    if (!account || !account(user, token))
        return;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_library_state = Loading;
    }
    online::post("ra-library", [games, round = g_round.load()](online::Web *web) {
        std::vector<Summary> all;
        bool ok = web != nullptr;
        for (const bool wii : {false, true})
        {
            std::vector<Listed> list;
            std::string form, json;
            if (std::none_of(games.begin(), games.end(), [&](const Game &g) { return g.wii == wii; }))
                continue;
            ok = ok && games_of(*web, wii ? 19 : 16, list) && signed_form("allprogress", form) &&
                 ask(*web, form + "&c=" + (wii ? "19" : "16"), json, std::size_t(8) << 20) == 200;
            if (!ok)
                break;
            std::map<unsigned, Progress> done;
            for (const Progress &p : read_progress(json))
                done[p.id] = p;
            for (const Game &g : games)
            {
                const unsigned id = g.wii == wii ? match(list, g.titles) : 0;
                const auto it = std::find_if(list.begin(), list.end(), [&](const Listed &l) { return id != 0 && l.id == id; });
                if (it == list.end())
                    continue;
                const auto mine = done.find(id);
                Summary s;
                s.disc_id = g.id;
                s.title = it->title.substr(0, it->title.find(" |"));
                s.badge_url = it->badge;
                s.points_total = it->points;
                s.total = mine != done.end() ? mine->second.total : it->achievements;
                s.unlocked = mine != done.end() ? mine->second.unlocked : 0;
                if (s.total > 0)
                    all.push_back(std::move(s));
            }
        }
        std::lock_guard<std::mutex> hold(g_lock);
        if (round != g_round.load())
            return;
        g_library_state = ok ? Ready : Failed;
        if (ok)
            g_library = std::move(all);
    });
}

State library(std::vector<Summary> &out)
{
    std::lock_guard<std::mutex> lock(g_lock);
    out = g_library;
    return g_library_state;
}

bool take_changed(std::string &disc_id)
{
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_changed.empty())
        return false;
    disc_id = g_changed.back();
    g_changed.pop_back();
    return true;
}

void account_changed()
{
    ++g_round;
    std::lock_guard<std::mutex> lock(g_lock);
    g_state.clear();
    g_library.clear();
    g_library_state = Unknown;
}
} // namespace porpoise::racat
