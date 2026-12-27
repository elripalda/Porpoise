/* Porpoise UI - a game's RetroAchievements: the in-game menu's Achievements
 * tab, and the library's Achievements page (Square on a game's Details).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A list on the left, in the menu's glass: the game's badge and how much of
 * the set is unlocked, then every achievement with its badge, its title and
 * description and its points, unlocked ones bright and the rest dimmed with a
 * lock. On the right, the one in focus, large. */
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/stat.h>

#include "porpoise_pad.hpp"
#include <dirent.h>

#include "porpoise_racat.hpp"
#include "ui_achievements.hpp"
#include "ui_app.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
const Color kGold = rgba(0xFFD45C);

std::string unlock_date(long long when)
{
    if (when <= 0)
        return "";
    const std::time_t t = std::time_t(when);
    std::tm tm{};
    localtime_r(&t, &tm);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", &tm);
    return buf;
}
} // namespace

/* ---- loading ----------------------------------------------------------------------------- */

void App::load_achievements(const std::string &disc_id, bool live)
{
    ach_ = ach_source_ ? ach_source_(disc_id, live) : AchievementSet{};
    ach_for_ = disc_id;
    ach_live_ = live;
    ach_loaded_at_ = time_;
    ach_focus_ = std::clamp(ach_focus_, 0, std::max(0, int(ach_.list.size()) - 1));
}

Texture *App::badge_tex(const std::string &url)
{
    const std::string name = badge_file(url);
    if (name.empty())
        return nullptr;
    const std::string path = data_dir_ + "/achievements/badges/" + name;
    auto it = ach_tex_.find(path);
    if (it != ach_tex_.end() && it->second)
        return it->second;
    struct stat st{};
    if (stat(path.c_str(), &st) != 0 || st.st_size <= 0)
        return nullptr; /* not downloaded yet */
    bool pending = false;
    Texture *t = g_->texture_file_async(path, &pending, 256);
    if (t || !pending)
        ach_tex_[path] = t;
    return t;
}

void App::free_badges()
{
    for (auto &kv : ach_tex_)
        if (kv.second)
            g_->free_texture(kv.second);
    ach_tex_.clear();
}

bool App::achievements_nav(bool up, bool down)
{
    const int n = int(ach_.list.size());
    if (n == 0)
        return false;
    const int before = ach_focus_;
    if (up)
        ach_focus_ = std::max(0, ach_focus_ - 1);
    if (down)
        ach_focus_ = std::min(n - 1, ach_focus_ + 1);
    if (pressed(BtnL2))
        ach_focus_ = std::max(0, ach_focus_ - 6);
    if (pressed(BtnR2))
        ach_focus_ = std::min(n - 1, ach_focus_ + 6);
    return ach_focus_ != before;
}

/* ---- drawing ----------------------------------------------------------------------------- */

void App::draw_badge(const std::string &url, bool unlocked, float x, float y, float size)
{
    Gfx &g = *g_;
    Texture *t = badge_tex(url);
    if (t)
        g.image(t, x, y, size, size, unlocked ? kWhite : rgba(0xFFFFFF, 0.32f), size * 0.12f);
    else
        g.panel(x, y, size, size, rgba(0x07102E, 0.7f), 1, size * 0.12f, rgba(0x3D5AB0, 0.8f), 1.4f);
    if (!unlocked)
    {
        /* A small lock, drawn: a body and its shackle. */
        const float s = std::min(size * 0.34f, 34.0f), lx = x + size - s * 0.78f, ly = y + size - s * 0.62f;
        g.panel(lx - s * 0.42f, ly - s * 0.08f, s * 0.84f, s * 0.62f, rgba(0x0B1440, 0.95f), 1, s * 0.12f,
                rgba(0xC9D6FF, 0.95f), 1.6f);
        g.panel(lx - s * 0.26f, ly - s * 0.44f, s * 0.52f, s * 0.48f, kClear, 1, s * 0.24f,
                rgba(0xC9D6FF, 0.95f), 2.0f);
    }
}

void App::draw_achievement_list(float x, float y, float w, float h)
{
    Gfx &g = *g_;
    const AchievementSet &s = ach_;
    /* The set: its badge, how far along, a bar. */
    const float bs = 64;
    draw_badge(s.badge_url, true, x, y, bs);
    g.text_mid(Font::Bold, ts(27), x + bs + 20, y + 18, kWhite, Align::Left,
               trf("{done} of {total} unlocked", {{"done", std::to_string(s.unlocked)}, {"total", std::to_string(s.total)}}));
    g.text_mid(Font::SemiBold, ts(21), x + bs + 20, y + 48, kLavender, Align::Left,
               trf("{done} of {total} points", {{"done", std::to_string(s.points)}, {"total", std::to_string(s.points_total)}}));
    const float bar_x = x + bs + 20, bar_w = w - bs - 20, bar_y = y + 70;
    g.panel(bar_x, bar_y, bar_w, 8, rgba(0x07102E, 0.8f), 1, 4);
    if (s.total > 0)
        g.panel(bar_x, bar_y, std::max(8.0f, bar_w * float(s.unlocked) / float(s.total)), 8, kGold, 1, 4);

    /* The list, scrolled to keep the focus in view. */
    const float list_y = y + 100, row_h = 88;
    const int n = int(s.list.size());
    const int fit_rows = std::max(1, int((h - (list_y - y)) / row_h));
    const float target = float(std::clamp(ach_focus_ - fit_rows / 2, 0, std::max(0, n - fit_rows)));
    ach_scroll_ = target;
    const int first = std::max(0, int(std::floor(ach_scroll_)));
    for (int i = first; i < n && i < first + fit_rows + 1; ++i)
    {
        const float ry = list_y + (float(i) - ach_scroll_) * row_h;
        if (ry < list_y - 2 || ry + row_h > y + h + 2)
            continue;
        const Achievement &a = s.list[std::size_t(i)];
        const bool on = i == ach_focus_;
        if (on)
            g.panel(x - 12, ry + 2, w + 24, row_h - 4, rgba(0x1D45B8, 0.9f), 0.7f, kR, kIcy, 2.2f, 8, 0.18f);
        draw_badge(a.badge_url, a.unlocked, x, ry + 10, 66);
        const float tx = x + 86, tw = w - 86 - 110;
        g.text_mid(Font::Bold, ts(24), tx, ry + 30, a.unlocked ? kWhite : (on ? kWhite : kSoft), Align::Left,
                   fit(g, Font::Bold, ts(24), a.title, tw));
        g.text_mid(Font::Regular, ts(20), tx, ry + 60, a.unlocked ? kSoft : with_alpha(kLavender, 0.85f), Align::Left,
                   fit(g, Font::Regular, ts(20), a.description, tw));
        const bool light = card_pal().light; /* (gold on white can't be read) */
        in_true_color([&] {
            g.text_mid(Font::Bold, ts(24), x + w - 6, ry + 30, with_alpha(light ? rgba(0x8A5E00) : kGold, a.unlocked ? 1.0f : light ? 0.75f : 0.55f), Align::Right,
                       std::to_string(a.points));
        });
        const std::string side = a.unlocked ? unlock_date(a.unlock_time) : a.progress;
        if (!side.empty())
            g.text_mid(Font::SemiBold, ts(18), x + w - 6, ry + 60, a.unlocked ? kCyan : kLavender, Align::Right, side);
    }
    if (n == 0)
        g.text_mid(Font::Regular, ts(24), x, list_y + 40, kLavender, Align::Left, tr("No achievements to show yet."));
}

