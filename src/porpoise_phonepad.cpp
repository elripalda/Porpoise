/* Porpoise - phones as Wii Remotes (porpoise_phonepad.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_phonepad.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
#include <mutex>
#include <string>
#include <vector>

namespace porpoise::phonepad
{
/* ---- the protocol ------------------------------------------------------------------------ */
namespace
{
/* SHA-1 (RFC 3174), only for the handshake. */
struct Sha1
{
    std::uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::uint8_t block[64];
    std::size_t used = 0;
    std::uint64_t bits = 0;

    static std::uint32_t rol(std::uint32_t v, int n) { return (v << n) | (v >> (32 - n)); }
    void compress()
    {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = std::uint32_t(block[i * 4]) << 24 | std::uint32_t(block[i * 4 + 1]) << 16 |
                   std::uint32_t(block[i * 4 + 2]) << 8 | block[i * 4 + 3];
        for (int i = 16; i < 80; ++i)
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i)
        {
            std::uint32_t f, k;
            if (i < 20)
                f = (b & c) | (~b & d), k = 0x5A827999;
            else if (i < 40)
                f = b ^ c ^ d, k = 0x6ED9EBA1;
            else if (i < 60)
                f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
            else
                f = b ^ c ^ d, k = 0xCA62C1D6;
            const std::uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d, d = c, c = rol(b, 30), b = a, a = t;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
    }
    void add(const std::uint8_t *p, std::size_t n)
    {
        for (std::size_t i = 0; i < n; ++i)
        {
            block[used++] = p[i];
            bits += 8;
            if (used == 64)
            {
                compress();
                used = 0;
            }
        }
    }
    void finish(std::uint8_t out[20])
    {
        const std::uint64_t total = bits;
        const std::uint8_t one = 0x80, zero = 0;
        add(&one, 1);
        while (used != 56)
            add(&zero, 1);
        std::uint8_t len[8];
        for (int i = 0; i < 8; ++i)
            len[i] = std::uint8_t(total >> (56 - 8 * i));
        add(len, 8);
        for (int i = 0; i < 5; ++i)
            for (int j = 0; j < 4; ++j)
                out[i * 4 + j] = std::uint8_t(h[i] >> (24 - 8 * j));
    }
};

std::string base64(const std::uint8_t *p, std::size_t n)
{
    static const char kAbc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    for (std::size_t i = 0; i < n; i += 3)
    {
        const std::uint32_t v = std::uint32_t(p[i]) << 16 | (i + 1 < n ? std::uint32_t(p[i + 1]) << 8 : 0) |
                                (i + 2 < n ? p[i + 2] : 0);
        s += kAbc[(v >> 18) & 63];
        s += kAbc[(v >> 12) & 63];
        s += i + 1 < n ? kAbc[(v >> 6) & 63] : '=';
        s += i + 2 < n ? kAbc[v & 63] : '=';
    }
    return s;
}
} // namespace

std::string accept_key(const std::string &key)
{
    const std::string k = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    Sha1 sha;
    sha.add(reinterpret_cast<const std::uint8_t *>(k.data()), k.size());
    std::uint8_t d[20];
    sha.finish(d);
    return base64(d, 20);
}

bool parse_message(const std::string &m, float &x, float &y, bool &down)
{
    int ix = 0, iy = 0, id = 0;
    if (std::sscanf(m.c_str(), "p %d %d %d", &ix, &iy, &id) != 3)
        return false;
    x = std::clamp(float(ix) / 5000.0f - 1.0f, -1.0f, 1.0f);
    y = std::clamp(float(iy) / 5000.0f - 1.0f, -1.0f, 1.0f);
    down = id != 0;
    return true;
}
bool parse_buttons(const std::string &m, std::uint32_t &mask)
{
    unsigned v = 0;
    if (std::sscanf(m.c_str(), "b %u", &v) != 1)
        return false;
    mask = v & 0xfffu; /* (A .. shake) */
    return true;
}

std::string form_field(const std::string &body, const char *name)
{
    const std::string key = std::string(name) + "=";
    std::size_t at = 0;
    while (at < body.size() && body.compare(at, key.size(), key) != 0)
    {
        at = body.find('&', at);
        if (at == std::string::npos)
            return {};
        ++at;
    }
    if (at >= body.size())
        return {};
    std::string out;
    const auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    for (std::size_t i = at + key.size(); i < body.size() && body[i] != '&'; ++i)
    {
        if (body[i] == '%' && i + 2 < body.size() && hex(body[i + 1]) >= 0 && hex(body[i + 2]) >= 0)
        {
            const char c = char(hex(body[i + 1]) * 16 + hex(body[i + 2]));
            if (static_cast<unsigned char>(c) >= 32 && c != 127) /* (no control characters) */
                out += c;
            i += 2;
        }
        else
            out += body[i] == '+' ? ' ' : body[i];
    }
    return out;
}

int page_player(const std::string &req)
{
    if (req.size() > 6 && req.compare(0, 5, "GET /") == 0 && req[5] >= '1' && req[5] < '1' + kPhones &&
        (req[6] == ' ' || req[6] == '?'))
        return req[5] - '1';
    return -1;
}

void parse_join(const std::string &req, int &player, std::string &id)
{
    player = -1;
    id.clear();
    const std::string line = req.substr(0, req.find_first_of("\r\n"));
    const std::size_t p = line.find("?p=");
    if (p != std::string::npos && p + 3 < line.size() && line[p + 3] >= '1' && line[p + 3] < '1' + kPhones)
        player = line[p + 3] - '1';
    const std::size_t i = line.find("&id=");
    if (i == std::string::npos || line.size() < i + 4 + 16)
        return;
    const std::string v = line.substr(i + 4, 16);
    if (v.find_first_not_of("0123456789abcdef") == std::string::npos)
        id = v;
}

std::string url(int player)
{
    const std::string base = url();
    return base.empty() || player < 0 || player >= kPhones ? base : base + "/" + std::to_string(player + 1);
}

int next_free()
{
    for (int k = 0; k < kPhones; ++k)
        if (!player_connected(k))
            return k;
    return -1;
}
} // namespace porpoise::phonepad

#if defined(PORPOISE_DESKTOP)
namespace porpoise::phonepad
{
void set_enabled(bool) {}
bool enabled() { return false; }
#ifdef PORPOISE_UI_PREVIEW
std::string url() { return "http://192.168.1.20:8866"; } /* (tools/ui-preview: the code drawn) */
#else
std::string url() { return {}; }
#endif
bool connected() { return false; }
int phones() { return 0; }
bool player_connected(int) { return false; }
bool pointer(int, float &, float &) { return false; }
std::uint32_t buttons(int) { return 0; }
Stats stats(int) { return {}; }
void set_smoothing(int) {}
int smoothing() { return 2; }
bool motion(int, float *, float *) { return false; }
void set_hold(int, int) {}
#ifdef PORPOISE_UI_PREVIEW
bool g_preview_signin_seen = false;
bool signin_seen() { return g_preview_signin_seen; }
std::string signin_url() { return "https://192.168.1.20:8866/signin"; }
#else
bool signin_seen() { return false; }
std::string signin_url() { return {}; }
#endif
void open_signin(const SignInText &) {}
void close_signin() {}
bool take_signin(std::string &, std::string &) { return false; }
void signin_state(int, const std::string &) {}
} // namespace porpoise::phonepad
#else

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MBEDTLS_CONFIG_FILE "porpoise_mbedtls_config.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/ecp.h"
#include "mbedtls/entropy.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/ssl.h"
#include "mbedtls/oid.h"
#include "mbedtls/x509_crt.h"

#include "porpoise_debuglog.hpp"
#include "porpoise_paths.hpp"
#include "title_threads.hpp"

