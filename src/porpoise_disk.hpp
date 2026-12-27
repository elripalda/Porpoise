/* Porpoise - getting files onto the drive itself, off the menus' and the game's threads.
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Asking the drive to have a file written for good (fsync) takes it several milliseconds, longer when
 * it's busy: a frame of the menus or of a game, lost each time a setting changed. Here one thread
 * waits for the drive instead. */
#pragma once

#include <string>

namespace porpoise::disk
{
/* This open file, or the file at path, is on the drive as soon as it can be; returns at once. The
 * same one asked for again before its turn is done once. */
void sync_soon(int fd) noexcept;
void sync_soon(const std::string &path) noexcept;
/* Waits until everything asked for is on the drive (leaving Porpoise), a second at most. */
void settle() noexcept;
} // namespace porpoise::disk
