/* Porpoise - a phone as the Wii pointer.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Settings > Controllers & Accessories > Phone as Wii Remote: Porpoise
 * serves a small page on the home network (port kPort). Opened on a phone
 * (the QR code beside the setting), it is a Wii Remote: its buttons, its
 * turning as the pointer (Tilt, calibrated on the phone), a shake; or its
 * screen as the TV (Touch). Up to four phones, players 1 to 4. The page talks
 * back over a WebSocket on a secure page whose certificate Porpoise makes
 * (its own authority, trusted once on the phone if the player likes);
 * nothing leaves the home network. Its lines in the app log start "phone:". */
#pragma once

#include <cstdint>
#include <string>

namespace porpoise::phonepad
{
constexpr int kPort = 8866;

/* The setting: the page served (true) or not. */
void set_enabled(bool on);
bool enabled();
/* "http://192.168.1.20:8866", or "" when the console has no network. */
std::string url();
/* 5.5: player's own page (0..3), so each player scans their own code: "http://192.168.1.20:8866/2". */
std::string url(int player);
/* The first player with no phone yet (0..3), or -1 when all four have one. */
int next_free();
/* 5.1: up to four phones, players 1 to 4 in the order they open the page. */
constexpr int kPhones = 4;
/* Any phone has the page open; how many. */
bool connected();
int phones();
/* A phone is player's (0..3) Wii Remote. */
bool player_connected(int player);
/* Where that phone points (-1..1 across the screen, y down), while a finger
 * is on it or Tilt is on, and for a moment after. False: not pointing. */
bool pointer(int player, float &x, float &y);
/* The Wii Remote buttons held on that phone, a bit for each WiiInput
 * (porpoise_pad.hpp: A 0, B 1, 1 2, 2 3, - 4, + 5, HOME 6, up 7, down 8,
 * left 9, right 10, shake 11). 0 when no phone is that player's. */
std::uint32_t buttons(int player);
/* 5.1: for Porpoise's Phone Remote Test. What that phone's link is doing:
 * pointer messages a second, the longest wait between two in the last
 * second, the motion readings a second its browser gets. */
struct Stats
{
    float rate = 0;
    int max_gap_ms = 0;
    int sensor_hz = 0;
};
Stats stats(int player);
/* How much the phones smooth their pointer: 0 (quickest) .. 4 (steadiest). */
void set_smoothing(int level);
int smoothing();
/* That phone's own motion, just now, in a Wii Remote's axes (x left, y back
 * toward the player, z up): g, and radians a second. False: none lately. */
bool motion(int player, float *accel, float *gyro);
/* What that phone's player is in, so its page can lay itself out: 0 Porpoise's
 * menus, 1 a Wii game with the Remote upright, 2 one that holds it sideways. */
void set_hold(int player, int hold);

/* 5.5: signing in to RetroAchievements on the phone (ui_app_account): while the TV shows its code, a
 * page of its own at /signin, over TLS only, never the plain page. What's typed goes to
 * take_signin() and nowhere else: not to a file, not to the log. */
struct SignInText
{
    std::string lang, title, lead, user, password, button, keep, busy, done, done_lead, closed, lost;
    /* With no user, one box in plain letters instead (an API key), and a link to where it's from. */
    std::string link, link_to;
};
void open_signin(const SignInText &text); /* (the page served from now) */
void close_signin();
/* "https://192.168.1.20:8866/signin", or "" while the secure page isn't ready (no network yet). */
std::string signin_url();
/* A phone has the page open. */
bool signin_seen();
/* Once, what a phone sent. */
bool take_signin(std::string &user, std::string &password);
/* What the page says: 0 type away, 1 signing in, 2 signed in, 3 it didn't work (message). */
void signin_state(int state, const std::string &message);

/* ---- the protocol (pure; the PC tests') -------------------------------------------------- */
/* The WebSocket handshake's answer to Sec-WebSocket-Key. */
std::string accept_key(const std::string &key);
/* One message from the page: "p <x> <y> <down>" with x and y 0..10000. */
bool parse_message(const std::string &m, float &x, float &y, bool &down);
/* "b <mask>": the buttons held. */
bool parse_buttons(const std::string &m, std::uint32_t &mask);
/* 5.5: the player in "GET /2 ..." (0..3), or -1 for the plain page; and what a
 * WebSocket's request asks: the player wanted (-1 any) and the phone's own id. */
int page_player(const std::string &req);
void parse_join(const std::string &req, int &player, std::string &id);
/* 5.5: a field of "user=a%20b&password=c+d", decoded. */
std::string form_field(const std::string &body, const char *name);
} // namespace porpoise::phonepad