/* Mbed TLS's secure zeroize (third_party/mbedtls/ps5: no explicit_bzero to import). */
extern "C" void mbedtls_platform_zeroize(void *buf, size_t len)
{
    volatile unsigned char *p = static_cast<volatile unsigned char *>(buf);
    while (len--)
        *p++ = 0;
}

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace porpoise::phonepad
{
namespace
{
std::atomic<bool> g_want{false}, g_running{false}, g_secure{false};
/* Each player's phone, as its page last said. */
struct Phone
{
    std::atomic<bool> here{false};
    std::atomic<std::uint32_t> buttons{0};
    float x = 0, y = 0;
    bool down = false;
    std::uint64_t up_ms = 0;
    /* the link, for the test screen */
    std::uint64_t last_ms = 0, window_ms = 0;
    int count = 0, gap = 0;
    float rate = 0;
    int max_gap = 0;
    std::atomic<int> sensor_hz{0};
    float accel[3] = {0, 0, 0}, gyro[3] = {0, 0, 0};
    std::uint64_t motion_ms = 0;
};
Phone g_phone[kPhones];
std::atomic<int> g_smoothing{2};
std::atomic<int> g_hold[kPhones];
std::mutex g_lock; /* (x, y, down, up_ms) */

/* 5.5: signing in on the phone. */
struct SignIn
{
    std::mutex m;
    bool open = false, sent = false;
    int state = 0;
    std::string message, user, password;
    SignInText text;
    std::uint64_t seen_ms = 0;
};
SignIn g_sign;

void wipe(std::string &s)
{
    if (!s.empty())
        mbedtls_platform_zeroize(&s[0], s.size());
    s.clear();
}

std::uint64_t now_ms()
{
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return std::uint64_t(t.tv_sec) * 1000u + std::uint64_t(t.tv_nsec) / 1000000u;
}

/* The page: a Wii Remote on the phone (5.1). Its buttons are player 1's
 * Remote's; Tilt points with the phone's own turning (the secure page only),
 * a shake shakes; Touch Pad is the phone's screen as the TV, a finger as the
 * pointer. White or black, as the player likes it. */
const char kPage[] = R"PAGE(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,minimum-scale=1,user-scalable=no,viewport-fit=cover">
<meta name="apple-mobile-web-app-capable" content="yes">
<meta name="mobile-web-app-capable" content="yes">
<meta name="theme-color" content="#dfe2e8">
<meta name="apple-mobile-web-app-status-bar-style" content="black-translucent">
<title>Porpoise Remote</title>
<style>
:root{--u:4px;--body:#f1f2f5;--bodyHi:#f7f8fa;--btn:#f6f7f9;--btnHi:#ffffff;--btnLo:#e4e6eb;--btnEdge:#c3c7d0;--ink:#5a5f6a;--shadow:rgba(20,26,40,.2);--pad:#f4f5f7;--rim:inset 0 1.5px 0 rgba(255,255,255,.8),inset 0 -2px 3px rgba(0,0,0,.07);--bodyRim:inset 0 1.5px 0 rgba(255,255,255,.9),inset 0 0 0 1px rgba(255,255,255,.5),inset 0 -3px 8px rgba(40,50,70,.08);--aTop:#fdfdfe;--aMid:#eef0f4;--aLo:#dcdfe6;--aRim:rgba(255,255,255,.95);--aWell:#e4e6eb;--aWellEdge:#c5c9d2;--aCatch:rgba(255,255,255,.95);--aShade:rgba(110,120,140,.22);--aInk:#9a9fa9;--aLetter:rgba(255,255,255,.9)}
.black{--body:#1a1b1e;--bodyHi:#1e1f23;--btn:#25272b;--btnHi:#2c2e33;--btnLo:#1d1e22;--btnEdge:#0a0b0c;--ink:#d2d5db;--shadow:rgba(0,0,0,.55);--pad:#232529;--rim:inset 0 1px 0 rgba(255,255,255,.09);--bodyRim:inset 0 1px 0 rgba(255,255,255,.07),inset 0 0 0 1px rgba(255,255,255,.04);--aTop:#3a3d44;--aMid:#2b2d32;--aLo:#202125;--aRim:rgba(255,255,255,.14);--aWell:#0f1012;--aWellEdge:#2a2c31;--aCatch:rgba(255,255,255,.07);--aShade:rgba(0,0,0,.4);--aInk:#d6d9df;--aLetter:rgba(0,0,0,.6)}
*{box-sizing:border-box;touch-action:none;-webkit-tap-highlight-color:transparent}
html{background:#dfe2e8;color-scheme:light}html.black{background:#0b0c0e;color-scheme:dark}
html,body{margin:0;height:100%;color:#c9d3ff;font:600 15px -apple-system,system-ui,sans-serif;
overflow:hidden;position:fixed;inset:0;-webkit-user-select:none;user-select:none;-webkit-touch-callout:none;-webkit-text-size-adjust:100%}
/* the Remote: the whole screen, along its long side; its parts in --u (set from the screen's size) */
#stage{position:fixed;left:calc(env(safe-area-inset-left) + 8px);right:calc(env(safe-area-inset-right) + 8px);
top:calc(env(safe-area-inset-top) + 6px);bottom:calc(env(safe-area-inset-bottom) + 6px)}
#remote{position:absolute;background:linear-gradient(180deg,var(--bodyHi),var(--body));border-radius:calc(var(--u)*8);
box-shadow:0 12px 34px var(--shadow),var(--bodyRim);display:flex;flex-direction:column;align-items:center;padding:calc(var(--u)*5) 0}
.t{display:block;transition:transform .2s}.side .t{transform:rotate(90deg)}
.b{position:relative;display:flex;align-items:center;justify-content:center;color:var(--ink);
background:linear-gradient(180deg,var(--btnHi) 0,var(--btn) 45%,var(--btnLo) 100%);border:1px solid var(--btnEdge);
box-shadow:0 calc(var(--u)*.8) 0 var(--btnEdge),0 calc(var(--u)*1.6) calc(var(--u)*2.6) var(--shadow),var(--rim);
transition:transform .05s,box-shadow .05s}
.b.down{transform:translateY(calc(var(--u)*.6));box-shadow:0 calc(var(--u)*.2) 0 var(--btnEdge),0 2px 4px var(--shadow),inset 0 2px 5px rgba(0,0,0,.18)}
#ptop{display:flex;width:100%;padding:0 calc(var(--u)*9);align-items:center;justify-content:space-between}
#power{width:calc(var(--u)*12);height:calc(var(--u)*12);border-radius:50%}
#power svg{width:55%;height:55%}
#status{display:flex;align-items:center;gap:calc(var(--u)*1.6);height:calc(var(--u)*7);padding:0 calc(var(--u)*2.6);border-radius:calc(var(--u)*3.5);
background:rgba(128,134,148,.14);font:700 calc(var(--u)*2.7)/1 -apple-system,system-ui,sans-serif;color:var(--ink)}
#link{width:calc(var(--u)*1.8);height:calc(var(--u)*1.8);border-radius:50%;background:#e0a23a}#link.on{background:#35c47c}
#dpad{position:relative;width:calc(var(--u)*38);height:calc(var(--u)*38);margin-top:calc(var(--u)*2);
filter:drop-shadow(0 calc(var(--u)*.7) 0 var(--btnEdge)) drop-shadow(0 0 .6px var(--btnEdge)) drop-shadow(0 calc(var(--u)*1.4) calc(var(--u)*2) var(--shadow))}
#dpad .cross{position:absolute;inset:0;background:linear-gradient(180deg,var(--btnHi),var(--pad) 40%,var(--btnLo));
clip-path:polygon(34% 2%,66% 2%,66% 34%,98% 34%,98% 66%,66% 66%,66% 98%,34% 98%,34% 66%,2% 66%,2% 34%,34% 34%)}
#dpad .z{position:absolute;width:34%;height:34%;z-index:2;display:flex;align-items:center;justify-content:center}
#dpad .z i{display:block;width:30%;height:3px;border-radius:2px;background:var(--ink);opacity:.35}
#dpad .z.down i{opacity:1}
#up{left:33%;top:0}#down{left:33%;bottom:0}#left{left:0;top:33%}#right{right:0;top:33%}
#up i,#down i{width:3px!important;height:30%!important}
#A{width:calc(var(--u)*28);height:calc(var(--u)*28);border-radius:50%;margin-top:calc(var(--u)*4);
font:400 calc(var(--u)*8.5)/1 -apple-system,system-ui,sans-serif;color:var(--aInk);text-shadow:0 1px 0 var(--aLetter);
border:1px solid var(--aRim);
background:radial-gradient(circle at 50% 30%,var(--aTop) 0,var(--aMid) 58%,var(--aLo) 100%);
box-shadow:0 0 0 calc(var(--u)*.9) var(--aWell),0 0 0 calc(var(--u)*1.1) var(--aWellEdge),0 calc(var(--u)*1.6) calc(var(--u)*2.6) var(--shadow),
inset 0 calc(var(--u)*-1.3) calc(var(--u)*1.8) var(--aCatch),inset 0 calc(var(--u)*1.1) calc(var(--u)*2.2) var(--aShade)}
#A.down{transform:translateY(calc(var(--u)*.4)) scale(.985);box-shadow:0 0 0 calc(var(--u)*.9) var(--aWell),0 0 0 calc(var(--u)*1.1) var(--aWellEdge),
inset 0 calc(var(--u)*-.6) calc(var(--u)*1.2) var(--aCatch),inset 0 calc(var(--u)*1.8) calc(var(--u)*3) var(--aShade)}
#B{width:calc(var(--u)*44);height:calc(var(--u)*12);border-radius:calc(var(--u)*6);margin-top:calc(var(--u)*4.5);
font:700 calc(var(--u)*4.6)/1 -apple-system,system-ui,sans-serif}
#row{display:flex;width:calc(var(--u)*70);justify-content:space-between;align-items:center;margin-top:calc(var(--u)*5)}
.small{width:calc(var(--u)*15);height:calc(var(--u)*15);border-radius:50%;font:600 calc(var(--u)*6)/1 -apple-system,system-ui,sans-serif}
#home svg{width:46%;height:46%}
#theme span{display:flex;width:100%;height:100%;align-items:center;justify-content:center}
#grill{display:grid;grid-template-columns:repeat(3,calc(var(--u)*1.6));gap:calc(var(--u)*1.8) calc(var(--u)*2.4);margin-top:auto}
#grill i{width:calc(var(--u)*1.6);height:calc(var(--u)*1.6);border-radius:50%;background:#0d0e10;opacity:.6}
.num{width:calc(var(--u)*16);height:calc(var(--u)*16);border-radius:50%;font:600 calc(var(--u)*6)/1 -apple-system,system-ui,sans-serif}
#one{margin-top:auto}#two{margin-top:calc(var(--u)*3.5)}
#leds{display:flex;gap:calc(var(--u)*6);justify-content:center;margin-top:calc(var(--u)*4.5)}
#leds i{width:calc(var(--u)*2.4);height:calc(var(--u)*2.4);border-radius:2px;background:#15161a;box-shadow:inset 0 0 0 1px rgba(255,255,255,.12)}
#leds i.on{background:#2b7de9;box-shadow:0 0 calc(var(--u)*2.5) #2b7de9}
#tools{display:flex;gap:calc(var(--u)*2.4);margin-top:calc(var(--u)*4.5)}
.chip{width:calc(var(--u)*10.5);height:calc(var(--u)*10.5);padding:0;border-radius:50%;border:1px solid var(--btnEdge);
background:linear-gradient(180deg,var(--btnHi) 0,var(--btn) 45%,var(--btnLo) 100%);color:var(--ink);display:flex;align-items:center;justify-content:center;
box-shadow:0 calc(var(--u)*.6) 0 var(--btnEdge),0 calc(var(--u)*1.2) calc(var(--u)*2) var(--shadow),var(--rim);transition:transform .05s,box-shadow .05s}
.chip svg{width:54%;height:54%}
.chip:active{transform:translateY(calc(var(--u)*.5));box-shadow:0 calc(var(--u)*.15) 0 var(--btnEdge),0 2px 4px var(--shadow),inset 0 2px 5px rgba(0,0,0,.18)}
.chip.on{color:#2b7de9}
#theme .sun{display:none}.black #theme .sun{display:flex}.black #theme .moon{display:none}
/* the touch pad */
#pad{position:fixed;inset:0;display:none;flex-direction:column;align-items:center;justify-content:center;gap:16px;padding:16px}
#tv{position:relative;width:min(100%,calc((100% - 80px)*16/9));aspect-ratio:16/9;border-radius:22px;background:var(--well);box-shadow:inset 0 2px 10px var(--cshadow);max-height:80%}
#dot{position:absolute;width:34px;height:34px;margin:-17px 0 0 -17px;border-radius:50%;left:50%;top:50%;
border:3px solid #2b7de9;box-shadow:0 0 0 6px rgba(43,125,233,.18);opacity:.4}
#dot.down{opacity:1}
#padback{height:54px;padding:0 26px;border-radius:99px;border:none;background:var(--pill);color:var(--pillInk);font:700 16px -apple-system,system-ui,sans-serif;box-shadow:0 6px 18px var(--cshadow)}
body.touch #remote{display:none}body.touch #pad{display:flex}
/* sheets: the guide, calibration, trusting Porpoise: Porpoise's glass */
:root{--sheet:rgba(226,229,235,.7);--card:rgba(255,255,255,.86);--cardEdge:rgba(255,255,255,.95);--head:#3a3e45;--text:#5a5f6a;
--pill:#fff;--pillInk:#3a3e45;--mainBg:#3a3e45;--mainInk:#fff;--well:#e3e6ec;--cshadow:rgba(40,50,70,.22)}
.black{--sheet:rgba(8,9,12,.72);--card:rgba(38,40,46,.92);--cardEdge:rgba(255,255,255,.1);--head:#f1f2f5;--text:#b9bdc6;
--pill:#34373e;--pillInk:#f1f2f5;--mainBg:#f1f2f5;--mainInk:#1b1c20;--well:#1b1c20;--cshadow:rgba(0,0,0,.6)}
body{background:#dfe2e8}body.black{background:#0b0c0e}
.sheet{position:fixed;inset:0;background:var(--sheet);-webkit-backdrop-filter:blur(14px);backdrop-filter:blur(14px);display:none;
align-items:flex-end;justify-content:center;z-index:5;padding:calc(env(safe-area-inset-top) + 16px) 14px calc(env(safe-area-inset-bottom) + 14px)}
.sheet.show{display:flex}
.card{width:min(100%,460px);max-height:100%;overflow:auto;touch-action:pan-y;background:var(--card);border:1px solid var(--cardEdge);
border-radius:30px;padding:24px 22px 20px;box-shadow:0 24px 60px var(--cshadow)}
.card *{touch-action:pan-y}
.card h2{margin:0 0 8px;color:var(--head);font:800 23px -apple-system,system-ui,sans-serif;letter-spacing:-.01em}
.card h3{margin:16px 0 4px;color:var(--head);font:800 12px -apple-system,system-ui,sans-serif;letter-spacing:.1em;text-transform:uppercase;opacity:.7}
.card p,.card li{color:var(--text);font:500 16px/1.45 -apple-system,system-ui,sans-serif;margin:8px 0}
.card b{color:var(--head)}
.card ol{padding-left:22px;margin:8px 0}
.card a{color:#2b7de9;font-weight:700}
.card .row{display:flex;gap:10px;margin-top:18px}
.card button{flex:1;height:56px;border-radius:99px;border:none;background:var(--pill);color:var(--pillInk);
font:700 17px -apple-system,system-ui,sans-serif;box-shadow:0 6px 18px var(--cshadow)}
.card button.main{background:var(--mainBg);color:var(--mainInk)}
.card button:active{transform:scale(.97)}
.card .line{display:flex;align-items:center;gap:14px;margin:6px 0 2px}
.card .line span{min-width:92px;text-align:right;color:var(--head);font:700 16px -apple-system,system-ui,sans-serif}
.card input[type=range]{flex:1;height:34px;accent-color:#2b7de9;touch-action:none;margin:0}
.card .pair{display:flex;gap:10px;margin:6px 0 0}
.card .pair label{flex:1;display:flex;flex-direction:column;gap:6px;color:var(--text);font:600 13px -apple-system,system-ui,sans-serif}
.card .pair input{width:100%;box-sizing:border-box;height:50px;border-radius:16px;border:none;background:var(--well);color:var(--head);
padding:0 16px;font:700 18px -apple-system,system-ui,sans-serif;box-shadow:inset 0 2px 6px var(--cshadow)}
.card .seg{display:flex;gap:10px;margin:6px 0 0}
.card .seg button{height:50px}.card .seg button.on{background:#2b7de9;color:#fff}
.card .row.one{margin-top:10px}
#calTv{position:relative;width:100%;aspect-ratio:16/9;border-radius:18px;background:var(--well);margin:14px 0 6px;box-shadow:inset 0 2px 8px var(--cshadow)}
#calTv:after{content:'TV';position:absolute;left:0;right:0;top:50%;margin-top:-34px;text-align:center;color:var(--text);opacity:.35;font-weight:800;font-size:13px;letter-spacing:.2em}
#calTarget{position:absolute;width:26px;height:26px;margin:-13px 0 0 -13px;border-radius:50%;background:#2b7de9;box-shadow:0 0 0 7px rgba(43,125,233,.22);transition:left .25s,top .25s}
#calDots{display:flex;gap:7px;justify-content:center;margin-top:12px}
#calDots i{width:8px;height:8px;border-radius:50%;background:var(--text);opacity:.25}#calDots i.on{opacity:1;background:#2b7de9}
#note{position:fixed;left:50%;top:calc(env(safe-area-inset-top) + 14px);transform:translateX(-50%);background:var(--card);color:var(--head);
padding:11px 18px;border-radius:99px;font-size:14px;font-weight:700;opacity:0;transition:opacity .2s;z-index:6;max-width:88vw;text-align:center;
pointer-events:none;box-shadow:0 10px 30px var(--cshadow)}
</style></head><body>
<div id="stage"><div id="remote">
 <div id="ptop">
  <div class="b" id="power" data-c="1"><svg class="t" viewBox="0 0 24 24"><path d="M12 3v8" stroke="#d6283a" stroke-width="2.6" stroke-linecap="round" fill="none"/><path d="M6.6 6.8a7.5 7.5 0 1 0 10.8 0" stroke="#d6283a" stroke-width="2.6" stroke-linecap="round" fill="none"/></svg></div>
  <div id="status" class="t"><i id="link"></i><span id="who">Porpoise</span></div>
 </div>
 <div id="dpad"><div class="cross"></div>
  <div class="z" id="up" data-k="7"><i></i></div><div class="z" id="down" data-k="8"><i></i></div>
  <div class="z" id="left" data-k="9"><i></i></div><div class="z" id="right" data-k="10"><i></i></div></div>
 <div class="b" id="A" data-k="0"><span class="t">A</span></div>
 <div class="b" id="B" data-k="1"><span class="t">B</span></div>
 <div id="row"><div class="b small" data-k="4"><span class="t">&minus;</span></div>
  <div class="b small" id="home" data-k="6"><svg class="t" viewBox="0 0 24 24"><path d="M4 11.5 12 5l8 6.5V20h-5.5v-5h-5v5H4z" fill="#2b7de9"/></svg></div>
  <div class="b small" data-k="5"><span class="t">+</span></div></div>
 <div id="grill"><i></i><i></i><i></i><i></i><i></i><i></i><i></i><i></i><i></i></div>
 <div class="b num" id="one" data-k="2"><span class="t">1</span></div>
 <div class="b num" id="two" data-k="3"><span class="t">2</span></div>
 <div id="leds"><i></i><i></i><i></i><i></i></div>
 <div id="tools"><button class="chip" id="tilt" aria-label="Tilt"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><rect x="8.2" y="4.5" width="7.6" height="15" rx="2" transform="rotate(18 12 12)"/><path d="M3.6 8.8a8.6 8.6 0 0 0 0 6.4M20.4 8.8a8.6 8.6 0 0 1 0 6.4"/></svg></button><button class="chip" id="touchpad" aria-label="Touch Pad"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M10 11.2V5.6a1.6 1.6 0 0 1 3.2 0v5.2l3.7.9a2 2 0 0 1 1.5 2.3l-.6 3.4a3.2 3.2 0 0 1-3.1 2.6h-2.4a3.2 3.2 0 0 1-2.6-1.4l-2.9-4.2a1.45 1.45 0 0 1 2.2-1.8z"/></svg></button>
  <button class="chip" id="rot" aria-label="Sideways"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M19.5 12a7.5 7.5 0 0 1-13.2 4.9M4.5 12a7.5 7.5 0 0 1 13.2-4.9"/><path d="M18.2 3.6v3.8h-3.8M5.8 20.4v-3.8h3.8"/></svg></button><button class="chip" id="theme" aria-label="Color"><span class="moon"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M19.6 14.4A8 8 0 1 1 9.6 4.4a6.4 6.4 0 0 0 10 10z"/></svg></span><span class="sun"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3.6"/><path d="M12 3v2.2M12 18.8V21M3 12h2.2M18.8 12H21M5.6 5.6l1.6 1.6M16.8 16.8l1.6 1.6M5.6 18.4l1.6-1.6M16.8 7.2l1.6-1.6"/></svg></span></button>
  <button class="chip" id="more" aria-label="Settings"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><path d="M10.24 2.87L13.76 2.87L14.10 5.22L15.31 5.72L17.22 4.30L19.70 6.78L18.28 8.69L18.78 9.90L21.13 10.24L21.13 13.76L18.78 14.10L18.28 15.31L19.70 17.22L17.22 19.70L15.31 18.28L14.10 18.78L13.76 21.13L10.24 21.13L9.90 18.78L8.69 18.28L6.78 19.70L4.30 17.22L5.72 15.31L5.22 14.10L2.87 13.76L2.87 10.24L5.22 9.90L5.72 8.69L4.30 6.78L6.78 4.30L8.69 5.72L9.90 5.22Z"/><circle cx="12" cy="12" r="2.9"/></svg></button><button class="chip" id="help" aria-label="Guide"><svg class="t" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="8.6"/><path d="M12 11.2v5.4"/><path d="M12 7.6v.1" stroke-width="2.6"/></svg></button></div>
</div></div>
<div id="pad"><div id="tv"><div id="dot"></div></div><button id="padback" data-t="back">Back to the Remote</button></div>

<div class="sheet" id="guide"><div class="card">
 <h2 data-t="title">Phone as Wii Remote</h2>
 <p data-t="guide1"><b>Set Up Pointing</b> takes about 15 seconds: you aim your phone at five spots on the TV. After that, the red button re-centers the pointer.</p>
 <p data-t="guide2">Along the bottom: pointing on or off, a touch pad, <b>sideways</b> for games that hold the Remote that way, light or dark, settings, and this guide.</p>
 <p><span data-t="tired">Tired of the "not private" warning?</span> <a href="#" id="trustLink" data-t="trust">Trust Porpoise</a></p>
 <div class="row"><button class="main" id="guideCal" data-t="setup">Set Up Pointing</button><button id="guideClose" data-t="notnow">Not Now</button></div>
</div></div>

<div class="sheet" id="trust"><div class="card">
 <h2 data-t="trust">Trust Porpoise</h2>
 <p data-t="cert">Your PS5 made its own certificate for this page. Install it once and the warning stops.</p>
 <p><a id="crt" href="/porpoise.crt" download="Porpoise.crt" data-t="download">Download the Certificate</a></p>
 <h3>iPhone</h3>
 <ol><li data-t="ios1">Tap the link, then Allow.</li><li data-t="ios2">Settings, General, VPN &amp; Device Management: tap Porpoise, Install.</li>
 <li data-t="ios3">Settings, General, About, Certificate Trust Settings: turn on Porpoise.</li></ol>
 <h3>Android</h3>
 <ol><li data-t="and1">Tap the link.</li><li data-t="and2">Settings, Security, Encryption &amp; credentials, Install a certificate, CA certificate: pick Porpoise.crt.</li></ol>
 <div class="row"><button id="trustClose" data-t="done">Done</button></div>
</div></div>

<div class="sheet" id="opts"><div class="card">
 <h2 data-t="settings">Settings</h2>
 <div class="row one"><button class="main" id="cal" data-t="setup">Set Up Pointing</button></div>
 <h3 id="playersT">Player</h3>
 <div class="row" id="players"><button>1</button><button>2</button><button>3</button><button>4</button></div>
 <h3 data-t="sens">Sensitivity</h3>
 <div class="line"><input type="range" id="sens" min="50" max="200" step="5" value="100"><span id="sensV">100%</span></div>
 <h3 data-t="smooth">Smoothing</h3>
 <div class="line"><input type="range" id="smooth" min="0" max="4" step="1" value="2"><span id="smoothV">Balanced</span></div>
 <h3 data-t="tvhead">TV Size and Distance</h3>
 <div class="pair"><label><span data-t="tvsize">TV Size (Inches)</span><input id="tvIn" type="number" inputmode="decimal" placeholder="55"></label>
 <label><span id="distL" data-t="distft">Distance (Feet)</span><input id="tvFt" type="number" inputmode="decimal" placeholder="8"></label></div>
 <div class="row"><button id="tvUse" data-t="use">Use This Size</button><button id="optsClose" data-t="done">Done</button></div>
</div></div>

<div class="sheet" id="calib"><div class="card">
 <h2 id="calTitle" data-t="setup">Set Up Pointing</h2>
 <p id="calText"></p>
 <div id="calTv"><div id="calTarget"></div></div>
 <div id="calDots"><i></i><i></i><i></i><i></i><i></i></div>
 <div class="row"><button class="main" id="calNext" data-t="there">I'm Pointing There</button><button id="calCancel" data-t="cancel">Cancel</button></div>
</div></div>
<label id="hap" style="position:fixed;left:-200px;top:0;opacity:0;pointer-events:none"><input type="checkbox" switch></label>
<div id="note"></div>
<script>
(function(){
/* the phone's own language, where Porpoise has it; English otherwise */
var EN={"trust":"Trust Porpoise","done":"Done","sens":"Sensitivity","smooth":"Smoothing","distm":"Distance (Meters)","there":"I'm Pointing There","player":"Player {n}","full":"Four phones are connected already","centered":"Pointer centered","sm0":"Quickest","sm1":"Quick","sm2":"Balanced","sm3":"Steady","sm4":"Steadiest","secure":"Pointing needs the secure page: open it from the code on your TV","denied1":"Motion was not allowed: allow it in your browser settings","denied2":"Motion was not allowed","cal1":"Hold your phone like a remote, its top toward the TV. Point at the <b>middle<\/b> of the TV.","cal2":"Now point at the <b>left edge<\/b> of the TV.","cal3":"Point at the <b>right edge<\/b>.","cal4":"Point at the <b>top edge<\/b>.","cal5":"Point at the <b>bottom edge<\/b>.","calfail":"That didn't take (saw {a}° across, {b}° up and down). Try again, turning the phone toward each edge","calok":"Pointing is set up","side":"Sideways: hold the phone with its top to the left","upright":"Upright","enterft":"Enter the TV's size in inches and your distance in feet","enterm":"Enter the TV's size in inches and your distance in meters","tvset":"Set. Point at the middle of the TV and press the red button"},L={"de":{"back":"Zurück zur Remote","title":"Handy als Wii-Remote","guide1":"<b>Zeiger einrichten<\/b> dauert etwa 15 Sekunden: Du richtest dein Handy auf fünf Stellen am TV. Danach zentriert die rote Taste den Zeiger neu.","guide2":"Unten in der Leiste: Zeiger ein oder aus, ein Touchpad, <b>quer<\/b> für Spiele, die die Remote so halten, hell oder dunkel, Einstellungen und diese Anleitung.","tired":"Genug von der Warnung „nicht privat“?","trust":"Porpoise vertrauen","setup":"Zeiger einrichten","notnow":"Nicht jetzt","cert":"Deine PS5 hat für diese Seite ein eigenes Zertifikat erstellt. Installiere es einmal, dann bleibt die Warnung aus.","download":"Zertifikat herunterladen","ios1":"Tippe auf den Link, dann auf „Zulassen“.","ios2":"Einstellungen, Allgemein, VPN und Geräteverwaltung: Tippe auf Porpoise, dann auf „Installieren“.","ios3":"Einstellungen, Allgemein, Info, Zertifikatsvertrauenseinstellungen: Schalte Porpoise ein.","and1":"Tippe auf den Link.","and2":"Einstellungen, Sicherheit, Verschlüsselung & Anmeldedaten, Zertifikat installieren, CA-Zertifikat: Wähle Porpoise.crt.","done":"Fertig","settings":"Einstellungen","sens":"Empfindlichkeit","smooth":"Glättung","tvhead":"TV-Größe und Abstand","tvsize":"TV-Größe (Zoll)","distft":"Abstand (Fuß)","distm":"Abstand (Meter)","use":"Diese Größe verwenden","there":"Ich zeige dorthin","cancel":"Abbrechen","player":"Spieler {n}","full":"Es sind schon vier Handys verbunden","centered":"Zeiger zentriert","sm0":"Am schnellsten","sm1":"Schnell","sm2":"Ausgewogen","sm3":"Gleichmäßig","sm4":"Am ruhigsten","secure":"Zum Zeigen brauchst du die sichere Seite: Öffne sie über den Code auf deinem TV","denied1":"Bewegungszugriff wurde nicht erlaubt: Erlaube ihn in den Browser-Einstellungen","denied2":"Bewegungszugriff wurde nicht erlaubt","cal1":"Halte dein Handy wie eine Fernbedienung, die Oberkante zum TV. Zeige auf die <b>Mitte<\/b> des TVs.","cal2":"Zeige jetzt auf den <b>linken Rand<\/b> des TVs.","cal3":"Zeige auf den <b>rechten Rand<\/b>.","cal4":"Zeige auf den <b>oberen Rand<\/b>.","cal5":"Zeige auf den <b>unteren Rand<\/b>.","calfail":"Das hat nicht geklappt ({a}° seitlich, {b}° nach oben und unten erkannt). Versuche es noch einmal und drehe das Handy dabei zu jedem Rand","calok":"Zeiger ist eingerichtet","side":"Quer: Halte das Handy mit der Oberkante nach links","upright":"Aufrecht","enterft":"Gib die TV-Größe in Zoll und deinen Abstand in Fuß ein","enterm":"Gib die TV-Größe in Zoll und deinen Abstand in Metern ein","tvset":"Eingestellt. Zeige auf die Mitte des TVs und drücke die rote Taste"},"es-419":{"back":"Volver al Wii Remote","title":"Celular como Wii Remote","guide1":"<b>Configurar el puntero<\/b> toma unos 15 segundos: apuntas con el celular a cinco puntos de la TV. Después, el botón rojo vuelve a centrar el puntero.","guide2":"En la parte de abajo: puntero activado o desactivado, un panel táctil, <b>de lado<\/b> para los juegos que usan el Wii Remote así, claro u oscuro, configuración y esta guía.","tired":"¿Te cansa el aviso de “no es privada”?","trust":"Confiar en Porpoise","setup":"Configurar el puntero","notnow":"Ahora no","cert":"Tu PS5 creó su propio certificado para esta página. Instálalo una vez y el aviso desaparece.","download":"Descargar el certificado","ios1":"Toca el enlace y luego Permitir.","ios2":"Configuración, General, VPN y administración de dispositivos: toca Porpoise y luego Instalar.","ios3":"Configuración, General, Información, Configuración de confianza de certificados: activa Porpoise.","and1":"Toca el enlace.","and2":"Configuración, Seguridad, Encriptación y credenciales, Instalar un certificado, Certificado de CA: elige Porpoise.crt.","done":"Listo","settings":"Configuración","sens":"Sensibilidad","smooth":"Suavizado","tvhead":"Tamaño de la TV y distancia","tvsize":"Tamaño de la TV (pulgadas)","distft":"Distancia (pies)","distm":"Distancia (metros)","use":"Usar este tamaño","there":"Estoy apuntando ahí","cancel":"Cancelar","player":"Jugador {n}","full":"Ya hay cuatro celulares conectados","centered":"Puntero centrado","sm0":"Más rápido","sm1":"Rápido","sm2":"Equilibrado","sm3":"Estable","sm4":"Más estable","secure":"Para apuntar se necesita la página segura: ábrela con el código de tu TV","denied1":"No se permitió el acceso al movimiento: permítelo en la configuración del navegador","denied2":"No se permitió el acceso al movimiento","cal1":"Sostén el celular como un control remoto, con la parte de arriba hacia la TV. Apunta al <b>centro<\/b> de la TV.","cal2":"Ahora apunta al <b>borde izquierdo<\/b> de la TV.","cal3":"Apunta al <b>borde derecho<\/b>.","cal4":"Apunta al <b>borde superior<\/b>.","cal5":"Apunta al <b>borde inferior<\/b>.","calfail":"No funcionó (se detectaron {a}° a lo ancho y {b}° a lo alto). Inténtalo de nuevo, girando el celular hacia cada borde","calok":"El puntero está configurado","side":"De lado: sostén el celular con la parte de arriba hacia la izquierda","upright":"Vertical","enterft":"Escribe el tamaño de la TV en pulgadas y tu distancia en pies","enterm":"Escribe el tamaño de la TV en pulgadas y tu distancia en metros","tvset":"Guardado. Apunta al centro de la TV y presiona el botón rojo"},"es":{"back":"Volver al mando","title":"Móvil como mando de Wii","guide1":"<b>Configurar el puntero<\/b> lleva unos 15 segundos: apuntas con el móvil a cinco puntos de la TV. Después, el botón rojo vuelve a centrar el puntero.","guide2":"En la parte inferior: puntero activado o desactivado, un panel táctil, <b>en horizontal<\/b> para los juegos que usan el mando así, claro u oscuro, ajustes y esta guía.","tired":"¿Te cansa el aviso de «no es privada»?","trust":"Confiar en Porpoise","setup":"Configurar el puntero","notnow":"Ahora no","cert":"Tu PS5 ha creado su propio certificado para esta página. Instálalo una vez y el aviso desaparece.","download":"Descargar el certificado","ios1":"Toca el enlace y luego Permitir.","ios2":"Ajustes, General, VPN y gestión de dispositivos: toca Porpoise y luego Instalar.","ios3":"Ajustes, General, Información, Ajustes de confianza de los certificados: activa Porpoise.","and1":"Toca el enlace.","and2":"Ajustes, Seguridad, Cifrado y credenciales, Instalar un certificado, Certificado de CA: elige Porpoise.crt.","done":"Listo","settings":"Ajustes","sens":"Sensibilidad","smooth":"Suavizado","tvhead":"Tamaño de la TV y distancia","tvsize":"Tamaño de la TV (pulgadas)","distft":"Distancia (pies)","distm":"Distancia (metros)","use":"Usar este tamaño","there":"Estoy apuntando ahí","cancel":"Cancelar","player":"Jugador {n}","full":"Ya hay cuatro móviles conectados","centered":"Puntero centrado","sm0":"Más rápido","sm1":"Rápido","sm2":"Equilibrado","sm3":"Estable","sm4":"Más estable","secure":"Para apuntar hace falta la página segura: ábrela con el código de tu TV","denied1":"No se ha permitido el acceso al movimiento: permítelo en los ajustes del navegador","denied2":"No se ha permitido el acceso al movimiento","cal1":"Sujeta el móvil como un mando a distancia, con la parte de arriba hacia la TV. Apunta al <b>centro<\/b> de la TV.","cal2":"Ahora apunta al <b>borde izquierdo<\/b> de la TV.","cal3":"Apunta al <b>borde derecho<\/b>.","cal4":"Apunta al <b>borde superior<\/b>.","cal5":"Apunta al <b>borde inferior<\/b>.","calfail":"No ha salido bien (se han detectado {a}° a lo ancho y {b}° a lo alto). Inténtalo de nuevo, girando el móvil hacia cada borde","calok":"El puntero está configurado","side":"En horizontal: sujeta el móvil con la parte de arriba hacia la izquierda","upright":"En vertical","enterft":"Introduce el tamaño de la TV en pulgadas y tu distancia en pies","enterm":"Introduce el tamaño de la TV en pulgadas y tu distancia en metros","tvset":"Guardado. Apunta al centro de la TV y pulsa el botón rojo"},"fr":{"back":"Retour à la télécommande","title":"Téléphone comme télécommande Wii","guide1":"<b>Configurer le pointeur<\/b> prend environ 15 secondes : vous visez cinq points de la TV avec votre téléphone. Ensuite, le bouton rouge recentre le pointeur.","guide2":"En bas : pointeur activé ou désactivé, un pavé tactile, <b>à l'horizontale<\/b> pour les jeux qui tiennent la télécommande ainsi, clair ou sombre, les paramètres et ce guide.","tired":"L'avertissement « non privée » vous agace ?","trust":"Faire confiance à Porpoise","setup":"Configurer le pointeur","notnow":"Pas maintenant","cert":"Votre PS5 a créé son propre certificat pour cette page. Installez-le une fois et l'avertissement disparaît.","download":"Télécharger le certificat","ios1":"Touchez le lien, puis Autoriser.","ios2":"Réglages, Général, VPN et gestion de l'appareil : touchez Porpoise, puis Installer.","ios3":"Réglages, Général, Informations, Réglages des certificats : activez Porpoise.","and1":"Touchez le lien.","and2":"Paramètres, Sécurité, Chiffrement et identifiants, Installer un certificat, Certificat CA : choisissez Porpoise.crt.","done":"Terminé","settings":"Paramètres","sens":"Sensibilité","smooth":"Lissage","tvhead":"Taille de la TV et distance","tvsize":"Taille de la TV (pouces)","distft":"Distance (pieds)","distm":"Distance (mètres)","use":"Utiliser cette taille","there":"Je vise cet endroit","cancel":"Annuler","player":"Joueur {n}","full":"Quatre téléphones sont déjà connectés","centered":"Pointeur centré","sm0":"Le plus rapide","sm1":"Rapide","sm2":"Équilibré","sm3":"Régulier","sm4":"Le plus stable","secure":"Le pointeur a besoin de la page sécurisée : ouvrez-la avec le code affiché sur votre TV","denied1":"L'accès aux mouvements a été refusé : autorisez-le dans les réglages de votre navigateur","denied2":"L'accès aux mouvements a été refusé","cal1":"Tenez votre téléphone comme une télécommande, le haut vers la TV. Visez le <b>milieu<\/b> de la TV.","cal2":"Visez maintenant le <b>bord gauche<\/b> de la TV.","cal3":"Visez le <b>bord droit<\/b>.","cal4":"Visez le <b>bord supérieur<\/b>.","cal5":"Visez le <b>bord inférieur<\/b>.","calfail":"Ça n'a pas fonctionné ({a}° en largeur et {b}° en hauteur détectés). Réessayez en tournant le téléphone vers chaque bord","calok":"Le pointeur est configuré","side":"À l'horizontale : tenez le téléphone avec le haut vers la gauche","upright":"À la verticale","enterft":"Saisissez la taille de la TV en pouces et votre distance en pieds","enterm":"Saisissez la taille de la TV en pouces et votre distance en mètres","tvset":"C'est réglé. Visez le milieu de la TV et appuyez sur le bouton rouge"},"it":{"back":"Torna al telecomando","title":"Telefono come telecomando Wii","guide1":"<b>Configura il puntatore<\/b> richiede circa 15 secondi: punti il telefono verso cinque punti della TV. Dopo, il tasto rosso ricentra il puntatore.","guide2":"In basso: puntatore attivo o no, un touchpad, <b>in orizzontale<\/b> per i giochi che tengono il telecomando così, chiaro o scuro, le impostazioni e questa guida.","tired":"L'avviso «non privata» ti ha stancato?","trust":"Fidati di Porpoise","setup":"Configura il puntatore","notnow":"Non ora","cert":"La tua PS5 ha creato un proprio certificato per questa pagina. Installalo una volta e l'avviso non compare più.","download":"Scarica il certificato","ios1":"Tocca il link, poi Consenti.","ios2":"Impostazioni, Generali, VPN e gestione dispositivi: tocca Porpoise, poi Installa.","ios3":"Impostazioni, Generali, Info, Attendibilità certificati: attiva Porpoise.","and1":"Tocca il link.","and2":"Impostazioni, Sicurezza, Crittografia e credenziali, Installa un certificato, Certificato CA: scegli Porpoise.crt.","done":"Fine","settings":"Impostazioni","sens":"Sensibilità","smooth":"Stabilizzazione","tvhead":"Dimensioni della TV e distanza","tvsize":"Dimensioni della TV (pollici)","distft":"Distanza (piedi)","distm":"Distanza (metri)","use":"Usa queste dimensioni","there":"Sto puntando lì","cancel":"Annulla","player":"Giocatore {n}","full":"Ci sono già quattro telefoni collegati","centered":"Puntatore centrato","sm0":"Più rapido","sm1":"Rapido","sm2":"Bilanciato","sm3":"Costante","sm4":"Più stabile","secure":"Per puntare serve la pagina sicura: aprila dal codice sulla TV","denied1":"L'accesso al movimento non è stato consentito: consentilo nelle impostazioni del browser","denied2":"L'accesso al movimento non è stato consentito","cal1":"Tieni il telefono come un telecomando, con la parte superiore verso la TV. Punta il <b>centro<\/b> della TV.","cal2":"Ora punta il <b>bordo sinistro<\/b> della TV.","cal3":"Punta il <b>bordo destro<\/b>.","cal4":"Punta il <b>bordo superiore<\/b>.","cal5":"Punta il <b>bordo inferiore<\/b>.","calfail":"Non ha funzionato (rilevati {a}° in orizzontale e {b}° in verticale). Riprova, girando il telefono verso ogni bordo","calok":"Il puntatore è configurato","side":"In orizzontale: tieni il telefono con la parte superiore a sinistra","upright":"In verticale","enterft":"Inserisci le dimensioni della TV in pollici e la tua distanza in piedi","enterm":"Inserisci le dimensioni della TV in pollici e la tua distanza in metri","tvset":"Fatto. Punta il centro della TV e premi il tasto rosso"},"ja":{"back":"リモコンに戻る","title":"スマホをWiiリモコンに","guide1":"<b>ポインターを設定<\/b>は15秒ほどで終わります。スマホをTVの5か所に向けるだけです。そのあとは、赤いボタンでポインターを中央に戻せます。","guide2":"画面下のボタン：ポインターのオン／オフ、タッチパッド、リモコンを横に持つゲーム用の<b>横持ち<\/b>、ライト／ダーク、設定、このガイド。","tired":"「安全ではありません」の警告が気になりますか？","trust":"Porpoiseを信頼する","setup":"ポインターを設定","notnow":"今はしない","cert":"PS5がこのページ用の証明書を作成しました。一度インストールすれば、警告は出なくなります。","download":"証明書をダウンロード","ios1":"リンクをタップし、「許可」をタップします。","ios2":"設定 → 一般 → VPNとデバイス管理：Porpoiseをタップし、「インストール」をタップします。","ios3":"設定 → 一般 → 情報 → 証明書信頼設定：Porpoiseをオンにします。","and1":"リンクをタップします。","and2":"設定 → セキュリティ → 暗号化と認証情報 → 証明書のインストール → CA証明書：Porpoise.crtを選びます。","done":"完了","settings":"設定","sens":"感度","smooth":"スムージング","tvhead":"TVのサイズと距離","tvsize":"TVのサイズ（インチ）","distft":"距離（フィート）","distm":"距離（メートル）","use":"このサイズを使う","there":"そこに向けました","cancel":"キャンセル","player":"プレイヤー{n}","full":"すでに4台のスマホが接続されています","centered":"ポインターを中央に合わせました","sm0":"最速","sm1":"速い","sm2":"バランス","sm3":"安定","sm4":"最も安定","secure":"ポインター操作には安全なページが必要です。TVに表示されたコードから開いてください","denied1":"モーションへのアクセスが許可されませんでした。ブラウザの設定で許可してください","denied2":"モーションへのアクセスが許可されませんでした","cal1":"スマホをリモコンのように持ち、上側をTVに向けます。TVの<b>中央<\/b>に向けてください。","cal2":"次に、TVの<b>左端<\/b>に向けてください。","cal3":"<b>右端<\/b>に向けてください。","cal4":"<b>上端<\/b>に向けてください。","cal5":"<b>下端<\/b>に向けてください。","calfail":"うまくいきませんでした（左右{a}°、上下{b}°を検出）。スマホをそれぞれの端に向けて、もう一度お試しください","calok":"ポインターの設定が完了しました","side":"横持ち：スマホの上側を左に向けて持ちます","upright":"縦持ち","enterft":"TVのサイズをインチで、距離をフィートで入力してください","enterm":"TVのサイズをインチで、距離をメートルで入力してください","tvset":"設定しました。TVの中央に向けて、赤いボタンを押してください"},"ko":{"back":"리모컨으로 돌아가기","title":"휴대폰을 Wii 리모컨으로","guide1":"<b>포인터 설정<\/b>은 15초 정도 걸립니다. 휴대폰으로 TV의 다섯 곳을 가리키면 됩니다. 그 뒤에는 빨간 버튼으로 포인터를 다시 가운데로 맞춥니다.","guide2":"아래쪽 버튼: 포인터 켜기/끄기, 터치패드, 리모컨을 가로로 잡는 게임을 위한 <b>가로 잡기<\/b>, 라이트/다크, 설정, 그리고 이 안내.","tired":"“비공개 아님” 경고가 번거로우신가요?","trust":"Porpoise 신뢰하기","setup":"포인터 설정","notnow":"나중에","cert":"PS5가 이 페이지용 인증서를 직접 만들었습니다. 한 번만 설치하면 경고가 더 이상 나오지 않습니다.","download":"인증서 다운로드","ios1":"링크를 누른 다음 허용을 누르세요.","ios2":"설정 → 일반 → VPN 및 기기 관리: Porpoise를 누른 다음 설치를 누르세요.","ios3":"설정 → 일반 → 정보 → 인증서 신뢰 설정: Porpoise를 켜세요.","and1":"링크를 누르세요.","and2":"설정 → 보안 → 암호화 및 사용자 인증 정보 → 인증서 설치 → CA 인증서: Porpoise.crt를 선택하세요.","done":"완료","settings":"설정","sens":"감도","smooth":"스무딩","tvhead":"TV 크기와 거리","tvsize":"TV 크기(인치)","distft":"거리(피트)","distm":"거리(미터)","use":"이 크기 사용","there":"그곳을 가리키고 있습니다","cancel":"취소","player":"플레이어 {n}","full":"이미 휴대폰 4대가 연결되어 있습니다","centered":"포인터를 가운데로 맞췄습니다","sm0":"가장 빠름","sm1":"빠름","sm2":"균형","sm3":"안정","sm4":"가장 안정적","secure":"포인터를 쓰려면 보안 페이지가 필요합니다. TV에 나온 코드로 여세요","denied1":"모션 접근이 허용되지 않았습니다. 브라우저 설정에서 허용하세요","denied2":"모션 접근이 허용되지 않았습니다","cal1":"휴대폰을 리모컨처럼 잡고 윗부분이 TV를 향하게 하세요. TV의 <b>가운데<\/b>를 가리키세요.","cal2":"이제 TV의 <b>왼쪽 가장자리<\/b>를 가리키세요.","cal3":"<b>오른쪽 가장자리<\/b>를 가리키세요.","cal4":"<b>위쪽 가장자리<\/b>를 가리키세요.","cal5":"<b>아래쪽 가장자리<\/b>를 가리키세요.","calfail":"제대로 되지 않았습니다(좌우 {a}°, 상하 {b}° 감지). 휴대폰을 각 가장자리 쪽으로 돌리면서 다시 해 보세요","calok":"포인터 설정이 끝났습니다","side":"가로 잡기: 휴대폰 윗부분이 왼쪽을 향하게 잡으세요","upright":"세로 잡기","enterft":"TV 크기를 인치로, 거리를 피트로 입력하세요","enterm":"TV 크기를 인치로, 거리를 미터로 입력하세요","tvset":"설정했습니다. TV 가운데를 가리키고 빨간 버튼을 누르세요"},"nl":{"back":"Terug naar de Remote","title":"Telefoon als Wii Remote","guide1":"<b>Aanwijzer instellen<\/b> duurt ongeveer 15 seconden: je richt je telefoon op vijf plekken op de TV. Daarna centreert de rode knop de aanwijzer opnieuw.","guide2":"Onderaan: aanwijzer aan of uit, een touchpad, <b>zijwaarts<\/b> voor games die de Remote zo vasthouden, licht of donker, instellingen en deze uitleg.","tired":"Genoeg van de waarschuwing 'niet privé'?","trust":"Porpoise vertrouwen","setup":"Aanwijzer instellen","notnow":"Niet nu","cert":"Je PS5 heeft een eigen certificaat voor deze pagina gemaakt. Installeer het één keer en de waarschuwing verdwijnt.","download":"Certificaat downloaden","ios1":"Tik op de link en dan op 'Sta toe'.","ios2":"Instellingen, Algemeen, VPN en apparaatbeheer: tik op Porpoise en dan op 'Installeer'.","ios3":"Instellingen, Algemeen, Info, Vertrouwensinstellingen certificaat: zet Porpoise aan.","and1":"Tik op de link.","and2":"Instellingen, Beveiliging, Versleuteling en inloggegevens, Een certificaat installeren, CA-certificaat: kies Porpoise.crt.","done":"Klaar","settings":"Instellingen","sens":"Gevoeligheid","smooth":"Afvlakking","tvhead":"TV-formaat en afstand","tvsize":"TV-formaat (inch)","distft":"Afstand (voet)","distm":"Afstand (meter)","use":"Dit formaat gebruiken","there":"Ik wijs ernaar","cancel":"Annuleren","player":"Speler {n}","full":"Er zijn al vier telefoons verbonden","centered":"Aanwijzer gecentreerd","sm0":"Snelst","sm1":"Snel","sm2":"Gebalanceerd","sm3":"Stabiel","sm4":"Stabielst","secure":"Voor het aanwijzen is de beveiligde pagina nodig: open die via de code op je TV","denied1":"Toegang tot beweging is niet toegestaan: sta die toe in je browserinstellingen","denied2":"Toegang tot beweging is niet toegestaan","cal1":"Houd je telefoon vast als een afstandsbediening, met de bovenkant naar de TV. Wijs naar het <b>midden<\/b> van de TV.","cal2":"Wijs nu naar de <b>linkerrand<\/b> van de TV.","cal3":"Wijs naar de <b>rechterrand<\/b>.","cal4":"Wijs naar de <b>bovenrand<\/b>.","cal5":"Wijs naar de <b>onderrand<\/b>.","calfail":"Dat is niet gelukt ({a}° in de breedte en {b}° in de hoogte gemeten). Probeer het opnieuw en draai de telefoon naar elke rand","calok":"De aanwijzer is ingesteld","side":"Zijwaarts: houd de telefoon met de bovenkant naar links","upright":"Rechtop","enterft":"Vul het TV-formaat in inch in en je afstand in voet","enterm":"Vul het TV-formaat in inch in en je afstand in meters","tvset":"Ingesteld. Wijs naar het midden van de TV en druk op de rode knop"},"pl":{"back":"Wróć do pilota","title":"Telefon jako Wii Remote","guide1":"<b>Konfiguracja wskaźnika<\/b> zajmuje około 15 sekund: celujesz telefonem w pięć miejsc na TV. Potem czerwony przycisk ponownie wyśrodkowuje wskaźnik.","guide2":"Na dole: włączanie i wyłączanie wskaźnika, panel dotykowy, <b>poziomo<\/b> do gier, w których tak trzyma się pilota, jasny lub ciemny motyw, ustawienia i ten przewodnik.","tired":"Masz dość ostrzeżenia „strona nie jest prywatna”?","trust":"Zaufaj Porpoise","setup":"Konfiguracja wskaźnika","notnow":"Nie teraz","cert":"Twoja PS5 utworzyła własny certyfikat dla tej strony. Zainstaluj go raz, a ostrzeżenie zniknie.","download":"Pobierz certyfikat","ios1":"Stuknij łącze, a potem Pozwól.","ios2":"Ustawienia, Ogólne, VPN i zarządzanie urządzeniami: stuknij Porpoise, a potem Instaluj.","ios3":"Ustawienia, Ogólne, To urządzenie, Ustawienia zaufania certyfikatów: włącz Porpoise.","and1":"Stuknij łącze.","and2":"Ustawienia, Bezpieczeństwo, Szyfrowanie i dane logowania, Zainstaluj certyfikat, Certyfikat CA: wybierz Porpoise.crt.","done":"Gotowe","settings":"Ustawienia","sens":"Czułość","smooth":"Wygładzanie","tvhead":"Rozmiar TV i odległość","tvsize":"Rozmiar TV (cale)","distft":"Odległość (stopy)","distm":"Odległość (metry)","use":"Użyj tego rozmiaru","there":"Wskazuję to miejsce","cancel":"Anuluj","player":"Gracz {n}","full":"Połączono już cztery telefony","centered":"Wskaźnik wyśrodkowany","sm0":"Najszybszy","sm1":"Szybki","sm2":"Zrównoważony","sm3":"Stabilny","sm4":"Najstabilniejszy","secure":"Wskazywanie wymaga bezpiecznej strony: otwórz ją, skanując kod na TV","denied1":"Nie zezwolono na dostęp do ruchu: zezwól na niego w ustawieniach przeglądarki","denied2":"Nie zezwolono na dostęp do ruchu","cal1":"Trzymaj telefon jak pilota, górną krawędzią w stronę TV. Wskaż <b>środek<\/b> TV.","cal2":"Teraz wskaż <b>lewą krawędź<\/b> TV.","cal3":"Wskaż <b>prawą krawędź<\/b>.","cal4":"Wskaż <b>górną krawędź<\/b>.","cal5":"Wskaż <b>dolną krawędź<\/b>.","calfail":"Nie udało się (wykryto {a}° w poziomie i {b}° w pionie). Spróbuj ponownie, obracając telefon w stronę każdej krawędzi","calok":"Wskaźnik jest skonfigurowany","side":"Poziomo: trzymaj telefon górną krawędzią w lewo","upright":"Pionowo","enterft":"Podaj rozmiar TV w calach i swoją odległość w stopach","enterm":"Podaj rozmiar TV w calach i swoją odległość w metrach","tvset":"Ustawione. Wskaż środek TV i naciśnij czerwony przycisk"},"pt-BR":{"back":"Voltar ao Wii Remote","title":"Celular como Wii Remote","guide1":"<b>Configurar o ponteiro<\/b> leva uns 15 segundos: você aponta o celular para cinco pontos da TV. Depois, o botão vermelho centraliza o ponteiro de novo.","guide2":"Na parte de baixo: ponteiro ligado ou desligado, um touch pad, <b>na horizontal<\/b> para os jogos que seguram o Remote assim, claro ou escuro, configurações e este guia.","tired":"Cansou do aviso de “não é privada”?","trust":"Confiar no Porpoise","setup":"Configurar o ponteiro","notnow":"Agora não","cert":"Seu PS5 criou um certificado próprio para esta página. Instale uma vez e o aviso some.","download":"Baixar o certificado","ios1":"Toque no link e depois em Permitir.","ios2":"Ajustes, Geral, VPN e Gerenciamento de Dispositivos: toque em Porpoise e depois em Instalar.","ios3":"Ajustes, Geral, Sobre, Ajustes de Confiança de Certificado: ative o Porpoise.","and1":"Toque no link.","and2":"Configurações, Segurança, Criptografia e credenciais, Instalar um certificado, Certificado de CA: escolha Porpoise.crt.","done":"Pronto","settings":"Configurações","sens":"Sensibilidade","smooth":"Suavização","tvhead":"Tamanho da TV e distância","tvsize":"Tamanho da TV (polegadas)","distft":"Distância (pés)","distm":"Distância (metros)","use":"Usar este tamanho","there":"Estou apontando ali","cancel":"Cancelar","player":"Jogador {n}","full":"Já há quatro celulares conectados","centered":"Ponteiro centralizado","sm0":"Mais rápido","sm1":"Rápido","sm2":"Equilibrado","sm3":"Estável","sm4":"Mais estável","secure":"Para apontar, você precisa da página segura: abra pelo código na sua TV","denied1":"O acesso ao movimento não foi permitido: permita nas configurações do navegador","denied2":"O acesso ao movimento não foi permitido","cal1":"Segure o celular como um controle remoto, com o topo virado para a TV. Aponte para o <b>meio<\/b> da TV.","cal2":"Agora aponte para a <b>borda esquerda<\/b> da TV.","cal3":"Aponte para a <b>borda direita<\/b>.","cal4":"Aponte para a <b>borda superior<\/b>.","cal5":"Aponte para a <b>borda inferior<\/b>.","calfail":"Não deu certo (detectados {a}° na horizontal e {b}° na vertical). Tente de novo, virando o celular para cada borda","calok":"O ponteiro está configurado","side":"Na horizontal: segure o celular com o topo para a esquerda","upright":"Na vertical","enterft":"Digite o tamanho da TV em polegadas e a sua distância em pés","enterm":"Digite o tamanho da TV em polegadas e a sua distância em metros","tvset":"Definido. Aponte para o meio da TV e pressione o botão vermelho"},"pt":{"back":"Voltar ao Remote","title":"Telemóvel como Wii Remote","guide1":"<b>Configurar o ponteiro<\/b> demora cerca de 15 segundos: apontas o telemóvel para cinco pontos da TV. Depois, o botão vermelho volta a centrar o ponteiro.","guide2":"Em baixo: ponteiro ligado ou desligado, um painel tátil, <b>na horizontal<\/b> para os jogos que seguram o Remote assim, claro ou escuro, definições e este guia.","tired":"O aviso «não é privada» já cansa?","trust":"Confiar no Porpoise","setup":"Configurar o ponteiro","notnow":"Agora não","cert":"A tua PS5 criou o seu próprio certificado para esta página. Instala-o uma vez e o aviso deixa de aparecer.","download":"Transferir o certificado","ios1":"Toca na ligação e depois em Permitir.","ios2":"Definições, Geral, VPN e gestão de dispositivos: toca em Porpoise e depois em Instalar.","ios3":"Definições, Geral, Informações, Definições de confiança dos certificados: ativa o Porpoise.","and1":"Toca na ligação.","and2":"Definições, Segurança, Encriptação e credenciais, Instalar um certificado, Certificado da AC: escolhe Porpoise.crt.","done":"Concluir","settings":"Definições","sens":"Sensibilidade","smooth":"Suavização","tvhead":"Tamanho da TV e distância","tvsize":"Tamanho da TV (polegadas)","distft":"Distância (pés)","distm":"Distância (metros)","use":"Usar este tamanho","there":"Estou a apontar para aí","cancel":"Cancelar","player":"Jogador {n}","full":"Já estão ligados quatro telemóveis","centered":"Ponteiro centrado","sm0":"Mais rápido","sm1":"Rápido","sm2":"Equilibrado","sm3":"Estável","sm4":"Mais estável","secure":"Para apontar precisas da página segura: abre-a com o código na tua TV","denied1":"O acesso ao movimento não foi permitido: permite-o nas definições do navegador","denied2":"O acesso ao movimento não foi permitido","cal1":"Segura o telemóvel como um telecomando, com o topo virado para a TV. Aponta para o <b>meio<\/b> da TV.","cal2":"Agora aponta para a <b>margem esquerda<\/b> da TV.","cal3":"Aponta para a <b>margem direita<\/b>.","cal4":"Aponta para a <b>margem superior<\/b>.","cal5":"Aponta para a <b>margem inferior<\/b>.","calfail":"Não resultou (detetados {a}° na horizontal e {b}° na vertical). Tenta de novo, rodando o telemóvel para cada margem","calok":"O ponteiro está configurado","side":"Na horizontal: segura o telemóvel com o topo para a esquerda","upright":"Na vertical","enterft":"Introduz o tamanho da TV em polegadas e a tua distância em pés","enterm":"Introduz o tamanho da TV em polegadas e a tua distância em metros","tvset":"Definido. Aponta para o meio da TV e prime o botão vermelho"},"ru":{"back":"Вернуться к пульту","title":"Телефон как Wii Remote","guide1":"<b>Настройка наведения<\/b> занимает около 15 секунд: вы наводите телефон на пять точек на TV. После этого красная кнопка возвращает курсор в центр.","guide2":"Внизу: курсор вкл. или выкл., сенсорная панель, <b>горизонтально<\/b> для игр, где пульт держат так, светлая или тёмная тема, настройки и эта справка.","tired":"Надоело предупреждение «не защищено»?","trust":"Доверять Porpoise","setup":"Настройка наведения","notnow":"Не сейчас","cert":"PS5 создала собственный сертификат для этой страницы. Установите его один раз, и предупреждение исчезнет.","download":"Скачать сертификат","ios1":"Нажмите ссылку, затем «Разрешить».","ios2":"«Настройки», «Основные», «VPN и управление устройством»: нажмите Porpoise, затем «Установить».","ios3":"«Настройки», «Основные», «Об этом устройстве», «Доверие сертификатам»: включите Porpoise.","and1":"Нажмите ссылку.","and2":"«Настройки», «Безопасность», «Шифрование и учётные данные», «Установить сертификат», «Сертификат ЦС»: выберите Porpoise.crt.","done":"Готово","settings":"Настройки","sens":"Чувствительность","smooth":"Сглаживание","tvhead":"Размер TV и расстояние","tvsize":"Размер TV (дюймы)","distft":"Расстояние (футы)","distm":"Расстояние (метры)","use":"Использовать этот размер","there":"Навожу туда","cancel":"Отмена","player":"Игрок {n}","full":"Уже подключены четыре телефона","centered":"Курсор отцентрирован","sm0":"Самый быстрый","sm1":"Быстрый","sm2":"Сбалансированный","sm3":"Стабильный","sm4":"Самый устойчивый","secure":"Для наведения нужна защищённая страница: откройте её по коду на TV","denied1":"Доступ к датчикам движения не разрешён: разрешите его в настройках браузера","denied2":"Доступ к датчикам движения не разрешён","cal1":"Держите телефон как пульт, верхним краем к TV. Наведите его на <b>центр<\/b> TV.","cal2":"Теперь наведите на <b>левый край<\/b> TV.","cal3":"Наведите на <b>правый край<\/b>.","cal4":"Наведите на <b>верхний край<\/b>.","cal5":"Наведите на <b>нижний край<\/b>.","calfail":"Не получилось (определено {a}° по горизонтали и {b}° по вертикали). Попробуйте ещё раз, поворачивая телефон к каждому краю","calok":"Наведение настроено","side":"Горизонтально: держите телефон верхним краем влево","upright":"Вертикально","enterft":"Введите размер TV в дюймах и расстояние до него в футах","enterm":"Введите размер TV в дюймах и расстояние до него в метрах","tvset":"Готово. Наведите на центр TV и нажмите красную кнопку"},"sv":{"back":"Tillbaka till Remoten","title":"Telefon som Wii Remote","guide1":"<b>Ställ in pekaren<\/b> tar ungefär 15 sekunder: du riktar telefonen mot fem ställen på TV:n. Sedan centrerar den röda knappen pekaren igen.","guide2":"Längst ner: pekare på eller av, en pekplatta, <b>i sidled<\/b> för spel som håller Remoten så, ljust eller mörkt, inställningar och den här guiden.","tired":"Trött på varningen ”inte privat”?","trust":"Lita på Porpoise","setup":"Ställ in pekaren","notnow":"Inte nu","cert":"Din PS5 har skapat ett eget certifikat för den här sidan. Installera det en gång så försvinner varningen.","download":"Ladda ner certifikatet","ios1":"Tryck på länken och sedan på Tillåt.","ios2":"Inställningar, Allmänt, VPN och enhetshantering: tryck på Porpoise och sedan på Installera.","ios3":"Inställningar, Allmänt, Om, Tillförlitlighetsinställningar för certifikat: slå på Porpoise.","and1":"Tryck på länken.","and2":"Inställningar, Säkerhet, Kryptering och användaruppgifter, Installera ett certifikat, CA-certifikat: välj Porpoise.crt.","done":"Klar","settings":"Inställningar","sens":"Känslighet","smooth":"Glättning","tvhead":"TV-storlek och avstånd","tvsize":"TV-storlek (tum)","distft":"Avstånd (fot)","distm":"Avstånd (meter)","use":"Använd den här storleken","there":"Jag pekar dit","cancel":"Avbryt","player":"Spelare {n}","full":"Fyra telefoner är redan anslutna","centered":"Pekaren centrerad","sm0":"Snabbast","sm1":"Snabb","sm2":"Balanserad","sm3":"Stadig","sm4":"Stadigast","secure":"Pekaren kräver den säkra sidan: öppna den via koden på din TV","denied1":"Rörelseåtkomst tilläts inte: tillåt den i webbläsarens inställningar","denied2":"Rörelseåtkomst tilläts inte","cal1":"Håll telefonen som en fjärrkontroll, med toppen mot TV:n. Peka på <b>mitten<\/b> av TV:n.","cal2":"Peka nu på TV:ns <b>vänstra kant<\/b>.","cal3":"Peka på den <b>högra kanten<\/b>.","cal4":"Peka på den <b>övre kanten<\/b>.","cal5":"Peka på den <b>nedre kanten<\/b>.","calfail":"Det gick inte ({a}° i sidled och {b}° i höjdled uppmättes). Försök igen och vrid telefonen mot varje kant","calok":"Pekaren är inställd","side":"I sidled: håll telefonen med toppen åt vänster","upright":"Upprätt","enterft":"Ange TV:ns storlek i tum och ditt avstånd i fot","enterm":"Ange TV:ns storlek i tum och ditt avstånd i meter","tvset":"Klart. Peka på mitten av TV:n och tryck på den röda knappen"},"tr":{"back":"Remote'a dön","title":"Wii Remote Olarak Telefon","guide1":"<b>İmleci ayarla<\/b> yaklaşık 15 saniye sürer: telefonunu TV'deki beş noktaya doğrultursun. Sonra kırmızı düğme imleci yeniden ortalar.","guide2":"Alt kısımda: imleci açıp kapatma, bir dokunmatik yüzey, Remote'u öyle tutan oyunlar için <b>yatay<\/b>, açık ya da koyu tema, ayarlar ve bu kılavuz.","tired":"“Gizli değil” uyarısından sıkıldın mı?","trust":"Porpoise'a güven","setup":"İmleci ayarla","notnow":"Şimdi değil","cert":"PS5'in bu sayfa için kendi sertifikasını oluşturdu. Bir kez yükle, uyarı bir daha çıkmasın.","download":"Sertifikayı indir","ios1":"Bağlantıya, sonra İzin Ver'e dokun.","ios2":"Ayarlar, Genel, VPN ve Aygıt Yönetimi: Porpoise'a, sonra Yükle'ye dokun.","ios3":"Ayarlar, Genel, Hakkında, Sertifika Güven Ayarları: Porpoise'u aç.","and1":"Bağlantıya dokun.","and2":"Ayarlar, Güvenlik, Şifreleme ve kimlik bilgileri, Sertifika yükle, CA sertifikası: Porpoise.crt dosyasını seç.","done":"Bitti","settings":"Ayarlar","sens":"Hassasiyet","smooth":"Yumuşatma","tvhead":"TV boyutu ve mesafe","tvsize":"TV boyutu (inç)","distft":"Mesafe (fit)","distm":"Mesafe (metre)","use":"Bu boyutu kullan","there":"Oraya doğrultuyorum","cancel":"İptal","player":"{n}. oyuncu","full":"Zaten dört telefon bağlı","centered":"İmleç ortalandı","sm0":"En Hızlı","sm1":"Hızlı","sm2":"Dengeli","sm3":"Sabit","sm4":"En Sabit","secure":"İmleç için güvenli sayfa gerekir: TV'deki kodla aç","denied1":"Hareket erişimine izin verilmedi: tarayıcı ayarlarından izin ver","denied2":"Hareket erişimine izin verilmedi","cal1":"Telefonunu kumanda gibi tut, üst kısmı TV'ye baksın. TV'nin <b>ortasına<\/b> doğrult.","cal2":"Şimdi TV'nin <b>sol kenarına<\/b> doğrult.","cal3":"<b>Sağ kenara<\/b> doğrult.","cal4":"<b>Üst kenara<\/b> doğrult.","cal5":"<b>Alt kenara<\/b> doğrult.","calfail":"Olmadı (yatayda {a}°, dikeyde {b}° algılandı). Telefonu her kenara doğru çevirerek yeniden dene","calok":"İmleç ayarlandı","side":"Yatay: telefonu üst kısmı solda olacak şekilde tut","upright":"Dik","enterft":"TV'nin boyutunu inç, mesafeni fit olarak gir","enterm":"TV'nin boyutunu inç, mesafeni metre olarak gir","tvset":"Ayarlandı. TV'nin ortasına doğrult ve kırmızı düğmeye bas"},"zh-Hans":{"back":"返回遥控器","title":"手机作为 Wii 遥控器","guide1":"<b>设置指针<\/b>大约需要 15 秒：把手机依次对准 TV 上的五个位置。之后，按红色按钮可让指针重新居中。","guide2":"底部一排：指针开关、触摸板、<b>横握<\/b>（用于横握遥控器的游戏）、浅色或深色、设置，以及这份指南。","tired":"不想再看到“不是私密连接”的警告？","trust":"信任 Porpoise","setup":"设置指针","notnow":"暂不","cert":"你的 PS5 为这个页面生成了自己的证书。安装一次，警告就不会再出现。","download":"下载证书","ios1":"点按链接，然后点按“允许”。","ios2":"设置 → 通用 → VPN与设备管理：点按 Porpoise，然后点按“安装”。","ios3":"设置 → 通用 → 关于本机 → 证书信任设置：打开 Porpoise。","and1":"点按链接。","and2":"设置 → 安全 → 加密与凭据 → 安装证书 → CA 证书：选择 Porpoise.crt。","done":"完成","settings":"设置","sens":"灵敏度","smooth":"平滑度","tvhead":"TV 尺寸和距离","tvsize":"TV 尺寸（英寸）","distft":"距离（英尺）","distm":"距离（米）","use":"使用此尺寸","there":"我已对准那里","cancel":"取消","player":"玩家{n}","full":"已经连接了四部手机","centered":"指针已居中","sm0":"最快","sm1":"快","sm2":"均衡","sm3":"稳定","sm4":"最稳","secure":"指针功能需要安全页面：请通过 TV 上的二维码打开","denied1":"未获得体感权限：请在浏览器设置中允许","denied2":"未获得体感权限","cal1":"像拿遥控器一样握住手机，顶部朝向 TV。对准 TV 的<b>中央<\/b>。","cal2":"现在对准 TV 的<b>左边缘<\/b>。","cal3":"对准<b>右边缘<\/b>。","cal4":"对准<b>上边缘<\/b>。","cal5":"对准<b>下边缘<\/b>。","calfail":"没有成功（检测到左右 {a}°、上下 {b}°）。请再试一次，把手机分别转向各个边缘","calok":"指针已设置好","side":"横握：握住手机，顶部朝左","upright":"竖握","enterft":"请输入 TV 的尺寸（英寸）和你的距离（英尺）","enterm":"请输入 TV 的尺寸（英寸）和你的距离（米）","tvset":"已设置。对准 TV 中央并按下红色按钮"},"zh-Hant":{"back":"返回遙控器","title":"手機作為 Wii 遙控器","guide1":"<b>設定指標<\/b>大約需要 15 秒：將手機依序對準 TV 上的五個位置。之後，按紅色按鈕可讓指標重新置中。","guide2":"底部一排：指標開關、觸控板、<b>橫握<\/b>（用於橫握遙控器的遊戲）、淺色或深色、設定，以及這份指南。","tired":"不想再看到「不是私人連線」的警告？","trust":"信任 Porpoise","setup":"設定指標","notnow":"暫不","cert":"你的 PS5 為這個頁面產生了自己的憑證。安裝一次，警告就不會再出現。","download":"下載憑證","ios1":"點按連結，然後點按「允許」。","ios2":"設定 → 一般 → VPN 與裝置管理：點按 Porpoise，然後點按「安裝」。","ios3":"設定 → 一般 → 關於本機 → 憑證信任設定：開啟 Porpoise。","and1":"點按連結。","and2":"設定 → 安全性 → 加密與憑證 → 安裝憑證 → CA 憑證：選擇 Porpoise.crt。","done":"完成","settings":"設定","sens":"靈敏度","smooth":"平滑化","tvhead":"TV 尺寸與距離","tvsize":"TV 尺寸（吋）","distft":"距離（英尺）","distm":"距離（公尺）","use":"使用此尺寸","there":"我已對準那裡","cancel":"取消","player":"玩家 {n}","full":"已經連接了四支手機","centered":"指標已置中","sm0":"最快","sm1":"快","sm2":"均衡","sm3":"穩定","sm4":"最穩","secure":"指標功能需要安全頁面：請透過 TV 上的 QR 碼開啟","denied1":"未取得動作感應權限：請在瀏覽器設定中允許","denied2":"未取得動作感應權限","cal1":"像拿遙控器一樣握住手機，頂端朝向 TV。對準 TV 的<b>中央<\/b>。","cal2":"現在對準 TV 的<b>左邊緣<\/b>。","cal3":"對準<b>右邊緣<\/b>。","cal4":"對準<b>上邊緣<\/b>。","cal5":"對準<b>下邊緣<\/b>。","calfail":"沒有成功（偵測到左右 {a}°、上下 {b}°）。請再試一次，將手機分別轉向各個邊緣","calok":"指標已設定完成","side":"橫握：握住手機，頂端朝左","upright":"直握","enterft":"請輸入 TV 的尺寸（吋）和你的距離（英尺）","enterm":"請輸入 TV 的尺寸（吋）和你的距離（公尺）","tvset":"已設定。對準 TV 中央並按下紅色按鈕"}},
lc=String((navigator.languages&&navigator.languages[0])||navigator.language||'en').toLowerCase(),
lang=lc.indexOf('zh')===0?(/tw|hk|mo|hant/.test(lc)?'zh-Hant':'zh-Hans'):lc.indexOf('pt')===0?(lc.indexOf('br')>0?'pt-BR':'pt'):
lc.indexOf('es')===0?((lc==='es'||lc==='es-es')?'es':'es-419'):lc.slice(0,2),DT=L[lang]||{},
/* how far away the TV is: feet in the US, meters everywhere else */
metric=!/(^en$|-us$)/.test(lc);
function T(k,a){var s=DT[k]||EN[k]||k;if(a)for(var n in a)s=s.split('{'+n+'}').join(a[n]);return s}
if(L[lang]){document.documentElement.lang=lang;Array.prototype.forEach.call(document.querySelectorAll('[data-t]'),function(el){var v=DT[el.getAttribute('data-t')];if(v)el.innerHTML=v})}
var $=function(i){return document.getElementById(i)},body=document.body,note=$('note'),ws=null,last='',want=null,timer=0,
mask=0,sentMask=-1,player=-1,tilt=false,noteT=0,shakeUntil=0,calibrating=false,hold=0,game=0,userSide=false,side=false,lastUse=0,asked=false,askUp=false,full=false;
/* the size: the Remote fills the screen; its parts scale with it */
function size(){var st=$('stage').getBoundingClientRect(),land=st.width>st.height,rm=$('remote'),w=land?st.height:st.width,h=land?st.width:st.height;
rm.style.width=w+'px';rm.style.height=h+'px';rm.style.left=((st.width-w)/2)+'px';rm.style.top=((st.height-h)/2)+'px';
rm.style.transform=land?'rotate(-90deg)':'none';
document.documentElement.style.setProperty('--u',Math.max(2.2,Math.min(w/88,h/214)).toFixed(2)+'px');
/* sideways: the screen turned on its side, or Sideways chosen (a phone that doesn't turn its screen) */
side=land||userSide;body.classList.toggle('side',side);$('rot').className=side?'chip on':'chip'}
window.addEventListener('resize',size);window.addEventListener('orientationchange',function(){setTimeout(size,250)});
/* no zooming: double taps and pinches do nothing */
var lastEnd=0;document.addEventListener('touchend',function(e){var t=Date.now();if(t-lastEnd<350&&!e.target.closest('.card,.chip,#padback'))e.preventDefault();lastEnd=t},{passive:false});
['gesturestart','gesturechange','gestureend','dblclick'].forEach(function(n){document.addEventListener(n,function(e){e.preventDefault()},{passive:false})});
document.addEventListener('touchmove',function(e){if(!e.target.closest('.card'))e.preventDefault()},{passive:false});
document.addEventListener('contextmenu',function(e){e.preventDefault()});
/* an iPhone lets a page ask for motion only once a touch has ended */
document.addEventListener('touchend',function(){if(askUp){askUp=false;asked=true;wantMotion(function(){},true)}},{passive:true});
/* the screen stays on while the Remote is up; put away, it lets go of every button */
function awake(){try{if(navigator.wakeLock&&!document.hidden)navigator.wakeLock.request('screen').catch(function(){})}catch(e){}}
document.addEventListener('visibilitychange',function(){if(!document.hidden)return awake();
Array.prototype.forEach.call(document.querySelectorAll('[data-side]'),function(el){el.removeAttribute('data-side');el.classList.remove('down')});
mask=0;sendMask();if(want&&/ 1$/.test(want))aim(.5,.5,false)});
function hap(){try{if(navigator.vibrate)navigator.vibrate(10);else $('hap').click()}catch(e){}}
function say(t){note.textContent=t;note.style.opacity=1;clearTimeout(noteT);noteT=setTimeout(function(){note.style.opacity=0},2800)}
function store(k,v){try{if(v===undefined)return localStorage.getItem(k);localStorage.setItem(k,v)}catch(e){return null}}
/* the link: the player this page's code was for (/2), and who this phone is, so it comes back as the same player */
var ask=/^\/[1-4]$/.test(location.pathname)?+location.pathname.charAt(1):0,id=store('porpoise-id');
if(!/^[0-9a-f]{16}$/.test(id||'')){id='';for(var q=0;q<16;q++)id+=Math.floor(Math.random()*16).toString(16);store('porpoise-id',id)}
function who(){var b=document.querySelectorAll('#players button');for(var i=0;i<4;i++)b[i].className=i===player?'main':''}
function lights(){var l=document.querySelectorAll('#leds i');for(var i=0;i<4;i++)l[i].className=i===player?'on':''}
function open(){ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws?p='+ask+'&id='+id);
ws.onopen=function(){$('link').className='on';last='';sentMask=-1;sendMask();awake()};
ws.onmessage=function(m){var d=String(m.data);if(d.charAt(0)==='i'){player=parseInt(d.slice(2),10);
$('who').textContent=T('player',{n:player+1});ask=player+1;try{history.replaceState(null,'','/'+ask)}catch(e){}lights();who();say(T('player',{n:player+1}))}
else if(d.charAt(0)==='o'){var was=hold;hold=parseInt(d.slice(2),10)||0;
/* a game that holds the Remote sideways turns it; one that doesn't turns it back */
if(hold===2&&was!==2){userSide=true;size()}else if(hold===1&&game===2){userSide=false;size()}if(hold)game=hold}else if(d==='full'){full=true;say(T('full'))}
else if(d.charAt(0)==='f'){sm=Math.max(0,Math.min(4,parseInt(d.slice(2),10)||0));showOpts()}};
ws.onclose=function(){$('link').className='';player=-1;$('who').textContent='Porpoise';lights();setTimeout(open,full?5000:1000);full=false}}
function ready(){return ws&&ws.readyState===1}
function sendMask(){var m=calibrating?0:(mask|(performance.now()<shakeUntil?2048:0));if(m!==sentMask&&ready()){ws.send('b '+m);sentMask=m}}
function flush(){timer=0;if(!want||!ready())return;if(want!==last){ws.send(want);last=want}}
function aim(x,y,down){$('dot').style.left=(x*100)+'%';$('dot').style.top=(y*100)+'%';$('dot').className=down?'down':'';
want='p '+Math.round(x*10000)+' '+Math.round(y*10000)+' '+(down?1:0);if(!down){flush();return}if(!timer)timer=setTimeout(flush,8)}
/* buttons: any finger, several at once */
/* sideways, the D-pad's arms point another way: up on the screen is up, except when the game's own
   Remote is the upright one (then the game reads the buttons as they are) */
var SIDE={7:9,8:10,9:8,10:7};
function press(el,on){var k=el.getAttribute('data-k');el.classList.toggle('down',on);lastUse=performance.now();
if(on&&!asked&&!wantMotion.on&&window.isSecureContext&&('DeviceMotionEvent' in window)){
if(typeof DeviceMotionEvent.requestPermission==='function')askUp=true;else{asked=true;wantMotion(function(){},true)}}
if(k!==null){var n=+k;if(on){freeze();if(el.hasAttribute('data-side'))return;n=(side&&hold!==1&&SIDE[n])?SIDE[n]:n;el.setAttribute('data-side',n)}
else{if(!el.hasAttribute('data-side'))return;n=+el.getAttribute('data-side');el.removeAttribute('data-side')}var bit=1<<n;mask=on?(mask|bit):(mask&~bit);sendMask();if(on)hap();
}}
Array.prototype.forEach.call(document.querySelectorAll('[data-k],[data-c]'),function(el){
el.addEventListener('pointerdown',function(e){e.preventDefault();try{el.setPointerCapture(e.pointerId)}catch(x){}press(el,true);
if(el.hasAttribute('data-c')){recenter();say(T('centered'))}});
var up=function(){press(el,false)};el.addEventListener('pointerup',up);el.addEventListener('pointercancel',up);el.addEventListener('lostpointercapture',up)});

/* ---- motion: the phone's turning, against gravity, so it works however it's held ---- */
var ios=/iPhone|iPad|iPod/.test(navigator.userAgent)||(navigator.platform==='MacIntel'&&navigator.maxTouchPoints>1),
g=null,anchored=false,right=[1,0,0],yaw=0,pitch=0,lastT=0,calib=null,cyaw=0,cpitch=0,fx=null,fy=null;
try{calib=JSON.parse(store('porpoise-calib3')||'null')}catch(e){calib=null}
function norm(v){var l=Math.sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2])||1;return[v[0]/l,v[1]/l,v[2]/l]}
function len(v){return Math.sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2])}
function dot3(a,b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]}
function cross(a,b){return[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]}
/* the One Euro filter: steady when still, quick when moving */
/* each level: the filter's slowest cutoff (Hz), how fast it opens with speed, and the slack (degrees) */
var SM=[[5,14,0],[2.6,9,.06],[1.5,6,.12],[.9,4,.2],[.55,2.6,.32]],SMN=[T('sm0'),T('sm1'),T('sm2'),T('sm3'),T('sm4')],sm=2,evs=0,
sens=Math.max(.5,Math.min(2,parseFloat(store('porpoise-sens'))||1)),sYaw=null,sPit=null,px=0,py=0,dxh=0,dyh=0,hist=[],frz=null;
function lp(prev,x,fc,dt){var a=1/(1+1/(2*Math.PI*fc*dt));return prev+a*(x-prev)}
function motion(e){var t=performance.now(),r=e.rotationRate,a=e.accelerationIncludingGravity,lin=e.acceleration;
var dt=lastT?Math.min(.05,Math.max(.001,(t-lastT)/1000)):0;lastT=t;
evs++;
if(lin&&lin.x!=null){var sh=Math.sqrt(lin.x*lin.x+lin.y*lin.y+lin.z*lin.z);if(sh>17){shakeUntil=t+160}sendMask()}
if(!a||a.x==null||!r)return;
/* every phone's browser gives the turning as alpha about x, beta about y, gamma about z */
var w=[(r.alpha||0),(r.beta||0),(r.gamma||0)],D=.0174533,k=ios?-1:1,av=[a.x*k,a.y*k,a.z*k],am=len(av),wm=len(w);
/* which way is up (an iPhone reports gravity the other way round from Android): carried by the turning,
   and pulled to what the phone feels only while it isn't being swung, so a swing never tips it */
if(!g)g=av;else if(dt){var c=cross([w[0]*D,w[1]*D,w[2]*D],g);g=[g[0]-c[0]*dt,g[1]-c[1]*dt,g[2]-c[2]*dt];
if(Math.abs(am-9.81)<1){var kc=Math.min(1,dt/.35);g=[g[0]+kc*(av[0]-g[0]),g[1]+kc*(av[1]-g[1]),g[2]+kc*(av[2]-g[2])]}}
var up=norm(g),f=[-up[0]*up[1],1-up[1]*up[1],-up[2]*up[1]];
if(len(f)>.3)right=norm(cross(norm(f),up));
yaw+=dot3(w,up)*dt;pitch+=dot3(w,right)*dt;
/* up and down has gravity to hold on to, so it never drifts */
if(Math.abs(am-9.81)<1.2&&wm<90){var el=Math.asin(Math.max(-1,Math.min(1,up[1])))*57.29578;
if(!anchored){pitch=el;anchored=true}else pitch+=(el-pitch)*Math.min(1,dt/1.2)}
/* the phone's own motion, as a Wii Remote's (x left, y back, z up; g and rad/s), while it's in use */
if(ready()&&(tilt||side||t-lastUse<30000)){ws.send('m '+Math.round(-av[0]*101.97)+' '+Math.round(-av[1]*101.97)+' '+Math.round(av[2]*101.97)+' '+
Math.round(-w[0]*D*1000)+' '+Math.round(-w[1]*D*1000)+' '+Math.round(w[2]*D*1000))}
if(!tilt||!dt||calibrating)return;
/* a little slack: the pointer stays put until the phone has turned further than the hand's tremor */
var R=SM[sm][2];if(sYaw===null){sYaw=yaw;sPit=pitch}
var ey=yaw-sYaw,ep=pitch-sPit,d=Math.sqrt(ey*ey+ep*ep);if(d>R){var m=d?(d-R)/d:0;sYaw+=ey*m;sPit+=ep*m}
var sx=(calib?calib.sx:-1/36)*sens,sy=(calib?calib.sy:-1/22)*sens;
var tx=.5+(sYaw-cyaw)*sx,ty=.5+(sPit-cpitch)*sy;
/* pointing a little past an edge keeps the middle where it is; far past, the middle follows */
var M=.6;if(tx<-M){cyaw=sYaw+(.5+M)/sx;tx=-M}else if(tx>1+M){cyaw=sYaw-(.5+M)/sx;tx=1+M}
if(ty<-M){cpitch=sPit+(.5+M)/sy;ty=-M}else if(ty>1+M){cpitch=sPit-(.5+M)/sy;ty=1+M}
/* One Euro: steady when slow, quick when moving; both directions share one speed, so paths stay straight */
if(fx===null){fx=px=tx;fy=py=ty;dxh=dyh=0}
dxh=lp(dxh,(tx-px)/dt,1.2,dt);dyh=lp(dyh,(ty-py)/dt,1.2,dt);px=tx;py=ty;
var fc=SM[sm][0]+SM[sm][1]*Math.sqrt(dxh*dxh+dyh*dyh);fx=lp(fx,tx,fc,dt);fy=lp(fy,ty,fc,dt);
/* pressing a button jolts the phone: the pointer holds where it was just before, then eases back */
var ox=fx,oy=fy;
if(frz){if(t<frz.u){ox=frz.x;oy=frz.y}else if(t<frz.u+130){var bl=(t-frz.u)/130;ox=frz.x+(fx-frz.x)*bl;oy=frz.y+(fy-frz.y)*bl}else frz=null}
hist.push([t,ox,oy]);if(hist.length>16)hist.shift();
aim(Math.max(0,Math.min(1,ox)),Math.max(0,Math.min(1,oy)),true)}
function freeze(){if(!tilt||!hist.length)return;var t=performance.now(),h=hist[0];
for(var i=hist.length-1;i>=0;i--)if(t-hist[i][0]>=55){h=hist[i];break}
frz={x:h[1],y:h[2],u:t+170};aim(Math.max(0,Math.min(1,h[1])),Math.max(0,Math.min(1,h[2])),true);if(timer){clearTimeout(timer);flush()}}
function recenter(){cyaw=sYaw=yaw;cpitch=sPit=pitch;fx=fy=null;frz=null;hist=[];if(tilt)aim(.5,.5,true)}
function wantMotion(then,quiet){if(!window.isSecureContext||!('DeviceMotionEvent' in window)){if(!quiet)say(T('secure'));return}
var go=function(){if(!wantMotion.on){window.addEventListener('devicemotion',motion);wantMotion.on=true}then()};
if(typeof DeviceMotionEvent.requestPermission==='function')DeviceMotionEvent.requestPermission().then(function(s){
if(s==='granted')go();else if(!quiet)say(T('denied1'))}).catch(function(){if(!quiet)say(T('denied2'))});else go()}
function setTilt(on){tilt=on;lastUse=performance.now();$('tilt').className=on?'chip on':'chip';if(on){recenter()}else aim(.5,.5,false)}
$('tilt').onclick=function(){if(tilt)return setTilt(false);wantMotion(function(){setTilt(true)})};

/* ---- setting up pointing: five spots on the TV, a tap for each ---- */
var steps=[{d:T('cal1'),x:.5,y:.5},{d:T('cal2'),x:.04,y:.5},{d:T('cal3'),x:.96,y:.5},{d:T('cal4'),x:.5,y:.07},{d:T('cal5'),x:.5,y:.93}],step=-1,cap=[];
function calShow(){var s=steps[step];$('calText').innerHTML=s.d;$('calTarget').style.left=(s.x*100)+'%';$('calTarget').style.top=(s.y*100)+'%';
var d=document.querySelectorAll('#calDots i');for(var i=0;i<d.length;i++)d[i].className=i<=step?'on':'';
$('calNext').textContent=T(step===steps.length-1?'done':'there')}
function calStep(){if(!calibrating)return;cap.push([yaw,pitch]);hap();step++;
if(step<steps.length)return calShow();
/* the TV's width and height, in degrees, and which way each goes */
var C=cap[0],wy=cap[2][0]-cap[1][0],hp=cap[4][1]-cap[3][1];calEnd();
if(Math.abs(wy)<4||Math.abs(hp)<2.5){say(T('calfail',{a:Math.abs(wy).toFixed(0),b:Math.abs(hp).toFixed(0)}));return}
calib={sx:1/wy,sy:1/hp};store('porpoise-calib3',JSON.stringify(calib));
/* where it points now: the bottom edge, just captured */
cyaw=C[0];cpitch=C[1];sYaw=yaw;sPit=pitch;fx=fy=null;frz=null;tilt=true;$('tilt').className='chip on';say(T('calok'))}
function calEnd(){calibrating=false;$('calib').classList.remove('show');sendMask()}
$('cal').onclick=$('guideCal').onclick=function(){$('guide').classList.remove('show');$('opts').classList.remove('show');
wantMotion(function(){calibrating=true;step=0;cap=[];$('calib').classList.add('show');calShow()})};
$('calCancel').onclick=calEnd;$('calNext').onclick=calStep;
/* ---- the rest ---- */
$('playersT').textContent=T('player',{n:''}).trim();
Array.prototype.forEach.call(document.querySelectorAll('#players button'),function(b,i){b.onclick=function(){if(ready()&&i!==player)ws.send('g '+(i+1))}});
$('help').onclick=function(){$('guide').classList.add('show')};$('guideClose').onclick=function(){$('guide').classList.remove('show')};
$('trustLink').onclick=function(e){e.preventDefault();$('guide').classList.remove('show');$('trust').classList.add('show')};
$('trustClose').onclick=function(){$('trust').classList.remove('show')};
function colour(b){body.classList.toggle('black',b);document.documentElement.classList.toggle('black',b);
document.querySelector('meta[name=theme-color]').content=b?'#0b0c0e':'#dfe2e8'}
function showOpts(){$('sens').value=Math.round(sens*100);$('sensV').textContent=Math.round(sens*100)+'%';
$('smooth').value=sm;$('smoothV').textContent=SMN[sm];if(calib&&calib.tv){$('tvIn').value=calib.tv;$('tvFt').value=metric?(calib.ft/3.28084).toFixed(1):calib.ft}}
$('more').onclick=function(){showOpts();$('opts').classList.add('show')};$('optsClose').onclick=function(){$('opts').classList.remove('show')};
$('sens').oninput=function(){sens=(+this.value)/100;store('porpoise-sens',String(sens));$('sensV').textContent=this.value+'%'};
$('smooth').oninput=function(){sm=+this.value;$('smoothV').textContent=SMN[sm];if(ready())ws.send('f '+sm)};
$('theme').onclick=function(){var b=!body.classList.contains('black');colour(b);store('porpoise-remote',b?'black':'white')};
$('rot').onclick=function(){userSide=!side;size();say(T(side?'side':'upright'))};
/* the TV's size and how far away it is: how far the phone turns to reach its edges */
$('tvUse').onclick=function(){var tv=parseFloat(String($('tvIn').value).replace(',','.')),ft=parseFloat(String($('tvFt').value).replace(',','.'))*(metric?3.28084:1);
if(!(tv>=10&&tv<=300)||!(ft>=1&&ft<=60)){say(T(metric?'enterm':'enterft'));return}
var w=2*Math.atan(tv*.8716/2/(ft*12))*57.29578,h=2*Math.atan(tv*.4903/2/(ft*12))*57.29578;
calib={sx:-1/w,sy:-1/h,tv:tv,ft:Math.round(ft*10)/10};store('porpoise-calib3',JSON.stringify(calib));$('opts').classList.remove('show');
wantMotion(function(){setTilt(true);say(T('tvset'))})};
if(metric){$('distL').innerHTML=T('distm');$('tvFt').placeholder='2.5'}
if(store('porpoise-remote')==='black')colour(true);
$('touchpad').onclick=function(){setTilt(false);body.classList.add('touch')};$('padback').onclick=function(){body.classList.remove('touch')};
var held=false,tv=$('tv');
function put(e,down){var r=tv.getBoundingClientRect();aim(Math.max(0,Math.min(1,(e.clientX-r.left)/r.width)),Math.max(0,Math.min(1,(e.clientY-r.top)/r.height)),down)}
tv.addEventListener('pointerdown',function(e){held=true;put(e,true);e.preventDefault()});
document.addEventListener('pointermove',function(e){if(held)put(e,true)});
function lift(e){if(!held)return;held=false;put(e,false)}
document.addEventListener('pointerup',lift);document.addEventListener('pointercancel',lift);
if(!window.isSecureContext){$('tilt').style.display='none';$('cal').style.display='none'}
var mq=window.matchMedia&&window.matchMedia('(orientation:landscape)');if(mq&&mq.addEventListener)mq.addEventListener('change',function(){setTimeout(size,60)});
setInterval(function(){if(ready()&&wantMotion.on)ws.send('s '+evs);evs=0},1000);
size();open();
if(!store('porpoise-guide')){store('porpoise-guide','1');$('guide').classList.add('show')}
})();
</script></body></html>
)PAGE";

