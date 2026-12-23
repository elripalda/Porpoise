/* Porpoise - the Nintendo Switch Pro Controller over USB (porpoise_switchpro.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_switchpro.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

namespace porpoise::switchpro
{
using ns2gc::Status;
using namespace ns2gc; /* the Button bits */

/* ---- the protocol ------------------------------------------------------------------------ */
namespace
{
int low12(const std::uint8_t *p) { return p[0] | ((p[1] & 0x0f) << 8); }
int high12(const std::uint8_t *p) { return (p[1] >> 4) | (p[2] << 4); }

bool sane(int centre, int below, int above)
{
    return centre > 1024 && centre < 3072 && below > 256 && below < 2048 && above > 256 && above < 2048;
}

float axis(int raw, const Calibration &cal, int a)
{
    const float v = float(raw - cal.centre[a]);
    return std::clamp(v / float(v < 0 ? cal.below[a] : cal.above[a]), -1.0f, 1.0f);
}
} // namespace

bool parse_left_calibration(const std::uint8_t d[9], Calibration &cal)
{
    /* dekuNukem's notes: the left stick's are above, centre, below */
    const int ax = low12(d), ay = high12(d), cx = low12(d + 3), cy = high12(d + 3), bx = low12(d + 6),
              by = high12(d + 6);
    if (!sane(cx, bx, ax) || !sane(cy, by, ay))
        return false;
    cal.centre[0] = cx, cal.centre[1] = cy;
    cal.above[0] = ax, cal.above[1] = ay;
    cal.below[0] = bx, cal.below[1] = by;
    return true;
}

bool parse_right_calibration(const std::uint8_t d[9], Calibration &cal)
{
    /* the right stick's: centre, below, above */
    const int cx = low12(d), cy = high12(d), bx = low12(d + 3), by = high12(d + 3), ax = low12(d + 6),
              ay = high12(d + 6);
    if (!sane(cx, bx, ax) || !sane(cy, by, ay))
        return false;
    cal.centre[2] = cx, cal.centre[3] = cy;
    cal.above[2] = ax, cal.above[3] = ay;
    cal.below[2] = bx, cal.below[3] = by;
    return true;
}

bool decode_report(const std::uint8_t *r, int length, const Calibration &cal, Status &s)
{
    if (length < 12 || (r[0] != 0x30 && r[0] != 0x21))
        return false;
    s.report_id = r[0];
    s.report_length = length;
    std::memcpy(s.raw_buttons, r + 3, 3);
    /* As the Switch Online GameCube games map it: A, B, X and Y where they
     * are, ZL and ZR the L and R triggers (all the way), L and R the Z. */
    struct Bit
    {
        int byte;
        std::uint8_t mask;
        std::uint32_t button;
    };
    static const Bit kBits[] = {
        {3, 0x08, GcA},       {3, 0x04, GcB},  {3, 0x02, GcX},    {3, 0x01, GcY},     {3, 0x40, GcZ},
        {5, 0x40, GcZ},       {3, 0x80, GcR},  {5, 0x80, GcL},    {4, 0x02, GcStart}, {4, 0x10, GcHome},
        {4, 0x20, GcCapture}, {5, 0x02, GcUp}, {5, 0x01, GcDown}, {5, 0x08, GcLeft},  {5, 0x04, GcRight},
    };
    std::uint32_t b = 0;
    for (const Bit &k : kBits)
        if (r[k.byte] & k.mask)
            b |= k.button;
    s.buttons = b;
    s.raw_stick[0] = low12(r + 6);
    s.raw_stick[1] = high12(r + 6);
    s.raw_stick[2] = low12(r + 9);
    s.raw_stick[3] = high12(r + 9);
    s.lx = axis(s.raw_stick[0], cal, 0);
    s.ly = axis(s.raw_stick[1], cal, 1);
    s.rx = axis(s.raw_stick[2], cal, 2);
    s.ry = axis(s.raw_stick[3], cal, 3);
    s.lt = (b & GcL) ? 1.0f : 0.0f;
    s.rt = (b & GcR) ? 1.0f : 0.0f;
    s.raw_trigger[0] = (b & GcL) ? 255 : 0;
    s.raw_trigger[1] = (b & GcR) ? 255 : 0;
    return true;
}
} // namespace porpoise::switchpro

#if defined(PORPOISE_DESKTOP)
namespace porpoise::switchpro
{
void start() {}
bool close_for_exit(unsigned) { return true; }
bool connected() { return false; }
Status status() { return {}; }
ns2gc::Pad pad() { return {}; }
bool take_home_press() { return false; }
void set_rumble(bool) {}
void test_rumble(unsigned) {}
} // namespace porpoise::switchpro
#else