void App::draw_achievement_card(float x, float y, float w, float h)
{
    Gfx &g = *g_;
    if (ach_.list.empty())
        return;
    const Achievement &a = ach_.list[std::size_t(std::clamp(ach_focus_, 0, int(ach_.list.size()) - 1))];
    /* As tall as what it holds, centred where it was given room. */
    const auto title = wrap(g, Font::Bold, ts(36), a.title, w - 96, 2);
    const auto desc = wrap(g, Font::Regular, ts(26), a.description, w - 110, 4);
    const float bs = 200;
    const float content = 56 + bs + 58 + float(title.size()) * 46 + 6 + float(desc.size()) * 36 + 22 + 48 + 40 +
                          (a.rarity > 0.0f ? 34.0f : 0.0f) + (a.type == 1 && !a.unlocked ? 34.0f : 0.0f) + 30;
    const float ch = std::min(h, std::max(520.0f, content));
    y += (h - ch) * 0.5f;
    h = ch;
    Glass face;
    face.tint = rgba(0x13308A, 0.86f);
    face.rim = a.unlocked ? kGold : rgba(0x8BD9FF);
    face.radius = kR;
    face.rim_w = 2.2f;
    face.glow = a.unlocked ? 14 : 8;
    face.phase = 0.3f;
    glass_block(g, x + w * 0.5f, y + h * 0.5f, w, h, 18, 0, 0, 30, face);
    draw_badge(a.badge_url, a.unlocked, x + (w - bs) * 0.5f, y + 56, bs);
    float ly = y + 56 + bs + 58;
    for (const std::string &l : title)
    {
        g.text_mid(Font::Bold, ts(36), x + w * 0.5f, ly, kWhite, Align::Center, l);
        ly += 46;
    }
    ly += 6;
    for (const std::string &l : desc)
    {
        g.text_mid(Font::Regular, ts(26), x + w * 0.5f, ly, kSoft, Align::Center, l);
        ly += 36;
    }
    ly += 22;
    const bool light = card_pal().light;
    in_true_color([&] {
        g.text_mid(Font::Bold, ts(30), x + w * 0.5f, ly, light ? rgba(0x8A5E00) : kGold, Align::Center,
                   plural((long long)a.points, "1 point", "{n} points"));
    });
    ly += 48;
    std::string state = a.unlocked ? trf("Unlocked {date}", {{"date", unlock_date(a.unlock_time)}})
                                   : a.progress.empty() ? tr("Locked")
                                                        : trf("Locked \xE2\x80\xA2 {progress}", {{"progress", a.progress}});
    g.text_mid(Font::SemiBold, ts(26), x + w * 0.5f, ly, a.unlocked ? kCyan : kLavender, Align::Center, state);
    ly += 40;
    if (a.rarity > 0.0f)
    {
        char pct[16];
        std::snprintf(pct, sizeof pct, "%.1f", double(a.rarity));
        g.text_mid(Font::Regular, ts(22), x + w * 0.5f, ly, kLavender, Align::Center,
                   trf("{pct}% of players have it", {{"pct", pct}}));
        ly += 34;
    }
    if (a.type == 1 && !a.unlocked)
        g.text_mid(Font::SemiBold, ts(22), x + w * 0.5f, ly, rgba(0xFFC266), Align::Center,
                   tr("Missable: it can be missed for good in a playthrough."));
}

/* ---- the library's page ------------------------------------------------------------------ */

const AchievementSet &App::details_achievements(const Game &game)
{
    if (details_ach_for_ != game.id)
    {
        details_ach_for_ = game.id;
        details_ach_at_ = time_;
        details_ach_ = ach_source_ && !game.id.empty() ? ach_source_(game.id, false) : AchievementSet{};
    }
    return details_ach_;
}

bool App::can_have_achievements(const Game &game) const
{
    return ach_source_ && ra_state_ && !game.id.empty() && game.kind.empty() && !game.boot_menu;
}

/* Its list asked of RetroAchievements, by the names it goes by. */
int App::want_achievements(const Game &game)
{
    if (!can_have_achievements(game))
        return racat::NoSet;
    racat::Game g;
    g.id = game.id;
    g.wii = game.platform == "Wii";
    g.titles = {game.db_title, game.title, game.file.substr(0, game.file.rfind('.'))};
    return racat::want(g);
}

/* Each frame in the menus: the lists that came, and the one for the game being looked at. */
void App::poll_achievements()
{
    if (!ach_source_ || !lib_)
        return;
    for (std::string id; racat::take_changed(id);)
    {
        if (id == details_ach_for_)
        {
            details_ach_ = ach_source_(id, false);
            racat::want_badges(id, 16);
        }
        if (screen_ == Screen::Achievements && !ach_all_ && id == ach_for_ && !ach_live_)
        {
            /* The badge in focus stays in focus. */
            const unsigned on = ach_view_.empty() ? 0 : ach_.list[std::size_t(ach_view_[std::size_t(ach_at_)])].id;
            const bool first = !ach_.valid();
            load_achievements(id, false);
            if (first && ach_.valid())
                ach_came_at_ = ach_tiles_at_ = time_;
            ach_make_view();
            for (int i = 0; on && i < int(ach_view_.size()); ++i)
                if (ach_.list[std::size_t(ach_view_[std::size_t(i)])].id == on)
                    ach_at_ = i;
            racat::want_badges(id, 1000);
        }
    }
    if (screen_ == Screen::Achievements)
    {
        if (ach_all_)
        {
            std::vector<racat::Summary> all;
            const int now = racat::library(all);
            if (now != ach_library_)
                read_achievement_games(); /* (reads ach_library_ anew) */
        }
        else if (!ach_live_)
            ach_state_ = racat::state(ach_for_);
        return;
    }
    /* A game's page, once it's stayed on (not each one gone past with L2 and R2). */
    if (screen_ == Screen::Details && lib_->shown() > 0 && time_ - details_ach_at_ > 0.6 && time_ >= details_ach_at_)
    {
        const Game &game = lib_->games()[std::size_t(std::clamp(selected_, 0, lib_->shown() - 1))];
        if (game.id == details_ach_for_ && racat::state(game.id) == racat::Unknown && ra_state_ && ra_state_().signed_in)
        {
            want_achievements(game);
            racat::want_badges(game.id, 16);
        }
    }
}

bool App::ach_hidden(const Achievement &a) const
{
    return a.unlocked && settings_ && settings_->ra_hide_unlocked;
}

/* What the grid shows: the filter's, in the order chosen. */
void App::ach_make_view()
{
    ach_view_.clear();
    for (int i = 0; i < int(ach_.list.size()); ++i)
    {
        const Achievement &a = ach_.list[std::size_t(i)];
        if ((ach_filter_ == 0 && !ach_hidden(a)) || (ach_filter_ == 1 && a.unlocked) || (ach_filter_ == 2 && !a.unlocked) ||
            (ach_filter_ == 3 && a.type == 1 && !ach_hidden(a)))
            ach_view_.push_back(i);
    }
    if (ach_order_ != 0) /* (0: as the list comes, the latest unlocked first) */
        std::stable_sort(ach_view_.begin(), ach_view_.end(), [&](int l, int r) {
            const Achievement &a = ach_.list[std::size_t(l)], &b = ach_.list[std::size_t(r)];
            if (ach_order_ == 2)
                return a.points > b.points;
            const float ra = a.rarity > 0 ? a.rarity : 1000.0f, rb = b.rarity > 0 ? b.rarity : 1000.0f;
            return ra < rb;
        });
    ach_at_ = std::clamp(ach_at_, 0, std::max(0, int(ach_view_.size()) - 1));
}