/* ---- TLS: the page is a secure one (the browsers give motion only to
 * those). Porpoise is its own authority: a root made once on the console,
 * which a phone can install and trust (/porpoise.crt), and a certificate for
 * the console's address signed by it, made again when the address changes.
 * Untrusted, the phone warns once and lets the player through. ---------- */
struct Tls
{
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
    mbedtls_pk_context ca_key, key;
    mbedtls_x509_crt chain; /* this address's certificate, then the root */
    std::string ca_der;     /* the root, for /porpoise.crt */
    mbedtls_ssl_config conf;
    std::string ip; /* the address its certificate is for ("" none yet) */
    bool ready = false;
};
Tls *g_tls = nullptr;

/* Entropy: the CPU's own generator (RDRAND) where it answers, and the clock's
 * jitter mixed in. */
#if defined(__x86_64__)
__attribute__((target("rdrnd")))
#endif
int entropy_source(void *, unsigned char *out, size_t len, size_t *olen)
{
    std::size_t n = 0;
    while (n < len)
    {
        unsigned long long v = 0;
        int ok = 0;
#if defined(__x86_64__)
        for (int tries = 0; tries < 10 && !ok; ++tries)
            ok = __builtin_ia32_rdrand64_step(&v);
#endif
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        v ^= std::uint64_t(t.tv_nsec) * 0x9E3779B97F4A7C15ull ^ std::uint64_t(t.tv_sec);
        for (int i = 0; i < 8 && n < len; ++i)
            out[n++] = static_cast<unsigned char>(v >> (8 * i));
    }
    *olen = len;
    return 0;
}

