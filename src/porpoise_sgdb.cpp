/* Porpoise - SteamGridDB's art (porpoise_sgdb.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_sgdb.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <dirent.h>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <utility>

#include "porpoise_json.hpp"
#include "porpoise_online.hpp"
#include "trace.hpp"

namespace porpoise::sgdb
{
namespace
{
constexpr const char *kApi = "https://www.steamgriddb.com/api/v2";
constexpr const char *kLaunchBox = "https://gamesdb-api.launchbox-app.com/api";
constexpr const char *kLaunchBoxPics = "https://images.launchbox-app.com/";
constexpr const char *kLaunchBoxNewer = "https://gamesdb-images.launchbox.gg/"; /* names that start with r2_ */

std::mutex g_lock;
std::string g_file, g_dir, g_key;
std::atomic<unsigned> g_changes{0};
State g_key_state = Idle, g_search_state = Idle, g_fetch_state = Idle;
std::vector<Hit> g_hits;
std::string g_term, g_fetched;
Source g_source = SteamGrid;
std::map<long long, std::string> g_launchbox; /* a game's answer: every kind is in it */
std::map<std::pair<long long, int>, Listing> g_lists;
std::set<std::string> g_asked, g_failed; /* small pictures: on their way, or not to be had */

State why(int status)
{
    return status == 401 || status == 403 ? BadKey : status == 429 ? Busy : status == 404 ? Empty : Offline;
}

/* The answer to an API path. Ready with it in out, or why not. */
State ask(online::Web *web, const std::string &key, const std::string &path, std::string &out)
{
    if (key.empty())
        return NoKey;
    if (!web)
        return Offline;
    std::vector<std::uint8_t> body;
    const int status = web->request(kApi + path, nullptr, key, body, std::size_t(8) << 20);
    out.assign(body.begin(), body.end());
    if (status == 200)
        return json::parse(out)["success"].truth() ? Ready : Offline;
    ps5::debug::mark_value("sgdb: answered", status);
    return why(status);
}

State ask_launchbox(online::Web *web, const std::string &path, std::string &out)
{
    if (!web)
        return Offline;
    std::vector<std::uint8_t> body;
    const int status = web->request(kLaunchBox + path, nullptr, "", body, std::size_t(8) << 20);
    out.assign(body.begin(), body.end());
    if (status == 200)
        return Ready;
    ps5::debug::mark_value("launchbox: answered", status);
    const State s = why(status);
    return s == BadKey ? Offline : s; /* (there's no key to be wrong) */
}

/* The letters and digits of a name, for telling whether two are the same. */
std::string plain(const std::string &s)
{
    std::string out;
    for (const unsigned char c : s)
        if (std::isalnum(c) || c >= 0x80)
            out += char(std::tolower(c));
    return out;
}

/* A picture that may be on either of LaunchBox's two servers: the other one. */
std::string elsewhere(const std::string &url)
{
    const std::string newer = kLaunchBoxNewer;
    return url.rfind(newer, 0) == 0 ? kLaunchBoxPics + url.substr(newer.size()) : std::string();
}

int get_picture(online::Web *web, const std::string &url, std::vector<std::uint8_t> &data, std::size_t most)
{
    int status = web->request(url, nullptr, "", data, most);
    const std::string other = elsewhere(url);
    if (status != 200 && !other.empty())
        status = web->request(other, nullptr, "", data, most);
    return status;
}

std::string current_key()
{
    std::lock_guard<std::mutex> lock(g_lock);
    return g_key;
}

std::string cache_path(const std::string &url)
{
    unsigned long long h = 14695981039346656037ull;
    for (const unsigned char c : url)
        h = (h ^ c) * 1099511628211ull;
    char name[40];
    std::snprintf(name, sizeof name, "/%016llx.img", h);
    return g_dir + name;
}

