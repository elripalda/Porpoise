/* Porpoise UI - Online: Settings > Online's rows, and the Online hub, the one
 * place for Wii games online. Four ways in, each a card on the left:
 *
 * - Custom Server: a community's own server, reached as a Wii reaches one -
 *   through its DNS server. The servers are kept in a list (name and address,
 *   <data>/online-servers.txt), one is chosen, and Test asks it for
 *   Nintendo's login server to see that it answers. With it on, Porpoise adds
 *   the https-to-http code to every Wii game (ui_cheats add_online_code), so
 *   no game needs a cheat file of its own.
 * - WiiLink WFC: a code per game from WiiLink's site, dropped into the cheats
 *   folder; the page lists the games that have one.
 * - Wiimmfi: the game patched on a computer; the page says how.
 * - WiiConnect24: the channels through WiiLink, and which are installed.
 *
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui_app.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <sys/stat.h>

#include "porpoise_atomic.hpp"
#include "porpoise_pad.hpp"
#include "title_threads.hpp"
#include "ui_cheats.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"
#ifndef PORPOISE_DESKTOP
#include "porpoise_dns.hpp"
#endif

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

struct OnlineTest
{
    std::mutex m;
    std::atomic<bool> done{false};
    int result = -1; /* 1 an address, 0 an answer without one, -1 none */
    int ms = 0;
    std::string server, address;
};

namespace
{
enum Mode
{
    ModeCustom,
    ModeWiiLink,
    ModeWiimmfi,
    ModeChannels,
    ModeCount,
};

/* Nintendo's login server: what a game asks for first. */
constexpr const char *kLoginServer = "naswii.nintendowifi.net";

void *run_test(void *arg)
{
    auto *held = static_cast<std::shared_ptr<OnlineTest> *>(arg);
    std::shared_ptr<OnlineTest> test = *held;
    delete held;
    int result = -1, ms = 0;
    std::string address;
#ifndef PORPOISE_DESKTOP
    result = porpoise::dns::probe(test->server, kLoginServer, ms, address);
#endif
    std::lock_guard<std::mutex> lock(test->m);
    test->result = result;
    test->ms = ms;
    test->address = address;
    test->done = true;
    return nullptr;
}

/* Four numbers 0-255 with dots between. */
bool dotted_quad(const std::string &text)
{
    int parts = 0, value = -1;
    for (char c : text)
    {
        if (c >= '0' && c <= '9')
        {
            if (value == 0)
                return false; /* a leading zero (192.168.001.2): not read as meant */
            value = (value < 0 ? 0 : value) * 10 + (c - '0');
            if (value > 255)
                return false;
        }
        else if (c == '.' && value >= 0 && parts < 3)
        {
            /* Not a server anywhere: 0.x, the console itself (127.x),
             * multicast and broadcast (224 and up). */
            if (parts == 0 && (value == 0 || value == 127 || value >= 224))
                return false;
            ++parts;
            value = -1;
        }
        else
            return false;
    }
    return parts == 3 && value >= 0;
}

/* The WiiConnect24 channels, by their IDs' first three letters. */
struct WcChannel
{
    const char *id, *name;
};
constexpr WcChannel kChannels[] = {
    {"HAF", "Forecast Channel"},     {"HAG", "News Channel"},        {"HAJ", "Everybody Votes Channel"},
    {"HAP", "Check Mii Out Channel"}, {"HAT", "Nintendo Channel"},    {"HAY", "Photo Channel"},
};
} // namespace

/* ---- Settings > Online ---------------------------------------------------------------------- */