bool read_all(const std::string &path, std::string &out)
{
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.append(buf, n);
    std::fclose(f);
    return !out.empty();
}

bool write_all(const std::string &path, const void *p, std::size_t n)
{
    std::FILE *f = std::fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const bool ok = std::fwrite(p, 1, n, f) == n;
    std::fclose(f);
    return ok;
}

/* "YYYYMMDDhhmmss" for a day count from 1970 (Howard Hinnant's civil date). */
std::string x509_date(long long days)
{
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned doe = unsigned(days - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    y += m <= 2;
    char b[16];
    std::snprintf(b, sizeof b, "%04lld%02u%02u000000", y, m, d);
    return b;
}

bool new_key(Tls &t, mbedtls_pk_context &k)
{
    return mbedtls_pk_setup(&k, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) == 0 &&
           mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(k), mbedtls_ctr_drbg_random, &t.drbg) == 0;
}

bool save_key(mbedtls_pk_context &k, const std::string &path)
{
    unsigned char kb[512];
    const int kn = mbedtls_pk_write_key_der(&k, kb, sizeof kb);
    const bool ok = kn > 0 && write_all(path, kb + sizeof kb - kn, std::size_t(kn));
    mbedtls_platform_zeroize(kb, sizeof kb);
    return ok;
}

