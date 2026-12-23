/* Porpoise - the Nintendo Switch Pro Controller (057e:2009) over USB, as a
 * GameCube controller in games. The 8BitDo USB Wireless Adapter 2 on its
 * Switch setting shows up as one too, so controllers paired to it work the
 * same way.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * It's a HID device: Porpoise's HID layer (porpoise_usbhid.cpp) opens it, the
 * USB handshake goes out (SDL's HIDAPI Switch driver,
 * src/joystick/hidapi/SDL_hidapi_switch.c, has the sequence), its stick
 * calibration is read from its flash, and it's set to send its full input
 * report (0x30) about 120 times a second. One thread, started with
 * Porpoise, looks for it once a second while there's none. What it reads
 * reaches the game through porpoise_ns2gc (its Status and Pad), so the
 * screens and the core treat it like the Switch 2's controllers. Its lines
 * in the controllers' log start "switchpro:". */
#pragma once

#include <cstdint>

#include "porpoise_ns2gc.hpp"

namespace porpoise::switchpro
{
constexpr std::uint16_t kVendor = 0x057e, kProduct = 0x2009;

void start();
bool close_for_exit(unsigned max_ms);

/* Plugged in and sending input. */
bool connected();
/* What ns2gc shows and gives the game when no Switch 2 controller is there
 * (model Model::Pro). */
ns2gc::Status status();
ns2gc::Pad pad();
bool take_home_press();
void set_rumble(bool on);
void test_rumble(unsigned ms);

/* ---- the protocol (pure) ----------------------------------------------------------------- */
/* Its stick calibration: centre and reach below and above, lx ly rx ry. */
struct Calibration
{
    int centre[4] = {2048, 2048, 2048, 2048};
    int below[4] = {1400, 1400, 1400, 1400};
    int above[4] = {1400, 1400, 1400, 1400};
};
/* The left stick's 9 bytes (above, centre, below) or the right's (centre,
 * below, above) into cal; false when they make no sense (erased flash). */
bool parse_left_calibration(const std::uint8_t d[9], Calibration &cal);
bool parse_right_calibration(const std::uint8_t d[9], Calibration &cal);
/* Its full input report (0x30, or 0x21 with a reply) into s: buttons as
 * GameCube buttons, the sticks, ZL and ZR as full L and R. */
bool decode_report(const std::uint8_t *r, int length, const Calibration &cal, ns2gc::Status &s);
} // namespace porpoise::switchpro
