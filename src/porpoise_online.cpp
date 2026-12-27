/* Porpoise - the menus' internet worker (porpoise_online.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_online.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <pthread.h>
#include <sys/stat.h>

#include "title_threads.hpp"

namespace porpoise::online
{
namespace
{
struct State
{
    std::mutex lock;
    std::condition_variable wake;
    std::function<std::unique_ptr<Web>()> make;
    std::deque<std::pair<std::string, Job>> queue;
    bool running = false, stopped = false, busy = false;
};
State &S()
{
    static State *const s = new State(); /* the worker outlives main's statics */
    return *s;
}

void *worker(void *)
{
    State &s = S();
    std::unique_ptr<Web> web;
    bool tried = false;
    for (;;)
    {
        Job job;
        std::function<std::unique_ptr<Web>()> make;
        {
            std::unique_lock<std::mutex> lock(s.lock);
            s.busy = false;
            /* (kept open a moment for the next ask: a page asks for one thing after another) */
            s.wake.wait_for(lock, std::chrono::seconds(4), [&s] { return !s.queue.empty() || s.stopped; });
            if (s.queue.empty() || s.stopped)
            {
                s.queue.clear();
                s.running = false;
                break;
            }
            job = std::move(s.queue.front().second);
            s.queue.pop_front();
            s.busy = true;
            make = s.make;
        }
        if (!tried)
        {
            tried = true;
            web = make ? make() : nullptr;
            if (web && !web->open())
                web.reset();
        }
        job(web.get());
        if (!web)
            tried = false; /* the console may be online by the next */
    }
    return nullptr;
}
} // namespace

void set_web(std::function<std::unique_ptr<Web>()> make)
{
    std::lock_guard<std::mutex> lock(S().lock);
    S().make = std::move(make);
}

bool available()
{
    std::lock_guard<std::mutex> lock(S().lock);
    return bool(S().make);
}

void post(const std::string &key, Job job, bool first)
{
    State &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    if (s.stopped || !s.make)
        return;
    s.queue.erase(std::remove_if(s.queue.begin(), s.queue.end(), [&](const auto &q) { return q.first == key; }), s.queue.end());
    if (first)
        s.queue.emplace_front(key, std::move(job));
    else
        s.queue.emplace_back(key, std::move(job));
    if (!s.running)
    {
        pthread_t thread;
        s.running = create_title_thread(&thread, worker, nullptr) == 0;
        if (s.running)
            pthread_detach(thread);
        else
            s.queue.clear();
    }
    s.wake.notify_one();
}

void forget(const std::string &prefix)
{
    State &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    s.queue.erase(std::remove_if(s.queue.begin(), s.queue.end(),
                                 [&](const auto &q) { return q.first.compare(0, prefix.size(), prefix) == 0; }),
                  s.queue.end());
}

void stop()
{
    State &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    s.stopped = true;
    s.queue.clear();
    s.wake.notify_one();
}

void go()
{
    State &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    s.stopped = false;
}

bool idle()
{
    State &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    return s.queue.empty() && !s.busy;
}

std::string url_encode(const std::string &s)
{
    std::string out;
    for (const unsigned char c : s)
    {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
            out += char(c);
        else
        {
            char hex[4];
            std::snprintf(hex, sizeof hex, "%%%02X", c);
            out += hex;
        }
    }
    return out;
}

bool save_file(const std::string &path, const void *data, std::size_t size, int mode)
{
    const std::string tmp = path + ".part";
    std::FILE *f = std::fopen(tmp.c_str(), "wb");
    if (!f)
        return false;
    chmod(tmp.c_str(), mode_t(mode));
    const bool ok = std::fwrite(data, 1, size, f) == size;
    if (std::fclose(f) == 0 && ok && std::rename(tmp.c_str(), path.c_str()) == 0)
        return true;
    std::remove(tmp.c_str());
    return false;
}

bool read_file(const std::string &path, std::string &out)
{
    out.clear();
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char buf[8192];
    for (std::size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;)
        out.append(buf, n);
    std::fclose(f);
    return true;
}

bool have_file(const std::string &path)
{
    struct stat st;
    return !path.empty() && stat(path.c_str(), &st) == 0 && st.st_size > 0;
}

bool is_picture(const std::vector<std::uint8_t> &d)
{
    return d.size() > 8 && (std::memcmp(d.data(), "\x89PNG", 4) == 0 || (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF));
}
} // namespace porpoise::online