bool load_key(Tls &t, mbedtls_pk_context &k, const std::string &path)
{
    std::string d;
    const bool ok = read_all(path, d) &&
                    mbedtls_pk_parse_key(&k, reinterpret_cast<const unsigned char *>(d.data()), d.size(), nullptr, 0,
                                         mbedtls_ctr_drbg_random, &t.drbg) == 0;
    if (!d.empty())
        mbedtls_platform_zeroize(&d[0], d.size());
    return ok;
}

/* A file that held a key: written over, then removed. */
void forget_file(const std::string &path)
{
    std::string d;
    if (!read_all(path, d))
        return;
    const std::string blank(d.size(), '\0');
    write_all(path, blank.data(), blank.size());
    if (!d.empty())
        mbedtls_platform_zeroize(&d[0], d.size());
    std::remove(path.c_str());
}

/* A certificate signed by issuer_key: the root (ip empty) or the address's. */
std::string make_cert(Tls &t, mbedtls_pk_context &subject_key, const std::string &ip, const unsigned char ip4[4])
{
    static const char *kRoot = "CN=Porpoise on PS5,O=Porpoise";
    mbedtls_x509write_cert w;
    mbedtls_x509write_crt_init(&w);
    unsigned char serial[16];
    mbedtls_ctr_drbg_random(&t.drbg, serial, sizeof serial);
    serial[0] &= 0x7f;
    const long long today = (long long)(time(nullptr) / 86400);
    const bool root = ip.empty();
    mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&w, &subject_key);
    mbedtls_x509write_crt_set_issuer_key(&w, root ? &subject_key : &t.ca_key);
    const std::string subject = root ? std::string(kRoot) : "CN=" + ip + ",O=Porpoise";
    bool ok = mbedtls_x509write_crt_set_subject_name(&w, subject.c_str()) == 0 &&
              mbedtls_x509write_crt_set_issuer_name(&w, kRoot) == 0 &&
              mbedtls_x509write_crt_set_serial_raw(&w, serial, sizeof serial) == 0;
    if (root)
        ok = ok && mbedtls_x509write_crt_set_validity(&w, "20260101000000", "20451231235959") == 0 &&
             mbedtls_x509write_crt_set_basic_constraints(&w, 1, 0) == 0 &&
             mbedtls_x509write_crt_set_key_usage(&w, MBEDTLS_X509_KU_KEY_CERT_SIGN | MBEDTLS_X509_KU_CRL_SIGN) == 0 &&
             mbedtls_x509write_crt_set_subject_key_identifier(&w) == 0;
    else
    {
        /* what phones ask of a server's certificate: its address named, for
         * serverAuth, at most 397 days */
        mbedtls_x509_san_list san{};
        san.node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
        san.node.san.unstructured_name.p = const_cast<unsigned char *>(ip4);
        san.node.san.unstructured_name.len = 4;
        mbedtls_asn1_sequence eku{};
        eku.buf.tag = MBEDTLS_ASN1_OID;
        eku.buf.p = reinterpret_cast<unsigned char *>(const_cast<char *>(MBEDTLS_OID_SERVER_AUTH));
        eku.buf.len = MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH);
        ok = ok &&
             mbedtls_x509write_crt_set_validity(&w, x509_date(today - 1).c_str(), x509_date(today + 390).c_str()) == 0 &&
             mbedtls_x509write_crt_set_basic_constraints(&w, 0, -1) == 0 &&
             mbedtls_x509write_crt_set_key_usage(&w, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) == 0 &&
             mbedtls_x509write_crt_set_ext_key_usage(&w, &eku) == 0 &&
             mbedtls_x509write_crt_set_subject_alternative_name(&w, &san) == 0 &&
             mbedtls_x509write_crt_set_authority_key_identifier(&w) == 0;
    }
    unsigned char buf[2048];
    const int n = ok ? mbedtls_x509write_crt_der(&w, buf, sizeof buf, mbedtls_ctr_drbg_random, &t.drbg) : -1;
    mbedtls_x509write_crt_free(&w);
    if (n <= 0)
        return {};
    return std::string(reinterpret_cast<const char *>(buf + sizeof buf - n), std::size_t(n));
}

