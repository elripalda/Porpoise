/* Porpoise UI - RetroAchievements: signing in and the account. 5.5: with a phone
 * (a code on the TV, a form on the phone: porpoise_phonepad's /signin), or with
 * the controller, a box at a time over a keyboard of its own. Signed in: the
 * account, what was unlocked last, and the way to every game's achievements.
 * L1 + Square in the library opens it, as does Settings > Games.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_pad.hpp"
#include "porpoise_racat.hpp"
#include "ui_app.hpp"

#include <sys/stat.h>

#include <cmath>
#include <cstring>

#include "porpoise_phonepad.hpp"
#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
const Color kTeal = rgba(0x35D2FF), kTealInk = rgba(0x05293C), kRed = rgba(0xE5484D);

/* Gone from memory, not only from the screen. */
void forget(std::string &s)
{
    volatile char *p = s.empty() ? nullptr : &s[0];
    for (std::size_t i = 0; i < s.size(); ++i)
        p[i] = 0;
    s.clear();
}

/* The last character of UTF-8 text starts here. */
std::size_t last_char(const std::string &s)
{
    std::size_t i = s.size();
    while (i > 0 && (static_cast<unsigned char>(s[i - 1]) & 0xC0) == 0x80)
        --i;
    return i > 0 ? i - 1 : 0;
}
} // namespace

void App::open_account()
{
    if (!ra_state_)
        return;
    acct_ = AccountPanel{};
    acct_.open = true;
    const RaState s = ra_state_();
    acct_.user = s.signed_in ? std::string() : s.user;
    acct_.was_busy = s.busy;
    if (s.signed_in)
    {
        if (ra_avatar_)
            ra_avatar_();
        read_achievement_games();
    }
    else
    {
        porpoise::phonepad::SignInText t;
        t.lang = language_tag();
        t.title = tr("Sign In to RetroAchievements");
        t.lead = tr("For Porpoise on your PS5.");
        t.user = tr("Username");
        t.password = tr("Password");
        t.button = title_case(tr("Sign in"));
        t.keep = tr("Porpoise keeps a sign-in token, never your password.");
        t.busy = tr("Signing in\xE2\x80\xA6");
        t.done = tr("You're Signed In");
        t.done_lead = tr("Look at the TV. You can close this page.");
        t.closed = tr("Open the sign-in on the TV again.");
        t.lost = tr("Can't reach the PS5. Is the phone on the same Wi-Fi?");
        porpoise::phonepad::open_signin(t);
    }
    sfx(Sound::DetailsFlip);
}

void App::close_account()
{
    porpoise::phonepad::close_signin();
    if (acct_.qr)
        g_->free_texture(acct_.qr);
    forget(acct_.pass);
    acct_ = AccountPanel{};
}

