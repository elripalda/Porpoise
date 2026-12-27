/* Porpoise - PS5 notifications (see porpoise_notify.hpp).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The rich toast's JSON, the sounds, the channels, the pacing and the relay
 * through the ELF loader follow PS5SX2 (Spyros, ps5/coreorbis/orbis-shims/
 * ProsperoNotify.cpp, GPL-3.0-or-later), whose notes record what was seen on
 * a console: only logged toasts show; "psfx_trophy_toast" and
 * "psfx_platinum_trophy_toast" play the trophy sounds; a toast in a game's
 * first seconds loses its picture; the icon may be an https URL. The JSON
 * layout is the payload SDK's notify sample (LightningMods). */
#include "porpoise_notify.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <functional>
#include <mutex>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <vector>

#include "porpoise_loader.hpp"
#include "title_threads.hpp"
#include "trace.hpp"

#if __has_include("notify_relay_elf.inc")
#include "notify_relay_elf.inc" /* kNotifyRelay, kNotifyRelaySize (tools/build-porpoise.sh) */
#define PORPOISE_NOTIFY_RELAY 1
#endif

extern "C"
{
    int sceKernelSendNotificationRequest(int device, void *request, std::size_t size, int blocking);
    int sceKernelLoadStartModule(const char *path, std::size_t args, const void *argp, std::uint32_t flags, void *opt,
                                 int *res);
    int sceKernelDlsym(int handle, const char *name, void **address);
}