void App::add_online_rows(Settings &t, bool per_game)
{
    if (!per_game)
    {
        SettingRow r;
        r.section = "Online";
        r.label = tr("Online Hub");
        r.help = tr("Everything for Wii games online in one place: custom servers (with a test), WiiLink WFC, "
                    "Wiimmfi and the WiiConnect24 channels.");
        r.values = {tr("Open\xE2\x80\xA6")};
        r.action = kRowOnlineHub;
        rows_.push_back(r);
    }
    {
        SettingRow r;
        r.section = "Online";
        r.key = "online_custom";
        r.label = tr("Custom Server");
        r.help = tr("Wii games go online through a community's server: the DNS server set in Settings > Online "
                    "sends them there, and Porpoise adds the fix such servers need to every Wii game. It needs that "
                    "DNS server first. Off: each game goes online its own way (a game patched for Wiimmfi, or a "
                    "WiiLink WFC code).");
        r.bool_value = &t.online_custom;
        r.values = {tr("Off"), tr("On")};
        rows_.push_back(r);
    }
#ifndef PORPOISE_DESKTOP
    if (!per_game)
    {
        /* The DNS server a custom server asks for. */
        SettingRow r;
        r.section = "Online";
        r.label = tr("DNS Server for Online Play");
        r.help = tr("Where Wii games look up their online servers. Automatic: the console's own. For a custom "
                    "server, type the DNS address its instructions give, as on a real Wii.");
        r.values = {settings_ && !settings_->online_dns.empty() ? settings_->online_dns : tr("Automatic")};
        r.action = kRowOnlineDns;
        rows_.push_back(r);
    }
#endif
}

/* ---- the hub -------------------------------------------------------------------------------- */

std::string App::hub_servers_path() const
{
    return data_dir_ + "/online-servers.txt";
}

void App::hub_save_servers()
{
    const std::string path = hub_servers_path();
    std::FILE *f = porpoise::open_atomic(path);
    if (!f)
        return;
    std::fprintf(f, "# Porpoise's online servers: a name, a tab, its DNS server's address\n");
    for (const auto &[name, address] : hub_.servers)
        std::fprintf(f, "%s\t%s\n", name.c_str(), address.c_str());
    porpoise::finish_atomic(f, path);
}

void App::open_hub()
{
    hub_ = HubPanel{};
    hub_.open = true;
    hub_.coded = hub_coded_games();
    if (std::FILE *f = std::fopen(hub_servers_path().c_str(), "r"))
    {
        char buf[512];
        while (std::fgets(buf, sizeof buf, f))
        {
            std::string line = buf;
            while (!line.empty() && (line.back() == '\n' || line.back() == '\r'))
                line.pop_back();
            /* A comment: "#" and no tab (a server's name may start with "#"). */
            const std::size_t tab = line.find('\t');
            if (line.empty() || (line[0] == '#' && tab == std::string::npos))
                continue;
            if (tab == std::string::npos)
                continue;
            const std::string name = line.substr(0, tab), address = line.substr(tab + 1);
            if (!name.empty() && dotted_quad(address))
                hub_.servers.push_back({name, address});
        }
        std::fclose(f);
    }
    /* A server typed in before the hub (Settings' DNS row): in the list. */
    if (settings_ && !settings_->online_dns.empty())
    {
        bool listed = false;
        for (const auto &s : hub_.servers)
            listed |= s.second == settings_->online_dns;
        if (!listed)
        {
            hub_.servers.push_back({tr("My Server"), settings_->online_dns});
            hub_save_servers();
        }
    }
    sfx(Sound::DetailsFlip);
}

/* A setting the hub changes: in effect at once, as Settings' own rows do
 * after Apply (the next game uses it). */
void App::hub_set(bool Settings::*field, bool value)
{
    if (!settings_)
        return;
    settings_->*field = value;
    draft_.*field = value;
    base_.*field = value;
    settings_->save(settings_path_);
}

void App::hub_use_server(const std::string &address)
{
    if (!settings_)
        return;
    settings_->online_dns = address;
    draft_.online_dns = address;
    base_.online_dns = address;
    settings_->online_custom = draft_.online_custom = base_.online_custom = !address.empty();
    settings_->save(settings_path_);
#ifndef PORPOISE_DESKTOP
    porpoise::dns::set_server(settings_->online_custom ? address : std::string());
#endif
}

int App::hub_rows() const
{
    switch (hub_.mode)
    {
    case ModeCustom:
        return 1 + int(hub_.servers.size()) + 3; /* the switch, the servers, Add, Test, the https fix */
    case ModeChannels:
        return 1;
    default:
        return 0;
    }
}

/* The Wii games with a code file of their own (a WiiLink WFC code, most
 * likely, or any the player made): <data>/cheats/<ID>.txt or .ini. */
std::vector<std::pair<std::string, std::string>> App::hub_coded_games() const
{
    /* Looked for once, as the hub opens (two or more files a game). */
    std::vector<std::pair<std::string, std::string>> out;
    if (!lib_)
        return out;
    for (const Game &g : lib_->games())
    {
        if (g.platform != "Wii" || !g.kind.empty() || g.id.size() != 6)
            continue;
        if (!own_files(data_dir_ + "/cheats", g.id).empty())
            out.push_back({g.db_title.empty() ? g.title : g.db_title, g.id});
    }
    return out;
}