int App::ach_count(int filter) const
{
    int n = 0;
    for (const Achievement &a : ach_.list)
        n += (filter == 0 && !ach_hidden(a)) || (filter == 1 && a.unlocked) || (filter == 2 && !a.unlocked) ||
             (filter == 3 && a.type == 1 && !ach_hidden(a));
    return n;
}

void App::open_achievements(const Game &game)
{
    ach_focus_ = 0;
    ach_scroll_ = 0;
    load_achievements(game.id, false);
    if (!ach_.valid() && !can_have_achievements(game))
        return;
    ach_title_ = game.db_title.empty() ? game.title : game.db_title;
    ach_state_ = want_achievements(game);
    if (ach_state_ == racat::Failed && !ach_.valid())
    {
        racat::account_changed(); /* asked for again: the console may be online now */
        ach_state_ = want_achievements(game);
    }
    racat::want_badges(game.id, 1000);
    ach_all_ = ach_from_all_ = false;
    ach_filter_ = ach_at_ = 0;
    ach_row_ = 0;
    ach_make_view();
    ach_back_ = screen_;
    open_screen(Screen::Achievements);
    screen_anim_ = 0; /* (it has a way in of its own: ach_tick) */
    ach_tiles_at_ = time_ + 0.10;
    ach_came_at_ = -10;
    sfx(Sound::DetailsFlip);
}

/* Every set kept from the games played here (<data>/achievements), the one unlocked in last first. */
void App::read_achievement_games()
{
    ach_games_.clear();
    ach_latest_.clear();
    acct_.latest.clear();
    acct_.latest_game.clear();
    acct_.unlocked = acct_.games = 0;
    std::vector<std::string> ids;
    if (DIR *d = opendir((data_dir_ + "/achievements").c_str()))
    {
        while (const dirent *e = readdir(d))
        {
            const std::string name = e->d_name;
            if (name.size() > 4 && name.compare(name.size() - 4, 4, ".txt") == 0)
                ids.push_back(name.substr(0, name.size() - 4));
        }
        closedir(d);
    }
    std::vector<unsigned> seen; /* (one game's two discs share a set: once) */
    for (const std::string &id : ids)
    {
        const AchievementSet s = ach_source_ ? ach_source_(id, false) : AchievementSet{};
        if (!s.valid() || std::find(seen.begin(), seen.end(), s.game_id) != seen.end())
            continue;
        seen.push_back(s.game_id);
        AchGame g;
        g.id = id;
        g.kept = true;
        g.title = s.title;
        g.badge_url = s.badge_url;
        g.unlocked = s.unlocked;
        g.total = s.total;
        g.points = s.points;
        g.points_total = s.points_total;
        for (const Achievement &a : s.list)
            if (a.unlocked)
            {
                g.latest = std::max(g.latest, a.unlock_time);
                ach_latest_.push_back({a, s.title});
            }
        acct_.unlocked += s.unlocked;
        ach_games_.push_back(g);
    }
    acct_.games = int(ach_games_.size());
    /* The rest of the library's games that have a set. */
    std::vector<racat::Summary> all;
    ach_library_ = racat::library(all);
    std::vector<std::string> pictures;
    for (const racat::Summary &s : all)
    {
        pictures.push_back(s.badge_url);
        if (std::any_of(ach_games_.begin(), ach_games_.end(),
                        [&](const AchGame &g) { return g.id == s.disc_id || (!g.kept && g.badge_url == s.badge_url && g.title == s.title); }))
            continue;
        AchGame g;
        g.id = s.disc_id;
        g.title = s.title;
        g.badge_url = s.badge_url;
        g.unlocked = s.unlocked;
        g.total = s.total;
        g.points_total = s.points_total;
        ach_games_.push_back(g);
    }
    racat::want_pictures(pictures);
    std::stable_sort(ach_games_.begin(), ach_games_.end(), [](const AchGame &a, const AchGame &b) {
        const bool x = a.unlocked > 0, y = b.unlocked > 0;
        return a.latest != b.latest ? a.latest > b.latest : x != y ? x : a.title < b.title;
    });
    std::stable_sort(ach_latest_.begin(), ach_latest_.end(),
                     [](const auto &a, const auto &b) { return a.first.unlock_time > b.first.unlock_time; });
    if (ach_latest_.size() > 6)
        ach_latest_.resize(6);
    for (std::size_t i = 0; i < ach_latest_.size() && i < 3; ++i)
    {
        acct_.latest.push_back(ach_latest_[i].first);
        acct_.latest_game.push_back(ach_latest_[i].second);
    }
}

void App::open_all_achievements()
{
    std::vector<racat::Game> games;
    for (const Game &game : lib_->games())
        if (can_have_achievements(game) && std::none_of(games.begin(), games.end(), [&](const racat::Game &g) { return g.id == game.id; }))
            games.push_back({game.id, {game.db_title, game.title, game.file.substr(0, game.file.rfind('.'))}, game.platform == "Wii"});
    if (!games.empty())
        racat::want_library(games);
    if (ra_avatar_)
        ra_avatar_();
    read_achievement_games();
    ach_all_ = true;
    ach_from_all_ = false;
    ach_game_at_ = 0;
    ach_game_row_ = 0;
    ach_back_ = screen_ == Screen::Achievements ? ach_back_ : screen_;
    open_screen(Screen::Achievements);
    screen_anim_ = 0; /* (it has a way in of its own: ach_tick) */
    ach_tiles_at_ = time_ + 0.10;
    ach_came_at_ = -10;
    sfx(Sound::DetailsFlip);
}

namespace
{
constexpr int kAchCols = 8, kAchRows = 4;     /* a set's badges */
constexpr int kAchGameCols = 2, kAchGameRows = 5; /* every game's */
const char *const kAchFilters[4] = {"All", "Unlocked", "Locked", "Missable"};
const char *const kAchOrders[3] = {"Latest First", "Rarest First", "Most Points First"};

/* Around a grid of n: true when it moved. */
bool grid_move(int &at, int n, int cols, bool up, bool down, bool left, bool right, int page)
{
    const int was = at;
    if (left && at % cols > 0)
        --at;
    if (right && at % cols < cols - 1 && at + 1 < n)
        ++at;
    if (up && at >= cols)
        at -= cols;
    if (down)
    {
        if (at + cols < n)
            at += cols;
        else if (at / cols < (n - 1) / cols)
            at = n - 1; /* (the last row is shorter) */
    }
    if (page)
    {
        const int next = at + page * cols;
        at = next < 0 ? at % cols : next >= n ? n - 1 : next;
    }
    at = std::clamp(at, 0, std::max(0, n - 1));
    return at != was;
}
} // namespace

