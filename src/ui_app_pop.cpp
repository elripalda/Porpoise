/* Porpoise UI - what every pop-up is made of (5.5): the card, the box something is typed in, tiles, buttons,
 * and the typing pop-up over the keyboard. In card_pal's colors, so they fit each look; drawn inside
 * in_true_color.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui_app.hpp"

#include <algorithm>
#include <cmath>

#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;

namespace
{
const Color kTeal = rgba(0x35D2FF), kTealInk = rgba(0x05293C), kRed = rgba(0xE5484D);
} // namespace

App::PopInk App::pop_ink(const CardPal &p)
{
    return {p.light ? rgba(0x0B7FA8) : kTeal, p.light ? rgba(0x1B7F49) : rgba(0x7CF0A6), p.light ? rgba(0xC4323A) : rgba(0xFF8D8D),
            with_alpha(p.body, 0.78f)};
}

void App::pop_veil(const CardPal &p, float t)
{
    g_->panel(0, 0, 1920, 1080, with_alpha(p.veil, p.veil.a * t), 1, 0);
}

void App::pop_card(const CardPal &p, float x, float y, float w, float h)
{
    g_->panel(x - 8, y - 2, w + 16, h + 20, rgba(0x000000, p.light ? 0.10f : 0.30f), 1, 44); /* its shadow */
    g_->panel(x, y, w, h, p.card, 1, 34, p.edge, 1.4f);
}

void App::pop_tile(const CardPal &p, float x, float y, float w, float h, float radius, bool on)
{
    g_->panel(x, y, w, h, on ? with_alpha(kTeal, p.light ? 0.16f : 0.14f) : with_alpha(p.tile, p.tile.a * 1.3f), 1, radius,
              on ? kTeal : p.edge, on ? 3.0f : 1.2f);
}

void App::pop_button(const CardPal &p, float x, float y, float w, float h, const std::string &label, bool on, bool danger, bool dim)
{
    Gfx &g = *g_;
    if (on)
        g.panel(x, y, w, h, danger ? kRed : kTeal, 1, h * 0.5f);
    else
        g.panel(x, y, w, h, with_alpha(p.tile, p.tile.a * 1.5f), 1, h * 0.5f, p.edge, 1.4f);
    g.text_mid(Font::Bold, ts(27), x + w * 0.5f, y + h * 0.5f,
               on ? (danger ? rgba(0xFFFFFF) : kTealInk) : with_alpha(p.title, dim ? 0.55f : 1.0f), Align::Center,
               fit(g, Font::Bold, ts(27), label, w - 32));
}

/* The one box for typing in, over the keyboard: what's typed (its end, when it's longer than the box), and
 * under it what it's for, or what's wrong with it. */
void App::draw_name_box(const std::string &title, const std::string &text, const std::string &hint, const Keyboard &kb,
                        const std::string &done, const std::string &wrong, const std::string &empty)
{
    Gfx &g = *g_;
    const CardPal p = card_pal();
    const PopInk ink = pop_ink(p);
    const float w = 1120, pad = 48;
    const std::string &under = wrong.empty() ? hint : wrong;
    const Font face = wrong.empty() ? Font::Regular : Font::SemiBold;
    const auto lines = under.empty() ? std::vector<std::string>{} : wrap(g, face, ts(23), under, w - 2 * pad, 3);
    const float h = 214 + (lines.empty() ? 0.0f : float(lines.size()) * 32 + 12), all = h + 62 + keyboard_height_for(kb) + 26;
    const float x = 960 - w * 0.5f, y = std::clamp(540 - all * 0.5f, 28.0f, 118.0f);
    /* In from a little below, in 1/6 s; the next thing to type takes the last one's place at once. */
    if (time_ - type_box_at_ > 0.25 || time_ < type_box_at_)
        type_box_from_ = time_;
    type_box_at_ = time_;
    const float t = settings_ && settings_->reduced_motion ? 1.0f : ease_out(std::clamp(float(time_ - type_box_from_ + ui_dt_) * 6.0f, 0.0f, 1.0f));
    g.set_layer();
    in_true_color([&] { g.panel(0, 0, 1920, 1080, with_alpha(p.veil, std::min(1.0f, p.veil.a * 1.3f) * t), 1, 0); });
    g.set_layer(0, 24.0f * (1.0f - t), t);
    in_true_color([&] {
        pop_card(p, x, y, w, h);
        g.text_mid(Font::ExtraBold, ts(38), x + pad, y + 58, p.title, Align::Left, fit(g, Font::ExtraBold, ts(38), title, w - 2 * pad));
        const float bx = x + pad - 4, by = y + 100, bw = w - 2 * pad + 8, bh = 76;
        pop_tile(p, bx, by, bw, bh, 22, true);
        std::string show = text;
        while (!show.empty() && g.measure(Font::SemiBold, ts(30), show) > bw - 70)
        {
            std::size_t cut = 1;
            while (cut < show.size() && (static_cast<unsigned char>(show[cut]) & 0xC0) == 0x80)
                ++cut;
            show.erase(0, cut);
        }
        const float tw = show.empty() ? 0.0f : g.text_mid(Font::SemiBold, ts(30), bx + 28, by + bh * 0.5f, p.title, Align::Left, show);
        if (std::fmod(time_, 1.0) < 0.55)
            g.panel(bx + 28 + tw + 4, by + 18, 3, bh - 36, kTeal, 1, 1.5f);
        if (show.empty() && !empty.empty())
            g.text_mid(Font::Regular, ts(26), bx + 46, by + bh * 0.5f, ink.hint, Align::Left, fit(g, Font::Regular, ts(26), empty, bw - 90));
        float ly = y + 214;
        for (const std::string &l : lines)
        {
            g.text_mid(face, ts(23), x + pad, ly, wrong.empty() ? p.body : ink.bad, Align::Left, l);
            ly += 32;
        }
        draw_keyboard_card(kb, y + h + 62, p, done);
    });
    g.set_layer();
    if (dialog_.open)
        return;
    drawing_dialog_ = true;
    if (kb.numeric)
        draw_prompts({{Glyph::Cross, "Type"}, {Glyph::Square, "Delete"}, {Glyph::Triangle, "Letters"}, {Glyph::Options, done}},
                     {{Glyph::Circle, "Back"}}, "");
    else
        draw_prompts({{Glyph::Cross, "Type"}, {Glyph::Square, "Delete"}, {Glyph::L2, "Capitals"}, {Glyph::R2, "Symbols"}, {Glyph::Options, done}},
                     {{Glyph::Circle, "Back"}}, "");
    drawing_dialog_ = false;
}

