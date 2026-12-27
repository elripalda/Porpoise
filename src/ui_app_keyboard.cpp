/* Porpoise UI - the on-screen keyboard: typed with the controller, for the
 * RetroAchievements sign-in and a network share's details.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_pad.hpp"
#include "ui_app.hpp"

#include <cstring>

#include "ui_app_common.hpp"
#include "ui_i18n.hpp"

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
constexpr int kKeyCols = 10;
constexpr float kKeyW = 92, kKeyH = 70, kKeyGap = 10;
/* Letters (and Shift for capitals) or symbols; the last row is the wide keys. */
const char *const kLetters[4] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.@"};
const char *const kSymbols[4] = {"!#$%&*()+=", "~`^'\":;,?/", "<>[]{}|\\_.", "@-"};
enum WideKey
{
    KeyShift,
    KeySymbols,
    KeySpace,
    KeyDelete,
    KeyDone,
};
/* The wide keys: two columns each. */
WideKey wide_key(int col)
{
    return WideKey(std::min(col / 2, 4));
}
int wide_first(WideKey k)
{
    return int(k) * 2;
}
/* The number pad: three columns of digits, then a dot, 0 and Delete, then
 * the letters and OK under them. */
constexpr int kPadCols = 3, kPadRows = 5;
constexpr float kPadW = 150, kPadH = 82, kPadGap = 12;
const char *const kPad[4] = {"123", "456", "789", ".0"};
enum PadKey
{
    PadType,    /* a digit or the dot */
    PadDelete,  /* row 3, column 2 */
    PadLetters, /* row 4, columns 0-1 */
    PadDone,    /* row 4, column 2 */
};
PadKey pad_key(int r, int c)
{
    if (r == 4)
        return c < 2 ? PadLetters : PadDone;
    if (r == 3 && c == 2)
        return PadDelete;
    return PadType;
}

/* The character a key types, or 0. */
char key_char(int r, int c, bool shift, bool symbols)
{
    if (r < 0 || r >= 4 || c < 0 || c >= kKeyCols)
        return 0;
    const char *row = symbols ? kSymbols[r] : kLetters[r];
    if (c >= int(std::strlen(row)))
        return 0;
    char ch = row[c];
    if (shift && !symbols && ch >= 'a' && ch <= 'z')
        ch = char(ch - 'a' + 'A');
    return ch;
}
} // namespace

float App::keyboard_height()
{
    return kKeyboardRows * kKeyH + (kKeyboardRows - 1) * kKeyGap;
}

float App::keyboard_height_for(const Keyboard &kb) const
{
    return kb.numeric ? kPadRows * kPadH + (kPadRows - 1) * kPadGap : keyboard_height();
}

bool App::keyboard_update(Keyboard &kb, std::string &text, std::size_t limit, bool spaces, bool up, bool down,
                          bool left, bool right)
{
    if (kb.numeric)
    {
        /* The number pad. */
        if (up)
            kb.kr = (kb.kr + kPadRows - 1) % kPadRows;
        if (down)
            kb.kr = (kb.kr + 1) % kPadRows;
        if (left)
            kb.kc = (kb.kc + kPadCols - 1) % kPadCols;
        if (right)
            kb.kc = (kb.kc + 1) % kPadCols;
        if (up || down || left || right)
            sfx(Sound::MenuScroll);
        auto letters = [&] {
            kb = Keyboard{};
            sfx(Sound::DetailsFlip);
        };
        auto erase = [&] {
            if (!text.empty())
                text.pop_back();
            sfx(Sound::MenuScroll);
        };
        if (pressed(BtnCross))
        {
            switch (pad_key(kb.kr, kb.kc))
            {
            case PadType:
                if (text.size() < limit)
                {
                    text += kPad[kb.kr][kb.kc];
                    sfx(Sound::MenuScroll);
                }
                break;
            case PadDelete:
                erase();
                break;
            case PadLetters:
                letters();
                return false;
            case PadDone:
                sfx(Sound::MenuScroll);
                return true;
            }
        }
        if (pressed(BtnSquare))
            erase();
        if (pressed(BtnTriangle))
        {
            letters();
            return false;
        }
        return pressed(BtnOptions | BtnCircle) != 0;
    }

    if (up)
        kb.kr = (kb.kr + kKeyboardRows - 1) % kKeyboardRows;
    if (down)
        kb.kr = (kb.kr + 1) % kKeyboardRows;
    if (kb.kr == 4 && (left || right))
    {
        /* Across the wide keys, a key at a time. */
        const WideKey k = wide_key(kb.kc);
        const int next = left ? (k == KeyShift ? int(KeyDone) : int(k) - 1) : (k == KeyDone ? 0 : int(k) + 1);
        kb.kc = wide_first(WideKey(next));
    }
    else
    {
        if (left)
            kb.kc = (kb.kc + kKeyCols - 1) % kKeyCols;
        if (right)
            kb.kc = (kb.kc + 1) % kKeyCols;
    }
    if (kb.kr < 4)
    {
        /* A shorter row (the symbols' last, "@-"): only its own keys. */
        const int len = int(std::strlen(kb.symbols ? kSymbols[kb.kr] : kLetters[kb.kr]));
        if (len > 0 && kb.kc >= len)
            kb.kc = right ? 0 : len - 1;
    }
    if (up || down || left || right)
        sfx(Sound::MenuScroll);

    auto press = [&](int kr, int kc) {
        if (kr == 4)
        {
            sfx(Sound::MenuScroll);
            switch (wide_key(kc))
            {
            case KeyShift:
                kb.shift = !kb.shift;
                return false;
            case KeySymbols:
                kb.symbols = !kb.symbols;
                return false;
            case KeySpace:
                if (spaces && text.size() < limit)
                    text += ' ';
                return false;
            case KeyDelete:
                if (!text.empty())
                    text.pop_back();
                return false;
            case KeyDone:
                return true;
            }
            return false;
        }
        const char ch = key_char(kr, kc, kb.shift, kb.symbols);
        if (ch && text.size() < limit)
        {
            text += ch;
            sfx(Sound::MenuScroll);
        }
        return false;
    };
    bool done = false;
    if (pressed(BtnCross))
        done |= press(kb.kr, kb.kc);
    if (pressed(BtnSquare))
        done |= press(4, wide_first(KeyDelete));
    if (pressed(BtnTriangle))
        done |= press(4, wide_first(KeySpace));
    if (pressed(BtnL2))
        done |= press(4, wide_first(KeyShift));
    if (pressed(BtnR2))
        done |= press(4, wide_first(KeySymbols));
    if (pressed(BtnOptions | BtnCircle))
        done |= press(4, wide_first(KeyDone));
    return done;
}