bool good_key(const std::string &key)
{
    return key.size() >= 16 && key.size() <= 128 &&
           std::all_of(key.begin(), key.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
}

/* The oldest small pictures go once there are more than 600. */
void trim()
{
    std::vector<std::pair<long long, std::string>> files;
    if (DIR *d = opendir(g_dir.c_str()))
    {
        while (const dirent *e = readdir(d))
        {
            const std::string name = e->d_name;
            struct stat st;
            if (name.size() == 20 && name.compare(16, 4, ".img") == 0 && stat((g_dir + "/" + name).c_str(), &st) == 0)
                files.emplace_back((long long)st.st_mtime, name);
        }
        closedir(d);
    }
    if (files.size() <= 600)
        return;
    std::sort(files.begin(), files.end());
    for (std::size_t i = 0; i + 400 < files.size(); ++i)
        std::remove((g_dir + "/" + files[i].second).c_str());
}
} // namespace

bool allowed(const std::string &url)
{
    for (const char *host : {"https://cdn2.steamgriddb.com/", "https://cdn.steamgriddb.com/", "https://www.steamgriddb.com/",
                             "https://steamgriddb.com/", kLaunchBoxPics, kLaunchBoxNewer})
        if (url.rfind(host, 0) == 0)
            return true;
    return false;
}

std::vector<Hit> read_hits(const std::string &text)
{
    std::vector<Hit> out;
    const json::Value v = json::parse(text);
    for (const json::Value &g : v["data"].items)
    {
        Hit h;
        h.id = g["id"].integer();
        h.name = g["name"].str();
        const std::time_t when = std::time_t(g["release_date"].integer());
        std::tm tm{};
        if (when > 0 && gmtime_r(&when, &tm))
            h.year = tm.tm_year + 1900;
        if (h.id > 0 && !h.name.empty())
            out.push_back(std::move(h));
    }
    return out;
}

/* The games of that name, added to those already found: this console's first, and the very same name before one
 * that only has it in it. True once this console's own is there. */
bool read_launchbox_hits(const std::string &text, const std::string &name, bool wii, std::vector<Hit> &out)
{
    const json::Value v = json::parse(text);
    const std::string want = plain(name);
    const auto rank = [&](const Hit &h) {
        const bool here = h.platform == (wii ? "Nintendo Wii" : "Nintendo GameCube");
        const bool near = h.platform == (wii ? "Nintendo GameCube" : "Nintendo Wii") || h.platform == "Nintendo WiiWare" || h.platform == "WiiWare";
        return (plain(h.name) == want ? 0 : 4) + (here ? 0 : near ? 1 : 2);
    };
    for (const json::Value &g : v["data"].items)
    {
        Hit h;
        h.id = g["gameKey"].integer();
        h.name = g["name"].str();
        h.platform = g["platformName"].str();
        const int year = int(g["releaseYear"].integer());
        h.year = year > 1950 && year < 2100 ? year : 0;
        if (h.id > 0 && !h.name.empty() && out.size() < 40 && std::none_of(out.begin(), out.end(), [&](const Hit &o) { return o.id == h.id; }))
            out.push_back(std::move(h));
    }
    std::stable_sort(out.begin(), out.end(), [&](const Hit &a, const Hit &b) { return rank(a) < rank(b); });
    return !out.empty() && rank(out[0]) == 0;
}

