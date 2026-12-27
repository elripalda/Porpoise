/* Porpoise - small programs of ours through the ELF loader (porpoise_loader.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "porpoise_loader.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

namespace porpoise::loader
{
namespace
{
constexpr int kNonBlocking = 0x1200; /* SO_NBIO, the console's own */

std::string failed(const char *step)
{
    return std::string(step) + ": " + std::strerror(errno) + " (" + std::to_string(errno) + ")";
}

/* Up to a second for the loader to answer. On the console a socket is made non-blocking with SO_NBIO only:
 * fcntl's O_NONBLOCK is refused there on 13.x, and asking for it is what kept the pop-ups from ever being
 * sent. Where neither takes, the connection simply waits: nobody listening is told at once on this address. */
bool connect_loader(int fd, std::string &why)
{
    int on = 1;
    const bool quick = setsockopt(fd, SOL_SOCKET, kNonBlocking, &on, sizeof on) == 0;
    sockaddr_in to{};
#ifdef __PROSPERO__
    to.sin_len = sizeof to;
#endif
    to.sin_family = AF_INET;
    to.sin_port = htons(9021);
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int rc = connect(fd, reinterpret_cast<sockaddr *>(&to), sizeof to);
    if (rc != 0 && quick && errno == EINPROGRESS)
    {
        pollfd p{fd, POLLOUT, 0};
        int err = ETIMEDOUT;
        socklen_t len = sizeof err;
        if (poll(&p, 1, 1000) == 1 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0)
            rc = 0;
        else
            errno = err ? err : ETIMEDOUT;
    }
    if (rc != 0)
    {
        why = failed("connect");
        return false;
    }
    if (quick)
    {
        on = 0;
        setsockopt(fd, SOL_SOCKET, kNonBlocking, &on, sizeof on);
    }
    return true;
}
} // namespace

std::size_t find_room(const std::uint8_t *elf, std::size_t size, const char *marker, std::size_t room)
{
    const std::size_t len = std::strlen(marker);
    for (std::size_t i = 0; i + room <= size; ++i)
    {
        if (std::memcmp(elf + i, marker, len) != 0)
            continue;
        std::size_t j = i + len;
        while (j < i + room && elf[j] == 0)
            ++j;
        if (j == i + room)
            return i;
    }
    return std::size_t(-1);
}

bool run(const std::vector<std::uint8_t> &elf, int wait_ms, std::string &why)
{
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
    {
        why = failed("socket");
        return false;
    }
    timeval limit{5, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    bool ok = connect_loader(fd, why);
    for (std::size_t sent = 0; ok && sent < elf.size();)
    {
        const ssize_t n = send(fd, elf.data() + sent, elf.size() - sent, 0);
        if (n > 0)
        {
            sent += std::size_t(n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
        {
            pollfd p{fd, POLLOUT, 0};
            if (poll(&p, 1, 3000) == 1)
                continue;
            errno = ETIMEDOUT;
        }
        why = failed("send");
        ok = false;
    }
    if (ok)
    {
        shutdown(fd, SHUT_WR);
        /* The loader closes the connection when the program has ended. */
        const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
        for (;;)
        {
            const int left =
                int(std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now()).count());
            pollfd p{fd, POLLIN, 0};
            char buf[256];
            if (left <= 0 || poll(&p, 1, left) != 1 || recv(fd, buf, sizeof buf, 0) <= 0)
                break;
        }
    }
    close(fd);
    return ok;
}

bool run_with(const std::uint8_t *elf, std::size_t size, const char *marker, std::size_t room, const std::string &text,
              int wait_ms, std::string &why)
{
    const std::size_t at = find_room(elf, size, marker, room);
    if (at == std::size_t(-1) || text.size() >= room)
    {
        why = at == std::size_t(-1) ? "no room in the program" : "too long: " + std::to_string(text.size());
        return false;
    }
    std::vector<std::uint8_t> copy(elf, elf + size);
    std::memcpy(copy.data() + at, text.data(), text.size());
    copy[at + text.size()] = 0;
    return run(copy, wait_ms, why);
}
} // namespace porpoise::loader