App::Action App::update_hub(bool up, bool down, bool left, bool right)
{
    HubPanel &p = hub_;
    if (p.typing)
    {
        if (pressed(BtnCircle))
        {
            p.typing = 0;
            p.message.clear();
            sfx(Sound::DetailsFlip);
            return Action::None;
        }
        if (!keyboard_update(p.kb, p.text, p.typing == 1 ? 24 : 15, p.typing == 1, up, down, left, right))
            return Action::None;
        if (p.typing == 1)
        {
            /* The name; then the address on the number pad. */
            if (p.text.empty())
            {
                p.message = tr("Give the server a name first.");
                sfx(Sound::MovingTab);
                return Action::None;
            }
            p.name = p.text;
            p.text = p.edit >= 0 ? p.servers[std::size_t(p.edit)].second : std::string();
            p.typing = 2;
            p.kb = Keyboard{};
            p.kb.numeric = true;
            p.message.clear();
            sfx(Sound::DetailsFlip);
            return Action::None;
        }
        std::string address = p.text;
        while (!address.empty() && address.back() == '.')
            address.pop_back();
        if (!dotted_quad(address))
        {
            p.message = tr("That isn't an address. Type one like 192.168.1.2.");
            p.kb.numeric = true;
            sfx(Sound::MovingTab);
            return Action::None;
        }
        const bool was_chosen = p.edit >= 0 && settings_ && settings_->online_dns == p.servers[std::size_t(p.edit)].second;
        if (p.edit >= 0)
            p.servers[std::size_t(p.edit)] = {p.name, address};
        else
            p.servers.push_back({p.name, address});
        hub_save_servers();
        /* A new server (or the chosen one changed) is the one used. */
        if (p.edit < 0 || was_chosen)
            hub_use_server(address);
        p.row = 1 + (p.edit >= 0 ? p.edit : int(p.servers.size()) - 1);
        p.typing = 0;
        p.message = trf("{name} is ready. Test it to see that it answers.", {{"name", p.name}});
        sfx(Sound::LaunchGame);
        return Action::None;
    }

    if (!p.inside)
    {
        if (pressed(BtnCircle))
        {
            hub_ = HubPanel{};
            sfx(Sound::DetailsFlip);
            build_settings();
            return Action::None;
        }
        const int before = p.mode;
        if (up)
            p.mode = (p.mode + ModeCount - 1) % ModeCount;
        if (down)
            p.mode = (p.mode + 1) % ModeCount;
        if (p.mode != before)
        {
            p.row = 0;
            p.message.clear();
            sfx(Sound::MenuScroll);
        }
        if ((right || pressed(BtnCross)) && hub_rows() > 0)
        {
            p.inside = true;
            p.row = 0;
            sfx(Sound::MovingTab);
        }
        return Action::None;
    }

    const int rows = hub_rows();
    if (left || pressed(BtnCircle))
    {
        p.inside = false;
        sfx(Sound::MovingTab);
        return Action::None;
    }
    if (up && p.row > 0)
    {
        --p.row;
        sfx(Sound::MenuScroll);
    }
    if (down && p.row + 1 < rows)
    {
        ++p.row;
        sfx(Sound::MenuScroll);
    }
    if (p.mode == ModeChannels)
    {
        if (pressed(BtnCross))
        {
            hub_set(&Settings::wii_online, !settings_->wii_online);
            sfx(settings_->wii_online ? Sound::LaunchGame : Sound::MovingTab);
        }
        return Action::None;
    }
    /* Custom Server's rows. */
    const int n = int(p.servers.size());
    const int row_add = 1 + n, row_test = row_add + 1, row_https = row_test + 1;
    const bool on_server = p.row >= 1 && p.row <= n;
    if (pressed(BtnCross))
    {
        if (p.row == 0)
        {
            const bool on = !settings_->online_custom;
            if (on && settings_->online_dns.empty())
            {
                p.message = n > 0 ? tr("Pick a server below first.") : tr("Add your server below first.");
                sfx(Sound::MovingTab);
                return Action::None;
            }
            hub_set(&Settings::online_custom, on);
#ifndef PORPOISE_DESKTOP
            porpoise::dns::set_server(on ? settings_->online_dns : std::string());
#endif
            sfx(on ? Sound::LaunchGame : Sound::MovingTab);
        }
        else if (on_server)
        {
            const auto &s = p.servers[std::size_t(p.row - 1)];
            hub_use_server(s.second);
            p.message = trf("Wii games use {name} now.", {{"name", s.first}});
            sfx(Sound::LaunchGame);
        }
        else if (p.row == row_add)
        {
            p.typing = 1;
            p.edit = -1;
            p.text.clear();
            p.kb = Keyboard{};
            p.message.clear();
            sfx(Sound::DetailsFlip);
        }
        else if (p.row == row_test)
        {
            if (!settings_ || settings_->online_dns.empty())
            {
                p.message = tr("Pick a server to test first.");
                sfx(Sound::MovingTab);
                return Action::None;
            }
            if (!p.test || p.test->done)
            {
                auto test = std::make_shared<OnlineTest>();
                test->server = settings_->online_dns;
                p.test = test;
                p.message.clear();
                pthread_t thread;
                auto *arg = new std::shared_ptr<OnlineTest>(test);
                if (create_title_thread(&thread, run_test, arg) == 0)
                    pthread_detach(thread);
                else
                    run_test(arg);
                sfx(Sound::DetailsFlip);
            }
        }
        else if (p.row == row_https)
        {
            hub_set(&Settings::online_https, !settings_->online_https);
            sfx(settings_->online_https ? Sound::LaunchGame : Sound::MovingTab);
        }
    }
    else if (pressed(BtnTriangle) && on_server)
    {
        /* Change its name and address. */
        p.edit = p.row - 1;
        p.typing = 1;
        p.text = p.servers[std::size_t(p.edit)].first;
        p.kb = Keyboard{};
        p.message.clear();
        sfx(Sound::DetailsFlip);
    }
    else if (pressed(BtnSquare) && on_server)
    {
        /* Off the list; the chosen one goes with it. */
        const auto gone = p.servers[std::size_t(p.row - 1)];
        p.servers.erase(p.servers.begin() + (p.row - 1));
        hub_save_servers();
        if (settings_ && settings_->online_dns == gone.second)
            hub_use_server("");
        p.row = std::min(p.row, int(p.servers.size()) + 1);
        p.message = trf("{name} is off the list.", {{"name", gone.first}});
        sfx(Sound::MovingTab);
    }
    return Action::None;
}

