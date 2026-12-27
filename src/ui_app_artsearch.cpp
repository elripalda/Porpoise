/* Porpoise UI - art from SteamGridDB and LaunchBox for a game's home screen
 * tile (porpoise_sgdb.hpp has the requests).
 *
 * The game is looked for by its name (Triangle: another one; Square: which of
 * the games found). L2 / R2: which of the two; L1 / R1: icons, covers,
 * banners, backdrops, logos or screenshots. Cross puts the picture in focus on
 * the tile. SteamGridDB needs an API key: from a phone, or typed here.
 *
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <algorithm>
#include <cmath>
#include <map>
#include <sys/stat.h>

#include "porpoise_pad.hpp"
#include "porpoise_phonepad.hpp"
#include "porpoise_sgdb.hpp"
#include "porpoise_tile_art.hpp"
#include "ui_app.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
const char *const kKinds[sgdb::kKinds] = {"Icons", "Covers", "Banners", "Backdrops", "Logos", "Screenshots"};
const char *const kSites[2] = {"SteamGridDB", "LaunchBox"};
const Color kTeal = rgba(0x35D2FF), kTealInk = rgba(0x05293C);
constexpr const char *kKeyPage = "https://www.steamgriddb.com/profile/preferences/api";

/* The grid each kind is shown in: columns, rows, and a cell's shape. */
struct Shape
{
    int cols, rows;
    float ratio; /* width to height */
};
Shape shape_of(int kind, int source)
{
    if (source == sgdb::LaunchBox && (kind == sgdb::Backdrops || kind == sgdb::Screenshots))
        return {3, 3, 16.0f / 9.0f};
    switch (kind)
    {
    case sgdb::Icons: return {5, 3, 1.0f};
    case sgdb::Covers: return {6, 2, 2.0f / 3.0f};
    case sgdb::Banners: return {3, 4, 460.0f / 215.0f};
    case sgdb::Backdrops: return {2, 3, 1920.0f / 620.0f};
    default: return {3, 4, 2.2f};
    }
}

/* Why there's nothing to see, and what it means. */
void words_for(int state, bool search, const char *site, std::string &head, std::string &text)
{
    switch (state)
    {
    case sgdb::Empty:
        head = search ? tr("No Game by That Name") : tr("Nothing of This Kind Yet");
        text = search ? tr("Triangle looks for another name.") : trf("{site}'s community hasn't made any for this game.", {{"site", site}});
        break;
    case sgdb::NoKey:
        head = tr("Add Your SteamGridDB Key");
        text = tr("Icons, banners, backdrops and logos for your home screen, made by its community. The key is free.");
        break;
    case sgdb::BadKey:
        head = tr("SteamGridDB Didn't Take Your Key");
        text = tr("Cross opens the key's page, to put in a new one.");
        break;
    case sgdb::Busy:
        head = trf("{site} Is Busy", {{"site", site}});
        text = tr("Too many requests just now. Try again in a minute.");
        break;
    default:
        head = trf("Couldn't Reach {site}", {{"site", site}});
        text = tr("Check the PS5's internet connection, then try again.");
        break;
    }
}
} // namespace

/* Where a picture of this kind goes: logos and backdrops to their own place, the rest where the player
 * came from (or where they fit). */
int App::art_part_for(int kind) const
{
    if (kind == sgdb::Logos)
        return 2;
    if (kind == sgdb::Backdrops || kind == sgdb::Screenshots)
        return 1;
    return find_.part != 2 ? find_.part : kind == sgdb::Banners ? 1 : 0;
}

void App::open_art_search(int part)
{
    if (!game_for_)
        return;
    find_ = ArtSearch{};
    find_.part = part;
    find_.kind = part == 2 ? sgdb::Logos : part == 1 ? sgdb::Backdrops : sgdb::Icons;
    /* The name GameTDB gives it, without what a disc's own title carries in brackets. */
    std::string name = game_for_->db_title.empty() ? game_for_->title : game_for_->db_title;
    const std::size_t bracket = name.find_first_of("([");
    if (bracket != std::string::npos && bracket > 2)
        name.resize(bracket);
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    find_.name = name;
    open_screen(Screen::ArtSearch);
    sfx(Sound::DetailsFlip);
    /* A background starts on LaunchBox (16:9, which SteamGridDB has none of), the rest on SteamGridDB once
     * there's a key for it; then wherever the player was last. */
    if (art_source_ < 0)
        art_source_ = part == 1 || !sgdb::have_key() ? sgdb::LaunchBox : sgdb::SteamGrid;
    sgdb::set_source(sgdb::Source(art_source_));
    art_search_name();
}