/* A game's pictures of one kind, the large ones, with their small ones to look at. */
std::vector<Pic> read_launchbox_pics(const std::string &text, Kind kind)
{
    static const struct
    {
        Kind kind;
        const char *type;
        int smallest;
    } kTypes[] = {{Icons, "Icon", 128}, {Icons, "Square", 128}, {Icons, "Disc", 256}, {Icons, "Cart - Front", 256},
                  {Covers, "Box - Front", 0}, {Covers, "Box - Front - Reconstructed", 0}, {Covers, "Fanart - Box - Front", 0}, {Covers, "Box - 3D", 0},
                  {Covers, "Box - Back", 0}, {Covers, "Advertisement Flyer - Front", 0},
                  {Banners, "Banner", 0}, {Banners, "Arcade - Marquee", 0},
                  {Backdrops, "Fanart - Background", 0},
                  {Logos, "Clear Logo", 0},
                  {Screenshots, "Screenshot - Gameplay", 0}, {Screenshots, "Screenshot - Game Title", 0}, {Screenshots, "Screenshot - Game Select", 0},
                  {Screenshots, "Screenshot - High Scores", 0}, {Screenshots, "Screenshot - Game Over", 0}};
    std::vector<Pic> out;
    const json::Value v = json::parse(text);
    const auto address = [](const std::string &file) {
        if (file.empty() || file.size() > 120 ||
            !std::all_of(file.begin(), file.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; }))
            return std::string();
        const std::size_t dot = file.rfind('.');
        const std::string end = dot == std::string::npos ? "" : file.substr(dot);
        if (end != ".png" && end != ".jpg" && end != ".jpeg")
            return std::string();
        return (file.rfind("r2_", 0) == 0 ? kLaunchBoxNewer : kLaunchBoxPics) + file;
    };
    for (const auto &t : kTypes)
    {
        if (t.kind != kind)
            continue;
        for (const json::Value &g : v["gameImages"].items)
        {
            std::string type = g["imageTypeName"].str();
            const std::string thumb = " Thumb";
            if (type.size() > thumb.size() && type.compare(type.size() - thumb.size(), thumb.size(), thumb) == 0)
                type.resize(type.size() - thumb.size());
            if (type != t.type)
                continue;
            Pic p;
            const std::string small = g["imageFileName"].str(), whole = g["fullGameImageFileName"].str();
            p.url = address(whole.empty() ? small : whole);
            p.thumb = whole.empty() ? std::string() : address(small);
            p.w = int(g[whole.empty() ? "width" : "fullGameImageWidth"].integer());
            p.h = int(g[whole.empty() ? "height" : "fullGameImageHeight"].integer());
            p.style = t.type;
            p.author = g["regionName"].str();
            if (p.url.empty() || (p.w > 0 && (p.w < t.smallest || p.h < t.smallest)) ||
                std::any_of(out.begin(), out.end(), [&](const Pic &o) { return o.url == p.url; }))
                continue;
            p.id = (long long)out.size() + 1;
            out.push_back(std::move(p));
        }
    }
    if (kind == Backdrops) /* the sharpest first */
        std::stable_sort(out.begin(), out.end(), [](const Pic &a, const Pic &b) { return a.w > b.w; });
    return out;
}

bool read_pics(const std::string &text, int smallest, std::vector<Pic> &out, long long &total, long long &limit)
{
    const json::Value v = json::parse(text);
    if (!v["success"].truth())
        return false;
    total = v["total"].integer(-1);
    limit = v["limit"].integer(0);
    for (const json::Value &g : v["data"].items)
    {
        Pic p;
        p.id = g["id"].integer();
        p.url = g["url"].str();
        p.thumb = g["thumb"].str();
        p.author = g["author"]["name"].str();
        p.style = g["style"].str();
        p.w = int(g["width"].integer());
        p.h = int(g["height"].integer());
        if (allowed(p.url) && p.w >= smallest && p.h >= smallest &&
            std::none_of(out.begin(), out.end(), [&](const Pic &o) { return o.url == p.url; }))
            out.push_back(std::move(p));
    }
    return true;
}

void init(const std::string &data_dir)
{
    std::string text;
    std::lock_guard<std::mutex> lock(g_lock);
    g_file = data_dir + "/steamgriddb.ini";
    g_dir = data_dir + "/cache/steamgriddb";
    g_key.clear();
    if (online::read_file(g_file, text))
    {
        const std::size_t at = text.find("key=");
        if (at != std::string::npos)
            for (std::size_t i = at + 4; i < text.size() && static_cast<unsigned char>(text[i]) > ' '; ++i)
                g_key += text[i];
        chmod(g_file.c_str(), 0600);
        if (!good_key(g_key))
            g_key.clear();
    }
    trim();
}

