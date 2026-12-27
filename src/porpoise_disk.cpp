/* Porpoise - getting files onto the drive itself (see porpoise_disk.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_disk.hpp"

#include <algorithm>
#include <cerrno>
#include <mutex>
#include <vector>

#include <fcntl.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include "title_threads.hpp"

namespace porpoise::disk
{
#ifdef _WIN32
void sync_soon(int) noexcept {}
void sync_soon(const std::string &) noexcept {}
void settle() noexcept {}
#else
namespace
{
struct Wanted
{
    int fd = -1;
    std::string path;
};
/* Never destroyed: the log is written until the very end. */
std::mutex &lock()
{
    static auto *m = new std::mutex;
    return *m;
}
std::vector<Wanted> &wanted()
{
    static auto *v = new std::vector<Wanted>;
    return *v;
}
bool g_running = false, g_failed = false;

void sync_now(const Wanted &w)
{
    if (w.fd >= 0)
    {
        fsync(w.fd);
        return;
    }
    const int fd = open(w.path.c_str(), O_RDONLY);
    if (fd < 0)
        return;
    fsync(fd);
    close(fd);
}

/* Runs while there is work, and a little after: no thread is left waiting through a game. */
void *worker(void *)
{
    int idle = 0;
    for (;;)
    {
        Wanted next;
        {
            std::lock_guard<std::mutex> hold(lock());
            if (!wanted().empty())
            {
                next = wanted().front(); /* it stays first until it's done (settle) */
                idle = 0;
            }
            else if (++idle > 200)
            {
                g_running = false;
                return nullptr;
            }
        }
        if (idle > 0)
        {
            const timespec nap{0, 10'000'000};
            nanosleep(&nap, nullptr);
            continue;
        }
        {
            /* Off the list before it's done: a change made meanwhile asks again. */
            std::lock_guard<std::mutex> hold(lock());
            wanted().front().fd = -2;
        }
        sync_now(next);
        std::lock_guard<std::mutex> hold(lock());
        wanted().erase(wanted().begin());
    }
}

void ask(Wanted w) noexcept
{
    const int saved = errno;
    bool now = false;
    /* (never for long: a crash is logged from the thread that crashed, whatever it held) */
    std::unique_lock<std::mutex> hold(lock(), std::try_to_lock);
    for (int i = 0; i < 40 && !hold.owns_lock(); ++i)
    {
        const timespec nap{0, 50'000};
        nanosleep(&nap, nullptr);
        (void)hold.try_lock();
    }
    if (!hold.owns_lock())
        now = true;
    else
    {
        const bool there = std::any_of(wanted().begin(), wanted().end(), [&](const Wanted &x) {
            return x.fd == w.fd && x.path == w.path;
        });
        if (!there)
            wanted().push_back(w);
        if (!g_running && !g_failed)
        {
            pthread_t thread;
            g_running = create_title_thread(&thread, worker, nullptr) == 0;
            if (g_running)
                pthread_detach(thread);
            else
                g_failed = true;
        }
        if (!g_running)
        {
            wanted().clear();
            now = true;
        }
        hold.unlock();
    }
    if (now)
        sync_now(w); /* no thread to be had: as it always was */
    errno = saved;
}
} // namespace

void sync_soon(int fd) noexcept
{
    if (fd >= 0)
        ask(Wanted{fd, {}});
}

void sync_soon(const std::string &path) noexcept
{
    ask(Wanted{-1, path});
}

void settle() noexcept
{
    for (int i = 0; i < 200; ++i)
    {
        {
            std::lock_guard<std::mutex> hold(lock());
            if (wanted().empty() || !g_running)
                return;
        }
        const timespec nap{0, 5'000'000};
        nanosleep(&nap, nullptr);
    }
}
#endif
} // namespace porpoise::disk
