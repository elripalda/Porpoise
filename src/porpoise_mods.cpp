/* Porpoise - Riivolution mods (porpoise_mods.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_mods.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <map>
#include <strings.h>
#include <sys/stat.h>

namespace porpoise::mods
{
namespace
{
constexpr std::size_t kMaxXml = 4u << 20; /* (the largest known are a few hundred KB) */

bool read_file(const std::string &path, std::string &out)
{
    out.clear();
    FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char buf[16384];
    std::size_t n;
    while (out.size() <= kMaxXml && (n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    std::fclose(f);
    return out.size() <= kMaxXml;
}

/* &amp; and the rest, as text. */
std::string unescape(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const std::size_t e = s[i] == '&' ? s.find(';', i) : std::string::npos;
        if (e == std::string::npos || e - i > 10)
        {
            out += s[i];
            continue;
        }
        const std::string name = s.substr(i + 1, e - i - 1);
        if (name == "amp") out += '&';
        else if (name == "lt") out += '<';
        else if (name == "gt") out += '>';
        else if (name == "quot") out += '"';
        else if (name == "apos") out += '\'';
        else if (name.size() > 1 && name[0] == '#')
        {
            const bool hex = name[1] == 'x';
            const unsigned long c = std::strtoul(name.c_str() + (hex ? 2 : 1), nullptr, hex ? 16 : 10);
            if (c && c < 0x80)
                out += char(c);
            else if (c >= 0x80 && c < 0x800)
                out += char(0xC0 | c >> 6), out += char(0x80 | (c & 63));
            else if (c >= 0x800 && c < 0x10000)
                out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
        }
        else
        {
            out += s[i];
            continue;
        }
        i = e;
    }
    return out;
}

struct Tag
{
    std::string name;
    std::map<std::string, std::string> at;
    bool close = false, empty = false;
    std::string get(const char *k) const
    {
        const auto i = at.find(k);
        return i == at.end() ? std::string() : i->second;
    }
};

/* The next tag from at; comments, the declaration and text are passed over. */
bool next_tag(const std::string &x, std::size_t &at, Tag &t)
{
    for (;;)
    {
        at = x.find('<', at);
        if (at == std::string::npos)
            return false;
        if (x.compare(at, 4, "<!--") == 0)
        {
            at = x.find("-->", at + 4);
            if (at == std::string::npos)
                return false;
            continue;
        }
        if (x.compare(at, 9, "<![CDATA[") == 0)
        {
            at = x.find("]]>", at + 9);
            if (at == std::string::npos)
                return false;
            continue;
        }
        if (at + 1 < x.size() && (x[at + 1] == '?' || x[at + 1] == '!'))
        {
            at = x.find('>', at);
            if (at == std::string::npos)
                return false;
            continue;
        }
        break;
    }
    static const char *const kSpace = " \t\r\n";
    t = Tag{};
    std::size_t i = at + 1;
    if (i < x.size() && x[i] == '/')
        t.close = true, ++i;
    const std::size_t e = x.find_first_of(" \t\r\n/>", i);
    if (e == std::string::npos)
        return false;
    t.name = x.substr(i, e - i);
    i = e;
    for (;;)
    {
        i = x.find_first_not_of(kSpace, i);
        if (i == std::string::npos)
            return false;
        if (x[i] == '>')
            break;
        if (x[i] == '/')
        {
            t.empty = true;
            ++i;
            continue;
        }
        const std::size_t k = x.find_first_of(" \t\r\n=/>", i);
        if (k == std::string::npos)
            return false;
        if (k == i) /* (a stray '=': not a name) */
        {
            ++i;
            continue;
        }
        const std::string key = x.substr(i, k - i);
        i = x.find_first_not_of(kSpace, k);
        if (i == std::string::npos)
            return false;
        if (x[i] != '=')
            continue;
        i = x.find_first_not_of(kSpace, i + 1);
        if (i == std::string::npos)
            return false;
        if (x[i] != '"' && x[i] != '\'')
            return false;
        const std::size_t q = x.find(x[i], i + 1);
        if (q == std::string::npos)
            return false;
        t.at[key] = unescape(x.substr(i + 1, q - i - 1));
        i = q + 1;
    }
    at = i + 1;
    return true;
}

bool is_dir(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::vector<std::string> names_in(const std::string &dir)
{
    std::vector<std::string> out;
    if (DIR *d = opendir(dir.c_str()))
    {
        while (dirent *e = readdir(d))
            if (e->d_name[0] != '.')
                out.push_back(e->d_name);
        closedir(d);
    }
    std::sort(out.begin(), out.end(),
              [](const std::string &a, const std::string &b) { return strcasecmp(a.c_str(), b.c_str()) < 0; });
    return out;
}

/* The riivolution folder of an SD card's root, however its name is cased. */
std::string riivolution_in(const std::string &root)
{
    for (const std::string &n : names_in(root))
        if (strcasecmp(n.c_str(), "riivolution") == 0 && is_dir(root + "/" + n))
            return root + "/" + n;
    return {};
}

std::string choices_path(const std::string &dir, const std::string &id)
{
    return dir + "/.choices/" + id + ".txt";
}

/* What a line of the choices file knows an option by. */
std::string key_of(const Option &o, const std::string &dir)
{
    std::string xml = o.xml.compare(0, dir.size(), dir) == 0 ? o.xml.substr(dir.size()) : o.xml;
    std::string k = xml + "\t" + o.section + "\t" + (o.id.empty() ? o.name : o.id);
    std::replace(k.begin(), k.end(), '\n', ' ');
    return k;
}

std::string quote(const std::string &s)
{
    std::string out = "\"";
    for (const char c : s)
    {
        if (c == '"' || c == '\\')
            out += '\\', out += c;
        else if (static_cast<unsigned char>(c) < 0x20)
        {
            char u[8];
            std::snprintf(u, sizeof u, "\\u%04x", unsigned(static_cast<unsigned char>(c)));
            out += u;
        }
        else
            out += c;
    }
    return out + "\"";
}
} // namespace

bool parse_xml(const std::string &text, const std::string &id, std::vector<Option> &out)
{
    if (id.size() != 6)
        return false;
    std::vector<std::string> open; /* the elements we're in */
    std::vector<Option> found;
    std::string section;
    bool disc = false, regions = false, region_ok = false;
    std::size_t at = 0;
    Tag t;
    auto inside = [&](std::initializer_list<const char *> path) {
        return open.size() == path.size() && std::equal(open.begin(), open.end(), path.begin());
    };
    while (next_tag(text, at, t))
    {
        if (t.close)
        {
            while (!open.empty() && open.back() != t.name)
                open.pop_back();
            if (!open.empty())
                open.pop_back();
            continue;
        }
        if (open.empty() && t.name == "wiidisc")
        {
            if (std::atoi(t.get("version").c_str()) != 1)
                return false;
            disc = true;
        }
        else if (inside({"wiidisc"}) && t.name == "id")
        {
            /* (as Dolphin's Disc::IsValidForGame; its revision is left to Dolphin) */
            const std::string game = t.get("game"), dev = t.get("developer");
            if (id.compare(0, game.size(), game) != 0 || (!dev.empty() && id.compare(4, 2, dev) != 0))
                return false;
        }
        else if (inside({"wiidisc", "id"}) && t.name == "region")
        {
            regions = true;
            region_ok |= t.get("type") == id.substr(3, 1);
        }
        else if (inside({"wiidisc", "options"}) && t.name == "section")
            section = t.get("name");
        else if (inside({"wiidisc", "options", "section"}) && t.name == "option")
        {
            Option o;
            o.section = section;
            o.id = t.get("id");
            o.name = t.get("name");
            o.choice = std::atoi(t.get("default").c_str());
            found.push_back(std::move(o));
        }
        else if (inside({"wiidisc", "options", "section", "option"}) && t.name == "choice" && !found.empty())
            found.back().choices.push_back(t.get("name"));
        if (!t.empty)
            open.push_back(t.name);
    }
    if (!disc || (regions && !region_ok))
        return false;
    for (Option &o : found)
        if (!o.choices.empty())
        {
            if (o.choice < 0 || o.choice > int(o.choices.size()))
                o.choice = 0;
            out.push_back(std::move(o));
        }
    return true;
}

List load(const std::string &dir, const std::string &id)
{
    List list;
    if (id.size() != 6)
        return list;
    std::vector<std::pair<std::string, std::string>> roots; /* the folder, the mod's name */
    roots.push_back({dir, ""});
    for (const std::string &n : names_in(dir))
        if (strcasecmp(n.c_str(), "riivolution") != 0 && is_dir(dir + "/" + n))
            roots.push_back({dir + "/" + n, n});
    for (const auto &[root, name] : roots)
    {
        const std::string riiv = riivolution_in(root);
        if (riiv.empty())
            continue;
        for (const std::string &n : names_in(riiv))
        {
            if (n.size() < 5 || strcasecmp(n.c_str() + n.size() - 4, ".xml") != 0)
                continue;
            std::string text;
            std::vector<Option> here;
            if (!read_file(riiv + "/" + n, text) || !parse_xml(text, id, here))
                continue;
            for (Option &o : here)
            {
                o.xml = riiv + "/" + n;
                o.root = root;
                o.mod = name.empty() ? n.substr(0, n.size() - 4) : name;
                list.options.push_back(std::move(o));
            }
        }
    }
    std::string text;
    if (list.options.empty() || !read_file(choices_path(dir, id), text))
        return list;
    std::map<std::string, int> chosen;
    for (std::size_t at = 0; at < text.size();)
    {
        std::size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const std::size_t tab = line.find('\t');
        if (tab == std::string::npos)
            continue;
        const int v = std::atoi(line.c_str());
        if (line.compare(tab + 1, std::string::npos, "on") == 0)
            list.on = v != 0;
        else
            chosen[line.substr(tab + 1)] = v;
    }
    for (Option &o : list.options)
        if (const auto it = chosen.find(key_of(o, dir)); it != chosen.end() && it->second >= 0 && it->second <= int(o.choices.size()))
            o.choice = it->second;
    return list;
}

bool save(const std::string &dir, const std::string &id, const List &list)
{
    mkdir(dir.c_str(), 0777);
    mkdir((dir + "/.choices").c_str(), 0777);
    std::string text = std::to_string(list.on ? 1 : 0) + "\ton\n";
    for (const Option &o : list.options)
        text += std::to_string(o.choice) + "\t" + key_of(o, dir) + "\n";
    const std::string path = choices_path(dir, id), tmp = path + ".new";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0 || !ok)
    {
        std::remove(tmp.c_str());
        return false;
    }
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

std::string prepare(const std::string &dir, const std::string &id)
{
    const List list = load(dir, id);
    if (!list.on || std::none_of(list.options.begin(), list.options.end(), [](const Option &o) { return o.choice > 0; }))
        return {};
    /* Dolphin's game mod descriptor, one patch for each XML. Every option is
     * named, off ones too: what isn't named keeps the mod's own default. */
    std::string j = "{\"type\":\"dolphin-game-mod-descriptor\",\"version\":1,\"riivolution\":{\"patches\":[";
    for (std::size_t i = 0; i < list.options.size();)
    {
        const std::string &xml = list.options[i].xml;
        if (i)
            j += ",";
        j += "{\"xml\":" + quote(xml) + ",\"root\":" + quote(list.options[i].root) + ",\"options\":[";
        for (bool first = true; i < list.options.size() && list.options[i].xml == xml; ++i, first = false)
        {
            const Option &o = list.options[i];
            j += std::string(first ? "" : ",") + "{\"section-name\":" + quote(o.section) + ",\"option-id\":" + quote(o.id) +
                 ",\"option-name\":" + quote(o.name) + ",\"choice\":" + std::to_string(o.choice) + "}";
        }
        j += "]}";
    }
    j += "]}}\n";
    mkdir((dir + "/.choices").c_str(), 0777);
    const std::string path = dir + "/.choices/launch.json";
    FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        return {};
    const bool ok = std::fwrite(j.data(), 1, j.size(), f) == j.size();
    return std::fclose(f) == 0 && ok ? path : std::string();
}
} // namespace porpoise::mods