void App::art_search_name()
{
    ArtSearch &f = find_;
    f.hits.clear();
    f.list = {};
    f.hit = f.at = 0;
    f.scroll = 0;
    f.note.clear();
    sgdb::search(f.name, game_for_ && game_for_->platform == "Wii");
}

void App::open_art_key(bool from_settings)
{
    if (from_settings)
    {
        find_ = ArtSearch{};
        find_.from_settings = true;
        open_screen(Screen::ArtSearch);
        sfx(Sound::DetailsFlip);
    }
    find_.keying = true;
    find_.row = 0;
    find_.key = sgdb::Idle;
    porpoise::phonepad::SignInText t;
    t.lang = language_tag();
    t.title = tr("Add Your SteamGridDB Key");
    t.lead = tr("For Porpoise on your PS5.") + " " + tr("Get your free key first, then paste it here.");
    t.link = tr("Get Your Key at steamgriddb.com");
    t.link_to = kKeyPage;
    t.password = tr("API Key");
    t.button = tr("Send to the PS5");
    t.keep = tr("Porpoise keeps the key on your PS5 and sends it to SteamGridDB only.");
    t.busy = tr("Checking\xE2\x80\xA6");
    t.done = tr("Your Key Works");
    t.done_lead = tr("Look at the TV. You can close this page.");
    t.closed = tr("Open the key's page on the TV again.");
    t.lost = tr("Can't reach the PS5. Is the phone on the same Wi-Fi?");
    porpoise::phonepad::open_signin(t);
}

void App::close_art_search()
{
    porpoise::phonepad::close_signin();
    sgdb::close();
    if (find_.qr)
        g_->free_texture(find_.qr);
    for (auto &s : find_.small)
        if (s.second.tex)
            g_->free_texture(s.second.tex);
    const bool settings = find_.from_settings;
    find_ = ArtSearch{};
    if (settings)
    {
        build_settings(); /* its row says whether there's a key */
        open_screen(Screen::Main);
    }
    else
        open_screen(Screen::TileArt);
}

void App::art_search_kind(int kind)
{
    find_.kind = kind;
    find_.at = 0;
    find_.scroll = 0;
    find_.note.clear();
    find_.list = {};
    if (!find_.hits.empty())
    {
        const long long game = find_.hits[std::size_t(find_.hit)].id;
        sgdb::list(game, sgdb::Kind(kind));
        find_.list = sgdb::listing(game, sgdb::Kind(kind));
    }
}