#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include "porpoise_dolphinbar.hpp" /* the controllers' log */
#include "porpoise_hidapi.h"
#include "title_threads.hpp"

namespace porpoise::switchpro
{
namespace
{
std::mutex g_lock;
Status g_status;
std::atomic<bool> g_started{false}, g_run{false}, g_finished{true};
std::atomic<bool> g_rumble_want{false};
std::atomic<std::uint64_t> g_test_rumble_until{0}, g_home_at{0};
std::atomic<bool> g_home_taken{true};

std::uint64_t now_ms()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return std::uint64_t(t.tv_sec) * 1000u + std::uint64_t(t.tv_nsec) / 1000000u;
}

std::string hex(const std::uint8_t *p, int n)
{
    std::string s;
    char b[4];
    for (int i = 0; i < n; ++i)
    {
        std::snprintf(b, sizeof b, "%02x", p[i]);
        s += b;
    }
    return s;
}

/* The rumble bytes for one motor: 320 Hz high band and 160 Hz low band at 80 %
 * (dekuNukem's rumble notes), or still. */
const std::uint8_t kRumbleOn[4] = {0x00, 0xb5, 0x40, 0x6d};
const std::uint8_t kRumbleOff[4] = {0x00, 0x01, 0x40, 0x40};

struct Conn
{
    hid_device *h = nullptr;
    std::string node;
    unsigned packet = 0;
    bool rumble_on = false;
    std::uint64_t rumble_next = 0;
    Calibration cal;
    std::uint8_t in[64];
};

bool write64(Conn &l, const std::uint8_t *data, int length)
{
    std::uint8_t out[64] = {};
    std::memcpy(out, data, std::size_t(std::min(length, 64)));
    return hid_write(l.h, out, sizeof out) >= 0;
}

/* A report from it within ms that passes want, into l.in. */
template <typename F> int read_until(Conn &l, unsigned ms, F want)
{
    const std::uint64_t until = now_ms() + ms;
    while (now_ms() < until)
    {
        const int n = hid_read_timeout(l.h, l.in, sizeof l.in, 10);
        if (n < 0)
            return -1;
        if (n > 0 && want(l.in, n))
            return n;
    }
    return 0;
}

/* 0x80: the USB-only commands (handshake, high speed, force USB). */
bool proprietary(Conn &l, std::uint8_t id, bool reply)
{
    const std::uint8_t p[2] = {0x80, id};
    for (int tries = 0; tries < 3; ++tries)
    {
        if (!write64(l, p, 2))
            return false;
        if (!reply || read_until(l, 120, [&](const std::uint8_t *r, int n) { return n >= 2 && r[0] == 0x81 && r[1] == id; }) > 0)
            return true;
    }
    return false;
}

/* 0x01: rumble and a sub-command; its reply (0x21) is in l.in. */
bool subcommand(Conn &l, std::uint8_t id, const std::uint8_t *data, int length, unsigned spi_address = ~0u)
{
    std::uint8_t p[64] = {0x01, std::uint8_t(l.packet++ & 0x0f)};
    std::memcpy(p + 2, kRumbleOff, 4);
    std::memcpy(p + 6, kRumbleOff, 4);
    p[10] = id;
    if (length > 0)
        std::memcpy(p + 11, data, std::size_t(std::min(length, 50)));
    for (int tries = 0; tries < 3; ++tries)
    {
        if (!write64(l, p, 11 + length))
            return false;
        const int n = read_until(l, 150, [&](const std::uint8_t *r, int len) {
            if (len < 15 || r[0] != 0x21 || r[14] != id || !(r[13] & 0x80))
                return false;
            if (spi_address != ~0u && (len < 20 || unsigned(r[15] | r[16] << 8 | r[17] << 16 | r[18] << 24) != spi_address))
                return false;
            return true;
        });
        if (n > 0)
            return true;
        if (n < 0)
            return false;
    }
    return false;
}

bool read_flash(Conn &l, unsigned address, int length, std::uint8_t *out)
{
    const std::uint8_t d[5] = {std::uint8_t(address), std::uint8_t(address >> 8), std::uint8_t(address >> 16),
                               std::uint8_t(address >> 24), std::uint8_t(length)};
    if (!subcommand(l, 0x10, d, 5, address))
        return false;
    std::memcpy(out, l.in + 20, std::size_t(length));
    return true;
}

void publish_link(ns2gc::Link link, const std::string &step = {})
{
    std::lock_guard<std::mutex> g(g_lock);
    g_status.link = link;
    if (!step.empty())
        g_status.failed_step = step;
}

void service_rumble(Conn &l)
{
    const std::uint64_t t = now_ms();
    const bool want = g_rumble_want.load() || t < g_test_rumble_until.load();
    if (want == l.rumble_on && (!want || t < l.rumble_next))
        return;
    std::uint8_t p[10] = {0x10, std::uint8_t(l.packet++ & 0x0f)};
    std::memcpy(p + 2, want ? kRumbleOn : kRumbleOff, 4);
    std::memcpy(p + 6, want ? kRumbleOn : kRumbleOff, 4);
    write64(l, p, 10);
    l.rumble_on = want;
    l.rumble_next = t + 50; /* it stops by itself: sent again while it's on */
}

/* Set up what was found: false when it doesn't answer as one. */
bool set_up(Conn &l)
{
    publish_link(ns2gc::Link::Starting);
    /* The handshake: a Pro Controller answers; some made for it (8BitDo's)
     * skip high speed. One that answers nothing may still send its reports. */
    const bool usb = proprietary(l, 0x02, true);
    if (usb)
    {
        proprietary(l, 0x03, true);
        proprietary(l, 0x02, true);
        proprietary(l, 0x04, false);
    }
    dolphinbar::log("switchpro: %s: USB handshake %s", l.node.c_str(), usb ? "answered" : "not answered");
    std::uint8_t d[32] = {};
    /* The sticks' calibration: the player's own, else the factory's. */
    bool left = false, right = false;
    if (read_flash(l, 0x8010, 22, d))
    {
        if (d[0] == 0xb2 && d[1] == 0xa1)
            left = parse_left_calibration(d + 2, l.cal);
        if (d[11] == 0xb2 && d[12] == 0xa1)
            right = parse_right_calibration(d + 13, l.cal);
    }
    if ((!left || !right) && read_flash(l, 0x603d, 18, d))
    {
        if (!left)
            left = parse_left_calibration(d, l.cal);
        if (!right)
            right = parse_right_calibration(d + 9, l.cal);
    }
    dolphinbar::log("switchpro: %s: stick calibration %s / %s (left %d %d, right %d %d)", l.node.c_str(),
                    left ? "read" : "default", right ? "read" : "default", l.cal.centre[0], l.cal.centre[1],
                    l.cal.centre[2], l.cal.centre[3]);
    const std::uint8_t full = 0x30, on = 0x01, player1 = 0x01;
    const bool mode = subcommand(l, 0x03, &full, 1);
    const bool rumble = subcommand(l, 0x48, &on, 1);
    subcommand(l, 0x30, &player1, 1);
    dolphinbar::log("switchpro: %s: full reports %s, rumble %s", l.node.c_str(), mode ? "on" : "not confirmed",
                    rumble ? "on" : "not confirmed");
    {
        std::lock_guard<std::mutex> g(g_lock);
        g_status.stick_calibration = left && right;
        g_status.commands_sent = 3;
        g_status.commands_ok = int(mode) + int(rumble) + 1;
    }
    return true;
}

void *thread_main(void *)
{
    dolphinbar::log("switchpro: looking for a Switch Pro Controller (057e:2009) or an adapter set to Switch");
    hid_init();
    while (g_run)
    {
        /* Look for one. */
        std::string path, product;
        if (hid_device_info *list = hid_enumerate(kVendor, kProduct))
        {
            path = list->path;
            if (list->product_string)
                for (const wchar_t *c = list->product_string; *c; ++c)
                    product += char(*c < 0x80 ? *c : '?');
            hid_free_enumeration(list);
        }
        if (path.empty())
        {
            for (int k = 0; k < 20 && g_run; ++k)
                ::usleep(50000);
            continue;
        }
        Conn l;
        l.node = path.substr(0, path.find(':'));
        dolphinbar::log("switchpro: found on /dev/%s: \"%s\"", l.node.c_str(), product.c_str());
        {
            std::lock_guard<std::mutex> g(g_lock);
            const std::uint32_t gen = g_status.generation + 1;
            g_status = Status{};
            g_status.generation = gen;
            g_status.model = ns2gc::Model::Pro;
            g_status.link = ns2gc::Link::Opening;
            g_status.node = l.node;
            g_status.product = product.empty() ? "Pro Controller" : product;
        }
        l.h = hid_open_path(path.c_str());
        if (!l.h)
        {
            dolphinbar::log("switchpro: /dev/%s couldn't be opened", l.node.c_str());
            publish_link(ns2gc::Link::Failed, "opening it");
            for (int k = 0; k < 100 && g_run; ++k)
                ::usleep(50000);
            continue;
        }
        set_up(l);
        /* Its reports, until it's unplugged. */
        std::uint64_t first = 0, rate_since = now_ms(), last = now_ms();
        const std::uint64_t set_up_at = rate_since;
        std::uint32_t count = 0, prev = 0;
        bool asked_again = false;
        while (g_run)
        {
            const int n = hid_read_timeout(l.h, l.in, sizeof l.in, 8);
            const std::uint64_t t = now_ms();
            if (n < 0)
            {
                dolphinbar::log("switchpro: /dev/%s: read failed: unplugged", l.node.c_str());
                break;
            }
            if (n > 0)
            {
                std::lock_guard<std::mutex> g(g_lock);
                if (decode_report(l.in, n, l.cal, g_status))
                {
                    if (g_status.link != ns2gc::Link::Ready)
                    {
                        g_status.link = ns2gc::Link::Ready;
                        dolphinbar::log("switchpro: first input report, %d bytes: %s", n, hex(l.in, std::min(n, 16)).c_str());
                    }
                    if (!first)
                        first = t;
                    ++g_status.reports;
                    ++count;
                    last = t;
                    if ((g_status.buttons & GcHome) && !(prev & GcHome))
                    {
                        g_home_at = t;
                        g_home_taken = false;
                    }
                    prev = g_status.buttons;
                }
            }
            if (t - rate_since >= 1000)
            {
                std::lock_guard<std::mutex> g(g_lock);
                g_status.report_rate = float(count) * 1000.0f / float(t - rate_since);
                count = 0;
                rate_since = t;
            }
            {
                std::lock_guard<std::mutex> g(g_lock);
                g_status.last_report_age = first ? double(t - last) / 1000.0 : -1.0;
            }
            /* Nothing for 2 s after the set-up: asked for its reports once more. */
            if (!first && !asked_again && t - set_up_at > 2000)
            {
                asked_again = true;
                const std::uint8_t full = 0x30;
                subcommand(l, 0x03, &full, 1);
            }
            service_rumble(l);
        }
        const std::uint8_t off[10] = {0x10, 0, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40};
        write64(l, off, 10);
        hid_close(l.h);
        {
            std::lock_guard<std::mutex> g(g_lock);
            const std::uint32_t gen = g_status.generation + 1;
            g_status = Status{};
            g_status.generation = gen;
        }
    }
    g_finished = true;
    return nullptr;
}
} // namespace

