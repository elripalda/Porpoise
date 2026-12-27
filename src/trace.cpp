/*
 * PS5 RetroArch - the startup trace. See src/trace.hpp for why it exists.
 *
 * Copyright (C) 2026 Mihawk
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "trace.hpp"
#include "porpoise_paths.hpp"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#include "porpoise_disk.hpp"

namespace ps5::debug
{
namespace
{
/* Inside the title's own folder, which the console mounts at /app0 and which the
 * trace files written by an earlier build proved is writable. */
constexpr const char *trace_path = PORPOISE_APP "/trace.txt";
/* The first lines go to the disk itself, not only the console's cache: a
 * console that freezes as Porpoise starts has to be unplugged, and a file
 * still in the cache is lost with the power (2.1.1's first test left no
 * trace at all). Past them, the cache is enough. */
constexpr int kSyncedLines = 200;
/* The very first, before any other thread runs, wait for the disk; the rest are
 * sent to it by another thread at once (5.5: each of the first 120 held the
 * start up, or a frame of the menus, while the drive wrote it). */
constexpr int kWaitedLines = 4;
std::atomic<int> g_lines{0};
/* Kept open: opening and closing it for a line cost more than the line. In
 * append mode, so what others add to the file (crash_report.cpp, stderr) stays. */
std::atomic<int> g_fd{-1};

int trace_fd() noexcept
{
    int fd = g_fd.load(std::memory_order_acquire);
    if (fd >= 0)
        return fd;
#ifdef O_CLOEXEC
    fd = open(trace_path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
#else
    fd = open(trace_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
#endif
    if (fd < 0)
        return -1;
    int none = -1;
    if (!g_fd.compare_exchange_strong(none, fd, std::memory_order_acq_rel))
    {
        close(fd); /* another thread was first */
        return none;
    }
    return fd;
}

void write(const char *line) noexcept
{
    const int saved = errno;
    const int fd = trace_fd();
    if (fd >= 0)
    {
        /* One write, so lines from two threads never mix. */
        char text[1024];
        std::size_t n = std::strlen(line);
        if (n > sizeof text - 1)
            n = sizeof text - 1;
        std::memcpy(text, line, n);
        text[n] = '\n';
        (void)!::write(fd, text, n + 1);
        const int at = g_lines.fetch_add(1, std::memory_order_relaxed);
#ifndef _WIN32
        if (at < kWaitedLines)
            fsync(fd);
        else if (at < kSyncedLines)
            porpoise::disk::sync_soon(fd);
#else
        (void)at;
#endif
    }
    errno = saved;
}
} // namespace

void mark(const char *step) noexcept
{
    write(step);
}

void mark_value(const char *step, long long value) noexcept
{
    char line[192];
    std::snprintf(line, sizeof(line), "%s = %lld", step, value);
    write(line);
}

void mark_init(const char *step, bool have_video, int width, int height) noexcept
{
    char line[192];
    std::snprintf(line, sizeof(line), "%s (video=%s width=%d height=%d)", step,
                  have_video ? "present" : "NULL", width, height);
    write(line);
}
} // namespace ps5::debug

/* The C door src/input_ps5.cpp writes through; see the note in trace.hpp. */
extern "C" void ps5_input_trace(const char *line) noexcept
{
    ps5::debug::mark(line);
}