App::Action App::update_art_search(bool up, bool down, bool left, bool right)
{
    ArtSearch &f = find_;
    /* Small pictures off the page for a while go. */
    for (auto it = f.small.begin(); it != f.small.end();)
    {
        if (it->second.tex && time_ - it->second.at > 3.0)
        {
            g_->free_texture(it->second.tex);
            it = f.small.erase(it);
        }
        else
            ++it;
    }
    if (f.typing)
    {
        if (pressed(BtnCircle))
        {
            f.typing = 0;
            sfx(Sound::DetailsFlip);
            return Action::None;
        }
        if (keyboard_update(f.kb, f.text, f.typing == 1 ? 80 : 128, f.typing == 1, up, down, left, right) && !f.text.empty())
        {
            if (f.typing == 1)
            {
                f.name = f.text;
                art_search_name();
            }
            else
                sgdb::try_key(f.text);
            f.typing = 0;
            sfx(Sound::LaunchGame);
        }
        return Action::None;
    }
    auto type = [&](int what, const std::string &text) {
        f.typing = what;
        f.text = text;
        f.kb = Keyboard{};
        sfx(Sound::DetailsFlip);
    };

    if (f.keying)
    {
        if (time_ - f.url_at >= 1.0 || time_ < f.url_at)
        {
            f.url_at = time_;
            const std::string url = porpoise::phonepad::signin_url();
            if (url != f.url)
            {
                f.url = url;
                if (f.qr)
                    g_->free_texture(f.qr);
                f.qr = url.empty() ? nullptr : make_qr(*g_, url);
            }
        }
        const bool seen = porpoise::phonepad::signin_seen();
        if (seen && !f.phone)
            sfx(Sound::MovingTab);
        f.phone = seen;
        std::string user, key;
        if (porpoise::phonepad::take_signin(user, key))
            sgdb::try_key(key);
        const int state = sgdb::key_state();
        if (state != f.key)
        {
            const bool answered = f.key == sgdb::Loading;
            f.key = state;
            if (answered && state == sgdb::Ready)
            {
                porpoise::phonepad::signin_state(2, "");
                sfx(Sound::LaunchGame);
                f.keying = f.from_settings;
                if (!f.from_settings)
                {
                    porpoise::phonepad::close_signin();
                    art_search_name();
                }
            }
            else if (answered)
            {
                porpoise::phonepad::signin_state(3, state == sgdb::BadKey ? tr("SteamGridDB doesn't know that key. Copy it again.")
                                                                          : tr("Couldn't reach SteamGridDB. Try again."));
                sfx(Sound::MovingTab);
            }
        }
        if (pressed(BtnCircle))
        {
            if (!f.from_settings)
            {
                /* The art again. */
                porpoise::phonepad::close_signin();
                f.keying = false;
                if (f.search != sgdb::Ready)
                    art_search_name();
                sfx(Sound::MovingTab);
                return Action::None;
            }
            close_art_search();
            sfx(Sound::MovingTab);
            return Action::None;
        }
        if (state == sgdb::Loading)
            return Action::None;
        const int buttons = sgdb::have_key() ? 2 : 1;
        if ((up && f.row > 0) || (down && f.row + 1 < buttons))
        {
            f.row += up ? -1 : 1;
            sfx(Sound::MenuScroll);
        }
        f.row = std::clamp(f.row, 0, buttons - 1);
        if (pressed(BtnCross) && f.row == 0)
            type(2, "");
        else if (pressed(BtnCross))
        {
            sgdb::forget_key();
            f.key = sgdb::Idle;
            f.row = 0;
            sfx(Sound::MovingTab);
        }
        return Action::None;
    }

    /* What came. */
    if (const unsigned now = sgdb::changes(); now != f.seen)
    {
        f.seen = now;
        std::vector<sgdb::Hit> hits;
        const int state = sgdb::search_state(hits);
        if (state != f.search || hits.size() != f.hits.size())
        {
            f.search = state;
            f.hits = std::move(hits);
            f.hit = 0;
            if (state == sgdb::Ready)
                art_search_kind(f.kind);
        }
        if (!f.hits.empty())
            f.list = sgdb::listing(f.hits[std::size_t(f.hit)].id, sgdb::Kind(f.kind));
    }
    if (f.taking)
    {
        std::string file;
        const int state = sgdb::fetch_state(file);
        if (state == sgdb::Loading)
        {
            if (pressed(BtnCircle))
                f.taking = false; /* (it isn't used) */
            return Action::None;
        }
        f.taking = false;
        if (state != sgdb::Ready)
        {
            f.note = tr("That picture didn't download. Try it again.");
            sfx(Sound::MovingTab);
            return Action::None;
        }
        /* On the tile. */
        const int part = art_part_for(f.taking_kind);
        if (part == 2)
            art_.spec.logo = file;
        else
        {
            porpoise::tileart::Layer &l = part == 0 ? art_.spec.icon : art_.spec.bg;
            l.source = porpoise::tileart::File;
            l.file = file;
            /* A cover stays whole on an icon, a banner too; what's square or wide fills its place. */
            l.fit = part == 0 && f.taking_kind != sgdb::Icons ? porpoise::tileart::Whole : porpoise::tileart::Fill;
            porpoise::tileart::reset_position(l, part == 1);
        }
        art_.part = part;
        art_.row = 0;
        art_.src_from[part].clear(); /* (the same file's name, another picture) */
        art_.dirty[part] = true;
        art_.note.clear();
        close_art_search();
        sfx(Sound::LaunchGame);
        return Action::None;
    }
    if (f.choosing)
    {
        const int n = int(f.hits.size());
        if ((up && f.hit_at > 0) || (down && f.hit_at + 1 < n))
        {
            f.hit_at += up ? -1 : 1;
            sfx(Sound::MenuScroll);
        }
        if (pressed(BtnCross))
        {
            f.choosing = false;
            f.hit = std::clamp(f.hit_at, 0, std::max(0, n - 1));
            art_search_kind(f.kind);
            sfx(Sound::LaunchGame);
        }
        else if (pressed(BtnCircle | BtnSquare))
        {
            f.choosing = false;
            sfx(Sound::MovingTab);
        }
        return Action::None;
    }
    if (pressed(BtnCircle))
    {
        close_art_search();
        sfx(Sound::MovingTab);
        return Action::None;
    }
    if (pressed(BtnTriangle))
    {
        type(1, f.name);
        return Action::None;
    }
    if (pressed(BtnSquare) && f.hits.size() > 1)
    {
        f.choosing = true;
        f.hit_at = f.hit;
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (pressed(BtnL1) || pressed(BtnR1))
    {
        int kind = f.kind;
        do
            kind = (kind + (pressed(BtnR1) ? 1 : sgdb::kKinds - 1)) % sgdb::kKinds;
        while (!sgdb::has_kind(sgdb::source(), kind));
        art_search_kind(kind);
        sfx(Sound::MovingTab);
        return Action::None;
    }
    if (pressed(BtnL2) || pressed(BtnR2))
    {
        /* The other one's, for the same game. */
        art_source_ = sgdb::source() == sgdb::SteamGrid ? sgdb::LaunchBox : sgdb::SteamGrid;
        sgdb::set_source(sgdb::Source(art_source_));
        if (!sgdb::has_kind(sgdb::Source(art_source_), f.kind))
            f.kind = sgdb::Backdrops;
        art_search_name();
        sfx(Sound::MovingTab);
        return Action::None;
    }
    const int trouble = f.search != sgdb::Ready ? f.search : f.list.state;
    const int n = f.search == sgdb::Ready ? int(f.list.pics.size()) : 0;
    if (n == 0)
    {
        if (pressed(BtnCross) && trouble != sgdb::Loading && trouble != sgdb::Idle)
        {
            if (trouble == sgdb::BadKey || trouble == sgdb::NoKey)
                open_art_key(false);
            else if (f.search != sgdb::Ready)
                f.search == sgdb::Empty ? type(1, f.name) : art_search_name();
            else if (trouble != sgdb::Empty)
                art_search_kind(f.kind);
        }
        return Action::None;
    }
    const Shape sh = shape_of(f.kind, sgdb::source());
    const int was = f.at;
    if (left && f.at % sh.cols > 0)
        --f.at;
    if (right && f.at % sh.cols < sh.cols - 1 && f.at + 1 < n)
        ++f.at;
    if (up && f.at >= sh.cols)
        f.at -= sh.cols;
    if (down)
        f.at = f.at + sh.cols < n ? f.at + sh.cols : f.at / sh.cols < (n - 1) / sh.cols ? n - 1 : f.at;
    if (f.at != was)
    {
        f.note.clear();
        sfx(Sound::MenuScroll);
    }
    /* Near the end: the next page. */
    if (f.list.more && f.list.state == sgdb::Ready && f.at + sh.cols * 2 >= n)
        sgdb::list(f.hits[std::size_t(f.hit)].id, sgdb::Kind(f.kind), true);
    if (pressed(BtnCross) && f.at < n)
    {
        static const char *const kPart[3] = {"icon", "background", "logo"};
        const std::string folder = data_dir_ + "/home-art";
        mkdir(folder.c_str(), 0777);
        f.taking = true;
        f.taking_kind = f.kind;
        f.note.clear();
        sgdb::fetch(f.list.pics[std::size_t(f.at)], folder + "/" + tile_key() + (sgdb::source() == sgdb::LaunchBox ? "-lbdb-" : "-sgdb-") + kPart[art_part_for(f.kind)]);
        sfx(Sound::MenuScroll);
    }
    return Action::None;
}

Texture *App::art_small(const sgdb::Pic &pic)
{
    const std::string path = sgdb::small(pic);
    if (path.empty())
        return nullptr;
    ArtSearch::Small &s = find_.small[path];
    s.at = time_;
    if (!s.tex)
    {
        bool pending = false;
        s.tex = g_->texture_file_async(path, &pending, 512);
    }
    return s.tex;
}

/* The key's page: from a phone, or typed here. */
void App::draw_art_key(const CardPal &p)
{
    Gfx &g = *g_;
    const ArtSearch &f = find_;
    const float x = 104, right = 1816, top = 190, h = 736, gap = 28, w = (right - x - gap) * 0.5f, in = 40;
    const Color hint = p.light ? rgba(0x0B7FA8) : kTeal, bad = p.light ? rgba(0xC4323A) : rgba(0xFF8D8D);
    g.text_mid(Font::ExtraBold, ts(40), x, 98, p.title, Align::Left, tr("Your SteamGridDB Key"));
    g.text_mid(Font::Regular, ts(26), x, 146, p.body, Align::Left,
               fit(g, Font::Regular, ts(26), tr("Icons, banners, backdrops and logos for your home screen, made by its community. The key is free."), right - x));
    for (int k = 0; k < 2; ++k)
    {
        const float tx = x + float(k) * (w + gap);
        g.panel(tx, top, w, h, p.tile, 1, 28);
        g.text_mid(Font::Bold, ts(30), tx + in, top + 52, p.title, Align::Left, k == 0 ? tr("Use Your Phone") : tr("Use the Controller"));
    }
    {
        const float tx = x + in, qs = 300, qy = top + 104;
        if (f.qr)
            g.image(f.qr, tx, qy, qs, qs, rgba(0xFFFFFF), 18);
        else
        {
            g.panel(tx, qy, qs, qs, with_alpha(p.tile, p.tile.a * 1.5f), 1, 18, p.edge, 1.4f);
            g.text_mid(Font::SemiBold, ts(22), tx + qs * 0.5f, qy + qs * 0.5f, p.body, Align::Center, fit(g, Font::SemiBold, ts(22), tr("Getting ready\xE2\x80\xA6"), qs - 20));
        }
        const float sx = tx + qs + 34, sw = w - 2 * in - qs - 34;
        float sy = qy + 14;
        const std::string steps[4] = {tr("Scan the code with your phone's camera."), tr("If the phone says the page isn't private, choose to continue."),
                                      tr("Tap the link, sign in to SteamGridDB, and copy your API key."), tr("Paste it and tap Send to the PS5.")};
        for (int k = 0; k < 4; ++k)
        {
            g.text_mid(Font::Bold, ts(24), sx, sy, hint, Align::Left, std::to_string(k + 1));
            for (const std::string &l : wrap(g, Font::Regular, ts(24), steps[k], sw - 32, 4))
            {
                g.text_mid(Font::Regular, ts(24), sx + 32, sy, p.body, Align::Left, l);
                sy += 32;
            }
            sy += 14;
        }
        g.text_mid(Font::SemiBold, ts(23), tx, top + h - 50, f.phone ? p.ok : p.body, Align::Left,
                   fit(g, Font::SemiBold, ts(23),
                       f.phone ? tr("Your phone is connected.") : f.url.empty() ? tr("The phone and the PS5 need the same Wi-Fi.") : f.url.substr(8), w - 2 * in));
    }
    {
        const float tx = x + w + gap + in, bw = w - 2 * in;
        float y = top + 118;
        for (const std::string &l : wrap(g, Font::Regular, ts(25), tr("On a computer, open steamgriddb.com, sign in, then Preferences and API. Make a key there and type it here."), bw, 5))
        {
            g.text_mid(Font::Regular, ts(25), tx, y, p.body, Align::Left, l);
            y += 36;
        }
        y += 18;
        const bool have = sgdb::have_key();
        auto button = [&](int row, const std::string &text) {
            const bool on = f.row == row && f.key != sgdb::Loading;
            g.panel(tx, y, bw, 78, on ? kTeal : with_alpha(p.tile, p.tile.a * 1.5f), 1, 39, on ? kTeal : p.edge, 1.4f);
            g.text_mid(Font::Bold, ts(27), tx + bw * 0.5f, y + 39, on ? kTealInk : p.title, Align::Center, fit(g, Font::Bold, ts(27), text, bw - 50));
            y += 78 + 16;
        };
        button(0, f.key == sgdb::Loading ? tr("Checking\xE2\x80\xA6") : have ? tr("Type a New Key") : tr("Type the Key"));
        if (have)
            button(1, tr("Remove This Key"));
        y += 22;
        std::string say;
        Color c = bad;
        if (f.key == sgdb::BadKey)
            say = tr("SteamGridDB doesn't know that key. Copy it again.");
        else if (f.key == sgdb::Busy)
            say = tr("Too many requests just now. Try again in a minute.");
        else if (f.key == sgdb::Offline || f.key == sgdb::Empty)
            say = tr("Couldn't reach SteamGridDB. Try again.");
        else if (have)
        {
            say = trf("Your key is in, ending in {end}.", {{"end", sgdb::key_tail()}});
            c = p.ok;
        }
        for (const std::string &l : say.empty() ? std::vector<std::string>{} : wrap(g, Font::SemiBold, ts(24), say, bw, 2))
        {
            g.text_mid(Font::SemiBold, ts(24), tx, y, c, Align::Left, l);
            y += 32;
        }
        float ky = top + h - 82;
        for (const std::string &l : wrap(g, Font::Regular, ts(22), tr("Porpoise keeps the key on your PS5 and sends it to SteamGridDB only."), bw, 2))
        {
            g.text_mid(Font::Regular, ts(22), tx, ky, p.body, Align::Left, l);
            ky += 30;
        }
    }
}

void App::draw_art_search()
{
    Gfx &g = *g_;
    ArtSearch &f = find_;
    const CardPal p = card_pal();
    std::vector<std::pair<Glyph, std::string>> can;
    if (f.keying)
    {
        in_true_color([&] {
            g.panel(52, 34, 1816, 948, rgba(0x000000, p.light ? 0.10f : 0.30f), 1, 44);
            g.panel(60, 36, 1800, 930, p.card, 1, 34, p.edge, 1.4f);
            draw_art_key(p);
        });
        if (f.typing)
            draw_name_box(tr("SteamGridDB API Key"), f.text, tr("32 letters and numbers, exactly as SteamGridDB shows them."), f.kb, tr("Done"));
        else
            draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Select"}}, {{Glyph::Circle, "Back"}}, "");
        return;
    }
    const float x = 104, right = 1816, gw = 1256 - x, top = 262;
    const int trouble = f.search != sgdb::Ready ? f.search : f.list.state;
    const int n = f.search == sgdb::Ready ? int(f.list.pics.size()) : 0;
    in_true_color([&] {
        g.panel(52, 34, 1816, 948, rgba(0x000000, p.light ? 0.10f : 0.30f), 1, 44);
        g.panel(60, 36, 1800, 930, p.card, 1, 34, p.edge, 1.4f);
        /* What's looked for, and the game found. */
        float hw = 0;
        {
            float cx = x;
            g.glyph(Glyph::L2, cx + 20, 98, 34, p.body);
            cx += 54;
            for (int i = 0; i < 2; ++i)
            {
                const bool on = i == int(sgdb::source());
                const float w = g.measure(Font::ExtraBold, ts(27), kSites[i]) + 52;
                g.panel(cx, 67, w, 62, on ? with_alpha(kTeal, p.light ? 0.16f : 0.14f) : kClear, 1, 31, on ? kTeal : kClear, on ? 3.0f : 0.0f);
                g.text_mid(on ? Font::ExtraBold : Font::Bold, ts(27), cx + w * 0.5f, 98, on ? p.title : p.body, Align::Center, kSites[i]);
                cx += w + 6;
            }
            g.glyph(Glyph::R2, cx + 24, 98, 34, p.body);
            hw = cx + 44 - x;
        }
        {
            const float bx = x + hw + 36, bw = right - bx, bh = 62, by = 98 - bh * 0.5f;
            g.panel(bx, by, bw, bh, with_alpha(p.tile, p.tile.a * 1.5f), 1, bh * 0.5f, p.edge, 1.3f);
            /* (a magnifying glass) */
            g.panel(bx + 26, by + 19, 20, 20, kClear, 1, 10, p.body, 3.0f);
            const Corner c[4] = {{bx + 42, by + 37, 1}, {bx + 45, by + 34, 1}, {bx + 53, by + 42, 1}, {bx + 50, by + 45, 1}};
            g.quad3d(nullptr, c, 11, 4, p.body, 2, false, false);
            float vw = 0;
            if (!f.hits.empty())
            {
                const sgdb::Hit &hit = f.hits[std::size_t(f.hit)];
                const std::string found = hit.name + (hit.year ? " (" + std::to_string(hit.year) + ")" : "") +
                                          (hit.platform.empty() ? "" : "  \xC2\xB7  " + hit.platform);
                vw = g.text_mid(Font::SemiBold, ts(24), bx + bw - 28, 98, p.body, Align::Right, fit(g, Font::SemiBold, ts(24), found, bw * 0.5f));
            }
            g.text_mid(Font::SemiBold, ts(27), bx + 70, 98, p.title, Align::Left, fit(g, Font::SemiBold, ts(27), f.name, bw - vw - 130));
        }
        /* The kinds. */
        {
            float cx = x;
            const float cy = 172, ch = 54;
            g.glyph(Glyph::L1, cx + 20, cy + ch * 0.5f, 34, p.body);
            cx += 54;
            for (int i = 0; i < sgdb::kKinds; ++i)
            {
                if (!sgdb::has_kind(sgdb::source(), i))
                    continue;
                const bool on = i == f.kind;
                const std::string label = tr(kKinds[i]);
                const float w = g.measure(Font::Bold, ts(24), label) + 50;
                g.panel(cx, cy, w, ch, on ? kTeal : with_alpha(p.tile, p.tile.a * 1.5f), 1, ch * 0.5f, on ? kTeal : p.edge, 1.2f);
                g.text_mid(Font::Bold, ts(24), cx + w * 0.5f, cy + ch * 0.5f, on ? kTealInk : p.title, Align::Center, label);
                cx += w + 12;
            }
            g.glyph(Glyph::R1, cx + 22, cy + ch * 0.5f, 34, p.body);
        }
        const float dx = 1320, dw = right - dx, dh = 926 - top;
        if (n == 0)
        {
            /* On its way, or why there's nothing. */
            g.panel(x, top, right - x, dh, p.tile, 1, 28);
            if (trouble == sgdb::Loading || trouble == sgdb::Idle)
            {
                for (int i = 0; i < 3; ++i)
                {
                    const float jump = settings_->reduced_motion ? 0.0f : std::max(0.0f, std::sin(float(time_) * 5.0f - float(i) * 0.8f)) * 14.0f;
                    g.panel(960 - 41 + float(i) * 32, top + dh * 0.44f - jump, 18, 18, kTeal, 1, 9);
                }
                g.text_mid(Font::SemiBold, ts(28), 960, top + dh * 0.44f + 74, p.body, Align::Center, trf("Looking on {site}\xE2\x80\xA6", {{"site", kSites[sgdb::source()]}}));
                return;
            }
            std::string head, text;
            words_for(trouble, f.search != sgdb::Ready, kSites[sgdb::source()], head, text);
            g.text_mid(Font::ExtraBold, ts(36), 960, top + dh * 0.45f, p.title, Align::Center, fit(g, Font::ExtraBold, ts(36), head, 1500));
            g.text_mid(Font::Regular, ts(26), 960, top + dh * 0.45f + 56, p.body, Align::Center, fit(g, Font::Regular, ts(26), text, 1500));
            return;
        }
        /* The pictures. */
        const Shape sh = shape_of(f.kind, sgdb::source());
        const float gap = 20, vh = 926 - top;
        const float cw = (gw - gap * float(sh.cols - 1)) / float(sh.cols), pitch = (vh + gap) / float(sh.rows), ch = pitch - gap;
        const int rows = (n + sh.cols - 1) / sh.cols;
        const float last = float(std::max(0, rows - sh.rows));
        const float to = std::clamp(float(f.at / sh.cols) - float(sh.rows - 1) * 0.5f, 0.0f, last);
        f.scroll = settings_->reduced_motion ? to : smooth(f.scroll, to, ui_dt_, 12.0f);
        for (int i = std::max(0, int(f.scroll)) * sh.cols; i < n && float(i / sh.cols) < f.scroll + float(sh.rows) + 1; ++i)
        {
            const float row = float(i / sh.cols) - f.scroll;
            const float a = std::clamp(1.0f + 3.0f * std::min(row, float(sh.rows - 1) - row), 0.0f, 1.0f);
            if (a <= 0.01f)
                continue;
            const float cx = x + float(i % sh.cols) * (cw + gap), cy = top + row * pitch;
            const sgdb::Pic &pic = f.list.pics[std::size_t(i)];
            g.set_layer(layer_dx_, layer_dy_, layer_fade_ * a);
            /* (logos are mostly white: on a dark plate in every look) */
            g.panel(cx, cy, cw, ch, f.kind == sgdb::Logos ? rgba(0x1C2230) : p.tile, 1, 18);
            if (Texture *t = art_small(pic); t && t->width > 0 && t->height > 0)
            {
                const float in = f.kind == sgdb::Logos ? 18.0f : 0.0f;
                const float k = std::min((cw - 2 * in) / float(t->width), (ch - 2 * in) / float(t->height));
                const float w = float(t->width) * k, h = float(t->height) * k;
                g.image(t, cx + (cw - w) * 0.5f, cy + (ch - h) * 0.5f, w, h, {}, f.kind == sgdb::Logos ? 0.0f : 16.0f);
            }
            if (i == f.at)
                g.panel(cx - 6, cy - 6, cw + 12, ch + 12, kClear, 1, 24, kTeal, 4.0f);
        }
        g.set_layer(layer_dx_, layer_dy_, layer_fade_);
        if (rows > sh.rows)
        {
            const float k = float(sh.rows) / float(rows);
            g.panel(1282, top, 6, vh, with_alpha(p.tile, p.tile.a * 2.0f), 1, 3);
            g.panel(1282, top + vh * (1 - k) * (last > 0 ? f.scroll / last : 0.0f), 6, vh * k, p.body, 1, 3);
        }
        /* The one in focus. */
        g.panel(dx, top, dw, dh, p.tile, 1, 28);
        const sgdb::Pic &pic = f.list.pics[std::size_t(std::clamp(f.at, 0, n - 1))];
        const float iw = dw - 56, ih = 360, ix = dx + 28, iy = top + 28;
        g.panel(ix, iy, iw, ih, rgba(0x1C2230), 1, 20);
        if (Texture *t = art_small(pic); t && t->width > 0 && t->height > 0)
        {
            const float in = f.kind == sgdb::Logos ? 30.0f : 14.0f;
            const float k = std::min((iw - 2 * in) / float(t->width), (ih - 2 * in) / float(t->height));
            const float w = float(t->width) * k, h = float(t->height) * k;
            g.image(t, ix + (iw - w) * 0.5f, iy + (ih - h) * 0.5f, w, h, {}, f.kind == sgdb::Logos ? 0.0f : 12.0f);
        }
        float ly = iy + ih + 48;
        const char *const where[3] = {"Goes on the Icon", "Goes on the Background", "Goes on Its Page as the Logo"};
        g.text_mid(Font::Bold, ts(26), ix, ly, p.title, Align::Left, fit(g, Font::Bold, ts(26), tr(where[art_part_for(f.kind)]), iw));
        ly += 42;
        if (pic.w > 0 && pic.h > 0)
        {
            g.text_mid(Font::SemiBold, ts(23), ix, ly, p.body, Align::Left, std::to_string(pic.w) + " \xC3\x97 " + std::to_string(pic.h));
            ly += 36;
        }
        const std::string about = sgdb::source() == sgdb::LaunchBox ? pic.style + (pic.author.empty() ? "" : "  \xC2\xB7  " + pic.author)
                                  : pic.author.empty()              ? std::string()
                                                                    : trf("By {name}", {{"name", pic.author}});
        g.text_mid(Font::SemiBold, ts(23), ix, ly, p.body, Align::Left, fit(g, Font::SemiBold, ts(23), about, iw));
        ly += 46;
        if (f.taking || !f.note.empty())
            for (const std::string &l : wrap(g, Font::SemiBold, ts(24), f.taking ? tr("Downloading\xE2\x80\xA6") : f.note, iw, 2))
            {
                g.text_mid(Font::SemiBold, ts(24), ix, ly, f.taking ? (p.light ? rgba(0x0B7FA8) : kTeal) : p.warn, Align::Left, l);
                ly += 32;
            }
    });
    if (f.choosing)
    {
        /* Which of the games found. */
        in_true_color([&] {
            const int count = int(f.hits.size()), shown = std::min(count, 8), first = std::clamp(f.hit_at - 4, 0, count - shown);
            const float w = 940, rh = 66, h = 130 + float(shown) * rh + 30, wx = 960 - w * 0.5f, wy = 500 - h * 0.5f;
            g.panel(0, 0, 1920, 1080, with_alpha(p.veil, p.veil.a * layer_fade_), 1, 0);
            g.panel(wx, wy, w, h, p.card, 1, 34, p.edge, 1.4f);
            g.text_mid(Font::ExtraBold, ts(36), wx + 48, wy + 66, p.title, Align::Left, tr("Which Game?"));
            for (int i = 0; i < shown; ++i)
            {
                const sgdb::Hit &hit = f.hits[std::size_t(first + i)];
                const bool on = first + i == f.hit_at;
                const float ry = wy + 116 + float(i) * rh;
                if (on)
                    g.panel(wx + 28, ry, w - 56, rh - 6, with_alpha(kTeal, p.light ? 0.16f : 0.14f), 1, 20, kTeal, 3.0f);
                g.text_mid(Font::Bold, ts(26), wx + 52, ry + 30, p.title, Align::Left, fit(g, Font::Bold, ts(26), hit.name, w - (hit.platform.empty() ? 230 : 420)));
                const std::string side = !hit.platform.empty() ? fit(g, Font::SemiBold, ts(24), hit.platform, 290) : hit.year ? std::to_string(hit.year) : std::string();
                g.text_mid(Font::SemiBold, ts(24), wx + w - 56, ry + 30, p.body, Align::Right, side);
            }
        });
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Select"}}, {{Glyph::Circle, "Back"}}, "");
        return;
    }
    if (f.typing)
    {
        draw_name_box(tr("Look for Another Name"), f.text, trf("The game's name, as {site} would have it.", {{"site", kSites[sgdb::source()]}}), f.kb, tr("Search"));
        return;
    }
    if (n > 0)
        can = {{Glyph::DPad, "Browse"}, {Glyph::Cross, "Use It"}};
    else if (trouble == sgdb::NoKey)
        can = {{Glyph::Cross, "Add Key\xE2\x80\xA6"}};
    else if (trouble == sgdb::BadKey)
        can = {{Glyph::Cross, "Change the Key"}};
    else if (trouble == sgdb::Busy || trouble == sgdb::Offline)
        can = {{Glyph::Cross, "Try Again"}};
    can.push_back({Glyph::Triangle, "Change the Name"});
    if (f.hits.size() > 1)
        can.push_back({Glyph::Square, "Which Game"});
    draw_prompts(can, {{Glyph::Circle, "Back"}}, "");
}
} // namespace porpoise::ui
