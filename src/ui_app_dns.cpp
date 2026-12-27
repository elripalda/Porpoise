/* Porpoise UI - the DNS server for Wii games online: an address typed on the
 * number pad, as a Wii's own network settings take one for a custom server,
 * or empty for the console's own. Settings > System opens it; it applies at
 * once (porpoise_dns for the next lookup).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_pad.hpp"
#include "ui_app.hpp"

#include "ui_app_common.hpp"
#include "ui_i18n.hpp"
#ifndef PORPOISE_DESKTOP
#include "porpoise_dns.hpp"
#endif

namespace porpoise::ui
{
using namespace look;
using namespace porpoise::pad;

namespace
{
/* Four numbers 0-255 with dots between: an IPv4 address. */
bool plain_address(const std::string &text)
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
} // namespace

void App::open_dns()
{
    dns_ = DnsPanel{};
    dns_.open = true;
    dns_.text = settings_ ? settings_->online_dns : std::string();
    dns_.kb.numeric = true;
    dns_.kb.kr = 0;
    dns_.kb.kc = 0;
    sfx(Sound::DetailsFlip);
}

App::Action App::update_dns(bool up, bool down, bool left, bool right)
{
    DnsPanel &p = dns_;
    if (pressed(BtnCircle))
    {
        /* Cancel: the address stays as it was. */
        dns_ = DnsPanel{};
        sfx(Sound::DetailsFlip);
        return Action::None;
    }
    if (!keyboard_update(p.kb, p.text, 15, false, up, down, left, right))
        return Action::None;
    /* Done: an address, or nothing for the console's own. */
    std::string text = p.text;
    while (!text.empty() && text.back() == '.')
        text.pop_back();
    if (!text.empty() && !plain_address(text))
    {
        p.message = tr("That isn't an address. Type one like 192.168.1.2, or delete it all for Automatic.");
        p.kb.numeric = true;
        sfx(Sound::MovingTab);
        return Action::None;
    }
    if (settings_)
    {
        settings_->online_dns = text;
        draft_.online_dns = text;
        base_.online_dns = text;
        /* An address is a custom server, on; none, off. */
        settings_->online_custom = draft_.online_custom = base_.online_custom = !text.empty();
        settings_->save(settings_path_);
    }
#ifndef PORPOISE_DESKTOP
    porpoise::dns::set_server(text);
#endif
    dns_ = DnsPanel{};
    sfx(Sound::LaunchGame);
    build_settings();
    return Action::None;
}

void App::draw_dns()
{
    if (!dns_.open)
        return;
    g_->set_layer();
    draw_name_box(tr("DNS Server for Online Play"), dns_.text,
                  tr("For a custom server for Wii games online: the DNS address its instructions give, as "
                     "on a Wii's own network settings. Empty: Automatic, the console's own."),
                  dns_.kb, tr("Done"), dns_.message, tr("Automatic"));
}
} // namespace porpoise::ui
