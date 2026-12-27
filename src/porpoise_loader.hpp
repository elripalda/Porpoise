/* Porpoise - small programs of ours run through the jailbreak's ELF loader (127.0.0.1:9021), in a process of
 * their own: what an app isn't allowed to do itself (the console's pop-ups, the home screen's list of tiles).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace porpoise::loader
{
/* Where text goes in a program: after marker, room bytes in all, zeros to the end of them. SIZE_MAX: not there. */
std::size_t find_room(const std::uint8_t *elf, std::size_t size, const char *marker, std::size_t room);
/* The program sent to the loader. wait_ms: how long to wait for it to end (0: not at all). why: what went
 * wrong, for the log. */
bool run(const std::vector<std::uint8_t> &elf, int wait_ms, std::string &why);
/* The same with text written into its room first. */
bool run_with(const std::uint8_t *elf, std::size_t size, const char *marker, std::size_t room, const std::string &text,
              int wait_ms, std::string &why);
} // namespace porpoise::loader