std::string own_ip(unsigned char ip4[4]);

Tls *tls_start()
{
    Tls *t = new Tls;
    mbedtls_entropy_init(&t->entropy);
    mbedtls_ctr_drbg_init(&t->drbg);
    mbedtls_pk_init(&t->ca_key);
    mbedtls_pk_init(&t->key);
    mbedtls_x509_crt_init(&t->chain);
    mbedtls_ssl_config_init(&t->conf);
    const char *pers = "porpoise-phone";
    if (mbedtls_entropy_add_source(&t->entropy, entropy_source, nullptr, 32, MBEDTLS_ENTROPY_SOURCE_STRONG) != 0 ||
        mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->entropy,
                              reinterpret_cast<const unsigned char *>(pers), std::strlen(pers)) != 0)
        return t;
    const std::string dir = PORPOISE_DATA, ca_key = dir + "/phone-ca-key.der", ca_crt = dir + "/phone-ca.der",
                      key = dir + "/phone-key.der", crt = dir + "/phone-cert.der", for_ip = dir + "/phone-cert-ip.txt";
    std::remove((dir + "/phone-pointer-key.der").c_str()); /* (5.1 test 2's, no authority) */
    std::remove((dir + "/phone-pointer-cert.der").c_str());
    /* The address's certificate and the root that signed it. The root's key
     * is never kept: with it, anyone able to read Porpoise's folder could
     * sign for any site, and a phone that trusts Porpoise would believe it.
     * So a root signs the one address's certificate and its key is thrown
     * away; another address gets another root (and is trusted again). */
    unsigned char ip4[4] = {};
    const std::string ip = own_ip(ip4);
    t->ip = ip;
    std::string der, had_ip;
    read_all(for_ip, had_ip);
    const long long today = (long long)(time(nullptr) / 86400);
    long long made = 0;
    std::sscanf(had_ip.c_str(), "%*s %lld", &made);
    const std::string had = had_ip.substr(0, had_ip.find(' '));
    bool have = !ip.empty() && had == ip && today - made < 300 && load_key(*t, t->key, key) && read_all(crt, der) &&
                read_all(ca_crt, t->ca_der);
    if (!have && !ip.empty())
    {
        mbedtls_pk_free(&t->key);
        mbedtls_pk_init(&t->key);
        der.clear();
        /* A root a 5.1 test build left, with its key: it signs this once more
         * (a phone that trusted it still does). Otherwise a new root. */
        t->ca_der.clear();
        if (!load_key(*t, t->ca_key, ca_key) || !read_all(ca_crt, t->ca_der))
        {
            mbedtls_pk_free(&t->ca_key);
            mbedtls_pk_init(&t->ca_key);
            t->ca_der.clear();
            if (new_key(*t, t->ca_key) && !(t->ca_der = make_cert(*t, t->ca_key, "", nullptr)).empty())
            {
                write_all(ca_crt, t->ca_der.data(), t->ca_der.size());
                porpoise::debuglog::app("phone: Porpoise's certificate authority made");
            }
            else
                t->ca_der.clear();
        }
        if (!t->ca_der.empty() && new_key(*t, t->key) && !(der = make_cert(*t, t->key, ip, ip4)).empty())
        {
            save_key(t->key, key);
            write_all(crt, der.data(), der.size());
            const std::string line = ip + " " + std::to_string(today);
            write_all(for_ip, line.data(), line.size());
            have = true;
            porpoise::debuglog::app("phone: a certificate made for %s", ip.c_str());
        }
    }
    mbedtls_pk_free(&t->ca_key); /* (wiped) */
    mbedtls_pk_init(&t->ca_key);
    forget_file(ca_key);
    if (!have || mbedtls_x509_crt_parse_der(&t->chain, reinterpret_cast<const unsigned char *>(der.data()), der.size()) != 0 ||
        mbedtls_x509_crt_parse_der(&t->chain, reinterpret_cast<const unsigned char *>(t->ca_der.data()), t->ca_der.size()) != 0)
    {
        porpoise::debuglog::app("phone: no certificate for this address: the page stays plain (no tilt)");
        return t;
    }
    if (mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM,
                                    MBEDTLS_SSL_PRESET_DEFAULT) != 0 ||
        mbedtls_ssl_conf_own_cert(&t->conf, &t->chain, &t->key) != 0)
        return t;
    mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
    t->ready = true;
    return t;
}