bool have_key()
{
    return !current_key().empty();
}

std::string key_tail()
{
    const std::string k = current_key();
    return k.size() < 8 ? std::string() : k.substr(k.size() - 4);
}

void try_key(const std::string &typed)
{
    std::string key;
    for (const char c : typed)
        if (static_cast<unsigned char>(c) > ' ')
            key += c;
    std::lock_guard<std::mutex> lock(g_lock);
    ++g_changes;
    if (!good_key(key))
    {
        g_key_state = BadKey;
        return;
    }
    g_key_state = Loading;
    online::post("sgdb:key", [key](online::Web *web) {
        std::string json;
        State s = ask(web, key, "/search/autocomplete/zelda", json);
        if (s == Empty)
            s = Ready;
        std::lock_guard<std::mutex> hold(g_lock);
        g_key_state = s;
        ++g_changes;
        if (s != Ready)
            return;
        g_key = key;
        g_search_state = Idle;
        g_lists.clear();
        const std::string text = "# SteamGridDB: your API key. It's sent to steamgriddb.com only.\nkey=" + key + "\n";
        online::save_file(g_file, text.data(), text.size(), 0600);
        ps5::debug::mark("sgdb: the key works");
    });
}

State key_state()
{
    std::lock_guard<std::mutex> lock(g_lock);
    return g_key_state;
}

void forget_key()
{
    std::lock_guard<std::mutex> lock(g_lock);
    g_key.clear();
    g_key_state = g_search_state = Idle;
    g_hits.clear();
    g_lists.clear();
    std::remove(g_file.c_str());
    ++g_changes;
}

unsigned changes()
{
    return g_changes.load();
}

void set_source(Source to)
{
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_source == to)
        return;
    g_source = to;
    g_hits.clear();
    g_lists.clear();
    g_term.clear();
    g_search_state = Idle;
    ++g_changes;
}

Source source()
{
    std::lock_guard<std::mutex> lock(g_lock);
    return g_source;
}

bool has_kind(Source from, int kind)
{
    return kind >= 0 && kind < kKinds && (from == LaunchBox || kind != Screenshots);
}

void search(const std::string &name, bool wii)
{
    std::lock_guard<std::mutex> lock(g_lock);
    g_term = name;
    g_hits.clear();
    ++g_changes;
    if (g_source == LaunchBox)
    {
        g_search_state = name.empty() ? Empty : Loading;
        if (name.empty())
            return;
        online::post("sgdb:search", [name, wii](online::Web *web) {
            /* It answers with five games at a time, whatever their console: asked for with the console's name too
             * when this one's isn't among them, then by the first part of a long name. */
            std::vector<std::string> ask = {name, name + (wii ? " Wii" : " GameCube")};
            const std::size_t part = std::min(name.find(": "), name.find(" - "));
            if (part != std::string::npos && part >= 3)
                ask.push_back(name.substr(0, part));
            std::vector<Hit> hits;
            State s = Empty;
            for (std::size_t i = 0; i < ask.size(); ++i)
            {
                if (i == 2 && !hits.empty())
                    break;
                std::string json;
                const State one = ask_launchbox(web, "/search/" + online::url_encode(ask[i]), json);
                if (one != Ready && one != Empty)
                {
                    s = hits.empty() ? one : Ready;
                    break;
                }
                if (one == Ready && read_launchbox_hits(json, name, wii, hits))
                    break;
            }
            if (!hits.empty())
                s = Ready;
            std::lock_guard<std::mutex> hold(g_lock);
            if (g_term != name || g_source != LaunchBox)
                return; /* another name since */
            g_hits = std::move(hits);
            g_search_state = s;
            ++g_changes;
        });
        return;
    }
    if (g_key.empty() || name.empty())
    {
        g_search_state = name.empty() ? Empty : NoKey;
        return;
    }
    g_search_state = Loading;
    online::post("sgdb:search", [name, key = g_key](online::Web *web) {
        std::string json;
        State s = ask(web, key, "/search/autocomplete/" + online::url_encode(name), json);
        std::vector<Hit> hits;
        if (s == Ready && (hits = read_hits(json)).empty())
            s = Empty;
        std::lock_guard<std::mutex> hold(g_lock);
        if (g_term != name || g_source != SteamGrid)
            return; /* another name since */
        g_hits = std::move(hits);
        g_search_state = s;
        ++g_changes;
    });
}