App::Action App::update_achievements_screen(bool up, bool down, bool left, bool right)
{
    const int page = pressed(BtnR2) ? 1 : pressed(BtnL2) ? -1 : 0;
    if (ach_all_)
    {
        const int n = int(ach_games_.size());
        if (ra_state_ && !ra_state_().signed_in)
        {
            /* Signed out from here. */
            ach_close();
            return Action::None;
        }
        if (grid_move(ach_game_at_, n, kAchGameCols, up, down, left, right, page * kAchGameRows))
            sfx(Sound::MenuScroll);
        if (pressed(BtnCross) && n > 0)
        {
            ach_focus_ = 0;
            ach_scroll_ = 0;
            const AchGame &to = ach_games_[std::size_t(ach_game_at_)];
            load_achievements(to.id, false);
            ach_title_ = to.title;
            ach_state_ = racat::Unknown;
            for (const Game &game : lib_->games())
                if (game.id == to.id)
                {
                    ach_state_ = want_achievements(game);
                    break;
                }
            racat::want_badges(to.id, 1000);
            if (ach_.valid() || ach_state_ != racat::Unknown)
            {
                ach_all_ = false;
                ach_from_all_ = true;
                ach_tiles_at_ = time_;
                ach_came_at_ = -10;
                ach_filter_ = ach_at_ = 0;
                ach_row_ = 0;
                ach_make_view();
                sfx(Sound::DetailsFlip);
            }
            return Action::None;
        }
        if (pressed(BtnTriangle))
            open_account(); /* (signing out is there) */
        if (pressed(BtnCircle))
        {
            ach_close();
            sfx(Sound::DetailsFlip);
        }
        return Action::None;
    }
    if (!ach_.valid() && pressed(BtnCross))
    {
        if (ach_state_ == racat::SignedOut)
            open_account();
        else if (ach_state_ == racat::Failed)
            for (const Game &game : lib_->games())
                if (game.id == ach_for_)
                {
                    racat::account_changed(); /* again */
                    ach_state_ = want_achievements(game);
                    sfx(Sound::MenuScroll);
                    break;
                }
        return Action::None;
    }
    if (!ach_.valid() && ach_state_ == racat::SignedOut && ra_state_ && ra_state_().signed_in)
        for (const Game &game : lib_->games()) /* signed in since */
            if (game.id == ach_for_)
            {
                ach_state_ = want_achievements(game);
                break;
            }
    if (pressed(BtnSquare) && ach_.valid() && ach_.unlocked > 0)
    {
        /* The ones already unlocked, hidden or not: kept for every game. */
        settings_->ra_hide_unlocked = !settings_->ra_hide_unlocked;
        settings_->save(settings_path_);
        if (settings_->ra_hide_unlocked && ach_filter_ == 1)
            ach_filter_ = 0;
        ach_tiles_at_ = time_ - 0.05;
        ach_at_ = 0;
        ach_row_ = 0;
        ach_make_view();
        sfx(Sound::MovingTab);
        return Action::None;
    }
    if (grid_move(ach_at_, int(ach_view_.size()), kAchCols, up, down, left, right, page * kAchRows))
    {
        ach_moved_ = time_;
        sfx(Sound::MenuScroll);
    }
    if (pressed(BtnL1) || pressed(BtnR1))
    {
        /* Another filter: the ones with something in them. */
        const int step = pressed(BtnR1) ? 1 : 3;
        int next = ach_filter_;
        do
            next = (next + step) % 4;
        while (next != ach_filter_ && ach_count(next) == 0);
        if (next != ach_filter_)
        {
            ach_filter_ = next;
            ach_tiles_at_ = time_ - 0.05;
            ach_at_ = 0;
            ach_row_ = 0;
            ach_make_view();
            sfx(Sound::MovingTab);
        }
    }
    if (pressed(BtnTriangle) && ach_.valid())
    {
        ach_order_ = (ach_order_ + 1) % 3;
        ach_tiles_at_ = time_ - 0.05;
        ach_at_ = 0;
        ach_row_ = 0;
        ach_make_view();
        sfx(Sound::MovingTab);
    }
    if (pressed(BtnCircle))
    {
        if (ach_from_all_)
        {
            ach_all_ = true; /* back to every game's */
            ach_from_all_ = false;
            sfx(Sound::DetailsFlip);
            return Action::None;
        }
        ach_close();
        sfx(Sound::DetailsFlip);
    }
    return Action::None;
}

/* A badge on a card: its picture, dimmed with a lock until it's unlocked. */
void App::draw_ach_badge(const Achievement &a, float x, float y, float size, const CardPal &p)
{
    Gfx &g = *g_;
    const float r = size * 0.16f;
    const std::string &url = a.unlocked || a.badge_locked_url.empty() ? a.badge_url : a.badge_locked_url;
    Texture *t = badge_tex(url);
    if (!t && !a.unlocked)
        t = badge_tex(a.badge_url);
    if (t)
        g.image(t, x, y, size, size, a.unlocked ? kWhite : rgba(0xFFFFFF, p.light ? 0.42f : 0.34f), r);
    else
        g.panel(x, y, size, size, with_alpha(p.tile, p.tile.a * 2.0f), 1, r, p.edge, 1.2f);
    if (a.unlocked)
        return;
    const float s = std::clamp(size * 0.30f, 22.0f, 46.0f), cx = x + size - s * 0.62f, cy = y + size - s * 0.62f;
    g.panel(cx - s * 0.5f, cy - s * 0.5f, s, s, p.card, 1, s * 0.5f, p.edge, 1.2f);
    g.panel(cx - s * 0.13f, cy - s * 0.27f, s * 0.26f, s * 0.32f, kClear, 1, s * 0.13f, p.body, std::max(1.6f, s * 0.06f));
    g.panel(cx - s * 0.21f, cy - s * 0.06f, s * 0.42f, s * 0.31f, p.body, 1, s * 0.07f);
}

/* ---- the page's look, and its way in -------------------------------------------------------- */