App::Action App::update_account(bool up, bool down, bool left, bool right)
{
    const RaState s = ra_state_ ? ra_state_() : RaState{};
    if (acct_.was_busy && !s.busy)
    {
        /* The sign-in has answered. */
        racat::account_changed();
        sfx(s.signed_in ? Sound::LaunchGame : Sound::MovingTab);
        porpoise::phonepad::signin_state(s.signed_in ? 2 : 3, s.signed_in ? std::string() : tr(s.message));
        if (s.signed_in)
        {
            forget(acct_.pass);
            acct_.row = 0;
            read_achievement_games();
            if (ra_avatar_)
                ra_avatar_();
        }
        else if (!acct_.by_phone)
            acct_.row = 1; /* the password, to try again */
        acct_.by_phone = false;
    }
    acct_.was_busy = s.busy;

    if (!s.signed_in)
    {
        /* The code, as soon as the PS5 has an address; and what a phone sends. */
        if (time_ - acct_.url_at >= 1.0 || time_ < acct_.url_at)
        {
            acct_.url_at = time_;
            const std::string url = porpoise::phonepad::signin_url();
            if (url != acct_.url)
            {
                acct_.url = url;
                if (acct_.qr)
                    g_->free_texture(acct_.qr);
                acct_.qr = url.empty() ? nullptr : make_qr(*g_, url);
            }
        }
        const bool seen = porpoise::phonepad::signin_seen();
        if (seen && !acct_.phone)
            sfx(Sound::MovingTab);
        if (!seen)
            acct_.phone_off = false;
        acct_.phone = seen;
        std::string user, password;
        if (porpoise::phonepad::take_signin(user, password))
        {
            if (!s.busy && ra_login_ && ra_login_(user, password))
            {
                acct_.user = user;
                acct_.by_phone = acct_.was_busy = true;
                acct_.typing = false;
            }
            else
                porpoise::phonepad::signin_state(3, tr("Couldn't start signing in. Try again."));
            forget(password);
        }
    }

    auto sign_in = [&] {
        acct_.typing = false;
        acct_.row = 2;
        if (ra_login_ && ra_login_(acct_.user, acct_.pass))
        {
            acct_.was_busy = true;
            sfx(Sound::LaunchGame);
        }
    };
    auto type = [&](int field) {
        acct_.field = acct_.row = field;
        acct_.typing = true;
        acct_.show = false;
        acct_.kb = Keyboard{};
        acct_.typed_n = (field == 0 ? acct_.user : acct_.pass).size();
        sfx(Sound::DetailsFlip);
    };

    if (acct_.typing)
    {
        std::string &text = acct_.field == 0 ? acct_.user : acct_.pass;
        if (pressed(BtnCircle))
        {
            /* Back: a box, then the panel. */
            if (acct_.field == 1)
                type(0);
            else
            {
                acct_.typing = false;
                sfx(Sound::DetailsFlip);
            }
            return Action::None;
        }
        if (acct_.field == 1 && pressed(BtnR3))
        {
            acct_.show = !acct_.show;
            sfx(Sound::MenuScroll);
        }
        const bool done = keyboard_update(acct_.kb, text, acct_.field == 0 ? 32 : 128, acct_.field == 1, up, down, left, right);
        if (text.size() != acct_.typed_n)
        {
            acct_.typed_at = text.size() > acct_.typed_n ? time_ : -10;
            acct_.typed_n = text.size();
        }
        if (done && !text.empty())
        {
            if (acct_.field == 0)
                type(1);
            else if (acct_.user.empty())
                type(0);
            else
                sign_in();
        }
        return Action::None;
    }

    if (pressed(BtnCircle))
    {
        if (acct_.phone && !acct_.phone_off && !s.signed_in && !s.busy)
        {
            acct_.phone_off = true; /* the panel again, for the controller */
            sfx(Sound::MovingTab);
            return Action::None;
        }
        close_account();
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (s.busy)
        return Action::None;
    if (s.signed_in)
    {
        if ((left && acct_.row > 0) || (right && acct_.row < 1))
        {
            acct_.row = left ? 0 : 1;
            sfx(Sound::MenuScroll);
        }
        if (pressed(BtnCross) && acct_.row == 0)
        {
            close_account();
            open_all_achievements();
        }
        else if (pressed(BtnCross) && ra_logout_)
        {
            ra_logout_();
            racat::account_changed();
            build_settings(); /* its row says who is signed in */
            if (acct_.qr)
                g_->free_texture(acct_.qr);
            open_account(); /* signed out: the way back in */
        }
        return Action::None;
    }
    if (acct_.phone && !acct_.phone_off)
        return Action::None; /* it's all on the phone */
    if (up && acct_.row > 0)
    {
        --acct_.row;
        sfx(Sound::MenuScroll);
    }
    if (down && acct_.row < 2)
    {
        ++acct_.row;
        sfx(Sound::MenuScroll);
    }
    if (pressed(BtnCross))
    {
        if (acct_.row == 2 && !acct_.user.empty() && !acct_.pass.empty())
            sign_in();
        else
            type(acct_.row == 2 ? (acct_.user.empty() ? 0 : 1) : acct_.row); /* a box, or Sign In with one still empty */
    }
    return Action::None;
}

/* An account's picture, round; its name's first letter until that's here. */
void App::draw_avatar(const RaState &who, float x, float y, float size, const CardPal &p)
{
    Gfx &g = *g_;
    Texture *face = nullptr;
    struct stat st;
    if (!who.avatar.empty())
    {
        auto it = ach_tex_.find(who.avatar);
        if (it != ach_tex_.end())
            face = it->second;
        else if (stat(who.avatar.c_str(), &st) == 0 && st.st_size > 0)
        {
            bool pending = false;
            face = g.texture_file_async(who.avatar, &pending, 256);
            if (face || !pending)
                ach_tex_[who.avatar] = face;
        }
    }
    if (face)
    {
        g.image(face, x, y, size, size, {}, size * 0.5f);
        return;
    }
    g.panel(x, y, size, size, p.card, 1, size * 0.5f);
    std::string letter = who.user.substr(0, 1);
    if (!letter.empty())
        letter[0] = char(std::toupper(static_cast<unsigned char>(letter[0])));
    g.text_mid(Font::ExtraBold, size * 0.47f, x + size * 0.5f, y + size * 0.5f, p.title, Align::Center, letter);
}

void App::draw_account()
{
    if (!acct_.open)
        return;
    Gfx &g = *g_;
    acct_.anim = settings_ && settings_->reduced_motion ? 1.0f : std::min(1.0f, acct_.anim + float(ui_dt_) * 6.0f); /* (open in 1/6 s, at 60 or 120 Hz) */
    const float t = ease_out(acct_.anim);
    const RaState s = ra_state_ ? ra_state_() : RaState{};
    const CardPal p = card_pal();
    const bool phone = acct_.phone && !acct_.phone_off && !s.signed_in && !acct_.typing;
    g.set_layer();
    in_true_color([&] { g.panel(0, 0, 1920, 1080, with_alpha(p.veil, std::min(1.0f, p.veil.a * 1.2f) * t), 1, 0); });
    g.set_layer(0, 24.0f * (1.0f - t), t);

    auto card = [&](float x, float y, float w, float h) {
        g.panel(x - 8, y - 2, w + 16, h + 20, rgba(0x000000, p.light ? 0.10f : 0.30f), 1, 44); /* its shadow */
        g.panel(x, y, w, h, p.card, 1, 34, p.edge, 1.4f);
    };
    auto button = [&](float x, float y, float w, float h, const std::string &label, bool on, bool danger, bool dim) {
        if (on)
            g.panel(x, y, w, h, danger ? kRed : kTeal, 1, h * 0.5f);
        else
            g.panel(x, y, w, h, with_alpha(p.tile, p.tile.a * 1.5f), 1, h * 0.5f, p.edge, 1.4f);
        g.text_mid(Font::Bold, ts(27), x + w * 0.5f, y + h * 0.5f,
                   on ? (danger ? rgba(0xFFFFFF) : kTealInk) : with_alpha(p.title, dim ? 0.55f : 1.0f), Align::Center,
                   fit(g, Font::Bold, ts(27), label, w - 32));
    };
    const std::string wrong = !s.busy && !s.message.empty() ? tr(s.message) : std::string();

    in_true_color([&] {
        if (acct_.typing)
        {
            /* One box, large, over the keyboard. */
            const bool secret = acct_.field == 1;
            const std::string &text = secret ? acct_.pass : acct_.user;
            const float w = 1062, x = 960 - w * 0.5f, y = 74; /* (the keyboard's width) */
            card(x, y, w, 300);
            g.text_mid(Font::ExtraBold, ts(38), x + 52, y + 60, p.title, Align::Left,
                       secret ? tr("Your Password") : tr("Your RetroAchievements Username"));
            g.text_mid(Font::SemiBold, ts(25), x + w - 52, y + 60, p.body, Align::Right,
                       trf("{done} of {total}", {{"done", secret ? "2" : "1"}, {"total", "2"}}));
            const float fx = x + 52, fy = y + 104, fw = w - 104, fh = 92;
            g.panel(fx, fy, fw, fh, p.tile, 1, 22, kTeal, 3.0f);
            std::string shown = text;
            if (secret && !acct_.show)
            {
                /* a dot each; the one just typed shows for a moment */
                const std::size_t last = last_char(text);
                const bool peek = !text.empty() && time_ - acct_.typed_at < 1.0 && time_ >= acct_.typed_at;
                shown.clear();
                for (std::size_t i = 0; i < text.size(); ++i)
                    if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80 && (!peek || i < last))
                        shown += "\xE2\x80\xA2";
                if (peek)
                    shown += text.substr(last);
            }
            const std::string hint = secret ? "R3  " + (acct_.show ? tr("Hide") : tr("Show")) : std::string();
            const float hw = hint.empty() ? 0.0f : g.measure(Font::SemiBold, ts(24), hint) + 40;
            /* (a long one: its end is what's being typed) */
            while (!shown.empty() && g.measure(Font::SemiBold, ts(36), shown) > fw - 70 - hw)
            {
                std::size_t n = 1;
                while (n < shown.size() && (static_cast<unsigned char>(shown[n]) & 0xC0) == 0x80)
                    ++n;
                shown.erase(0, n);
            }
            const float tw = shown.empty() ? 0.0f : g.text_mid(Font::SemiBold, ts(36), fx + 28, fy + fh * 0.5f, p.title, Align::Left, shown);
            if (std::fmod(time_, 1.0) < 0.6)
                g.panel(fx + 32 + tw, fy + 24, 4, fh - 48, kTeal, 1, 2);
            if (!hint.empty())
                g.text_mid(Font::SemiBold, ts(24), fx + fw - 26, fy + fh * 0.5f, p.body, Align::Right, hint);
            g.text_mid(Font::Regular, ts(24), fx, fy + fh + 48, p.body, Align::Left,
                       fit(g, Font::Regular, ts(24),
                           secret ? trf("Signing in as {user}. Porpoise keeps a sign-in token, never your password.", {{"user", acct_.user}})
                                  : tr("The name you use at retroachievements.org"),
                           fw));
            draw_keyboard_card(acct_.kb, y + 300 + 56, p, secret ? title_case(tr("Sign in")) : tr("Next"));
            return;
        }
        if (s.signed_in)
        {
            const float w = 1320, h = 592, x = 960 - w * 0.5f, y = 540 - h * 0.5f - 24, pad = 56;
            card(x, y, w, h);
            /* The account: its picture (its first letter until that's here), its name, its points. */
            const float av = 128, ax = x + pad, ay = y + 48;
            g.panel(ax - 5, ay - 5, av + 10, av + 10, kTeal, 1, av * 0.5f + 5);
            draw_avatar(s, ax, ay, av, p);
            const float tx = ax + av + 34;
            g.text_mid(Font::ExtraBold, ts(44), tx, ay + 44, p.title, Align::Left,
                       fit(g, Font::ExtraBold, ts(44), s.user, x + w - pad - tx));
            std::string line = plural((long long)s.points, "1 point", "{n} points");
            if (acct_.unlocked > 0)
                line += "  \xC2\xB7  " + plural((long long)acct_.unlocked, "1 unlocked", "{n} unlocked");
            g.text_mid(Font::SemiBold, ts(26), tx, ay + 94, p.body, Align::Left, fit(g, Font::SemiBold, ts(26), line, x + w - pad - tx));
            /* The last ones unlocked. */
            float ly = ay + av + 62;
            g.text_mid(Font::Bold, ts(28), x + pad, ly, p.title, Align::Left, tr("Last Unlocked"));
            ly += 34;
            const float gap = 20, cw = (w - 2 * pad - 2 * gap) / 3, ch = 148;
            const int n = std::min(3, int(acct_.latest.size()));
            for (int i = 0; i < 3 && n > 0; ++i)
            {
                const float cx = x + pad + float(i) * (cw + gap);
                g.panel(cx, ly, cw, ch, p.tile, 1, 22);
                if (i >= n)
                    continue;
                const Achievement &a = acct_.latest[std::size_t(i)];
                draw_ach_badge(a, cx + 22, ly + 26, 96, p);
                const float ix = cx + 138, iw = cw - 138 - 18;
                const auto name = wrap(g, Font::Bold, ts(24), a.title, iw, 2);
                float iy = ly + ch * 0.5f - float(name.size()) * 15 - 3;
                for (const std::string &l : name)
                {
                    g.text_mid(Font::Bold, ts(24), ix, iy, p.title, Align::Left, l);
                    iy += 30;
                }
                g.text_mid(Font::Regular, ts(21), ix, iy + 2, p.body, Align::Left,
                           fit(g, Font::Regular, ts(21), acct_.latest_game[std::size_t(i)], iw));
            }
            if (n == 0)
            {
                g.panel(x + pad, ly, w - 2 * pad, ch, p.tile, 1, 22);
                g.text_mid(Font::Regular, ts(26), 960, ly + ch * 0.5f, p.body, Align::Center,
                           fit(g, Font::Regular, ts(26), tr("Play a game with achievements, and what you unlock shows here."), w - 2 * pad - 48));
            }
            const float bw = (w - 2 * pad - gap) * 0.5f, by = y + h - 48 - 66;
            button(x + pad, by, bw, 66, tr("My Achievements"), acct_.row == 0, false, false);
            button(x + pad + bw + gap, by, bw, 66, title_case(tr("Sign out")), acct_.row == 1, true, false);
            return;
        }
        if (phone || (s.busy && acct_.by_phone))
        {
            /* A phone has the page open: the rest is there. */
            const float w = 1040, h = 420, x = 960 - w * 0.5f, y = 540 - h * 0.5f - 24;
            card(x, y, w, h);
            const float px = x + 70, py = y + 62, pw = 176, ph = 296;
            g.panel(px, py, pw, ph, p.tile, 1, 30, p.title, 5.0f);
            g.panel(px + pw * 0.5f - 24, py + 20, 48, 9, p.title, 1, 4.5f);
            const float cx = px + pw * 0.5f, cy = py + ph * 0.5f + 4;
            g.panel(cx - 42, cy - 42, 84, 84, kTeal, 1, 42);
            auto bar = [&](float x0, float y0, float x1, float y1) {
                const float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy), th = 4.0f, nx = -dy / len * th, ny = dx / len * th;
                const Corner c[4] = {{x0 + nx, y0 + ny, 1}, {x1 + nx, y1 + ny, 1}, {x1 - nx, y1 - ny, 1}, {x0 - nx, y0 - ny, 1}};
                g.quad3d(nullptr, c, len, th * 2, kTealInk, th, false, false);
            };
            bar(cx - 18, cy + 1, cx - 5, cy + 14);
            bar(cx - 5, cy + 14, cx + 19, cy - 13);
            const float tx = px + pw + 62, tw = x + w - 60 - tx;
            const auto lines = wrap(g, Font::Regular, ts(28),
                                    s.busy ? tr("Checking your name and password with RetroAchievements.")
                                           : tr("Your phone is connected. Type your username and password there, then tap Sign In."),
                                    tw, 4);
            const auto bad = wrong.empty() ? std::vector<std::string>{} : wrap(g, Font::SemiBold, ts(25), wrong, tw, 2);
            float ly = y + h * 0.5f - (58 + float(lines.size()) * 40 + float(bad.size()) * 36) * 0.5f + 18;
            g.text_mid(Font::ExtraBold, ts(42), tx, ly, p.title, Align::Left,
                       fit(g, Font::ExtraBold, ts(42), s.busy ? tr("Signing in\xE2\x80\xA6") : tr("Finish on Your Phone"), tw));
            ly += 62;
            for (const std::string &l : lines)
            {
                g.text_mid(Font::Regular, ts(28), tx, ly, p.body, Align::Left, l);
                ly += 40;
            }
            for (const std::string &l : bad)
            {
                g.text_mid(Font::SemiBold, ts(25), tx, ly + 8, p.light ? rgba(0xC4323A) : rgba(0xFF8D8D), Align::Left, l);
                ly += 36;
            }
            return;
        }

        /* Signed out: with a phone, or with the controller. */
        const float w = 1400, h = 700, x = 960 - w * 0.5f, y = 540 - h * 0.5f - 24, pad = 56;
        card(x, y, w, h);
        g.text_mid(Font::ExtraBold, ts(42), x + pad, y + 66, p.title, Align::Left,
                   fit(g, Font::ExtraBold, ts(42), tr("Sign In to RetroAchievements"), w - 2 * pad));
        g.text_mid(Font::Regular, ts(26), x + pad, y + 120, p.body, Align::Left,
                   fit(g, Font::Regular, ts(26), tr("Earn achievements as you play. They pop up like PS5 trophies. Softcore only."), w - 2 * pad));
        const float gap = 28, tw = (w - 2 * pad - gap) * 0.5f, ty = y + 164, th = 436, in = 34;
        for (int k = 0; k < 2; ++k)
        {
            const float tx = x + pad + float(k) * (tw + gap);
            g.panel(tx, ty, tw, th, p.tile, 1, 26);
            g.text_mid(Font::Bold, ts(30), tx + in, ty + 46, p.title, Align::Left, k == 0 ? tr("Use Your Phone") : tr("Use the Controller"));
        }
        {
            const float tx = x + pad + in, qs = 244, qy = ty + 84;
            if (acct_.qr)
                g.image(acct_.qr, tx, qy, qs, qs, rgba(0xFFFFFF), 16);
            else
            {
                g.panel(tx, qy, qs, qs, with_alpha(p.tile, p.tile.a * 1.5f), 1, 16, p.edge, 1.4f);
                g.text_mid(Font::SemiBold, ts(22), tx + qs * 0.5f, qy + qs * 0.5f, p.body, Align::Center,
                           fit(g, Font::SemiBold, ts(22), tr("Getting ready\xE2\x80\xA6"), qs - 20));
            }
            const float sx = tx + qs + 30, sw = tw - 2 * in - qs - 30;
            float sy = qy + 14;
            const std::string steps[3] = {tr("Scan the code with your phone's camera."),
                                          tr("If the phone says the page isn't private, choose to continue."), tr("Sign in there.")};
            for (int k = 0; k < 3; ++k)
            {
                g.text_mid(Font::Bold, ts(23), sx, sy, p.light ? rgba(0x0B7FA8) : kTeal, Align::Left, std::to_string(k + 1));
                for (const std::string &l : wrap(g, Font::Regular, ts(23), steps[k], sw - 30, 4))
                {
                    g.text_mid(Font::Regular, ts(23), sx + 30, sy, p.body, Align::Left, l);
                    sy += 31;
                }
                sy += 14;
            }
            g.text_mid(Font::SemiBold, ts(22), tx, ty + th - 40, p.body, Align::Left,
                       fit(g, Font::SemiBold, ts(22),
                           acct_.url.empty() ? tr("The phone and the PS5 need the same Wi-Fi.") : acct_.url.substr(8), tw - 2 * in));
        }
        {
            const float tx = x + pad + tw + gap + in, bw = tw - 2 * in, bh = 84;
            float by = ty + 84;
            for (int k = 0; k < 2; ++k)
            {
                const bool on = acct_.row == k && !s.busy;
                const std::string &text = k == 0 ? acct_.user : acct_.pass;
                g.panel(tx, by, bw, bh, on ? with_alpha(kTeal, p.light ? 0.16f : 0.14f) : with_alpha(p.tile, p.tile.a * 1.5f), 1, 22,
                        on ? kTeal : p.edge, on ? 3.0f : 1.4f);
                const float lw = g.text_mid(Font::Bold, ts(26), tx + 26, by + bh * 0.5f, p.title, Align::Left, k == 0 ? tr("Username") : tr("Password"));
                std::string value = text.empty() ? tr("Not Set") : text;
                if (k == 1 && !text.empty())
                {
                    value.clear();
                    for (std::size_t i = 0; i < std::min<std::size_t>(text.size(), 12); ++i)
                        value += "\xE2\x80\xA2";
                }
                g.text_mid(Font::SemiBold, ts(25), tx + bw - 26, by + bh * 0.5f, with_alpha(p.body, text.empty() ? 0.8f : 1.0f), Align::Right,
                           fit(g, Font::SemiBold, ts(25), value, bw - lw - 80));
                by += bh + 18;
            }
            const bool ready = !acct_.user.empty() && !acct_.pass.empty();
            button(tx, by + 8, bw, 76, s.busy ? tr("Signing in\xE2\x80\xA6") : title_case(tr("Sign in")), acct_.row == 2 && !s.busy, false, !ready || s.busy);
            by += 8 + 76 + 32;
            for (const std::string &l : wrong.empty() ? std::vector<std::string>{} : wrap(g, Font::SemiBold, ts(22), wrong, bw, 2))
            {
                g.text_mid(Font::SemiBold, ts(22), tx, by, p.light ? rgba(0xC4323A) : rgba(0xFF8D8D), Align::Left, l);
                by += 29;
            }
        }
        const std::string keep = tr("Porpoise keeps a sign-in token, never your password."), make = tr("New here? Make a free account at retroachievements.org");
        const float room = w - 2 * pad - 40;
        g.text_mid(Font::Regular, ts(23), x + pad, y + h - 48, p.body, Align::Left, fit(g, Font::Regular, ts(23), keep, room * 0.5f));
        g.text_mid(Font::Regular, ts(23), x + w - pad, y + h - 48, p.body, Align::Right, fit(g, Font::Regular, ts(23), make, room * 0.5f));
    });

    g.set_layer();
    if (dialog_.open)
        return; /* the dialog over it brings its own prompts */
    drawing_dialog_ = true;
    if (acct_.typing)
        draw_prompts({{Glyph::Cross, "Type"}, {Glyph::Square, "Delete"}, {Glyph::L2, "Capitals"}, {Glyph::R2, "Symbols"},
                      {Glyph::Options, "Done"}},
                     {{Glyph::Circle, "Back"}}, "");
    else if (s.busy)
        draw_prompts({}, {{Glyph::Circle, "Close"}}, "");
    else if (phone)
        draw_prompts({}, {{Glyph::Circle, "Use the Controller"}}, "");
    else
        draw_prompts({{Glyph::DPad, "Choose"}, {Glyph::Cross, "Select"}}, {{Glyph::Circle, "Close"}}, "");
    drawing_dialog_ = false;
}
} // namespace porpoise::ui