State search_state(std::vector<Hit> &hits)
{
    std::lock_guard<std::mutex> lock(g_lock);
    hits = g_hits;
    return g_search_state;
}

void list(long long game, Kind kind, bool more)
{
    std::lock_guard<std::mutex> lock(g_lock);
    Listing &l = g_lists[{game, int(kind)}];
    if (l.state == Loading || (l.state == Ready && !(more && l.more)) || (l.state == Empty && !more))
        return;
    const int page = l.state == Ready ? l.pages : 0;
    if (page == 0)
        l = Listing{};
    l.state = Loading;
    ++g_changes;
    if (g_source == LaunchBox)
    {
        online::post("sgdb:list:" + std::to_string(game) + ":" + std::to_string(kind), [game, kind](online::Web *web) {
            std::string json;
            {
                std::lock_guard<std::mutex> hold(g_lock);
                if (const auto it = g_launchbox.find(game); it != g_launchbox.end())
                    json = it->second;
            }
            State s = Ready;
            if (json.empty())
                s = ask_launchbox(web, "/games/details/" + std::to_string(game), json);
            Listing got;
            if (s == Ready)
                got.pics = read_launchbox_pics(json, kind);
            got.state = s == Ready && got.pics.empty() ? Empty : s;
            got.pages = 1;
            std::lock_guard<std::mutex> hold(g_lock);
            if (s == Ready)
            {
                if (g_launchbox.size() > 6)
                    g_launchbox.clear();
                g_launchbox[game] = std::move(json);
            }
            if (g_source != LaunchBox)
                return;
            g_lists[{game, int(kind)}] = std::move(got);
            ++g_changes;
        });
        return;
    }
    online::post("sgdb:list:" + std::to_string(game) + ":" + std::to_string(kind), [game, kind, page, key = g_key](online::Web *web) {
        /* What each is for on a tile, the best sizes first. */
        static const struct
        {
            Kind kind;
            const char *from, *ask;
            int smallest;
        } kAsk[] = {{Icons, "grids", "dimensions=512x512,1024x1024&mimes=image/png,image/jpeg", 0},
                    {Icons, "icons", "mimes=image/png", 192},
                    {Covers, "grids", "dimensions=600x900,660x930,342x482&mimes=image/png,image/jpeg", 0},
                    {Banners, "grids", "dimensions=920x430,460x215&mimes=image/png,image/jpeg", 0},
                    {Backdrops, "heroes", "dimensions=3840x1240&mimes=image/png,image/jpeg", 0},
                    {Backdrops, "heroes", "dimensions=1920x620,1600x650&mimes=image/png,image/jpeg", 0},
                    {Logos, "logos", "mimes=image/png", 0}};
        std::vector<Pic> pics;
        State s = Empty;
        bool more_left = false;
        for (const auto &a : kAsk)
        {
            if (a.kind != kind)
                continue;
            std::string json;
            const State one = ask(web, key,
                                  std::string("/") + a.from + "/game/" + std::to_string(game) + "?" + a.ask +
                                      "&types=static&nsfw=false&page=" + std::to_string(page),
                                  json);
            long long total = 0, limit = 0;
            if (one == Ready && read_pics(json, a.smallest, pics, total, limit))
                more_left |= limit > 0 && total > (page + 1) * limit;
            else if (one != Empty && one != Ready)
            {
                s = one;
                break;
            }
            if (!pics.empty())
                s = Ready;
        }
        std::lock_guard<std::mutex> hold(g_lock);
        if (g_source != SteamGrid)
            return;
        Listing &l2 = g_lists[{game, int(kind)}];
        ++g_changes;
        if (page > 0)
        {
            for (Pic &p : pics)
                if (std::none_of(l2.pics.begin(), l2.pics.end(), [&](const Pic &o) { return o.url == p.url; }))
                    l2.pics.push_back(std::move(p));
            l2.state = Ready; /* (a page that didn't come can be asked for again) */
            if (s == Ready || s == Empty)
            {
                l2.pages = page + 1;
                l2.more = more_left;
            }
            return;
        }
        l2.pics = std::move(pics);
        l2.pages = 1;
        l2.more = more_left;
        l2.state = !l2.pics.empty() ? Ready : s == Ready ? Empty : s;
    });
}