namespace
{
constexpr float kAchTravel = 900; /* what goes up, and what comes in under it, go this far */

float ramp(float a, float b, float v)
{
    const float t = std::clamp((v - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
} // namespace

App::AchLook App::ach_look() const
{
    AchLook l;
    CardPal &p = l.p;
    p.ok = rgba(0x4ADE80);
    p.warn = rgba(0xFFB347);
    l.gold = kGold;
    if (glass())
    {
        /* On the room, as the game's page is. */
        const bool light = g_->toned();
        l.kind = 0;
        l.x = 64, l.y = 134, l.right = 1856, l.bottom = 960;
        p.card = rgba(0x12161E);
        p.edge = rgba(0xFFFFFF, 0.16f);
        p.title = rgba(0xFFFFFF);
        p.body = rgba(0xFFFFFF, 0.74f);
        p.tile = rgba(0xFFFFFF, 0.07f);
        p.light = light;
        l.track = rgba(0xFFFFFF, 0.16f);
        l.bar = rgba(0x35D2FF);
    }
    else if (revolution())
    {
        l.kind = 2;
        l.x = 158, l.y = 158, l.right = 1762, l.bottom = 932;
        p.card = rev::kTile;
        p.edge = rev::kRim;
        p.title = rev::kInk;
        p.body = rev::kInkSoft;
        p.tile = rgba(0xEEF1F5);
        p.ok = rgba(0x1E9E5A);
        p.warn = rgba(0xC77A12);
        p.light = true;
        l.track = rev::kLine;
        l.bar = rev::kBlue;
        l.gold = rgba(0xD9920A);
    }
    else
    {
        l.kind = starcube() ? 3 : 1;
        l.x = 128, l.right = 1792;
        l.y = starcube() ? 164 : 182, l.bottom = starcube() ? 910 : 910;
        p.card = starcube() ? rgba(0x17124A) : rgba(0x0F1B52);
        p.edge = starcube() ? rgba(0x5560D8, 0.7f) : rgba(0x3D5AB0, 0.8f);
        p.title = kWhite;
        p.body = kSoft;
        p.tile = rgba(0xFFFFFF, 0.05f);
        l.track = rgba(0x07102E, 0.8f);
        l.bar = kCyan;
    }
    return l;
}

/* A panel of the page, as the look's own are. */
void App::ach_card(const AchLook &l, float x, float y, float w, float h)
{
    Gfx &g = *g_;
    if (l.kind == 0)
        glass_pill(x, y, w, h, 28, 0.8f, false);
    else if (l.kind == 2)
        g.panel(x, y, w, h, l.p.tile, 1, rev::kTileR, rev::kLine, 2);
    else if (l.kind == 3)
        g.panel(x, y, w, h, rgba(0x101860, 0.55f), 0.65f, kR, rgba(0x5560D8, 0.7f), 1.4f, 0, 0.25f);
    else
        g.panel(x, y, w, h, rgba(0x0E1C55, 0.55f), 0.8f, kR, rgba(0x3D5AB0, 0.8f), 1.4f);
}

/* A button's worth of words, chosen or not. */
void App::ach_chip(const AchLook &l, float x, float y, float w, float h, const std::string &label, bool on, float size)
{
    Gfx &g = *g_;
    const bool toned = g.toned();
    Color c = l.p.title;
    if (l.kind == 0)
    {
        if (on && l.p.light)
            in_true_color([&] { g.panel(x, y, w, h, l.bar, 1, h * 0.5f); }); /* (white on white says nothing) */
        else
            glass_pill(x, y, w, h, h * 0.5f, 1, on);
        if (on)
        {
            g.set_tone(false);
            c = rgba(0x0B1220);
        }
    }
    else if (l.kind == 2)
    {
        g.panel(x, y, w, h, rev::kTile, 0.94f, h * 0.5f, on ? rev::kBlue : rev::kBlueSoft, on ? 4.0f : 2.0f);
        c = on ? rgba(0x1E8CC4) : rev::kInk;
    }
    else if (l.kind == 3)
        g.panel(x, y, w, h, on ? rgba(0x3A3FE8, 0.85f) : rgba(0x101860, 0.55f), 0.65f, kR, on ? rgba(0xC8F2FF) : rgba(0x5560D8, 0.7f),
                on ? 2.2f : 1.4f, 0, 0.25f);
    else
        g.panel(x, y, w, h, on ? rgba(0x153A9E, 0.9f) : rgba(0x0E1C55, 0.55f), 0.8f, kR, on ? kIcy : rgba(0x3D5AB0, 0.8f),
                on ? 2.6f : 1.4f);
    g.text_mid(on ? Font::ExtraBold : Font::Bold, ts(size), x + w * 0.5f, y + h * 0.5f, c, Align::Center,
               fit(g, on ? Font::ExtraBold : Font::Bold, ts(size), label, w - 12));
    g.set_tone(toned);
}

/* Round what's in focus. */
void App::ach_ring(const AchLook &l, float x, float y, float w, float h, float r)
{
    Gfx &g = *g_;
    if (l.kind == 0)
        in_true_color([&] { g.panel(x, y, w, h, rgba(0x35D2FF, 0.18f), 1, r, rgba(0x35D2FF), 4.0f); });
    else if (l.kind == 2)
        g.panel(x, y, w, h, rgba(0xEAF7FD), 1, r, rev::kBlue, 4.0f);
    else
        g.panel(x, y, w, h, l.kind == 3 ? rgba(0x3A3FE8, 0.7f) : rgba(0x1D45B8, 0.7f), 0.8f, r, l.kind == 3 ? rgba(0xC8F2FF) : kIcy, 3.0f);
}

void App::ach_bar(const AchLook &l, float x, float y, float w, float h, float done, bool gold)
{
    Gfx &g = *g_;
    g.panel(x, y, w, h, l.track, 1, h * 0.5f);
    if (done <= 0)
        return;
    const float bw = std::max(h, w * std::min(1.0f, done));
    if (l.kind == 0)
        in_true_color([&] { g.panel(x, y, bw, h, gold ? (l.p.light ? rgba(0xB7791F) : kGold) : l.bar, 1, h * 0.5f); });
    else
        g.panel(x, y, bw, h, gold ? l.gold : l.bar, 1, h * 0.5f);
}

/* Each frame: the page on its way in or out. One motion either way, that turns round where it is. */
void App::ach_tick(double dt)
{
    const bool in = screen_ == Screen::Achievements;
    if (!in && screen_ != ach_back_)
        ach_k_ = ach_v_ = 0; /* gone somewhere else */
    const float to = in ? 1.0f : 0.0f;
    if (settings_->reduced_motion)
        ach_k_ = to, ach_v_ = 0;
    else
    {
        const float w = 10.0f;
        float left = std::min(float(dt), 0.05f);
        while (left > 0)
        {
            const float step = std::min(left, 1.0f / 240.0f);
            ach_v_ += (w * w * (to - ach_k_) - 2.0f * w * ach_v_) * step;
            ach_k_ += ach_v_ * step;
            left -= step;
        }
        if (std::fabs(to - ach_k_) < 0.0006f && std::fabs(ach_v_) < 0.02f)
            ach_k_ = to, ach_v_ = 0;
    }
    if (!in && ach_k_ <= 0 && ach_free_)
    {
        ach_free_ = false;
        free_badges();
    }
}

void App::ach_close()
{
    ach_free_ = true;
    open_screen(ach_back_);
    screen_anim_ = 0;
}

void App::ach_behind(bool on)
{
    if (on && ach_k_ > 0)
        g_->set_scroll(-kAchTravel * ach_k_, 1.0f - ramp(0.12f, 0.72f, ach_k_));
    else
        g_->set_scroll();
}

/* The page itself, in the look's frame, coming up into place. Drawn by each look over its own page. */
void App::draw_ach_page()
{
    if (!ach_page())
        return;
    Gfx &g = *g_;
    const AchLook l = ach_look();
    const bool toned = g.toned();
    g.set_layer();
    g.set_scroll(kAchTravel * (1.0f - ach_k_), ramp(0.12f, 0.6f, ach_k_));
    if (l.kind == 2)
    {
        g.set_tone(false);
        g.blob(960, 978, 1580, 60, rgba(0x1A2230, 0.10f));
        g.panel(118, 122, 1684, 848, rev::kTile, 0.97f, 34, rev::kRim, 3.0f, 0, 0.25f);
    }
    else if (l.kind == 3)
        draw_sc_page(90, 132, 1740, 808);
    else if (l.kind == 1)
        g.panel(90, 150, 1740, 790, rgba(0x0F1F63, 0.62f), 0.75f, kR, rgba(0x4C6FD8, 0.9f), 1.8f, 0, 0.12f);
    if (ach_all_)
        draw_ach_games(l);
    else if (ach_.valid())
    {
        /* (the words that said it was on its way go as it comes) */
        const float gone = float(time_ - ach_came_at_) / 0.18f;
        if (gone >= 0 && gone < 1 && !settings_->reduced_motion)
            draw_ach_wait(l, 1.0f - gone);
        draw_ach_set(l);
    }
    else
        draw_ach_wait(l, 1);
    g.set_layer();
    g.set_scroll();
    g.set_tone(toned);
}

void App::draw_ach_prompts()
{
    if (!ach_page())
        return;
    Gfx &g = *g_;
    const float a = ramp(0.7f, 0.98f, ach_k_);
    if (a <= 0.01f || acct_.open || dialog_.open)
        return;
    g.set_layer();
    g.set_scroll(0, a);
    drawing_dialog_ = true;
    if (ach_all_)
        draw_prompts({{Glyph::DPad, "Browse"}, {Glyph::Cross, "Open"}}, {{Glyph::Triangle, "Account"}, {Glyph::Circle, "Back"}},
                     ach_library_ == racat::Loading ? tr("Looking up your library\xE2\x80\xA6") : "");
    else if (!ach_.valid())
    {
        std::vector<std::pair<Glyph, std::string>> can;
        if (ach_state_ == racat::SignedOut)
            can.push_back({Glyph::Cross, title_case(tr("Sign in"))});
        else if (ach_state_ == racat::Failed)
            can.push_back({Glyph::Cross, "Try Again"});
        draw_prompts(can, {{Glyph::Circle, "Back"}}, "");
    }
    else
    {
        std::vector<std::pair<Glyph, std::string>> can = {{Glyph::Circle, "Back"}};
        if (ach_.unlocked > 0)
            can.insert(can.begin(), {Glyph::Square, settings_->ra_hide_unlocked ? "Show Unlocked" : "Hide Unlocked"});
        draw_prompts({{Glyph::DPad, "Browse"}, {Glyph::Triangle, kAchOrders[(ach_order_ + 1) % 3]}}, can,
                     ach_state_ == racat::Ready || ach_state_ == racat::Loading ? "" : tr("As of the last time you played it"));
    }
    drawing_dialog_ = false;
    g.set_scroll();
}

/* Along the top: the game (its case, box or disc flies here from its page; else the set's badge), and how far along. */
void App::draw_ach_head(const AchLook &l, const std::string &title, const AchievementSet *s)
{
    Gfx &g = *g_;
    const CardPal &p = l.p;
    const float bar_w = s ? 440.0f : 0.0f, tx = l.x + 112;
    /* (beside a case on its way there, the words wait until it's nearly in place) */
    const bool flying = ach_from_details() && l.kind != 2;
    if (flying)
        g.set_scroll(kAchTravel * (1.0f - ach_k_), ramp(0.86f, 0.99f, ach_k_));
    struct Back
    {
        Gfx &g;
        bool on;
        float k;
        ~Back()
        {
            if (on)
                g.set_scroll(kAchTravel * (1.0f - k), ramp(0.12f, 0.6f, k));
        }
    } back{g, flying, ach_k_};
    if (ach_from_details() && l.kind == 2)
    {
        Game *game = nullptr;
        for (Game &it : lib_->games())
            if (it.id == ach_for_)
                game = &it;
        if (Texture *cover = game ? cover_of(*game) : nullptr)
            g.image(cover, l.x + 12, l.y - 1, 64, 90, kWhite, 8);
    }
    else if (!ach_from_details())
    {
        Achievement badge;
        badge.unlocked = true;
        badge.badge_url = s ? s->badge_url : std::string();
        draw_ach_badge(badge, l.x, l.y, 88, p);
    }
    g.text_mid(Font::ExtraBold, ts(42), tx, l.y + (s ? 26.0f : 44.0f), p.title, Align::Left,
               fit(g, Font::ExtraBold, ts(42), title, l.right - bar_w - 60 - tx));
    if (!s)
        return;
    g.text_mid(Font::SemiBold, ts(25), tx, l.y + 68, p.body, Align::Left,
               trf("{done} of {total} unlocked", {{"done", std::to_string(s->unlocked)}, {"total", std::to_string(s->total)}}) +
                   "  \xC2\xB7  " +
                   trf("{done} of {total} points", {{"done", std::to_string(s->points)}, {"total", std::to_string(s->points_total)}}));
    const float done = s->total > 0 ? std::clamp(float(s->unlocked) / float(s->total), 0.0f, 1.0f) : 0.0f;
    const bool all = s->total > 0 && s->unlocked >= s->total;
    g.text_mid(Font::ExtraBold, ts(42), l.right, l.y + 26, all ? l.gold : p.title, Align::Right,
               all ? tr("Completed") : std::to_string(int(done * 100.0f)) + "%");
    ach_bar(l, l.right - bar_w, l.y + 62, bar_w, 12, done, all);
}

/* The page of a game whose list isn't here: on its way, or why there's none. */
void App::draw_ach_wait(const AchLook &l, float alpha)
{
    Gfx &g = *g_;
    const CardPal &p = l.p;
    if (!ach_.valid())
        draw_ach_head(l, ach_title_, nullptr);
    const bool loading = ach_state_ == racat::Loading || ach_.valid();
    std::string head, text;
    if (loading)
        head = tr("Getting Its Achievements\xE2\x80\xA6");
    else
        switch (ach_state_)
        {
        case racat::SignedOut:
            head = tr("Sign In to See Its Achievements");
            text = tr("RetroAchievements has achievements for many GameCube and Wii games. With a free account they show here, before you ever start the game.");
            break;
        case racat::Failed:
            head = tr("Couldn't Reach RetroAchievements");
            text = tr("Check the PS5's internet connection, then try again.");
            break;
        default:
            head = tr("No Achievements Yet");
            text = tr("RetroAchievements has none for this game, or knows it by another name. Start it once, and Porpoise asks with the disc itself.");
            break;
        }
    g.set_layer(0, -24.0f * (1.0f - alpha), alpha);
    const float mid = (l.y + 112 + l.bottom) * 0.5f;
    if (loading)
        for (int i = 0; i < 3; ++i)
        {
            const float up = settings_ && settings_->reduced_motion ? 0.0f : std::max(0.0f, std::sin(float(time_) * 5.0f - float(i) * 0.8f)) * 14.0f;
            const float dx = 960 - 41 + float(i) * 32, dy = mid - 62 - up;
            if (l.kind == 0)
                in_true_color([&] { g.panel(dx, dy, 18, 18, l.bar, 1, 9); });
            else
                g.panel(dx, dy, 18, 18, l.bar, 1, 9);
        }
    const auto lines = text.empty() ? std::vector<std::string>{} : wrap(g, Font::Regular, ts(27), text, 1100, 4);
    float y = loading ? mid + 16 : mid - float(lines.size()) * 20.0f - 20.0f;
    g.text_mid(Font::ExtraBold, ts(38), 960, y, p.title, Align::Center, fit(g, Font::ExtraBold, ts(38), head, 1500));
    y += 62;
    for (const std::string &t : lines)
    {
        g.text_mid(Font::Regular, ts(27), 960, y, p.body, Align::Center, t);
        y += 40;
    }
    g.set_layer();
}

/* One game's: how far along, the badges, and the one in focus. */
void App::draw_ach_set(const AchLook &l)
{
    Gfx &g = *g_;
    const CardPal &p = l.p;
    const bool calm = settings_ && settings_->reduced_motion;
    /* When the list came while the page was open, it all comes in; else with the page. */
    const float came = calm || ach_came_at_ < 0 ? 1.0f : std::clamp(float(time_ - ach_came_at_) / 0.25f, 0.0f, 1.0f);
    draw_ach_head(l, ach_.title.empty() ? ach_title_ : ach_.title, &ach_);
    g.set_layer(0, 0, came);
    const float dw = 484, dx = l.right - dw, grid_r = dx - 62;
    /* The filters, with how many each has. */
    {
        float cx = l.x;
        const float cy = l.y + 112, ch = 48;
        g.glyph(Glyph::L1, cx + 24, cy + ch * 0.5f, 36, p.body);
        cx += 62;
        for (int f = 0; f < 4; ++f)
        {
            const int n = ach_count(f);
            if (n == 0 && f != 0)
                continue;
            const std::string label = tr(kAchFilters[f]) + "  " + std::to_string(n);
            const float w = g.measure(Font::ExtraBold, ts(22), label) + 46;
            ach_chip(l, cx, cy, w, ch, label, f == ach_filter_, 22);
            cx += w + 12;
        }
        g.glyph(Glyph::R1, cx + 26, cy + ch * 0.5f, 36, p.body);
        cx += 62;
        g.text_mid(Font::SemiBold, ts(22), grid_r, cy + ch * 0.5f, p.body, Align::Right,
                   fit(g, Font::SemiBold, ts(22), tr(kAchOrders[ach_order_]), std::max(60.0f, grid_r - cx)));
    }
    /* The badges. */
    const int n = int(ach_view_.size());
    const float top = l.y + 188, room = l.bottom - top;
    const float cell = std::min({126.0f, (room - 3 * 26.0f) / float(kAchRows), (grid_r - l.x - 7 * 24.0f) / float(kAchCols)}), pitch = std::min(cell + 38.0f, (room - cell) / float(kAchRows - 1));
    const float gap = (grid_r - l.x - kAchCols * cell) / float(kAchCols - 1);
    {
        const int rows = (n + kAchCols - 1) / kAchCols, here = ach_at_ / kAchCols;
        const float last = float(std::max(0, rows - kAchRows));
        const float to = std::clamp(float(here) - 1.0f, 0.0f, last);
        ach_row_ = calm ? to : smooth(ach_row_, to, ui_dt_, 12.0f);
        for (int i = std::max(0, int(ach_row_)) * kAchCols; i < n && float(i / kAchCols) < ach_row_ + kAchRows + 1; ++i)
        {
            const float row = float(i / kAchCols) - ach_row_;
            /* (in and out at the edges while it glides) */
            float a = std::clamp(1.0f + 3.0f * std::min(row, float(kAchRows - 1) - row), 0.0f, 1.0f), rise = 0;
            if (!calm)
            {
                /* They come in one after another, from the top left. */
                const float t = (float(time_ - ach_tiles_at_) - 0.018f * (float(i % kAchCols) + 2.2f * std::max(0.0f, row))) / 0.34f;
                const float e = ease_out(t);
                a *= e;
                rise = 34.0f * (1.0f - e);
            }
            if (a <= 0.01f)
                continue;
            const float cx = l.x + float(i % kAchCols) * (cell + gap), cy = top + row * pitch;
            const Achievement &b = ach_.list[std::size_t(ach_view_[std::size_t(i)])];
            g.set_layer(0, rise, a);
            if (i == ach_at_)
                ach_ring(l, cx - 9, cy - 9, cell + 18, cell + 18, 28);
            draw_ach_badge(b, cx, cy, cell, p);
        }
        g.set_layer(0, 0, came);
        if (rows > kAchRows)
        {
            /* where in the list */
            const float bh = pitch * float(kAchRows - 1) + cell, k = float(kAchRows) / float(rows);
            g.panel(grid_r + 28, top, 6, bh, l.track, 1, 3);
            g.panel(grid_r + 28, top + bh * (1 - k) * (last > 0 ? ach_row_ / last : 0.0f), 6, bh * k, p.body, 1, 3);
        }
    }
    /* The one in focus. */
    const float dy = l.y + 112, dh = l.bottom - dy, mid = dx + dw * 0.5f;
    ach_card(l, dx, dy, dw, dh);
    if (n == 0)
    {
        /* Everything here is unlocked, and hidden. */
        g.text_mid(Font::ExtraBold, ts(32), (l.x + grid_r) * 0.5f, top + 250, p.title, Align::Center, tr("Nothing Left to Unlock Here"));
        g.text_mid(Font::Regular, ts(25), (l.x + grid_r) * 0.5f, top + 300, p.body, Align::Center,
                   fit(g, Font::Regular, ts(25), tr("Unlocked ones are hidden. Square shows them."), grid_r - l.x));
        g.set_layer();
        return;
    }
    const Achievement &a = ach_.list[std::size_t(ach_view_[std::size_t(std::clamp(ach_at_, 0, n - 1))])];
    const bool tight = dh < 680;
    const auto title = wrap(g, Font::ExtraBold, ts(32), a.title, dw - 64, 2);
    const auto desc = wrap(g, Font::Regular, ts(24), a.description, dw - 72, tight ? 4 : 5);
    const float bs = tight ? 146 : 180, pad = tight ? 30 : 40;
    draw_ach_badge(a, mid - bs * 0.5f, dy + pad, bs, p);
    float ly = dy + pad + bs + (tight ? 38 : 46);
    for (const std::string &t : title)
    {
        g.text_mid(Font::ExtraBold, ts(32), mid, ly, p.title, Align::Center, t);
        ly += 40;
    }
    ly += 4;
    for (const std::string &t : desc)
    {
        g.text_mid(Font::Regular, ts(24), mid, ly, p.body, Align::Center, t);
        ly += 33;
    }
    /* Its points, and what kind it is. */
    {
        ly += tight ? 4 : 14;
        const std::string kind = a.type == 1   ? tr("Missable")
                                 : a.type == 2 ? tr("Progression")
                                 : a.type == 3 ? tr("Win Condition")
                                               : std::string();
        const std::string pts = plural((long long)a.points, "1 point", "{n} points");
        const float w1 = g.measure(Font::ExtraBold, ts(23), pts) + 44, w2 = kind.empty() ? 0.0f : g.measure(Font::ExtraBold, ts(23), kind) + 44;
        float cx = mid - (w1 + (w2 > 0 ? w2 + 12 : 0.0f)) * 0.5f;
        if (l.kind == 0)
            in_true_color([&] {
                g.panel(cx, ly, w1, 46, l.bar, 1, 23);
                g.text_mid(Font::ExtraBold, ts(23), cx + w1 * 0.5f, ly + 23, rgba(0x05293C), Align::Center, pts);
            });
        else
            ach_chip(l, cx, ly, w1, 46, pts, true, 23);
        cx += w1 + 12;
        if (w2 > 0)
            ach_chip(l, cx, ly, w2, 46, kind, false, 23);
    }
    /* At the foot: when, or how far; and how many players have it. */
    float fy = l.bottom - 38;
    const float fx = dx + 36, fw = dw - 72;
    if (a.rarity > 0.0f)
    {
        char pct[16];
        std::snprintf(pct, sizeof pct, "%.1f", double(a.rarity));
        ach_bar(l, fx, fy, fw, 10, a.rarity * 0.01f, a.rarity < 10.0f);
        g.text_mid(Font::SemiBold, ts(22), fx, fy - 26, a.rarity < 10.0f ? l.gold : p.body, Align::Left,
                   fit(g, Font::SemiBold, ts(22), trf("{pct}% of players have it", {{"pct", pct}}), fw));
        fy -= 60;
    }
    const std::string state = a.unlocked ? trf("Unlocked {date}", {{"date", unlock_date(a.unlock_time)}})
                              : a.progress.empty() ? tr("Locked")
                                                   : trf("Locked \xE2\x80\xA2 {progress}", {{"progress", a.progress}});
    g.text_mid(Font::Bold, ts(24), fx, fy, a.unlocked ? p.ok : p.title, Align::Left, fit(g, Font::Bold, ts(24), state, fw));
    g.set_layer();
}

/* Every game's, and what was unlocked last. */
void App::draw_ach_games(const AchLook &l)
{
    Gfx &g = *g_;
    const CardPal &p = l.p;
    const float x = l.x, right = l.right;
    const int n = int(ach_games_.size());
    int unlocked = 0, completed = 0, started = 0;
    for (const AchGame &a : ach_games_)
    {
        unlocked += a.unlocked;
        started += a.unlocked > 0;
        completed += a.total > 0 && a.unlocked >= a.total;
    }
    /* The player: picture (the name's first letter until it's here), name and points. */
    const RaState who = ra_state_ ? ra_state_() : RaState{};
    {
        const float av = 92, ax = x + 4, ay = l.y - 2;
        if (l.kind == 0)
            in_true_color([&] { g.panel(ax - 4, ay - 4, av + 8, av + 8, l.bar, 1, av * 0.5f + 4); });
        else
            g.panel(ax - 4, ay - 4, av + 8, av + 8, l.bar, 1, av * 0.5f + 4);
        draw_avatar(who, ax, ay, av, p);
        const float tx = ax + av + 30;
        g.text_mid(Font::ExtraBold, ts(42), tx, l.y + 26, p.title, Align::Left, fit(g, Font::ExtraBold, ts(42), who.user.empty() ? tr("My Achievements") : who.user, 640));
        g.text_mid(Font::SemiBold, ts(25), tx, l.y + 70, p.body, Align::Left,
                   fit(g, Font::SemiBold, ts(25), who.user.empty() ? "" : tr("My Achievements"), 640));
        /* What it comes to, in tiles. */
        const std::pair<long long, std::string> facts[4] = {{who.points, tr("Points")}, {unlocked, tr("Unlocked")}, {started, tr("Games Started")}, {completed, tr("Completed")}};
        const float fw = 196, fg = 14;
        for (int i = 0; i < 4; ++i)
        {
            const float fx = right - 4 * fw - 3 * fg + float(i) * (fw + fg);
            ach_card(l, fx, l.y - 6, fw, 100);
            g.text_mid(Font::ExtraBold, ts(35), fx + fw * 0.5f, l.y + 28, i == 3 && completed > 0 ? l.gold : p.title, Align::Center, std::to_string(facts[i].first));
            g.text_mid(Font::SemiBold, ts(20), fx + fw * 0.5f, l.y + 68, p.body, Align::Center, fit(g, Font::SemiBold, ts(20), facts[i].second, fw - 24));
        }
    }

    const float top = l.y + 124, dh = l.bottom - top, dw = 484, dx = right - dw, grid_r = dx - 62;
    const float gx = 22, w = (grid_r - x - gx) / kAchGameCols, pitch = std::min(152.0f, (dh + 18) / float(kAchGameRows)), h = pitch - 18;
    if (n == 0)
    {
        ach_card(l, x, top, right - x, dh);
        g.text_mid(Font::SemiBold, ts(28), 960, top + dh * 0.5f, p.body, Align::Center,
                   fit(g, Font::SemiBold, ts(28),
                       ach_library_ == racat::Loading ? tr("Looking up your library\xE2\x80\xA6")
                                                      : tr("Play a game with achievements, and what you unlock shows here."),
                       right - x - 80));
        return;
    }
    const bool calm = settings_ && settings_->reduced_motion;
    const int rows = (n + kAchGameCols - 1) / kAchGameCols;
    const float last = float(std::max(0, rows - kAchGameRows)), to = std::clamp(float(ach_game_at_ / kAchGameCols) - 1.0f, 0.0f, last);
    ach_game_row_ = calm ? to : smooth(ach_game_row_, to, ui_dt_, 12.0f);
    for (int i = std::max(0, int(ach_game_row_)) * kAchGameCols; i < n && float(i / kAchGameCols) < ach_game_row_ + kAchGameRows + 1; ++i)
    {
        const float row = float(i / kAchGameCols) - ach_game_row_;
        const float a = std::clamp(1.0f + 3.0f * std::min(row, float(kAchGameRows - 1) - row), 0.0f, 1.0f);
        if (a <= 0.01f)
            continue;
        const AchGame &b = ach_games_[std::size_t(i)];
        const float cx = x + float(i % kAchGameCols) * (w + gx), cy = top + row * pitch;
        const bool on = i == ach_game_at_, all = b.total > 0 && b.unlocked >= b.total;
        g.set_layer(0, 0, a);
        if (on)
            ach_ring(l, cx, cy, w, h, 24);
        else
            ach_card(l, cx, cy, w, h);
        Achievement badge;
        badge.unlocked = true;
        badge.badge_url = b.badge_url;
        const float bs = h - 38;
        draw_ach_badge(badge, cx + 19, cy + 19, bs, p);
        const float tx = cx + bs + 42, tw = cx + w - 24 - tx, my = cy + h * 0.5f;
        g.text_mid(Font::Bold, ts(26), tx, my - 28, p.title, Align::Left, fit(g, Font::Bold, ts(26), b.title, tw));
        g.text_mid(Font::SemiBold, ts(22), tx, my + 6, all ? l.gold : p.body, Align::Left,
                   fit(g, Font::SemiBold, ts(22),
                       all ? tr("Completed")
                           : trf("{done} of {total} unlocked", {{"done", std::to_string(b.unlocked)}, {"total", std::to_string(b.total)}}),
                       tw));
        ach_bar(l, tx, my + 30, tw, 9, b.total > 0 ? float(b.unlocked) / float(b.total) : 0.0f, all);
    }
    g.set_layer();
    if (rows > kAchGameRows)
    {
        const float bh = pitch * kAchGameRows - 18, k = float(kAchGameRows) / float(rows);
        g.panel(grid_r + 28, top, 6, bh, l.track, 1, 3);
        g.panel(grid_r + 28, top + bh * (1 - k) * (last > 0 ? ach_game_row_ / last : 0.0f), 6, bh * k, p.body, 1, 3);
    }

    ach_card(l, dx, top, dw, dh);
    g.text_mid(Font::Bold, ts(28), dx + 32, top + 44, p.title, Align::Left, tr("Last Unlocked"));
    const float step = std::min(104.0f, (dh - 92) / 6.0f), bs = step - 22;
    float ly = top + 82;
    for (const auto &[a, game] : ach_latest_)
    {
        draw_ach_badge(a, dx + 32, ly, bs, p);
        const float tx = dx + 32 + bs + 20, tw = dx + dw - 28 - tx;
        g.text_mid(Font::Bold, ts(24), tx, ly + bs * 0.5f - 16, p.title, Align::Left, fit(g, Font::Bold, ts(24), a.title, tw));
        g.text_mid(Font::Regular, ts(21), tx, ly + bs * 0.5f + 16, p.body, Align::Left, fit(g, Font::Regular, ts(21), game, tw));
        ly += step;
    }
    if (ach_latest_.empty())
        for (const std::string &t : wrap(g, Font::Regular, ts(24), tr("Play a game with achievements, and what you unlock shows here."), dw - 64, 4))
        {
            g.text_mid(Font::Regular, ts(24), dx + 32, ly + 14, p.body, Align::Left, t);
            ly += 34;
        }
}
} // namespace porpoise::ui
