/* Porpoise UI - a game's save states, from its Details page: the three slots
 * with what each one saw. Cross starts the game from a slot; Square deletes.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <algorithm>
#include <ctime>

#include "porpoise_pad.hpp"
#include "porpoise_states.hpp"
#include "ui_app.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
std::string when(long long t)
{
    if (t <= 0)
        return "";
    std::time_t tt = static_cast<std::time_t>(t);
    std::tm tm{};
    localtime_r(&tt, &tm);
    char buf[48];
    std::strftime(buf, sizeof buf, "%Y-%m-%d  %H:%M", &tm);
    return buf;
}
} // namespace

void App::count_states(const Game *game)
{
    details_states_ = 0;
    if (!game)
        return;
    const std::string key = Library::key_of(*game);
    for (int i = 0; i < porpoise::states::kSlots; ++i)
        if (porpoise::states::slot(key, i).exists)
            ++details_states_;
}

void App::open_states(Game *game)
{
    states_game_ = game;
    load_slots(game);
    /* Focus the newest slot. */
    states_sel_ = 0;
    long long newest = -1;
    for (int i = 0; i < porpoise::states::kSlots; ++i)
        if (menu_slot_used_[i] && menu_slot_time_[i] > newest)
        {
            newest = menu_slot_time_[i];
            states_sel_ = i;
        }
    screen_ = Screen::States;
    sfx(Sound::DetailsFlip);
}

App::Action App::update_states(bool left, bool right)
{
    if (left && states_sel_ > 0)
    {
        --states_sel_;
        sfx(Sound::MenuScroll);
    }
    if (right && states_sel_ + 1 < porpoise::states::kSlots)
    {
        ++states_sel_;
        sfx(Sound::MenuScroll);
    }
    if (pressed(BtnCircle))
    {
        menu_free_slots();
        count_states(states_game_);
        screen_ = Screen::Details;
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (!states_game_)
        return Action::None;
    const bool used = menu_slot_used_[states_sel_];
    if (pressed(BtnCross) && used)
    {
        const std::string state = porpoise::states::slot(Library::key_of(*states_game_), states_sel_).state_path;
        Game *game = states_game_;
        menu_free_slots();
        screen_ = Screen::Details;
        sfx(Sound::LaunchGame);
        return start_game(game, state);
    }
    if (pressed(BtnSquare) && used)
        open_dialog(DialogKind::DeleteState, tr("Delete this save state?"),
                    trf("Slot {n} of {game} will be deleted. Your memory card saves are not touched.",
                        {{"n", std::to_string(states_sel_ + 1)}, {"game", states_game_->title}}),
                    tr("Delete"), true);
    return Action::None;
}

void App::draw_states()
{
    Gfx &g = *g_;
    if (!states_game_)
        return;
    const CardPal c = card_pal();
    const PopInk ink = pop_ink(c);
    g.set_layer();
    in_true_color([&] {
        pop_veil(c, 1.0f);
        constexpr float pw = 1640, ph = 640, px = (1920 - pw) * 0.5f, py = 190, pad = 60, gap = 36;
        pop_card(c, px, py, pw, ph);
        g.text_mid(Font::ExtraBold, ts(40), px + pad, py + 66, c.title, Align::Left, tr("Save States"));
        g.text_mid(Font::Regular, ts(26), px + pad, py + 114, c.body, Align::Left,
                   fit(g, Font::Regular, ts(26), states_game_->title, pw - 2 * pad));

        const float cw = (pw - 2 * pad - 2 * gap) / 3, ch = 360, cy = py + 162;
        for (int i = 0; i < porpoise::states::kSlots; ++i)
        {
            const float cx = px + pad + float(i) * (cw + gap);
            const bool on = i == states_sel_;
            pop_tile(c, cx, cy, cw, ch, 24, on);
            const float iw_max = cw - 28, ih_max = ch - 84;
            if (Texture *t = menu_slot_tex_[i]; t && t->width > 0 && t->height > 0)
            {
                const float k = std::min(iw_max / float(t->width), ih_max / float(t->height));
                const float iw = float(t->width) * k, ih = float(t->height) * k;
                g.image(t, cx + (cw - iw) * 0.5f, cy + 14 + (ih_max - ih) * 0.5f, iw, ih, rgba(0xFFFFFF, on ? 1.0f : 0.85f), 14);
            }
            else
                g.text_mid(Font::SemiBold, ts(28), cx + cw * 0.5f, cy + 14 + ih_max * 0.5f, ink.hint, Align::Center,
                           menu_slot_used_[i] ? tr("Saved") : tr("Empty"));
            const float line = cy + ch - 36;
            g.text_mid(Font::Bold, ts(28), cx + 26, line, c.title, Align::Left, trf("Slot {n}", {{"n", std::to_string(i + 1)}}));
            if (menu_slot_used_[i])
                g.text_mid(Font::Regular, ts(22), cx + cw - 26, line, c.body, Align::Right, when(menu_slot_time_[i]));
        }
        g.text_mid(Font::Regular, ts(23), 960, py + ph - 58, ink.hint, Align::Center,
                   fit(g, Font::Regular, ts(23), tr("Save a state from the in-game menu (OPTIONS + touch pad) while you play."), pw - 2 * pad));
    });
    if (menu_slot_used_[states_sel_])
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Play from Here"}, {Glyph::Circle, "Back"}},
                     {{Glyph::Square, "Delete"}}, "");
    else
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Circle, "Back"}}, {}, "");
}
} // namespace porpoise::ui