void App::draw_keyboard_card(const Keyboard &kb, float y, const CardPal &p, const std::string &done)
{
    Gfx &g = *g_;
    const Color teal = rgba(0x35D2FF), ink = rgba(0x05293C);
    const float keys_h = keyboard_height_for(kb);
    const float keys_w = kb.numeric ? kPadCols * kPadW + (kPadCols - 1) * kPadGap : kKeyCols * kKeyW + (kKeyCols - 1) * kKeyGap;
    const float kx = 960 - keys_w * 0.5f, kh = kb.numeric ? kPadH : kKeyH;
    pop_card(p, kx - 26, y - 26, keys_w + 52, keys_h + 52);
    auto key = [&](float cx, float cy, float cw, const std::string &label, float size, bool on, bool lit = false, bool main = false) {
        g.panel(cx, cy, cw, kh, on ? teal : lit ? with_alpha(teal, 0.28f) : with_alpha(p.tile, p.tile.a * 1.5f), 1, 18,
                on ? teal : main ? teal : p.edge, main && !on ? 2.2f : 1.2f);
        g.text_mid(Font::Bold, ts(size), cx + cw * 0.5f, cy + kh * 0.5f, on ? ink : p.title, Align::Center,
                   fit(g, Font::Bold, ts(size), label, cw - 16));
    };
    if (kb.numeric)
    {
        for (int r = 0; r < kPadRows; ++r)
        {
            const float ry = y + float(r) * (kPadH + kPadGap);
            if (r == 4)
            {
                const float wide = 2 * kPadW + kPadGap;
                key(kx, ry, wide, "ABC", 28, kb.kr == 4 && kb.kc < 2);
                key(kx + wide + kPadGap, ry, kPadW, done, 28, kb.kr == 4 && kb.kc == 2, false, true);
                continue;
            }
            for (int c = 0; c < kPadCols; ++c)
            {
                const float cx = kx + float(c) * (kPadW + kPadGap);
                const bool on = kb.kr == r && kb.kc == c;
                if (pad_key(r, c) == PadDelete)
                    key(cx, ry, kPadW, tr("Delete"), 26, on);
                else
                    key(cx, ry, kPadW, std::string(1, kPad[r][c]), kPad[r][c] == '.' ? 56 : 38, on);
            }
        }
        return;
    }
    for (int r = 0; r < kKeyboardRows; ++r)
    {
        const float ry = y + float(r) * (kKeyH + kKeyGap);
        if (r < 4)
        {
            for (int c = 0; c < kKeyCols; ++c)
                if (const char ch = key_char(r, c, kb.shift, kb.symbols))
                    key(kx + float(c) * (kKeyW + kKeyGap), ry, kKeyW, std::string(1, ch), 32, kb.kr == r && kb.kc == c);
            continue;
        }
        for (int k = KeyShift; k <= KeyDone; ++k)
            key(kx + float(wide_first(WideKey(k))) * (kKeyW + kKeyGap), ry, 2 * kKeyW + kKeyGap,
                k == KeyShift ? tr("Shift") : k == KeySymbols ? std::string(kb.symbols ? "abc" : "#+=") : k == KeySpace ? tr("Space")
                              : k == KeyDelete ? tr("Delete") : done,
                26, kb.kr == 4 && wide_key(kb.kc) == WideKey(k), (k == KeyShift && kb.shift) || (k == KeySymbols && kb.symbols),
                k == KeyDone);
    }
}
} // namespace porpoise::ui