void tls_stop(Tls *t)
{
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_x509_crt_free(&t->chain);
    mbedtls_pk_free(&t->key);
    mbedtls_pk_free(&t->ca_key);
    mbedtls_ctr_drbg_free(&t->drbg);
    mbedtls_entropy_free(&t->entropy);
    delete t;
}

/* One connection: plain, or TLS. */
struct Conn
{
    int fd = -1;
    mbedtls_ssl_context *ssl = nullptr;
};

int bio_send(void *ctx, const unsigned char *buf, size_t len)
{
    const ssize_t n = ::send(int(reinterpret_cast<std::intptr_t>(ctx)), buf, len, MSG_NOSIGNAL);
    if (n < 0)
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE
                                                                          : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    return int(n);
}

int bio_recv(void *ctx, unsigned char *buf, size_t len)
{
    const ssize_t n = ::recv(int(reinterpret_cast<std::intptr_t>(ctx)), buf, len, 0);
    if (n < 0)
        return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ
                                                                          : MBEDTLS_ERR_SSL_INTERNAL_ERROR;
    if (n == 0)
        return MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY;
    return int(n);
}

void conn_close(Conn &c)
{
    if (c.ssl)
    {
        mbedtls_ssl_close_notify(c.ssl);
        mbedtls_ssl_free(c.ssl);
        delete c.ssl;
        c.ssl = nullptr;
    }
    if (c.fd >= 0)
        ::close(c.fd);
    c.fd = -1;
}

bool wait_fd(int fd, short events, int ms)
{
    pollfd p{fd, events, 0};
    return ::poll(&p, 1, ms) > 0;
}

