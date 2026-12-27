/* Porpoise UI - the tile art editor: a game's home screen tile, its icon, the
 * background behind it and the logo on its page, seen as the home screen will
 * show them, and made as the player wants (porpoise_tile_art.hpp has the
 * pictures).
 *
 * L1 / R1: the icon, the background or the logo. Up / Down: a choice, Left /
 * Right: change it (the picture, how it fits, what's behind it). The left
 * stick moves the picture, R2 / L2 zoom, Triangle puts it back. Cross on the
 * picture: one of the player's own; on SteamGridDB: its art for the game
 * (ui_app_artsearch.cpp). Square saves and makes the tile; Circle leaves.
 *
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <algorithm>
#include <cmath>
#include <functional>
#include <sys/stat.h>

#include "porpoise_pad.hpp"
#include "porpoise_tile_art.hpp"
#include "ui_app.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;
namespace art = porpoise::tileart;

namespace
{
/* The preview's sizes: the icon as the home screen's chosen tile, the
 * background a quarter of the screen's. */
constexpr int kIconPx = 300;
constexpr int kBgW = 1152, kBgH = 648;

/* What can be set, a row each. */
enum TileRow
{
    RowPicture,
    RowFit,
    RowBehind,
    RowSearch, /* SteamGridDB */
    RowName,
};
const char *const kParts[3] = {"Icon", "Background", "Logo"};

/* The pictures each part can be made from, in the order Left / Right steps. */
const std::vector<int> &sources_for(int part)
{
    static const std::vector<int> icon = {art::Cover, art::Back, art::Screenshot, art::TitleScreen, art::File};
    static const std::vector<int> bg = {art::Porpoise, art::Cover,       art::Back,
                                        art::Screenshot, art::TitleScreen, art::File};
    return part == 0 ? icon : bg;
}

const char *source_name(int source)
{
    switch (source)
    {
    case art::Cover:
        return "The Cover";
    case art::Back:
        return "The Back of the Box";
    case art::Screenshot:
        return "A Screenshot";
    case art::TitleScreen:
        return "The Title Screen";
    case art::File:
        return "Your Picture";
    default:
        return "Porpoise's";
    }
}

const char *behind_name(int behind)
{
    switch (behind)
    {
    case art::White:
        return "White";
    case art::Black:
        return "Black";
    case art::Pattern:
        return "Porpoise Pattern";
    default:
        return "The picture, blurred";
    }
}
} // namespace

std::string App::tile_key() const
{
    if (!game_for_)
        return "";
    if (!game_for_->id.empty())
        return game_for_->id;
    /* No disc ID (a homebrew program): its file's name, made safe. */
    std::string key = "file-" + std::to_string(std::hash<std::string>{}(game_for_->path) & 0xFFFFFFFFu);
    return key;
}

void App::open_tile_art()
{
    if (!game_for_)
        return;
    for (Texture *&t : art_.tex)
        if (t)
            g_->free_texture(t);
    art_ = TileArtEditor{};
    art_.spec = art::load(data_dir_, tile_key());
    open_screen(Screen::TileArt);
    sfx(Sound::DetailsFlip);
}

void App::close_tile_art()
{
    for (Texture *&t : art_.tex)
        if (t)
        {
            g_->free_texture(t);
            t = nullptr;
        }
    art_.src[0] = art_.src[1] = {};
    for (std::string &from : art_.src_from)
        from.clear();
    art_.typing = false;
    browse_images_ = false;
}

std::string App::tile_name() const
{
    return !art_.spec.title.empty() ? art_.spec.title : game_for_ ? game_for_->title : std::string();
}

std::vector<int> App::tile_rows() const
{
    if (art_.part == 2)
        return {RowPicture, RowSearch, RowName};
    const art::Layer &l = art_.part == 0 ? art_.spec.icon : art_.spec.bg;
    std::vector<int> rows = {RowPicture};
    if (l.source != art::Porpoise)
        rows.push_back(RowFit);
    if (l.source != art::Porpoise && l.fit == art::Whole)
        rows.push_back(RowBehind);
    rows.push_back(RowSearch);
    rows.push_back(RowName);
    return rows;
}