namespace porpoise::notify
{
namespace
{
/* The kernel's text toast: 0xc30 bytes, the text from 0x2d. */
#pragma pack(push, 1)
struct KernelToast
{
    std::int32_t type, req_id, priority, msg_id, target_id, user_id, unk1, unk2, app_id, error_num, unk3;
    std::uint8_t use_icon_image_uri;
    char message[1024];
    char icon_uri[1024];
    char unk[1024];
    std::uint8_t pad[3];
};
#pragma pack(pop)
static_assert(sizeof(KernelToast) == 0xc30, "the kernel toast is 0xc30 bytes");

struct Toast
{
    bool rich = false;
    std::string message, sub, icon;
    Sound sound = Sound::Default;
    bool trophy = false;
    std::function<std::string()> picture;
    std::string action, link;
    std::function<void()> shown;
    std::function<void()> fallback; /* run instead of the plain notification when rich fails */
};

struct Shared
{
    std::mutex lock;
    std::condition_variable wake, idle;
    std::deque<Toast> queue;
    bool started = false, sending = false;
    std::chrono::steady_clock::time_point hold_until{};
};
Shared &S()
{
    static Shared *const s = new Shared(); /* never freed: the worker waits on it for good */
    return *s;
}
constexpr std::size_t kMaxQueued = 24;
std::atomic<int> g_rich_state{-1};
constexpr auto kGap = std::chrono::milliseconds(6500); /* between rich toasts */

std::string quote(const std::string &s)
{
    std::string out = "\"";
    for (const unsigned char c : s)
    {
        if (c == '"' || c == '\\')
        {
            out += '\\';
            out += char(c);
        }
        else if (c == '\n')
            out += "\\n";
        else if (c < 0x20)
        {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\u%04x", c);
            out += esc;
        }
        else
            out += char(c);
    }
    return out + "\"";
}

/* A picture as the system can open it: it reads the file itself, and sees /user/data, the same folder,
 * not /data (PS5SX2's finding). Whether Porpoise can see it there too says nothing about the system. */
std::string system_path(const std::string &icon)
{
    return icon.rfind("/data/", 0) == 0 ? "/user" + icon : icon;
}

std::string payload(const Toast &t)
{
    timespec ts{};
    clock_gettime(CLOCK_REALTIME, &ts);
    tm when{};
    gmtime_r(&ts.tv_sec, &when);
    char created[48];
    std::snprintf(created, sizeof created, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", when.tm_year + 1900, when.tm_mon + 1,
                  when.tm_mday, when.tm_hour, when.tm_min, when.tm_sec, int(ts.tv_nsec / 1000000));
    static unsigned count = 0;
    char id[16];
    std::snprintf(id, sizeof id, "%u", 100000000u + (unsigned(ts.tv_sec) % 800000u) * 1000u + (count++ % 1000u));
    const char *sound = t.sound == Sound::Trophy     ? "psfx_trophy_toast"
                        : t.sound == Sound::Platinum ? "psfx_platinum_trophy_toast"
                        : t.sound == Sound::Silent   ? "none"
                                                     : nullptr;
    std::string j = "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":" +
                    quote(t.trophy ? "Trophies" : "ServiceFeedback") + ",\"useCaseId\":\"IDC\",";
    if (sound)
        j += "\"soundEffect\":" + quote(sound) + ",";
    j += "\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,\"viewData\":{";
    if (!t.icon.empty())
        j += "\"icon\":{\"type\":\"Url\",\"parameters\":{\"url\":" + quote(system_path(t.icon)) + "}},";
    j += "\"message\":{\"body\":" + quote(t.message) + "}";
    if (!t.sub.empty())
        j += ",\"subMessage\":{\"body\":" + quote(t.sub) + "}";
    if (!t.action.empty() && !t.link.empty())
        j += ",\"actions\":[{\"actionName\":" + quote(t.action) + ",\"actionType\":\"DeepLink\",\"defaultFocus\":true,\"parameters\":{\"actionUrl\":" +
             quote(t.link) + "}}]";
    j += "}},\"createdDateTime\":" + quote(created) + ",\"localNotificationId\":" + quote(id) + "}";
    return j;
}

int send_kernel(const std::string &text)
{
    KernelToast req;
    std::memset(&req, 0, sizeof req);
    std::snprintf(req.message, sizeof req.message, "%s", text.c_str());
    return sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
}

/* libSceNotification in Porpoise's own process, when the system allows it. */
using SendFn = int (*)(int user, bool logged, const char *payload);
SendFn own_sender()
{
    static bool tried = false;
    static SendFn send = nullptr;
    if (tried)
        return send;
    tried = true;
    static const char *const dirs[] = {"/system/common/lib/", "/system/priv/lib/", "/system_ex/common_ex/lib/",
                                       "/system_ex/priv_ex/lib/"};
    for (const char *dir : dirs)
    {
        const std::string path = std::string(dir) + "libSceNotification.sprx";
        struct stat st;
        if (stat(path.c_str(), &st) != 0)
            continue;
        int res = 0;
        const int handle = sceKernelLoadStartModule(path.c_str(), 0, nullptr, 0, nullptr, &res);
        ps5::debug::mark_value(("notify: load " + path).c_str(), handle);
        if (handle < 0)
            continue;
        void *address = nullptr;
        if (sceKernelDlsym(handle, "sceNotificationSend", &address) == 0 && address)
            send = reinterpret_cast<SendFn>(address);
        break;
    }
    return send;
}

#ifdef PORPOISE_NOTIFY_RELAY
constexpr char kMarker[] = "PORPOISE-NOTIFY-RELAY-JSON-V1";
constexpr std::size_t kRoom = 16384; /* g_payload's size in tools/notify-relay/notify_relay.c */

/* The payload with this JSON to the ELF loader; true once it was handed over. The loader closes the
 * connection when it has ended, which keeps the toasts in order. */
bool send_relay(const std::string &json)
{
    std::string why;
    if (porpoise::loader::run_with(kNotifyRelay, kNotifyRelaySize, kMarker, kRoom, json, 5000, why))
        return true;
    ps5::debug::mark(("notify: not through the ELF loader: " + why).c_str());
    return false;
}
#endif

void send(const Toast &t)
{
    if (!t.rich)
    {
        ps5::debug::mark_value("notify: plain", send_kernel(t.message));
        return;
    }
    const std::string json = payload(t);
    if (SendFn own = own_sender())
    {
        const int rc = own(0xFE, true, json.c_str());
        ps5::debug::mark_value("notify: rich", rc);
        if (rc == 0)
        {
            g_rich_state = 1;
            return;
        }
    }
#ifdef PORPOISE_NOTIFY_RELAY
    if (send_relay(json))
    {
        ps5::debug::mark("notify: rich, through the ELF loader");
        g_rich_state = 1;
        return;
    }
#endif
    g_rich_state = 0;
    if (t.fallback)
    {
        ps5::debug::mark("notify: rich unavailable, drawn by Porpoise");
        t.fallback();
        return;
    }
    ps5::debug::mark_value("notify: rich unavailable, plain", send_kernel(t.message + (t.sub.empty() ? "" : "\n" + t.sub)));
}

void *worker(void *)
{
    Shared &s = S();
    std::chrono::steady_clock::time_point last_rich{};
    for (;;)
    {
        Toast t;
        std::chrono::steady_clock::time_point hold{};
        {
            std::unique_lock<std::mutex> lock(s.lock);
            s.sending = false;
            s.idle.notify_all();
            s.wake.wait(lock, [&s] { return !s.queue.empty(); });
            t = std::move(s.queue.front());
            s.queue.pop_front();
            s.sending = true;
            hold = s.hold_until;
        }
        if (t.rich)
        {
            auto when = hold;
            /* (the console's own popups need a moment between them; ones Porpoise draws itself,
             * where the console's don't work, queue there and needn't wait for each other here) */
            const bool own = g_rich_state == 0 && t.fallback;
            if (!own && last_rich.time_since_epoch().count() != 0 && last_rich + kGap > when)
                when = last_rich + kGap;
            if (when > std::chrono::steady_clock::now())
                std::this_thread::sleep_until(when);
        }
        if (t.picture)
        {
            t.icon = t.picture();
            struct stat st;
            ps5::debug::mark_value(("notify: picture " + (t.icon.empty() ? std::string("none") : t.icon) + ", bytes").c_str(),
                                   !t.icon.empty() && stat(t.icon.c_str(), &st) == 0 ? (long long)st.st_size : -1);
        }
        send(t);
        if (t.rich)
            last_rich = std::chrono::steady_clock::now();
        if (t.shown && g_rich_state == 1)
            t.shown();
    }
    return nullptr;
}

/* Under s.lock. True when the worker is running. */
bool start_worker(Shared &s)
{
    if (!s.started)
    {
        pthread_t thread;
        if (create_title_thread(&thread, worker, nullptr) != 0)
            return false;
        pthread_detach(thread);
        s.started = true;
    }
    return true;
}

void queue(Toast t)
{
    Shared &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    if (!start_worker(s))
        return;
    if (s.queue.size() >= kMaxQueued)
        return;
    s.queue.push_back(std::move(t));
    s.wake.notify_one();
}
} // namespace

void rich(const std::string &message, const std::string &sub, const std::string &icon, Sound sound, bool trophy)
{
    Toast t;
    t.rich = true;
    t.message = message;
    t.sub = sub;
    t.icon = icon.rfind("https://", 0) == 0 || icon.rfind("/data/", 0) == 0 ? icon : std::string();
    t.sound = sound;
    t.trophy = trophy;
    queue(std::move(t));
}

void rich_or(const std::string &message, const std::string &sub, const std::string &icon, Sound sound, bool trophy,
             std::function<void()> fallback)
{
    Toast t;
    t.rich = true;
    t.message = message;
    t.sub = sub;
    t.icon = icon.rfind("https://", 0) == 0 || icon.rfind("/data/", 0) == 0 ? icon : std::string();
    t.sound = sound;
    t.trophy = trophy;
    t.fallback = std::move(fallback);
    queue(std::move(t));
}

void rich_with(const std::string &message, const std::string &sub, Sound sound, bool trophy, Extras extras)
{
    Toast t;
    t.rich = true;
    t.message = message;
    t.sub = sub;
    t.sound = sound;
    t.trophy = trophy;
    t.picture = std::move(extras.picture);
    t.action = std::move(extras.action);
    t.link = std::move(extras.link);
    t.shown = std::move(extras.shown);
    t.fallback = std::move(extras.fallback);
    queue(std::move(t));
}

void plain(const std::string &text)
{
    Toast t;
    t.message = text;
    queue(std::move(t));
}

void hold(int seconds)
{
    Shared &s = S();
    std::lock_guard<std::mutex> lock(s.lock);
    /* The worker starts here, on Porpoise's own thread as a game starts,
     * rather than from a core thread's first popup. */
    start_worker(s);
    s.hold_until = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
}

int rich_state()
{
    return g_rich_state.load();
}

void flush(int max_ms)
{
    Shared &s = S();
    std::unique_lock<std::mutex> lock(s.lock);
    s.idle.wait_for(lock, std::chrono::milliseconds(max_ms), [&s] { return s.queue.empty() && !s.sending; });
}
} // namespace porpoise::notify