/* Up to len bytes within ms: > 0 read, 0 nothing yet, -1 closed. */
int conn_read(Conn &c, void *buf, std::size_t len, int ms)
{
    const std::uint64_t until = now_ms() + std::uint64_t(ms < 0 ? 0 : ms);
    for (;;)
    {
        if (c.ssl)
        {
            const int n = mbedtls_ssl_read(c.ssl, static_cast<unsigned char *>(buf), len);
            if (n > 0)
                return n;
            if (n != MBEDTLS_ERR_SSL_WANT_READ && n != MBEDTLS_ERR_SSL_WANT_WRITE)
                return -1;
        }
        else
        {
            const ssize_t r = ::recv(c.fd, buf, len, 0);
            if (r > 0)
                return int(r);
            if (r == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                return -1;
        }
        const std::uint64_t t = now_ms();
        if (t >= until || !wait_fd(c.fd, POLLIN, int(until - t)))
            return 0;
    }
}

bool conn_pending(Conn &c) { return c.ssl && mbedtls_ssl_get_bytes_avail(c.ssl) > 0; }

bool send_all(Conn &c, const void *p, std::size_t n)
{
    const unsigned char *b = static_cast<const unsigned char *>(p);
    const std::uint64_t until = now_ms() + 2000;
    while (n)
    {
        int w;
        if (c.ssl)
        {
            w = mbedtls_ssl_write(c.ssl, b, n);
            if (w == MBEDTLS_ERR_SSL_WANT_WRITE || w == MBEDTLS_ERR_SSL_WANT_READ)
                w = 0;
            else if (w < 0)
                return false;
        }
        else
        {
            const ssize_t r = ::send(c.fd, b, n, MSG_NOSIGNAL);
            if (r < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                return false;
            w = r < 0 ? 0 : int(r);
        }
        b += w;
        n -= std::size_t(w);
        if (n && now_ms() >= until)
            return false;
        if (n && w == 0)
            wait_fd(c.fd, POLLOUT, 100);
    }
    return true;
}

/* A text message to the page. */
bool ws_text(Conn &c, const std::string &m)
{
    std::uint8_t h[2] = {0x81, std::uint8_t(std::min<std::size_t>(m.size(), 125))};
    return send_all(c, h, 2) && send_all(c, m.data(), h[1]);
}

std::string header(const std::string &req, const char *name)
{
    std::string lower = req;
    for (char &ch : lower)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    std::string key = std::string("\r\n") + name + ":";
    for (char &ch : key)
        ch = char(std::tolower(static_cast<unsigned char>(ch)));
    const std::size_t at = lower.find(key);
    if (at == std::string::npos)
        return {};
    std::size_t b = at + key.size();
    const std::size_t e = req.find("\r\n", b);
    while (b < e && req[b] == ' ')
        ++b;
    return req.substr(b, e - b);
}

/* A new connection, until its request is whole: TLS (it starts with a
 * handshake record) or plain. Taken as it comes, never waited for: a
 * connection that says nothing (a browser's spare one) holds nobody up. */
struct Waiting
{
    Conn c;
    int stage = 0; /* 0 its first byte, 1 the TLS handshake, 2 the request */
    bool want_write = false;
    std::string req;
    std::uint64_t born_ms = 0;
};

/* What has come so far. False: to be closed. ready: its request is whole. */
bool advance(Waiting &w, bool &ready)
{
    ready = false;
    w.want_write = false;
    if (w.stage == 0)
    {
        unsigned char first = 0;
        const ssize_t n = ::recv(w.c.fd, &first, 1, MSG_PEEK);
        if (n == 0)
            return false;
        if (n < 0)
            return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        if (first != 0x16 || !g_tls || !g_tls->ready)
            w.stage = 2; /* plain */
        else
        {
            w.c.ssl = new mbedtls_ssl_context;
            mbedtls_ssl_init(w.c.ssl);
            if (mbedtls_ssl_setup(w.c.ssl, &g_tls->conf) != 0)
                return false;
            /* (the descriptor itself as the context: c is copied around) */
            mbedtls_ssl_set_bio(w.c.ssl, reinterpret_cast<void *>(std::intptr_t(w.c.fd)), bio_send, bio_recv, nullptr);
            w.stage = 1;
        }
    }
    if (w.stage == 1)
    {
        const int r = mbedtls_ssl_handshake(w.c.ssl);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE)
        {
            w.want_write = r == MBEDTLS_ERR_SSL_WANT_WRITE;
            return true;
        }
        if (r != 0)
        {
            static unsigned logged = 0;
            if (logged++ < 8) /* (a phone that hasn't trusted the certificate yet closes here) */
                porpoise::debuglog::app("phone: TLS handshake ended (-0x%04x)", unsigned(-r));
            return false;
        }
        w.stage = 2;
    }
    char buf[1024];
    while (w.req.find("\r\n\r\n") == std::string::npos && w.req.size() < 8192)
    {
        const int n = conn_read(w.c, buf, sizeof buf, 0);
        if (n < 0)
            return false;
        if (n == 0)
            return true; /* the rest is still to come */
        w.req.append(buf, std::size_t(n));
    }
    /* 5.5: the sign-in's form comes with a body: all of it, and not much of one. */
    if (w.req.compare(0, 13, "POST /signin ") == 0)
    {
        const std::size_t head = w.req.find("\r\n\r\n");
        const int length = std::atoi(header(w.req, "Content-Length").c_str());
        if (head == std::string::npos || length < 0 || length > 4096)
            return false;
        while (w.req.size() < head + 4 + std::size_t(length))
        {
            const int n = conn_read(w.c, buf, sizeof buf, 0);
            if (n < 0)
                return false;
            if (n == 0)
                return true;
            w.req.append(buf, std::size_t(n));
        }
        mbedtls_platform_zeroize(buf, sizeof buf);
    }
    ready = true;
    return true;
}

/* The page: a form, and what became of it. Its words are the console's language's. */
const char kSignPage[] = R"PAGE(<!DOCTYPE html>
<html lang="{lang}"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="theme-color" content="#0b0d13"><title>Porpoise</title><style>
*{box-sizing:border-box;margin:0}html,body{min-height:100%;background:#0b0d13;color:#fff;font:400 17px/1.5 -apple-system,system-ui,sans-serif}
main{max-width:460px;margin:0 auto;padding:calc(env(safe-area-inset-top) + 48px) 24px calc(env(safe-area-inset-bottom) + 32px)}
a{display:block;margin-top:18px;color:#35d2ff;font-weight:700}.b{font-weight:800;font-size:22px;color:#35d2ff;margin-bottom:36px}h1{font-size:28px;line-height:1.2;font-weight:800}
p{color:#c6cbd6;margin-top:12px}label{display:block;font-weight:600;font-size:15px;margin:22px 0 8px}
input{width:100%;height:54px;padding:0 16px;border-radius:14px;border:1px solid #6b707c;background:#1b1e26;color:#fff;font:600 17px -apple-system,system-ui,sans-serif}
input:focus{outline:0;border:2px solid #35d2ff}button{width:100%;height:56px;margin-top:28px;border:0;border-radius:28px;background:#35d2ff;color:#05293c;font:800 18px -apple-system,system-ui,sans-serif}
button:disabled{opacity:.55}#e{color:#ff8d8d;font-weight:600;min-height:0}small{display:block;margin-top:20px;font-size:14px;color:#b4bac6}
#d{display:none;text-align:center;padding-top:14vh}svg{display:block;margin:0 auto 28px}</style></head><body><main>
<div class="b">Porpoise</div><form id="f"><h1>{title}</h1><p>{lead}</p>
<!--u--><label for="u">{user}</label><input id="u" name="user" type="text" autocomplete="username" autocapitalize="none" autocorrect="off" spellcheck="false" maxlength="64" required><!--/u--><!--l--><a href="{link_to}" target="_blank" rel="noreferrer">{link}</a><!--/l-->
<label for="p">{password}</label><input id="p" name="password" type="password" autocomplete="current-password" maxlength="256" required>
<button id="b">{button}</button><p id="e" role="alert"></p><small>{keep}</small></form>
<div id="d"><svg width="96" height="96" viewBox="0 0 96 96" aria-hidden="true"><circle cx="48" cy="48" r="48" fill="#35d2ff"/><path d="M29 49l13 13 26-28" fill="none" stroke="#05293c" stroke-width="8" stroke-linecap="round" stroke-linejoin="round"/></svg>
<h1>{done}</h1><p>{done_lead}</p></div></main><script>
(function(){var $=function(i){return document.getElementById(i)},go=$('b').textContent,busy=false,over=false,miss=0;
function rest(t){busy=false;$('b').disabled=false;$('b').textContent=go;$('e').textContent=t||''}
function look(){if(over)return;fetch('/signin/state',{cache:'no-store'}).then(function(r){return r.json()}).then(function(j){miss=0;
if(j.s===2){over=true;$('p').value='';$('f').style.display='none';$('d').style.display='block';return}
if(j.s===3&&busy)rest(j.m);if(j.s===4){rest($('f').dataset.closed);$('b').disabled=true}else if(!busy&&$('b').disabled)rest('')
}).catch(function(){if(++miss===4&&!over)rest($('f').dataset.lost)}).then(function(){setTimeout(look,1000)})}
$('f').addEventListener('submit',function(e){e.preventDefault();if(busy)return;busy=true;$('b').disabled=true;$('b').textContent=$('f').dataset.busy;$('e').textContent='';
fetch('/signin',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},
body:'user='+encodeURIComponent($('u')?$('u').value.trim():'key')+'&password='+encodeURIComponent($('p').value)}).then(function(r){if(!r.ok)rest($('f').dataset.closed)}).catch(function(){rest($('f').dataset.lost)})});
look()})();
</script></body></html>
)PAGE";

std::string html(const std::string &s)
{
    std::string out;
    for (const char c : s)
        switch (c)
        {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    return out;
}

/* A string for JSON (control characters left out). */
std::string json(const std::string &s)
{
    std::string out = "\"";
    for (const char c : s)
    {
        if (c == '"' || c == '\\')
            out += '\\';
        if (static_cast<unsigned char>(c) >= 32)
            out += c;
    }
    return out + "\"";
}

std::string signin_page()
{
    SignInText t;
    {
        std::lock_guard<std::mutex> hold(g_sign.m);
        t = g_sign.text;
    }
    std::string page = kSignPage;
    auto cut = [&page](const char *from, const char *to) {
        const std::size_t a = page.find(from), b = page.find(to);
        if (a != std::string::npos && b != std::string::npos)
            page.erase(a, b + std::strlen(to) - a);
    };
    if (t.user.empty())
    {
        cut("<!--u-->", "<!--/u-->");
        const char *const secret = "type=\"password\" autocomplete=\"current-password\"";
        page.replace(page.find(secret), std::strlen(secret), "type=\"text\" autocomplete=\"off\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"");
    }
    if (t.link.empty())
        cut("<!--l-->", "<!--/l-->");
    auto put = [&page](const char *name, const std::string &value) {
        for (std::size_t at; (at = page.find(name)) != std::string::npos;)
            page.replace(at, std::strlen(name), html(value));
    };
    page.replace(page.find("<form id=\"f\">"), 13, "<form id=\"f\" data-busy=\"{busy}\" data-closed=\"{closed}\" data-lost=\"{lost}\">");
    put("{lang}", t.lang);
    put("{title}", t.title);
    put("{lead}", t.lead);
    put("{user}", t.user);
    put("{password}", t.password);
    put("{link}", t.link);
    put("{link_to}", t.link_to);
    put("{button}", t.button);
    put("{keep}", t.keep);
    put("{busy}", t.busy);
    put("{closed}", t.closed);
    put("{lost}", t.lost);
    put("{done}", t.done);
    put("{done_lead}", t.done_lead);
    return page;
}

void reply(Conn &c, const char *status, const char *type, const void *body, std::size_t n, const char *extra = "")
{
    char head[512];
    std::snprintf(head, sizeof head,
                  "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\n%s"
                  "Connection: close\r\n\r\n",
                  status, type, n, extra);
    send_all(c, head, std::strlen(head));
    if (n)
        send_all(c, body, n);
}

/* One request on c: true when c is now a WebSocket (kept open), false when it
 * was answered (and is to be closed). */
bool serve(Conn &c, const std::string &req)
{
    const std::string key = header(req, "Sec-WebSocket-Key");
    if (req.compare(0, 7, "GET /ws") == 0 && !key.empty())
    {
        /* Only Porpoise's own page, opened at the console's address: a page of some other
         * site, open on any device at home, isn't a Remote (browsers always say where a
         * WebSocket is from; a name instead of the address is a rebound one) */
        const std::string origin = header(req, "Origin"), at = header(req, "Host");
        const std::size_t sep = origin.find("://");
        if (at.empty() || at.find_first_not_of("0123456789.:") != std::string::npos || sep == std::string::npos ||
            origin.compare(sep + 3, std::string::npos, at) != 0)
        {
            reply(c, "403 Forbidden", "text/plain", nullptr, 0);
            return false;
        }
        const std::string ans = "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                                "Sec-WebSocket-Accept: " +
                                accept_key(key) + "\r\n\r\n";
        return send_all(c, ans.data(), ans.size());
    }
    /* Porpoise's authority, for a phone to trust (plain or secure) */
    if (req.compare(0, 18, "GET /porpoise.crt ") == 0 && g_tls && !g_tls->ca_der.empty())
    {
        reply(c, "200 OK", "application/x-x509-ca-cert", g_tls->ca_der.data(), g_tls->ca_der.size(),
              "Content-Disposition: attachment; filename=\"Porpoise.crt\"\r\n");
        return false;
    }
    /* the plain page sends on to the secure one, where tilt works */
    if (!c.ssl && g_tls && g_tls->ready)
    {
        std::string host = header(req, "Host");
        if (host.empty() || host.find_first_of("\r\n\"<> ") != std::string::npos)
        {
            const std::string own = url(); /* ("" with no network: nowhere to send it on to) */
            if (own.size() <= 7)
            {
                reply(c, "404 Not Found", "text/plain", nullptr, 0);
                return false;
            }
            host = own.substr(7);
        }
        const int player = page_player(req);
        const std::string loc = "Location: https://" + host + "/" +
                                (req.compare(0, 12, "GET /signin ") == 0 ? std::string("signin")
                                 : player >= 0                         ? std::to_string(player + 1)
                                                                       : std::string()) +
                                "\r\n";
        reply(c, "302 Found", "text/plain", nullptr, 0, loc.c_str());
        return false;
    }
    /* 5.5: signing in on the phone: only here, past the plain page, so never in the clear. */
    if (c.ssl && (req.compare(0, 11, "GET /signin") == 0 || req.compare(0, 13, "POST /signin ") == 0))
    {
        bool open;
        {
            std::lock_guard<std::mutex> hold(g_sign.m);
            open = g_sign.open;
            if (open)
                g_sign.seen_ms = now_ms();
        }
        if (req.compare(0, 18, "GET /signin/state ") == 0)
        {
            std::string body;
            {
                std::lock_guard<std::mutex> hold(g_sign.m);
                /* (signed in still says so once the TV has moved on) */
                const int state = g_sign.state == 2 ? 2 : open ? g_sign.state : 4;
                body = "{\"s\":" + std::to_string(state) + ",\"m\":" + json(g_sign.message) + "}";
            }
            reply(c, "200 OK", "application/json", body.data(), body.size());
        }
        else if (req.compare(0, 12, "GET /signin ") == 0)
        {
            const std::string page = signin_page();
            reply(c, "200 OK", "text/html; charset=utf-8", page.data(), page.size(),
                  "Referrer-Policy: no-referrer\r\nX-Frame-Options: DENY\r\n");
        }
        else if (req.compare(0, 13, "POST /signin ") == 0)
        {
            /* (from this page alone, as the WebSocket above) */
            const std::string at = header(req, "Host");
            bool ok = open && !at.empty() && at.find_first_not_of("0123456789.:") == std::string::npos &&
                      header(req, "Origin") == "https://" + at;
            if (ok)
            {
                std::string body = req.substr(req.find("\r\n\r\n") + 4);
                std::string user = form_field(body, "user"), password = form_field(body, "password");
                wipe(body);
                std::lock_guard<std::mutex> hold(g_sign.m);
                ok = g_sign.state != 1 && !g_sign.sent && !user.empty() && user.size() <= 64 && !password.empty() &&
                     password.size() <= 256;
                if (ok)
                {
                    g_sign.user = user;
                    g_sign.password = password;
                    g_sign.sent = true;
                    g_sign.state = 1;
                    g_sign.message.clear();
                }
                wipe(password);
            }
            reply(c, ok ? "204 No Content" : "409 Conflict", "text/plain", nullptr, 0);
        }
        else
            reply(c, "404 Not Found", "text/plain", nullptr, 0);
        return false;
    }
    const bool root = req.compare(0, 6, "GET / ") == 0 || req.compare(0, 6, "GET /?") == 0 ||
                      page_player(req) >= 0;
    if (root)
        reply(c, "200 OK", "text/html; charset=utf-8", kPage, sizeof kPage - 1);
    else
        reply(c, "404 Not Found", "text/plain", nullptr, 0);
    return false;
}

/* A phone's WebSocket: its frames as they come, into its player's state. */
struct Client
{
    Conn c;
    std::string in;
    int player = -1;
    int move_to = -1; /* 5.5: the player it asked to be ("g n") */
    std::string id;   /* the phone's own, so it comes back as the player it was */
    int hold_sent = -1; /* what it was last told of its player's game ("o n") */
    std::uint64_t heard_ms = 0, ping_ms = 0; /* anything from it; the last ping to it */
};

void set_buttons(int player, std::uint32_t mask) { g_phone[player].buttons = mask; }

void set_point(int player, float x, float y, bool down)
{
    std::lock_guard<std::mutex> g(g_lock);
    Phone &ph = g_phone[player];
    const std::uint64_t t = now_ms();
    if (ph.down && !down)
        ph.up_ms = t;
    ph.x = x, ph.y = y, ph.down = down;
    if (ph.last_ms && down)
        ph.gap = std::max(ph.gap, int(t - ph.last_ms));
    ph.last_ms = t;
    ++ph.count;
    if (t - ph.window_ms >= 1000)
    {
        ph.rate = ph.window_ms ? float(ph.count) * 1000.0f / float(t - ph.window_ms) : 0.0f;
        ph.max_gap = ph.gap;
        ph.count = ph.gap = 0;
        ph.window_ms = t;
    }
}

/* Nothing of a phone left for the next one to be this player. */
void let_go(int player)
{
    g_phone[player].buttons = 0;
    set_point(player, 0, 0, false);
    std::lock_guard<std::mutex> g(g_lock);
    g_phone[player].up_ms = g_phone[player].motion_ms = 0;
}

bool read_frames(Client &cl)
{
    char buf[2048];
    do
    {
        const int n = conn_read(cl.c, buf, sizeof buf, 0);
        if (n < 0)
            return false;
        if (n == 0)
            break;
        cl.in.append(buf, std::size_t(n));
        cl.heard_ms = now_ms();
    } while (conn_pending(cl.c));
    for (;;)
    {
        std::string &in = cl.in;
        if (in.size() < 2)
            return true;
        const std::uint8_t *p = reinterpret_cast<const std::uint8_t *>(in.data());
        const int op = p[0] & 0x0f;
        std::uint64_t len = p[1] & 0x7f;
        std::size_t at = 2;
        if (len == 126)
        {
            if (in.size() < 4)
                return true;
            len = std::uint64_t(p[2]) << 8 | p[3];
            at = 4;
        }
        else if (len == 127)
            return false; /* (never this long) */
        const bool masked = p[1] & 0x80;
        if (in.size() < at + (masked ? 4 : 0) + len)
            return true;
        std::uint8_t mask[4] = {};
        if (masked)
        {
            std::memcpy(mask, p + at, 4);
            at += 4;
        }
        std::string msg(in, at, std::size_t(len));
        for (std::size_t i = 0; i < msg.size(); ++i)
            msg[i] = char(msg[i] ^ mask[i & 3]);
        in.erase(0, at + std::size_t(len));
        if (op == 8)
            return false;
        if (op == 9) /* ping: pong */
        {
            std::uint8_t pong[2 + 125] = {0x8a, std::uint8_t(std::min<std::size_t>(msg.size(), 125))};
            std::memcpy(pong + 2, msg.data(), pong[1]);
            send_all(cl.c, pong, 2u + pong[1]);
        }
        else if (op == 1 && cl.player >= 0)
        {
            float x, y;
            bool down;
            std::uint32_t m = 0;
            int hz = 0;
            if (parse_buttons(msg, m))
                set_buttons(cl.player, m);
            else if (std::sscanf(msg.c_str(), "s %d", &hz) == 1)
                g_phone[cl.player].sensor_hz = std::clamp(hz, 0, 1000);
            else if (std::sscanf(msg.c_str(), "g %d", &hz) == 1)
            {
                if (hz >= 1 && hz <= kPhones)
                    cl.move_to = hz - 1;
            }
            else if (std::sscanf(msg.c_str(), "f %d", &hz) == 1)
                set_smoothing(hz); /* its Settings: every phone hears of it below */
            else if (int v[6]; std::sscanf(msg.c_str(), "m %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6)
            {
                /* the phone's own motion, in a Wii Remote's axes: milli-g, and milliradians a second */
                std::lock_guard<std::mutex> g(g_lock);
                Phone &ph = g_phone[cl.player];
                for (int i = 0; i < 3; ++i)
                {
                    ph.accel[i] = float(std::clamp(v[i], -16000, 16000)) * 0.001f;
                    ph.gyro[i] = float(std::clamp(v[3 + i], -40000, 40000)) * 0.001f;
                }
                ph.motion_ms = now_ms();
            }
            else if (parse_message(msg, x, y, down))
                set_point(cl.player, x, y, down);
        }
    }
}

void *thread_main(void *)
{
    if (!g_tls)
        g_tls = tls_start();
    g_secure = g_tls->ready;
    const int ls = ::socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0)
    {
        porpoise::debuglog::app("phone: no socket (errno %d)", errno);
        g_running = false;
        return nullptr;
    }
    int one = 1;
    ::setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
#ifdef __FreeBSD__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons(kPort);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (::bind(ls, reinterpret_cast<sockaddr *>(&a), sizeof a) != 0 || ::listen(ls, 8) != 0)
    {
        porpoise::debuglog::app("phone: port %d not opened (errno %d)", kPort, errno);
        ::close(ls);
        g_running = false;
        return nullptr;
    }
    porpoise::debuglog::app("phone: the page is at %s", url().c_str());
    std::vector<Client> clients;
    std::vector<Waiting> waiting;
    auto drop = [&](std::size_t i) {
        Client &cl = clients[i];
        if (cl.player >= 0)
        {
            g_phone[cl.player].here = false;
            let_go(cl.player);
            porpoise::debuglog::app("phone: player %d's phone left", cl.player + 1);
        }
        conn_close(cl.c);
        clients.erase(clients.begin() + long(i));
    };
    int smoothing_sent = g_smoothing.load();
    std::uint64_t tls_checked_ms = now_ms();
    while (g_want)
    {
        const std::uint64_t now = now_ms();
        /* No certificate yet (the PS5 had no address when the page started), or
         * the address changed: made again, for the address it has now. */
        if (now - tls_checked_ms >= 5000)
        {
            tls_checked_ms = now;
            if (const std::string ip = own_ip(nullptr); !ip.empty() && ip != g_tls->ip)
            {
                while (!clients.empty())
                    drop(clients.size() - 1);
                for (Waiting &w : waiting)
                    conn_close(w.c);
                waiting.clear();
                tls_stop(g_tls);
                g_tls = tls_start();
                g_secure = g_tls->ready;
            }
        }
        /* A phone that went to sleep or out of reach says nothing, and its
         * connection stays open: one not heard from (its browser answers the
         * pings by itself) has left, its buttons let go. */
        for (std::size_t i = clients.size(); i-- > 0;)
        {
            Client &cl = clients[i];
            if (now - cl.heard_ms > 6000)
                drop(i);
            else if (now - cl.ping_ms >= 2000)
            {
                static const std::uint8_t ping[2] = {0x89, 0};
                cl.ping_ms = now;
                send_all(cl.c, ping, 2);
            }
        }
        if (const int sm = g_smoothing.load(); sm != smoothing_sent)
        {
            smoothing_sent = sm;
            for (Client &cl : clients)
                ws_text(cl.c, "f " + std::to_string(sm));
        }
        for (Client &cl : clients)
            if (cl.player >= 0)
                if (const int h = g_hold[cl.player].load(); h != cl.hold_sent)
                {
                    cl.hold_sent = h;
                    ws_text(cl.c, "o " + std::to_string(h));
                }
        const std::size_t nc = clients.size(), nw = waiting.size();
        std::vector<pollfd> p(1 + nc + nw);
        p[0] = {ls, POLLIN, 0};
        bool pending = false;
        for (std::size_t i = 0; i < nc; ++i)
        {
            p[1 + i] = {clients[i].c.fd, POLLIN, 0};
            pending |= conn_pending(clients[i].c);
        }
        for (std::size_t i = 0; i < nw; ++i)
        {
            p[1 + nc + i] = {waiting[i].c.fd, short(waiting[i].want_write ? POLLOUT : POLLIN), 0};
            pending |= conn_pending(waiting[i].c);
        }
        if (::poll(p.data(), nfds_t(p.size()), pending ? 0 : 100) < 0)
            continue;
        for (std::size_t i = nc; i-- > 0;)
            if ((p[1 + i].revents & (POLLIN | POLLHUP | POLLERR)) || conn_pending(clients[i].c))
                if (!read_frames(clients[i]))
                    drop(i);
        /* 5.5: a phone that asked to be another player: that player's phone, if
         * there is one, takes its place. */
        for (std::size_t i = 0; i < clients.size(); ++i)
        {
            const int from = clients[i].player, to = std::exchange(clients[i].move_to, -1);
            if (to < 0 || to == from || from < 0)
                continue;
            Client *other = nullptr;
            for (Client &cl : clients)
                if (cl.player == to)
                    other = &cl;
            let_go(from);
            let_go(to);
            clients[i].player = to;
            clients[i].hold_sent = -1;
            g_phone[to].here = true;
            g_phone[from].here = other != nullptr;
            ws_text(clients[i].c, "i " + std::to_string(to));
            if (other)
            {
                other->player = from;
                other->hold_sent = -1;
                ws_text(other->c, "i " + std::to_string(from));
            }
            porpoise::debuglog::app("phone: player %d's phone is player %d's now%s", from + 1, to + 1,
                                    other ? " (and the other way round)" : "");
        }
        /* the connections on their way in: each as far as it has come */
        for (std::size_t i = nw; i-- > 0;)
        {
            Waiting &w = waiting[i];
            bool ready = false, keep = now_ms() - w.born_ms < 5000;
            if (keep && ((p[1 + nc + i].revents & (POLLIN | POLLOUT | POLLHUP | POLLERR)) || conn_pending(w.c)))
                keep = advance(w, ready);
            if (keep && !ready)
                continue;
            Client cl;
            cl.c = w.c;
            std::string req = std::move(w.req);
            waiting.erase(waiting.begin() + long(i));
            const bool socket = keep && serve(cl.c, req);
            if (req.compare(0, 5, "POST ") == 0)
                wipe(req); /* (it held a password) */
            if (socket)
            {
                int wanted = -1;
                parse_join(req, wanted, cl.id);
                /* the same phone again (its page reloaded, its Wi-Fi back): its old
                 * link goes, and it is the player it was */
                if (!cl.id.empty())
                    for (std::size_t k = clients.size(); k-- > 0;)
                        if (clients[k].id == cl.id)
                        {
                            if (wanted < 0)
                                wanted = clients[k].player;
                            drop(k);
                        }
                /* the player its code was for, else the next free one */
                if (wanted >= 0 && !g_phone[wanted].here)
                    cl.player = wanted;
                for (int k = 0; k < kPhones && cl.player < 0; ++k)
                    if (!g_phone[k].here)
                        cl.player = k;
                if (cl.player < 0)
                {
                    ws_text(cl.c, "full");
                    conn_close(cl.c);
                }
                else
                {
                    g_phone[cl.player].here = true;
                    cl.heard_ms = cl.ping_ms = now_ms();
                    ws_text(cl.c, "i " + std::to_string(cl.player));
                    ws_text(cl.c, "f " + std::to_string(g_smoothing.load()));
                    porpoise::debuglog::app("phone: a phone connected as player %d%s", cl.player + 1,
                                            cl.c.ssl ? " (secure)" : "");
                    clients.push_back(std::move(cl));
                }
            }
            else
                conn_close(cl.c);
        }
        if (p[0].revents & POLLIN)
        {
            const int fd = ::accept(ls, nullptr, nullptr);
            if (fd >= 0)
            {
                if (waiting.size() >= 8) /* (the oldest gives way) */
                {
                    conn_close(waiting.front().c);
                    waiting.erase(waiting.begin());
                }
                Waiting w;
                w.c.fd = fd;
                w.born_ms = now_ms();
#ifdef SO_NOSIGPIPE
                /* a phone that closed its end: an error to the next write, not a signal that ends Porpoise */
                int on = 1;
                ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#endif
                ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
                waiting.push_back(std::move(w));
            }
        }
    }
    while (!clients.empty())
        drop(clients.size() - 1);
    for (Waiting &w : waiting)
        conn_close(w.c);
    ::close(ls);
    g_running = false;
    /* turned on again while this was closing (set_enabled saw it still running) */
    if (g_want && !g_running.exchange(true))
        return thread_main(nullptr);
    return nullptr;
}

/* The address the console reaches the network from (a UDP connect only
 * picks the route: nothing is sent). */
std::string own_ip(unsigned char ip4[4])
{
    const int fd = ::socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return {};
    sockaddr_in to{};
#ifdef __FreeBSD__
    to.sin_len = sizeof to;
#endif
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = inet_addr("8.8.8.8");
    sockaddr_in own{};
    socklen_t length = sizeof own;
    const bool ok = ::connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0 &&
                    ::getsockname(fd, reinterpret_cast<sockaddr *>(&own), &length) == 0 && own.sin_addr.s_addr != 0;
    ::close(fd);
    if (!ok)
        return {};
    if (ip4)
        std::memcpy(ip4, &own.sin_addr.s_addr, 4);
    char ip[INET_ADDRSTRLEN] = "";
    inet_ntop(AF_INET, &own.sin_addr, ip, sizeof ip);
    return ip;
}
} // namespace

void set_enabled(bool on)
{
    g_want = on;
    if (!on || g_running.exchange(true))
        return;
    pthread_t t{};
    if (create_title_thread(&t, &thread_main, nullptr) != 0)
    {
        g_running = false;
        return;
    }
    pthread_detach(t);
}

bool enabled() { return g_want.load(); }

std::string url()
{
    const std::string ip = own_ip(nullptr);
    /* (http: the page sends a phone on to https itself, where it can) */
    return ip.empty() ? std::string() : "http://" + ip + ":" + std::to_string(kPort);
}

int phones()
{
    int n = 0;
    for (const Phone &p : g_phone)
        n += p.here.load();
    return n;
}

bool connected() { return phones() > 0; }

bool player_connected(int player) { return player >= 0 && player < kPhones && g_phone[player].here.load(); }

std::uint32_t buttons(int player) { return player_connected(player) ? g_phone[player].buttons.load() : 0u; }

Stats stats(int player)
{
    Stats s;
    if (!player_connected(player))
        return s;
    std::lock_guard<std::mutex> g(g_lock);
    const Phone &ph = g_phone[player];
    const bool fresh = now_ms() - ph.last_ms < 1500;
    s.rate = fresh ? ph.rate : 0;
    s.max_gap_ms = fresh ? ph.max_gap : 0;
    s.sensor_hz = ph.sensor_hz.load();
    return s;
}

void set_smoothing(int level) { g_smoothing = std::clamp(level, 0, 4); }
bool motion(int player, float *accel, float *gyro)
{
    if (!player_connected(player))
        return false;
    std::lock_guard<std::mutex> g(g_lock);
    const Phone &ph = g_phone[player];
    if (!ph.motion_ms || now_ms() - ph.motion_ms > 250)
        return false;
    for (int i = 0; i < 3; ++i)
        accel[i] = ph.accel[i], gyro[i] = ph.gyro[i];
    return true;
}
void set_hold(int player, int hold)
{
    if (player >= 0 && player < kPhones)
        g_hold[player] = hold;
}
int smoothing() { return g_smoothing.load(); }

bool pointer(int player, float &x, float &y)
{
    if (!player_connected(player))
        return false;
    std::lock_guard<std::mutex> g(g_lock);
    const Phone &ph = g_phone[player];
    /* while a finger is down (or Tilt is on), and 1.5 s after (time to press a button) */
    if (!ph.down && now_ms() - ph.up_ms > 1500)
        return false;
    x = ph.x;
    y = ph.y;
    return true;
}

/* ---- signing in ---------------------------------------------------------------------------- */

void open_signin(const SignInText &text)
{
    {
        std::lock_guard<std::mutex> hold(g_sign.m);
        g_sign.text = text;
        g_sign.open = true;
        g_sign.sent = false;
        g_sign.state = 0;
        g_sign.message.clear();
        g_sign.seen_ms = 0;
    }
    set_enabled(true);
}

void close_signin()
{
    std::lock_guard<std::mutex> hold(g_sign.m);
    g_sign.open = g_sign.sent = false;
    wipe(g_sign.password);
    g_sign.user.clear();
    g_sign.seen_ms = 0;
    if (g_sign.state != 2)
        g_sign.state = 0;
}

std::string signin_url()
{
    const std::string own = g_secure.load() ? url() : std::string();
    return own.size() > 7 ? "https://" + own.substr(7) + "/signin" : std::string();
}

bool signin_seen()
{
    std::lock_guard<std::mutex> hold(g_sign.m);
    return g_sign.open && g_sign.seen_ms && now_ms() - g_sign.seen_ms < 5000;
}

bool take_signin(std::string &user, std::string &password)
{
    std::lock_guard<std::mutex> hold(g_sign.m);
    if (!g_sign.sent)
        return false;
    g_sign.sent = false;
    user = g_sign.user;
    password = g_sign.password;
    wipe(g_sign.password);
    return true;
}

void signin_state(int state, const std::string &message)
{
    std::lock_guard<std::mutex> hold(g_sign.m);
    g_sign.state = state;
    g_sign.message = message;
}
} // namespace porpoise::phonepad
#endif