/* The preview made again for whichever part changed; a missing screenshot
 * or title screen asked of libretro. */
void App::tile_art_refresh()
{
    if (!game_for_)
        return;
    const std::string key = tile_key();
    if (art_.dirty[2])
    {
        /* The logo: its own shape, in its own texture. */
        art_.dirty[2] = false;
        art_.shown[2] = false;
        art::Picture logo;
        if (!art_.spec.logo.empty() && art::load_logo(art_.spec.logo, logo, 640, 256))
        {
            if (art_.tex[2] && (art_.logo_w != logo.w || art_.logo_h != logo.h))
            {
                g_->free_texture(art_.tex[2]);
                art_.tex[2] = nullptr;
            }
            if (!art_.tex[2])
                art_.tex[2] = g_->stream_texture(logo.w, logo.h);
            if (art_.tex[2])
            {
                g_->stream_update(art_.tex[2], logo.px.data());
                art_.logo_w = logo.w;
                art_.logo_h = logo.h;
                art_.shown[2] = true;
            }
        }
        else if (!art_.spec.logo.empty())
            art_.note = tr("That picture can't be used");
    }
    for (int part = 0; part < 2; ++part)
    {
        if (!art_.dirty[part])
            continue;
        art_.dirty[part] = false;
        const art::Layer &l = part == 0 ? art_.spec.icon : art_.spec.bg;
        art_.shown[part] = false;
        if (l.source == art::Porpoise)
            continue;
        const std::string path = art::picture_path(l, data_dir_, key, lib_->cover_path(*game_for_));
        if (path.empty())
        {
            if ((l.source == art::Screenshot || l.source == art::TitleScreen) && art_.waiting < 0 &&
                art::download_state() != 1)
            {
                art::Download d;
                d.data_dir = data_dir_;
                d.game_id = key;
                d.game_path = game_for_->path;
                d.title = game_for_->title;
                d.wii = game_for_->platform == "Wii";
                d.source = l.source;
                art::download(d);
                art_.waiting = l.source;
            }
            continue;
        }
        if (art_.src_from[part] != path)
        {
            art::load_picture(path, art_.src[part], 1024);
            art_.src_from[part] = path;
        }
        art::Picture made;
        const int w = part == 0 ? kIconPx : kBgW, h = part == 0 ? kIconPx : kBgH;
        if (!art::compose(l, art_.src[part], w, h, part == 1, made))
            continue;
        if (!art_.tex[part])
            art_.tex[part] = g_->stream_texture(w, h);
        if (art_.tex[part])
        {
            g_->stream_update(art_.tex[part], made.px.data());
            art_.shown[part] = true;
        }
    }
}