/* Something under way: a heading, how far along it is (0 to 1; less than 0 for only the dots), and a word on it. */
void App::draw_pop_progress(const std::string &title, const std::string &now, const std::string &note, float part, double time)
{
    Gfx &g = *g_;
    const CardPal p = card_pal();
    const float w = 900, pad = 56, h = note.empty() ? 236 : 282, x = 960 - w * 0.5f, y = 540 - h * 0.5f - 24;
    const bool still = settings_ && settings_->reduced_motion;
    g.set_layer();
    in_true_color([&] {
        pop_veil(p, 1.0f);
        pop_card(p, x, y, w, h);
        g.text_mid(Font::ExtraBold, ts(38), x + pad, y + 64, p.title, Align::Left, fit(g, Font::ExtraBold, ts(38), title, w - 2 * pad));
        const float by = y + 112, bw = w - 2 * pad;
        if (part >= 0)
        {
            g.panel(x + pad, by, bw, 16, with_alpha(p.tile, p.tile.a * 2.0f), 1, 8);
            g.panel(x + pad, by, std::max(16.0f, bw * std::clamp(part, 0.0f, 1.0f)), 16, kTeal, 1, 8);
        }
        const float ly = part >= 0 ? y + 172 : y + 138;
        pop_dots(x + pad, ly, time, still);
        g.text_mid(Font::SemiBold, ts(26), x + pad + 84, ly, p.body, Align::Left, fit(g, Font::SemiBold, ts(26), now, bw - 84));
        if (!note.empty())
            g.text_mid(Font::Regular, ts(23), x + pad, y + h - 54, pop_ink(p).hint, Align::Left, fit(g, Font::Regular, ts(23), note, bw));
    });
}

/* A tick, size across. */
void App::pop_tick(float cx, float cy, float size, Color c)
{
    auto bar = [&](float x0, float y0, float x1, float y1) {
        const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy), th = size * 0.085f;
        const float nx = -dy / len * th, ny = dx / len * th;
        const Corner q[4] = {{x0 + nx, y0 + ny, 1}, {x1 + nx, y1 + ny, 1}, {x1 - nx, y1 - ny, 1}, {x0 - nx, y0 - ny, 1}};
        g_->quad3d(nullptr, q, len, th * 2, c, th, false, false);
    };
    bar(cx - size * 0.33f, cy + size * 0.03f, cx - size * 0.10f, cy + size * 0.25f);
    bar(cx - size * 0.10f, cy + size * 0.25f, cx + size * 0.34f, cy - size * 0.23f);
}

/* Three dots bouncing in turn: working. */
void App::pop_dots(float x, float y, double time, bool still)
{
    for (int i = 0; i < 3; ++i)
    {
        const float wave = still ? 0.0f : std::max(0.0f, std::sin(float(time) * 7.0f - float(i) * 0.9f));
        g_->panel(x + 1 + float(i) * 24, y - 9.0f * wave - 8, 16, 16, with_alpha(kTeal, 0.4f + 0.6f * (still ? 1.0f : wave)), 1, 8);
    }
}
} // namespace porpoise::ui