void start()
{
    if (g_started.exchange(true))
        return;
    g_run = true;
    g_finished = false;
    pthread_t t{};
    if (create_title_thread(&t, &thread_main, nullptr) != 0)
    {
        g_finished = true;
        return;
    }
    pthread_detach(t);
}

bool close_for_exit(unsigned max_ms)
{
    if (!g_started)
        return true;
    g_run = false;
    const std::uint64_t until = now_ms() + max_ms;
    while (!g_finished && now_ms() < until)
        ::usleep(2000);
    return g_finished;
}

bool connected()
{
    std::lock_guard<std::mutex> g(g_lock);
    return g_status.link == ns2gc::Link::Ready;
}

Status status()
{
    std::lock_guard<std::mutex> g(g_lock);
    return g_status;
}

ns2gc::Pad pad()
{
    ns2gc::Pad p;
    std::lock_guard<std::mutex> g(g_lock);
    const Status &s = g_status;
    if (s.link != ns2gc::Link::Ready)
        return p;
    auto stick = [](float v) { return std::int16_t(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f)); };
    p.connected = true;
    p.buttons = s.buttons;
    p.lx = stick(s.lx);
    p.ly = stick(-s.ly);
    p.rx = stick(s.rx);
    p.ry = stick(-s.ry);
    p.lt = std::int16_t(std::lround(s.lt * 32767.0f));
    p.rt = std::int16_t(std::lround(s.rt * 32767.0f));
    return p;
}

bool take_home_press()
{
    if (g_home_taken.load() || now_ms() - g_home_at.load() > 500)
        return false;
    return !g_home_taken.exchange(true);
}

void set_rumble(bool on) { g_rumble_want = on; }
void test_rumble(unsigned ms) { g_test_rumble_until = now_ms() + ms; }
} // namespace porpoise::switchpro
#endif