Listing listing(long long game, Kind kind)
{
    std::lock_guard<std::mutex> lock(g_lock);
    const auto it = g_lists.find({game, int(kind)});
    return it == g_lists.end() ? Listing{} : it->second;
}

std::string small(const Pic &pic)
{
    std::lock_guard<std::mutex> lock(g_lock);
    const std::string &url = pic.thumb.empty() ? pic.url : pic.thumb;
    if (!allowed(url) || g_failed.count(url))
        return "";
    const std::string path = cache_path(url);
    if (online::have_file(path))
        return path;
    if (!g_asked.insert(url).second)
        return "";
    /* After the lists, in the order they're looked at. */
    online::post("sgdb:small:" + path, [url, path, full = pic.url](online::Web *web) {
        std::vector<std::uint8_t> data;
        bool ok = web && get_picture(web, url, data, std::size_t(4) << 20) == 200 && online::is_picture(data);
        if (!ok && web && full != url) /* a small one of a kind Porpoise doesn't read: the picture itself */
            ok = get_picture(web, full, data, std::size_t(12) << 20) == 200 && online::is_picture(data);
        std::string dir;
        {
            std::lock_guard<std::mutex> hold(g_lock);
            dir = g_dir;
        }
        if (ok)
        {
            mkdir(dir.substr(0, dir.rfind('/')).c_str(), 0777);
            mkdir(dir.c_str(), 0777);
            ok = online::save_file(path, data.data(), data.size());
        }
        std::lock_guard<std::mutex> hold(g_lock);
        g_asked.erase(url);
        if (!ok)
            g_failed.insert(url);
        ++g_changes;
    }, false);
    return "";
}

void fetch(const Pic &pic, const std::string &base)
{
    std::lock_guard<std::mutex> lock(g_lock);
    g_fetched.clear();
    g_fetch_state = allowed(pic.url) ? Loading : Offline;
    ++g_changes;
    if (g_fetch_state != Loading)
        return;
    online::post("sgdb:fetch", [url = pic.url, base](online::Web *web) {
        std::vector<std::uint8_t> data;
        const int status = web ? get_picture(web, url, data, std::size_t(48) << 20) : -1;
        const bool ok = status == 200 && online::is_picture(data);
        const std::string file = base + (ok && data[0] == 0xFF ? ".jpg" : ".png"), other = base + (ok && data[0] == 0xFF ? ".png" : ".jpg");
        const bool saved = ok && online::save_file(file, data.data(), data.size());
        if (saved)
            std::remove(other.c_str());
        std::lock_guard<std::mutex> hold(g_lock);
        g_fetch_state = saved ? Ready : why(status);
        g_fetched = saved ? file : std::string();
        ++g_changes;
    });
}

State fetch_state(std::string &file)
{
    std::lock_guard<std::mutex> lock(g_lock);
    file = g_fetched;
    const State s = g_fetch_state;
    if (s != Loading)
        g_fetch_state = Idle;
    return s;
}

void close()
{
    online::forget("sgdb:small:");
    std::lock_guard<std::mutex> lock(g_lock);
    g_asked.clear();
    g_failed.clear(); /* tried again the next time it's open */
}
} // namespace porpoise::sgdb