App::Action App::update_tile_art(double dt)
{
    auto press = [&](std::uint32_t bit) { return ((raw_held_ & ~raw_prev_) & bit) != 0; };
    int &part = art_.part;

    if (art_.typing)
    {
        if (press(BtnCircle))
        {
            art_.typing = false;
            sfx(Sound::DetailsFlip);
            return Action::None;
        }
        if (keyboard_update(art_.kb, art_.name, 60, true, press(BtnUp), press(BtnDown), press(BtnLeft), press(BtnRight)))
        {
            while (!art_.name.empty() && art_.name.back() == ' ')
                art_.name.pop_back();
            art_.spec.title = game_for_ && art_.name == game_for_->title ? std::string() : art_.name;
            art_.typing = false;
            sfx(Sound::LaunchGame);
        }
        return Action::None;
    }

    /* A download finished: its picture shows, or why it can't. */
    if (art_.waiting >= 0)
    {
        const int state = art::download_state(true);
        if (state >= 2)
        {
            const int what = art_.waiting;
            art_.waiting = -1;
            if (state == 2)
                art_.note.clear();
            else if (state == 3)
                art_.note = tr(what == art::TitleScreen ? "libretro has no title screen of this game"
                                                        : "libretro has no screenshot of this game");
            else
                art_.note = tr("It couldn't be downloaded. Is the console online?");
            art_.dirty[0] = art_.dirty[1] = true;
        }
    }

    if (press(BtnL1) || press(BtnR1))
    {
        part = (part + (press(BtnR1) ? 1 : 2)) % 3;
        art_.row = 0;
        art_.note.clear();
        sfx(Sound::MovingTab);
    }
    const bool logo = part == 2;
    art::Layer &l = part == 1 ? art_.spec.bg : art_.spec.icon;
    const std::vector<int> rows = tile_rows();
    if (press(BtnUp) && art_.row > 0)
    {
        --art_.row;
        sfx(Sound::MenuScroll);
    }
    if (press(BtnDown) && art_.row + 1 < int(rows.size()))
    {
        ++art_.row;
        sfx(Sound::MenuScroll);
    }
    art_.row = std::clamp(art_.row, 0, int(rows.size()) - 1);
    const int row = rows[std::size_t(art_.row)];
    const int step = press(BtnLeft) ? -1 : press(BtnRight) ? 1 : 0;
    if (step != 0 && logo && row == RowPicture)
    {
        /* None, or the one chosen before. */
        std::string kept = data_dir_ + "/home-art/" + tile_key() + "-sgdb-logo.png";
        struct stat st;
        if (stat(kept.c_str(), &st) != 0)
            kept = data_dir_ + "/home-art/" + tile_key() + "-lbdb-logo.png";
        if (!art_.spec.logo.empty())
            art_.spec.logo.clear();
        else if (stat(kept.c_str(), &st) == 0)
            art_.spec.logo = kept;
        art_.dirty[2] = true;
        sfx(Sound::MenuScroll);
    }
    else if (step != 0 && !logo && (row == RowPicture || row == RowFit || row == RowBehind))
    {
        if (row == RowPicture)
        {
            const auto &list = sources_for(part);
            auto at = std::find(list.begin(), list.end(), l.source);
            int i = at == list.end() ? 0 : int(at - list.begin());
            i = (i + step + int(list.size())) % int(list.size());
            l.source = list[std::size_t(i)];
            art_.note.clear();
        }
        else if (row == RowFit)
        {
            l.fit = l.fit == art::Whole ? art::Fill : art::Whole;
            art::reset_position(l, part == 1);
        }
        else
            l.behind = (l.behind + step + art::kBehinds) % art::kBehinds;
        art_.dirty[part] = true;
        sfx(Sound::MenuScroll);
    }
    if (press(BtnCross) && row == RowPicture && (logo || l.source != art::Porpoise))
    {
        /* One of the player's own: from Porpoise's folder for them, or a drive. */
        const std::string folder = data_dir_ + "/home-art";
        mkdir(folder.c_str(), 0777);
        browse_images_ = true;
        open_browser(folder);
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (press(BtnCross) && row == RowSearch)
    {
        open_art_search(part);
        return Action::None;
    }
    if (press(BtnCross) && row == RowName)
    {
        art_.typing = true;
        art_.name = tile_name();
        art_.kb = Keyboard{};
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (press(BtnTriangle) && !logo)
    {
        art::reset_position(l, part == 1);
        art_.dirty[part] = true;
        sfx(Sound::MenuScroll);
    }

    /* The stick moves the picture: whole, across the space; filling, the
     * part of it that shows. R2 / L2 zoom. */
    const bool whole = l.fit == art::Whole;
    const float sx = !logo && std::fabs(stick_x_) > 0.15f ? stick_x_ : 0.0f;
    const float sy = !logo && std::fabs(stick_y_) > 0.15f ? stick_y_ : 0.0f;
    if (sx != 0 || sy != 0)
    {
        const float speed = 0.55f * float(dt);
        if (whole)
        {
            l.x = std::clamp(l.x + sx * speed, -0.3f, 1.3f);
            l.y = std::clamp(l.y + sy * speed, -0.3f, 1.3f);
        }
        else
        {
            l.x = std::clamp(l.x - sx * speed / l.zoom, 0.0f, 1.0f);
            l.y = std::clamp(l.y - sy * speed / l.zoom, 0.0f, 1.0f);
        }
        art_.dirty[part] = true;
    }
    const bool in = (raw_held_ & BtnR2) != 0, out = (raw_held_ & BtnL2) != 0;
    if (in != out && !logo)
    {
        const float k = std::exp((in ? 1.0f : -1.0f) * 0.9f * float(dt));
        l.zoom = whole ? std::clamp(l.zoom * k, 0.25f, 3.0f) : std::clamp(l.zoom * k, 1.0f, 5.0f);
        art_.dirty[part] = true;
    }

    if (press(BtnSquare))
    {
        if (!art::save(data_dir_, tile_key(), art_.spec))
        {
            open_dialog(DialogKind::Info, tr("The tile art couldn't be saved"),
                        trf("Writing {path} failed.", {{"path", data_dir_ + "/home-art"}}), "");
            return Action::None;
        }
        close_tile_art();
        open_screen(Screen::GameSettings);
        sfx(Sound::LaunchGame);
        make_forwarder();
        return Action::None;
    }
    if (press(BtnCircle))
    {
        close_tile_art();
        open_screen(Screen::GameSettings);
        sfx(Sound::MovingTab);
        return Action::None;
    }
    tile_art_refresh();
    return Action::None;
}

void App::draw_tile_art(double)
{
    Gfx &g = *g_;
    if (!game_for_)
        return;
    const CardPal p = card_pal();
    const Color teal = rgba(0x35D2FF), teal_ink = rgba(0x05293C);
    const bool logo = art_.part == 2;
    const art::Layer &l = art_.part == 1 ? art_.spec.bg : art_.spec.icon;
    const std::string name = tile_name();
    in_true_color([&] {
        g.panel(52, 34, 1816, 948, rgba(0x000000, p.light ? 0.10f : 0.30f), 1, 44);
        g.panel(60, 36, 1800, 930, p.card, 1, 34, p.edge, 1.4f);
        g.text_mid(Font::ExtraBold, ts(40), 104, 98, p.title, Align::Left, tr("Tile Art"));
        g.text_mid(Font::SemiBold, ts(25), 104, 144, p.body, Align::Left, fit(g, Font::SemiBold, ts(25), game_for_->title, 1100));

        /* The home screen as it will look: the background, the tile chosen among others, and its page's
         * logo (or its name) over the button. */
        const float bx = 104, by = 186, bw = 1128, bh = bw * 9.0f / 16.0f;
        auto lit = [&](float x, float y, float w, float h, float r) { g.panel(x - 6, y - 6, w + 12, h + 12, kClear, 1, r + 6, teal, 4.0f); };
        g.panel(bx, by, bw, bh, rgba(0x0A0E18), 1, 16);
        if (art_.shown[1] && art_.tex[1])
            g.image(art_.tex[1], bx, by, bw, bh, {}, 16);
        else if (art_.spec.bg.source == art::Porpoise)
            g.text_mid(Font::SemiBold, ts(24), bx + bw * 0.66f, by + bh * 0.5f, rgba(0xFFFFFF, 0.6f), Align::Center, tr("Porpoise's Own Background"));
        if (art_.part == 1)
            lit(bx, by, bw, bh, 16);
        const Color white = rgba(0xFFFFFF);
        /* (a dark side for the words, as the console's own) */
        for (int i = 0; i < 12; ++i)
            g.panel(bx, by, bw * (0.10f + 0.04f * float(i)), bh, rgba(0x000000, 0.045f), 1, 16);
        const float tile = bh * 0.155f, tx = bx + bw * 0.045f, ty = by + bh * 0.10f, small = tile * 0.72f;
        for (int i = 0; i < 6; ++i)
            g.panel(tx + tile + 20 + float(i) * (small + 12), ty, small, small, rgba(0xFFFFFF, 0.16f), 1, 12);
        g.panel(tx - 4, ty - 4, tile + 8, tile + 8, white, 1, 20);
        if (art_.shown[0] && art_.tex[0])
            g.image(art_.tex[0], tx, ty, tile, tile, {}, 17);
        else
            g.panel(tx, ty, tile, tile, rgba(0x1D2F7A), 1, 17);
        g.text_mid(Font::SemiBold, ts(20), tx + tile + 20, ty + tile - 12, white, Align::Left, fit(g, Font::SemiBold, ts(20), name, bw * 0.5f));
        {
            const float lx = tx, ly = by + bh * 0.47f, lw = bw * 0.36f, lh = bh * 0.24f;
            if (art_.shown[2] && art_.tex[2])
            {
                const float k = std::min(lw / float(art_.logo_w), lh / float(art_.logo_h));
                const float w = float(art_.logo_w) * k, h = float(art_.logo_h) * k;
                g.image(art_.tex[2], lx, ly + lh - h, w, h, {}, 0);
                if (logo)
                    lit(lx - 6, ly + lh - h - 6, w + 12, h + 12, 10);
            }
            else
            {
                const auto lines = wrap(g, Font::Bold, ts(44), name, bw * 0.55f, 2);
                float y = ly + lh - float(lines.size()) * 52 + 26;
                if (logo)
                    lit(lx - 6, y - 32, std::min(bw * 0.56f, g.measure(Font::Bold, ts(44), lines.empty() ? name : lines[0]) + 16), float(lines.size()) * 52 + 12, 10);
                for (const std::string &line : lines)
                {
                    g.text_mid(Font::Bold, ts(44), lx, y, white, Align::Left, line);
                    y += 52;
                }
            }
            const float ph = bh * 0.085f, pw = bw * 0.20f, py = by + bh * 0.79f;
            g.panel(lx, py, pw, ph, rgba(0xFFFFFF, 0.92f), 1, ph * 0.5f);
            g.text_mid(Font::Bold, ts(22), lx + pw * 0.5f, py + ph * 0.5f, rgba(0x14171C), Align::Center, fit(g, Font::Bold, ts(22), tr("Play Game"), pw - 30));
            g.panel(lx + pw + 14, py, ph, ph, rgba(0xFFFFFF, 0.24f), 1, ph * 0.5f);
        }
        if (art_.part == 0)
        {
            /* The icon again, close up. */
            const float s = 288, ix = bx + bw - s - 34, iy = by + bh - s - 34;
            g.panel(ix - 6, iy - 6, s + 12, s + 12, rgba(0x0A0E18, 0.8f), 1, 40, teal, 4.0f);
            if (art_.shown[0] && art_.tex[0])
                g.image(art_.tex[0], ix, iy, s, s, {}, 34);
        }
        /* What the preview can't show, and why. */
        std::string note = art_.note;
        if (note.empty() && !logo && !art_.shown[art_.part] && l.source != art::Porpoise)
        {
            if (art_.waiting == l.source)
                note = tr("Downloading from libretro\xE2\x80\xA6");
            else if (l.source == art::Cover)
                note = tr("This game has no cover yet");
            else if (l.source == art::Back)
                note = tr("GameTDB has no back of the box for this game");
            else if (l.source == art::File)
                note = tr("Press Cross to choose a picture");
        }
        const float fy = by + bh + 58;
        if (!note.empty())
            g.text_mid(Font::SemiBold, ts(25), bx, fy, p.warn, Align::Left, fit(g, Font::SemiBold, ts(25), note, bw));
        else
            g.text_mid(Font::Regular, ts(24), bx, fy, p.body, Align::Left,
                       fit(g, Font::Regular, ts(24),
                           logo ? tr("The logo takes the name's place on the tile's page.") : tr("Your PS5's home screen, as it will look."), bw));

        /* The parts, and what can be set for this one. */
        const float rx = 1276, rw = 540;
        const float tab_w = (rw - 2 * 44 - 2 * 8) / 3.0f, th = 58;
        g.glyph(Glyph::L1, rx + 18, 98, 34, p.body);
        g.glyph(Glyph::R1, rx + rw - 18, 98, 34, p.body);
        for (int i = 0; i < 3; ++i)
        {
            const bool on = art_.part == i;
            const float cx = rx + 44 + float(i) * (tab_w + 8);
            g.panel(cx, 98 - th * 0.5f, tab_w, th, on ? teal : with_alpha(p.tile, p.tile.a * 1.5f), 1, th * 0.5f, on ? teal : p.edge, 1.2f);
            g.text_mid(Font::Bold, ts(22), cx + tab_w * 0.5f, 98, on ? teal_ink : p.title, Align::Center, fit(g, Font::Bold, ts(22), tr(kParts[i]), tab_w - 14));
        }
        float ry = 186;
        const std::vector<int> rows = tile_rows();
        for (int i = 0; i < int(rows.size()); ++i)
        {
            const bool on = art_.row == i;
            const int row = rows[std::size_t(i)];
            const float rh = 104;
            g.panel(rx, ry, rw, rh, on ? with_alpha(teal, p.light ? 0.16f : 0.14f) : p.tile, 1, 24, on ? teal : kClear, on ? 3.5f : 0.0f);
            std::string label, value;
            bool arrows = false;
            switch (row)
            {
            case RowPicture:
                label = tr("Picture");
                value = !logo ? tr(l.source == art::File && l.file.find("-sgdb-") != std::string::npos   ? "From SteamGridDB"
                                    : l.source == art::File && l.file.find("-lbdb-") != std::string::npos ? "From LaunchBox"
                                                                                                         : source_name(l.source))
                        : art_.spec.logo.empty() ? tr("None (the Name)")
                        : tr(art_.spec.logo.find("-sgdb-") != std::string::npos   ? "From SteamGridDB"
                             : art_.spec.logo.find("-lbdb-") != std::string::npos ? "From LaunchBox"
                                                                                  : "Your Picture");
                arrows = true;
                break;
            case RowFit:
                label = tr("Fit");
                value = tr(l.fit == art::Whole ? "Whole" : "Fill (Cropped)");
                arrows = true;
                break;
            case RowBehind:
                label = tr("Behind It");
                value = tr(behind_name(l.behind));
                arrows = true;
                break;
            case RowSearch:
                label = "SteamGridDB, LaunchBox";
                value = tr("Search Its Art\xE2\x80\xA6");
                break;
            default:
                label = tr("Tile Name");
                value = name;
                break;
            }
            g.text_mid(Font::SemiBold, ts(21), rx + 28, ry + 32, on ? p.title : p.body, Align::Left, label);
            g.text_mid(Font::Bold, ts(27), rx + 28, ry + 70, p.title, Align::Left, fit(g, Font::Bold, ts(27), value, rw - (arrows && on ? 128 : 90)));
            const Color hint = p.light ? rgba(0x0B7FA8) : teal;
            if (on && arrows)
            {
                g.glyph(Glyph::Arrow, rx + rw - 66, ry + 70, 17, hint, -kPi * 0.5f);
                g.glyph(Glyph::Arrow, rx + rw - 34, ry + 70, 17, hint, kPi * 0.5f);
            }
            else if (!arrows)
                g.glyph(Glyph::Arrow, rx + rw - 36, ry + rh * 0.5f, 17, on ? hint : p.body, kPi * 0.5f);
            ry += rh + 14;
        }
        /* How to move it. */
        ry += 20;
        auto hint = [&](Glyph gl, const std::string &text) {
            if (ry > 930)
                return;
            g.glyph(gl, rx + 24, ry, 34, p.body);
            g.text_mid(Font::Regular, ts(23), rx + 58, ry, p.body, Align::Left, fit(g, Font::Regular, ts(23), text, rw - 66));
            ry += 46;
        };
        if (!logo && l.source != art::Porpoise)
        {
            hint(Glyph::LStick, tr("Move the Picture"));
            hint(Glyph::R2, tr("Zoom In (L2: Out)"));
        }
        if (rows[std::size_t(std::clamp(art_.row, 0, int(rows.size()) - 1))] == RowPicture && (logo || l.source != art::Porpoise))
            hint(Glyph::Cross, tr("Choose Your Own Picture"));
    });

    std::vector<std::pair<Glyph, std::string>> can = {{Glyph::Circle, "Cancel"}};
    if (!logo)
        can.push_back({Glyph::Triangle, "Reset Position"});
    if (art_.typing)
    {
        draw_name_box(tr("Tile Name"), art_.name, tr("What the home screen calls it. Empty: the game's own name."), art_.kb, tr("Done"));
        return;
    }
    draw_prompts(can, {{Glyph::Square, "Save and Make the Tile"}}, "");
}
} // namespace porpoise::ui