void App::draw_hub()
{
    if (!hub_.open)
        return;
    HubPanel &p = hub_;
    Gfx &g = *g_;
    const bool still = settings_ && settings_->reduced_motion;
    p.anim = still ? 1.0f : std::min(1.0f, p.anim + float(ui_dt_) * 6.0f); /* (open in 1/6 s, at 60 or 120 Hz) */
    const float t = ease_out(p.anim);
    p.slide = still ? float(p.mode) : smooth(p.slide, float(p.mode), ui_dt_, 14.0f);
    if (p.typing)
    {
        /* A server's name, then its address. */
        std::string title = p.edit >= 0 ? p.servers[std::size_t(p.edit)].first : tr("Add a Server\xE2\x80\xA6");
        if (title.size() > 3 && title.compare(title.size() - 3, 3, "\xE2\x80\xA6") == 0)
            title.resize(title.size() - 3);
        draw_name_box(title, p.text,
                      p.typing == 1 ? tr("The server's name (any name you like)")
                                    : trf("{name}'s DNS server, as its instructions give it", {{"name", p.name}}),
                      p.kb, p.typing == 1 ? tr("Next") : tr("Save"), p.message,
                      p.typing == 1 ? tr("Like Dawnofthed WFC") : tr("Like 192.168.1.2"));
        return;
    }
    const CardPal c = card_pal();
    const PopInk ink = pop_ink(c);
    const Color teal = rgba(0x35D2FF), hint = ink.hint, good = ink.good;
    g.set_layer();
    in_true_color([&] { pop_veil(c, t); });
    g.set_layer(0, 24.0f * (1.0f - t), t);

    const float w = 1640, h = 840, x = 960 - w * 0.5f, y = 96;
    in_true_color([&] {
        pop_card(c, x, y, w, h);

        /* The title, and where the next game goes online. */
        const bool custom_on = settings_ && settings_->online_custom && !settings_->online_dns.empty();
        std::string chosen_name;
        for (const auto &s : p.servers)
            if (settings_ && s.second == settings_->online_dns)
                chosen_name = s.first;
        g.text_mid(Font::ExtraBold, ts(40), x + 56, y + 64, c.title, Align::Left, tr("Online"));
        {
            const std::string state = custom_on ? trf("Wii games go online through {name}",
                                                      {{"name", chosen_name.empty() ? settings_->online_dns : chosen_name}})
                                                : tr("Wii games go online their own way");
            g.text_mid(Font::SemiBold, ts(24), x + w - 56, y + 64, custom_on ? good : hint, Align::Right,
                       fit(g, Font::SemiBold, ts(24), state, 760));
        }

        /* The four ways in, as cards. */
        const std::vector<std::pair<std::string, std::string>> &coded = p.coded;
        std::vector<std::string> channels;
        if (lib_)
            for (const WcChannel &c : kChannels)
                for (const Game &gm : lib_->games())
                    if (!gm.kind.empty() && gm.id.compare(0, 3, c.id) == 0)
                    {
                        channels.push_back(tr(c.name));
                        break;
                    }
        const float cx0 = x + 56, cw = 450, ch = 150, cgap = 18, cy0 = y + 120;
        const char *const titles[ModeCount] = {"Custom Server", "WiiLink WFC", "Wiimmfi", "WiiConnect24"};
        const Color accents[ModeCount] = {rgba(0x35D2FF), rgba(0x3CCB7F), rgba(0xF2B33D), rgba(0x9B7BFF)};
        for (int m = 0; m < ModeCount; ++m)
        {
            const float cy = cy0 + float(m) * (ch + cgap);
            const bool here = p.mode == m, focus = here && !p.inside;
            /* (the one whose page this is, while the D-pad is in it: a thinner edge) */
            g.panel(cx0, cy, cw, ch, here ? with_alpha(teal, c.light ? 0.16f : 0.14f) : with_alpha(c.tile, c.tile.a * 1.3f), 1, 22,
                    here ? with_alpha(teal, focus ? 1.0f : 0.55f) : c.edge, focus ? 3.0f : here ? 1.8f : 1.2f);
            g.panel(cx0 + 22, cy + 34, 7, ch - 68, accents[m], 1, 3.5f);
            g.text_mid(Font::Bold, ts(30), cx0 + 52, cy + 54, c.title, Align::Left,
                       fit(g, Font::Bold, ts(30), tr(titles[m]), cw - 80));
            std::string status;
            bool lit = false;
            switch (m)
            {
            case ModeCustom:
                lit = custom_on;
                status = custom_on ? trf("On \xE2\x80\xA2 {name}", {{"name", chosen_name.empty() ? settings_->online_dns
                                                                                                   : chosen_name}})
                                   : p.servers.empty() ? tr("Add your community's server") : tr("Off");
                break;
            case ModeWiiLink:
                lit = !coded.empty();
                status = coded.empty() ? tr("A code for each game")
                                       : plural((long long)coded.size(), "1 game with a code", "{n} games with a code");
                break;
            case ModeWiimmfi:
                status = tr("Games patched on a computer");
                break;
            default:
                lit = settings_ && settings_->wii_online;
                status = lit ? (channels.empty() ? tr("On") : plural((long long)channels.size(), "On \xE2\x80\xA2 1 channel",
                                                                        "On \xE2\x80\xA2 {n} channels"))
                             : tr("Off");
                break;
            }
            g.text_mid(Font::SemiBold, ts(24), cx0 + 52, cy + 100, lit ? good : c.body, Align::Left,
                       fit(g, Font::SemiBold, ts(24), status, cw - 80));
        }

        /* The chosen card's page. */
        const float px = cx0 + cw + 40, pw = x + w - 56 - px, py = y + 120;
        float ly = py;
        auto paragraph = [&](const std::string &text, Color col, int lines) {
            for (const std::string &l : wrap(g, Font::Regular, ts(25), text, pw, std::size_t(lines)))
            {
                g.text_mid(Font::Regular, ts(25), px, ly + 16, col, Align::Left, l);
                ly += 34;
            }
            ly += 12;
        };
        auto row_box = [&](int index, const std::string &label, const std::string &value, Color value_color,
                           float indent = 0) {
            const bool on = p.inside && p.row == index;
            pop_tile(c, px, ly, pw, 64, 20, on);
            const float vw = value.empty() ? 0.0f : std::min(g.measure(Font::SemiBold, ts(26), value), pw * 0.45f);
            g.text_mid(Font::SemiBold, ts(28), px + 26 + indent, ly + 32, c.title, Align::Left,
                       fit(g, Font::SemiBold, ts(28), label, pw - vw - 80 - indent));
            if (!value.empty())
                g.text_mid(Font::SemiBold, ts(26), px + pw - 26, ly + 32, value_color, Align::Right,
                           fit(g, Font::SemiBold, ts(26), value, pw * 0.45f));
            ly += 74;
        };

        if (p.mode == ModeCustom)
        {
            paragraph(tr("Play on a community's own server, as on a real Wii: pick its DNS server here. Porpoise sends "
                         "Wii games to it, and fixes the secure connection they ask for, so no game needs a cheat file."),
                      c.body, 3);
            row_box(0, tr("Custom Server"), settings_ && settings_->online_custom ? tr("On") : tr("Off"),
                    settings_ && settings_->online_custom ? good : hint);
            /* The servers: three at a time around the one in focus (with the rows
             * under them and the note, the page's height). */
            const int n = int(p.servers.size());
            constexpr int kShown = 3;
            int first = 0;
            if (p.inside && p.row >= 1 && p.row <= n)
                first = std::clamp(p.row - 1 - kShown + 1, 0, std::max(0, n - kShown));
            else if (p.inside && p.row > n)
                first = std::max(0, n - kShown);
            for (int i = first; i < n && i < first + kShown; ++i)
            {
                const auto &s = p.servers[std::size_t(i)];
                const bool chosen = settings_ && s.second == settings_->online_dns;
                const float row_y = ly;
                row_box(1 + i, s.first, s.second, chosen ? good : hint, 34);
                /* A dot before its name: filled for the one in use. */
                g.panel(px + 26, row_y + 23, 18, 18, chosen ? good : with_alpha(c.body, 0.0f), 1, 9, chosen ? good : hint, 1.8f);
            }
            /* How many there are, when not all show: beside Add. */
            row_box(1 + n, tr("Add a Server\xE2\x80\xA6"),
                    n > kShown ? trf("{a}-{b} of {n}", {{"a", std::to_string(first + 1)},
                                                        {"b", std::to_string(std::min(n, first + kShown))},
                                                        {"n", std::to_string(n)}})
                               : std::string(),
                    hint);
            std::string test_value;
            Color test_color = hint;
            if (p.test)
            {
                std::lock_guard<std::mutex> lock(p.test->m);
                if (p.test->done)
                {
                    test_value = p.test->result > 0   ? trf("Answers in {ms} ms", {{"ms", std::to_string(p.test->ms)}})
                                 : p.test->result == 0 ? tr("Answers, without Nintendo's")
                                                       : tr("No answer");
                    test_color = p.test->result > 0 ? good : ink.bad;
                }
            }
            const float test_y = ly;
            row_box(2 + n, tr("Test the Server"), test_value, test_color);
            if (p.test && !p.test->done)
                pop_dots(px + pw - 92, test_y + 32, time_, still);
            row_box(3 + n, tr("Secure Connection Fix"), settings_ && settings_->online_https ? tr("On") : tr("Off"),
                    settings_ && settings_->online_https ? good : hint);
            /* What the row in focus does, or what just happened. */
            std::string note = p.message;
            if (note.empty() && p.test && p.test->done && p.inside && p.row == 2 + n)
            {
                std::lock_guard<std::mutex> lock(p.test->m);
                note = p.test->result > 0
                           ? trf("It sends Nintendo's login server to {address}: ready to play.",
                                 {{"address", p.test->address}})
                       : p.test->result == 0
                           ? tr("It answered, but doesn't know Nintendo's servers. Check the address in its instructions.")
                           : trf("Nothing came back from {server}. Check the address, and that the console is online.",
                                 {{"server", p.test->server}});
            }
            if (note.empty() && p.inside)
            {
                if (p.row == 0)
                    note = tr("On, every Wii game goes online through the chosen server. Off, each goes its own way.");
                else if (p.row >= 1 && p.row <= n)
                    note = tr("Cross uses this server. Triangle changes it, Square takes it off the list.");
                else if (p.row == 3 + n)
                    note = tr("Wii games ask for a secure connection that only Nintendo's servers could make. The fix "
                              "turns it into a plain one, which community servers take. Leave it on unless your "
                              "server's instructions say otherwise.");
            }
            if (!note.empty())
                for (const std::string &l : wrap(g, Font::SemiBold, ts(23), note, pw, 3))
                {
                    g.text_mid(Font::SemiBold, ts(23), px, ly + 14, ink.accent, Align::Left, l);
                    ly += 30;
                }
        }
        else if (p.mode == ModeWiiLink)
        {
            paragraph(tr("WiiLink WFC has a code for each game it runs. On its website, find your game, download the "
                         "code for your version, and save it as the game's ID with .txt (like RMCE01.txt) in "
                         "/data/porpoise/cheats. Porpoise turns it on for that game; it shows in the game's Cheats."),
                      c.body, 5);
            paragraph(tr("Turn Custom Server off for WiiLink WFC: its code finds the server by itself."), hint, 2);
            g.text_mid(Font::Bold, ts(26), px, ly + 14, c.title, Align::Left, tr("Your Wii games with a code"));
            ly += 46;
            if (coded.empty())
                paragraph(tr("None yet."), hint, 1);
            for (std::size_t i = 0; i < coded.size() && i < 6; ++i)
            {
                const auto &[title, id] = coded[i];
                pop_tile(c, px, ly, pw, 54, 18, false);
                g.text_mid(Font::SemiBold, ts(26), px + 22, ly + 27, c.title, Align::Left,
                           fit(g, Font::SemiBold, ts(26), title, pw - 200));
                g.text_mid(Font::Regular, ts(22), px + pw - 22, ly + 27, hint, Align::Right, id);
                ly += 62;
            }
            if (coded.size() > 6)
                paragraph(plural((long long)(coded.size() - 6), "and 1 more", "and {n} more"), hint, 1);
        }
        else if (p.mode == ModeWiimmfi)
        {
            paragraph(tr("Wiimmfi is the biggest home for Mario Kart Wii online. On Dolphin, and so in Porpoise, it "
                         "needs two things done on a computer:"),
                      c.body, 3);
            paragraph(tr("1. Patch your game with Wiimmfi's patcher."),
                      c.title, 2);
            paragraph(tr("2. Wiimmfi may also want your own Wii's system data (a NAND backup made with BootMii): "
                         "import it in Settings > Console > Wii System Data."),
                      c.title, 3);
            paragraph(tr("Then turn Custom Server off and start the patched game: it finds Wiimmfi by itself. Packs "
                         "with servers of their own, like Retro Rewind, also want Custom Server off."),
                      hint, 3);
        }
        else
        {
            paragraph(tr("The Wii's WiiConnect24 channels, back through WiiLink's servers: the weather, the news, polls "
                         "and more. The channels themselves are WADs from your own console, in your games."),
                      c.body, 4);
            row_box(0, tr("WiiConnect24 Channels"), settings_ && settings_->wii_online ? tr("On") : tr("Off"),
                    settings_ && settings_->wii_online ? good : hint);
            g.text_mid(Font::Bold, ts(26), px, ly + 14, c.title, Align::Left, tr("Channels in your library"));
            ly += 46;
            if (channels.empty())
                paragraph(tr("None yet."), hint, 1);
            for (const std::string &name : channels)
            {
                g.text_mid(Font::SemiBold, ts(26), px + 22, ly + 16, c.body, Align::Left, name);
                ly += 40;
            }
        }
    });

    g.set_layer();
    if (dialog_.open)
        return;
    drawing_dialog_ = true;
    if (!p.inside && hub_rows() > 0)
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Open"}}, {{Glyph::Circle, "Close"}}, "");
    else if (!p.inside)
        draw_prompts({{Glyph::DPad, "Choose"}}, {{Glyph::Circle, "Close"}}, "");
    else if (p.mode == ModeCustom && p.row >= 1 && p.row <= int(p.servers.size()))
        draw_prompts({{Glyph::Cross, "Use"}, {Glyph::Triangle, "Change"}, {Glyph::Square, "Remove"}},
                     {{Glyph::Circle, "Back"}}, "");
    else
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Select"}}, {{Glyph::Circle, "Back"}}, "");
    drawing_dialog_ = false;
}
} // namespace porpoise::ui
