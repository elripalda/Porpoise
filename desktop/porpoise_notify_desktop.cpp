/* Porpoise on Windows: no PS5 notifications (RetroAchievements is PS5-only
 * for now; the Windows core is built without it).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_notify.hpp"

namespace porpoise::notify
{
void rich(const std::string &, const std::string &, const std::string &, Sound, bool) {}
void rich_or(const std::string &, const std::string &, const std::string &, Sound, bool, std::function<void()>) {}
void plain(const std::string &) {}
void hold(int) {}
void flush(int) {}
int rich_state() { return 0; }
} // namespace porpoise::notify
