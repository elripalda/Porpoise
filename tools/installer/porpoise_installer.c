/* Porpoise - the installer: one file with the whole of Porpoise in it.
 *
 * The file is a small program with the release zip appended behind it. Sent to
 * the jailbreak's ELF loader (port 9021), only the program is loaded; the
 * loader leaves what follows it on the connection, as the program's standard
 * input, and the zip is unpacked from there as it arrives. Where a loader
 * keeps the rest to itself, the same file is looked for on USB drives and in
 * /data. Nothing larger than a few buffers is ever held in memory.
 *
 * It installs to /data/homebrew/PPSA99764 - or over the Porpoise that is
 * already there, wherever ShadowMountPlus has it from - and sees to its home
 * screen tile:
 *   - one that isn't there yet is mounted and registered here, the way
 *     ShadowMountPlus does it (which looks after it from then on);
 *   - where that doesn't work, ShadowMountPlus is given time to add it.
 * Every file is checked before any old one is replaced; saves, settings and
 * games (/data/porpoise) are never touched. A file that's already there with
 * the same contents is left alone: there are three thousand, nearly all of
 * them the same from one release to the next, and writing them all again is
 * what took minutes. What happened, and when, is written to
 * /data/porpoise/installer.txt.
 *
 * The mount and the registration follow EchoStretch's dump_installer and
 * drakmor's ShadowMountPlus (both GPL-3.0-or-later).
 * Copyright (C) 2026 Ruben (Project Porpoise)
 * SPDX-License-Identifier: GPL-3.0-or-later */

#include <errno.h>
#include <signal.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <dirent.h>
#include <poll.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#ifndef VERSION
#define VERSION "5.5"
#endif
#define TITLE_ID "PPSA99764"

/* The notification's icon (porpoise_installer_data.S). */
extern const uint8_t g_icon[], g_icon_end[];

/* What the zip starts behind (tools/build-installer.sh): this, then its size. */
#define MARK "PORPOISE-ZIP-1\n"

#ifdef INSTALLER_TEST /* on a PC: everything under a folder, nothing of the console's */
static const char *g_root = "";
#else
#define g_root ""
#endif

static FILE *g_log;

static void note(const char *fmt, ...)
{
    if (!g_log)
        return;
    struct timespec t;
    static struct timespec from;
    clock_gettime(CLOCK_MONOTONIC, &t);
    if (!from.tv_sec)
        from = t;
    fprintf(g_log, "%6.2f  ", (double)(t.tv_sec - from.tv_sec) + (double)(t.tv_nsec - from.tv_nsec) / 1e9);
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log, fmt, a);
    va_end(a);
    fputc('\n', g_log);
    fflush(g_log);
}

/* ---- notifications ---------------------------------------------------------------------- */

#ifndef INSTALLER_TEST
#include <dlfcn.h>
int sceKernelSendNotificationRequest(int device, void *request, size_t size, int blocking);
#endif

#ifndef INSTALLER_TEST
static char g_icon_path[256];
static time_t g_card_at; /* the last card: it posts from a thread of its own, waited for at the end (done) */
#endif

static void quote(char *out, size_t room, const char *s)
{
    size_t n = 0;
    for (; *s && n + 3 < room; ++s)
    {
        if (*s == '"' || *s == '\\')
            out[n++] = '\\';
        out[n++] = *s == '\n' ? ' ' : *s;
    }
    out[n] = 0;
}

/* Plain text: works on every system version, with nothing to load for it. */
static void tell(const char *title, const char *text)
{
    note("notice: %s | %s", title, text);
#ifndef INSTALLER_TEST
    struct
    {
        int32_t head[11];
        uint8_t use_icon;
        char message[1024], icon[1024], rest[1024];
        uint8_t pad[3];
    } __attribute__((packed)) req;
    memset(&req, 0, sizeof req);
    snprintf(req.message, sizeof req.message, "%s\n%s", title, text);
    sceKernelSendNotificationRequest(0, &req, sizeof req, 0);
#endif
}

/* The console's own card, with Porpoise's dolphin; plain text where it won't show. */
static void say(const char *title, const char *text)
{
#ifndef INSTALLER_TEST
    /* (looked up here, not linked: a payload that imports what a system
     * doesn't have doesn't start at all) */
    void *lib = dlopen("libSceNotification.sprx", RTLD_LAZY);
    int (*send)(int, bool, const char *) = lib ? (int (*)(int, bool, const char *))dlsym(lib, "sceNotificationSend") : NULL;
    static unsigned count;
    static char json[4096];
    char t[512], x[1024], when[40];
    quote(t, sizeof t, title);
    quote(x, sizeof x, text);
    const time_t now = time(NULL);
    struct tm tm;
    gmtime_r(&now, &tm);
    strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    snprintf(json, sizeof json,
             "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"ServiceFeedback\","
             "\"useCaseId\":\"IDC\",\"toastOverwriteType\":\"No\",\"isImmediate\":true,\"priority\":100,\"viewData\":{"
             "\"icon\":{\"type\":\"Url\",\"parameters\":{\"url\":\"%s\"}},\"message\":{\"body\":\"%s\"},"
             "\"subMessage\":{\"body\":\"%s\"}}},\"createdDateTime\":\"%s\",\"localNotificationId\":\"%u\"}",
             g_icon_path, t, x, when, 990000000u + (unsigned)(now % 90000) * 10u + count++);
    const int rc = send ? send(0xFE, true, json) : -1;
    note("card: %s | %s (0x%x)", title, text, rc);
    if (rc == 0)
    {
        g_card_at = time(NULL);
        return;
    }
#endif
    tell(title, text);
}

/* ---- the zip, as it arrives ------------------------------------------------------------- */

struct source
{
    int fd;
    uint64_t left; /* of the zip, not yet read from fd */
    uint64_t total;
    size_t at, have;
    uint8_t buf[1 << 16];
};
static struct source g_in;

static bool fill(struct source *s)
{
    if (!s->left)
        return false;
    ssize_t r;
    do
        r = read(s->fd, s->buf, s->left < sizeof s->buf ? (size_t)s->left : sizeof s->buf);
    while (r < 0 && errno == EINTR);
    if (r <= 0)
    {
        note("the files stopped arriving, %llu bytes short (%s)", (unsigned long long)s->left, r ? strerror(errno) : "closed");
        s->left = 0;
        return false;
    }
    s->left -= (uint64_t)r;
    s->at = 0;
    s->have = (size_t)r;
    return true;
}

static bool take(struct source *s, void *out, size_t n)
{
    uint8_t *o = out;
    while (n)
    {
        if (s->at == s->have && !fill(s))
            return false;
        size_t k = s->have - s->at;
        if (k > n)
            k = n;
        if (o)
        {
            memcpy(o, s->buf + s->at, k);
            o += k;
        }
        s->at += k;
        n -= k;
    }
    return true;
}

static uint32_t le32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

/* Where an entry's bytes go: a file (or memory), and their CRC. */
struct sink
{
    int fd;
    uint8_t *mem;
    size_t room;
    uint64_t total;
    uint32_t crc;
    bool failed;
};

static uint32_t g_crc[4][256];
static void crc_start(void)
{
    for (uint32_t i = 0; i < 256; ++i)
    {
        uint32_t c = i;
        for (int b = 0; b < 8; ++b)
            c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1;
        g_crc[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; ++i)
        for (int k = 1; k < 4; ++k)
            g_crc[k][i] = g_crc[k - 1][i] >> 8 ^ g_crc[0][g_crc[k - 1][i] & 255];
}

static uint32_t crc_on(uint32_t c, const uint8_t *p, size_t n)
{
    for (; n >= 4; n -= 4, p += 4)
    {
        c ^= le32(p);
        c = g_crc[3][c & 255] ^ g_crc[2][c >> 8 & 255] ^ g_crc[1][c >> 16 & 255] ^ g_crc[0][c >> 24];
    }
    while (n--)
        c = g_crc[0][(c ^ *p++) & 255] ^ c >> 8;
    return c;
}

static void put(struct sink *k, const uint8_t *p, size_t n)
{
    k->crc = crc_on(k->crc, p, n);
    if (k->mem)
    {
        if (k->total + n > k->room)
            k->failed = true;
        else
            memcpy(k->mem + k->total, p, n);
        k->total += n;
        return;
    }
    k->total += n;
    while (n && !k->failed)
    {
        const ssize_t w = write(k->fd, p, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
        {
            note("write: %s", w ? strerror(errno) : "nothing written");
            k->failed = true;
            return;
        }
        p += w;
        n -= (size_t)w;
    }
}

/* Deflate (RFC 1951), from the connection to the sink through a 64 KB ring. */
struct inflater
{
    struct source *in;
    uint64_t csize, bits;
    unsigned count;
    bool bad;
    struct sink *out;
    uint8_t ring[1 << 16];
    uint32_t pos;
};
static struct inflater g_z;

struct codes
{
    uint16_t fast[1024]; /* length << 9 | symbol; 0: a longer code */
    uint16_t count[16], symbol[288];
};

static bool more_bits(struct inflater *z, unsigned n)
{
    while (z->count < n)
    {
        if (z->in->at == z->in->have && (!z->csize || !fill(z->in)))
            return false;
        if (!z->csize)
            return false;
        --z->csize;
        z->bits |= (uint64_t)z->in->buf[z->in->at++] << z->count;
        z->count += 8;
    }
    return true;
}

static uint32_t bits(struct inflater *z, unsigned n)
{
    if (!n)
        return 0;
    if (z->bad || !more_bits(z, n))
    {
        z->bad = true;
        return 0;
    }
    const uint32_t v = (uint32_t)(z->bits & ((1u << n) - 1));
    z->bits >>= n;
    z->count -= n;
    return v;
}

static bool make_codes(struct codes *h, const uint8_t *lengths, int n)
{
    memset(h, 0, sizeof *h);
    for (int i = 0; i < n; ++i)
        ++h->count[lengths[i]];
    h->count[0] = 0;
    int left = 1;
    for (int i = 1; i < 16; ++i)
        if ((left = left * 2 - h->count[i]) < 0)
            return false;
    uint16_t offset[16], next[16];
    offset[1] = 0;
    next[1] = 0;
    for (int i = 1; i < 15; ++i)
    {
        offset[i + 1] = (uint16_t)(offset[i] + h->count[i]);
        next[i + 1] = (uint16_t)((next[i] + h->count[i]) << 1);
    }
    for (int i = 0; i < n; ++i)
    {
        const unsigned len = lengths[i];
        if (!len)
            continue;
        const unsigned code = next[len]++;
        h->symbol[offset[len]++] = (uint16_t)i;
        if (len <= 10)
        {
            unsigned r = 0;
            for (unsigned b = 0; b < len; ++b)
                r |= (code >> b & 1) << (len - 1 - b);
            for (; r < 1024; r += 1u << len)
                h->fast[r] = (uint16_t)(len << 9 | (unsigned)i);
        }
    }
    return true;
}

static int decode(struct inflater *z, const struct codes *h)
{
    (void)more_bits(z, 15); /* (as many as there are) */
    const unsigned quick = h->fast[z->bits & 1023];
    if (quick && quick >> 9 <= z->count)
    {
        z->bits >>= quick >> 9;
        z->count -= quick >> 9;
        return (int)(quick & 511);
    }
    int code = 0, first = 0, index = 0;
    for (unsigned len = 1; len < 16; ++len)
    {
        if (!z->count)
            break;
        code |= (int)(z->bits & 1);
        z->bits >>= 1;
        --z->count;
        const int n = h->count[len];
        if (code - n < first)
            return h->symbol[index + (code - first)];
        index += n;
        first = (first + n) << 1;
        code <<= 1;
    }
    z->bad = true;
    return -1;
}

static void emit(struct inflater *z, uint8_t b)
{
    z->ring[z->pos & 0xffff] = b;
    if (!(++z->pos & 0x7fff))
        put(z->out, z->ring + ((z->pos - 0x8000) & 0xffff), 0x8000);
}

/* An entry's csize bytes; how many bytes came out is in the sink. */
static bool inflate(struct source *in, uint64_t csize, struct sink *out)
{
    static const uint16_t len_base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t len_more[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t far_base[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t far_more[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    static struct codes lit, far;
    struct inflater *z = &g_z;
    z->in = in;
    z->csize = csize;
    z->bits = 0;
    z->count = 0;
    z->bad = false;
    z->out = out;
    z->pos = 0;
    for (bool last = false; !last && !z->bad && !out->failed;)
    {
        last = bits(z, 1);
        const uint32_t type = bits(z, 2);
        if (type == 0)
        {
            bits(z, z->count & 7);
            const uint32_t n = bits(z, 16), not_n = bits(z, 16);
            if (z->bad || (n ^ not_n) != 0xffff)
                return false;
            for (uint32_t i = 0; i < n && !z->bad; ++i)
                emit(z, (uint8_t)bits(z, 8));
            continue;
        }
        uint8_t lengths[320];
        if (type == 1)
        {
            for (int i = 0; i < 288; ++i)
                lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            make_codes(&lit, lengths, 288);
            memset(lengths, 5, 30);
            make_codes(&far, lengths, 30);
        }
        else if (type == 2)
        {
            const int nlit = (int)bits(z, 5) + 257, nfar = (int)bits(z, 5) + 1, ncode = (int)bits(z, 4) + 4;
            memset(lengths, 0, sizeof lengths);
            for (int i = 0; i < ncode; ++i)
                lengths[order[i]] = (uint8_t)bits(z, 3);
            if (z->bad || nlit > 286 || nfar > 30 || !make_codes(&lit, lengths, 19))
                return false;
            memset(lengths, 0, sizeof lengths);
            for (int i = 0; i < nlit + nfar;)
            {
                const int sym = decode(z, &lit);
                if (sym < 0)
                    return false;
                if (sym < 16)
                {
                    lengths[i++] = (uint8_t)sym;
                    continue;
                }
                if (sym == 16 && !i)
                    return false;
                const uint8_t same = sym == 16 ? lengths[i - 1] : 0;
                int again = sym == 16 ? 3 + (int)bits(z, 2) : sym == 17 ? 3 + (int)bits(z, 3) : 11 + (int)bits(z, 7);
                if (z->bad || i + again > nlit + nfar)
                    return false;
                while (again--)
                    lengths[i++] = same;
            }
            uint8_t far_lengths[30];
            memcpy(far_lengths, lengths + nlit, (size_t)nfar);
            if (!make_codes(&lit, lengths, nlit) || !make_codes(&far, far_lengths, nfar))
                return false;
        }
        else
            return false;
        while (!z->bad && !out->failed)
        {
            int sym = decode(z, &lit);
            if (sym < 0 || sym == 256)
                break;
            if (sym < 256)
            {
                emit(z, (uint8_t)sym);
                continue;
            }
            sym -= 257;
            if (sym >= 29)
                return false;
            unsigned n = len_base[sym] + bits(z, len_more[sym]);
            const int d = decode(z, &far);
            if (d < 0 || d >= 30)
                return false;
            const uint32_t back = far_base[d] + bits(z, far_more[d]);
            if (z->bad || back > z->pos)
                return false;
            while (n--)
                emit(z, z->ring[(z->pos - back) & 0xffff]);
        }
    }
    const uint32_t rest = z->pos & 0x7fff;
    put(out, z->ring + ((z->pos - rest) & 0xffff), rest);
    return !z->bad && !out->failed && z->csize == 0;
}

/* Up to the zip: true when its mark is found within the next `within` bytes.
 * (The mark's text is in this program too: what follows it says which is which.
 * The zip's first four bytes are read here; install_files knows.) */
static bool find_zip(struct source *s, uint64_t within)
{
    const size_t n = sizeof MARK - 1;
    size_t same = 0;
    s->at = s->have = 0;
    s->left = UINT64_MAX >> 1; /* (what's in the buffer may already be the zip's) */
    for (uint64_t seen = 0; seen < within; ++seen)
    {
        uint8_t c, next[12];
        if (!take(s, &c, 1))
            return false;
        same = c == (uint8_t)MARK[same] ? same + 1 : c == (uint8_t)MARK[0] ? 1 : 0;
        if (same < n)
            continue;
        same = 0;
        if (!take(s, next, sizeof next))
            return false;
        const uint64_t total = le32(next) | (uint64_t)le32(next + 4) << 32, here = s->have - s->at + 4;
        if (le32(next + 8) != 0x04034b50 || total < 1000 || total > 1ull << 30 || here > total)
            continue;
        s->left = total - here;
        s->total = total;
        return true;
    }
    return false;
}

/* ---- files ------------------------------------------------------------------------------ */

static bool exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

/* The folders above a file. */
static void folders_for(const char *path)
{
    char p[MAXPATHLEN];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; ++c)
        if (*c == '/')
        {
            *c = 0;
            if (mkdir(p, 0777) == 0)
                chmod(p, 0777);
            *c = '/';
        }
}

static bool write_file(const char *path, const void *data, size_t n)
{
    folders_for(path);
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (fd < 0)
        return false;
    const uint8_t *p = data;
    size_t left = n;
    while (left)
    {
        const ssize_t w = write(fd, p, left > (1u << 20) ? (1u << 20) : left);
        if (w <= 0)
            break;
        p += w;
        left -= (size_t)w;
    }
    const bool ok = left == 0;
    fchmod(fd, 0777);
    return close(fd) == 0 && ok;
}

static char *read_text(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *out = NULL;
    size_t n = 0;
    for (;;)
    {
        char *more = realloc(out, n + 65537);
        if (!more)
            break;
        out = more;
        const size_t r = fread(out + n, 1, 65536, f);
        n += r;
        if (!r || n > 8u << 20)
            break;
    }
    fclose(f);
    if (out)
        out[n] = 0;
    if (size)
        *size = n;
    return out;
}

/* Where Porpoise goes: over the one ShadowMountPlus already has, else /data/homebrew. */
static void find_target(char *out, size_t room)
{
    char lnk[MAXPATHLEN], eboot[MAXPATHLEN + 16];
    snprintf(lnk, sizeof lnk, "%s/user/app/" TITLE_ID "/mount.lnk", g_root);
    char *had = read_text(lnk, NULL);
    if (had)
    {
        had[strcspn(had, "\r\n")] = 0;
        const size_t n = strlen(had);
        const char *base = strrchr(had, '/');
        snprintf(eboot, sizeof eboot, "%s%s/eboot.bin", g_root, had);
        if (n > 1 && had[0] == '/' && base && strcmp(base + 1, TITLE_ID) == 0 && !strstr(had, "..") && exists(eboot))
        {
            snprintf(out, room, "%s%s", g_root, had);
            free(had);
            return;
        }
        free(had);
    }
    snprintf(out, room, "%s/data/homebrew/" TITLE_ID, g_root);
}

/* Settings > Video > Refresh Rate's VRR is a line of param.json: kept through an update. */
static void keep_vrr(const char *target, uint8_t *json, size_t n)
{
    char path[MAXPATHLEN];
    snprintf(path, sizeof path, "%s/porpoise/refresh.txt", target);
    char *mode = read_text(path, NULL);
    const char *from = "\"attribute3\": 524352", *to = "\"attribute3\": 262208";
    const size_t len = strlen(from);
    if (mode && strncmp(mode, "vrr", 3) == 0)
        for (size_t i = 0; i + len <= n; ++i)
            if (memcmp(json + i, from, len) == 0)
            {
                memcpy(json + i, to, len);
                break;
            }
    free(mode);
}

/* Whether a manifest ("<sha256>  <file>" lines) names a file. */
static bool named(const char *manifest, const char *name)
{
    const size_t n = strlen(name);
    for (const char *p = manifest; (p = strstr(p, name)); p += n)
        if (p > manifest && (p[-1] == ' ' || p[-1] == '*') && (p[n] == '\n' || p[n] == '\r' || p[n] == 0))
            return true;
    return false;
}

static int last_ones(const char *name) /* 0 any file, 1 eboot.bin, 2 the manifest: in that order */
{
    return strcmp(name, "manifest.sha256") == 0 ? 2 : strcmp(name, "eboot.bin") == 0 ? 1 : 0;
}

/* The file that's there already has these contents. */
static bool same_there(const char *path, uint32_t size, uint32_t crc)
{
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || (uint64_t)st.st_size != size)
        return false;
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return false;
    static uint8_t block[1 << 18];
    uint32_t c = 0xFFFFFFFFu;
    uint64_t got = 0;
    for (ssize_t n; (n = read(fd, block, sizeof block)) > 0; got += (uint64_t)n)
        c = crc_on(c, block, (size_t)n);
    close(fd);
    return got == size && ~c == crc;
}

/* Small files are written by a few threads at once: making one takes the drive far longer than filling it. */
#define WRITERS 6
#define WAITING 48
static struct
{
    pthread_mutex_t lock;
    pthread_cond_t some, less;
    struct
    {
        char *path;
        uint8_t *data;
        size_t size;
    } job[WAITING];
    int first, count, busy;
    bool end, failed;
    pthread_t thread[WRITERS];
    int threads;
} g_pool = {.lock = PTHREAD_MUTEX_INITIALIZER, .some = PTHREAD_COND_INITIALIZER, .less = PTHREAD_COND_INITIALIZER};

static void *writer(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&g_pool.lock);
    for (;;)
    {
        while (!g_pool.count && !g_pool.end)
            pthread_cond_wait(&g_pool.some, &g_pool.lock);
        if (!g_pool.count)
            break;
        char *path = g_pool.job[g_pool.first].path;
        uint8_t *data = g_pool.job[g_pool.first].data;
        const size_t size = g_pool.job[g_pool.first].size;
        g_pool.first = (g_pool.first + 1) % WAITING;
        --g_pool.count;
        ++g_pool.busy;
        pthread_cond_broadcast(&g_pool.less);
        pthread_mutex_unlock(&g_pool.lock);
        const bool ok = write_file(path, data, size);
        const int why = errno;
        pthread_mutex_lock(&g_pool.lock);
        if (!ok)
        {
            if (!g_pool.failed)
                note("%s: couldn't be written (%s)", path, strerror(why));
            g_pool.failed = true;
        }
        free(path);
        free(data);
        --g_pool.busy;
        pthread_cond_broadcast(&g_pool.less);
    }
    pthread_mutex_unlock(&g_pool.lock);
    return NULL;
}

/* data is the pool's from here (the path is copied). */
static bool hand_over(const char *path, uint8_t *data, size_t size)
{
    pthread_mutex_lock(&g_pool.lock);
    while (g_pool.threads < WRITERS && pthread_create(&g_pool.thread[g_pool.threads], NULL, writer, NULL) == 0)
        ++g_pool.threads;
    if (!g_pool.threads)
    {
        pthread_mutex_unlock(&g_pool.lock);
        const bool ok = write_file(path, data, size);
        free(data);
        return ok;
    }
    while (g_pool.count == WAITING)
        pthread_cond_wait(&g_pool.less, &g_pool.lock);
    const int at = (g_pool.first + g_pool.count) % WAITING;
    g_pool.job[at].path = strdup(path);
    g_pool.job[at].data = data;
    g_pool.job[at].size = size;
    const bool ok = g_pool.job[at].path && !g_pool.failed;
    if (g_pool.job[at].path)
        ++g_pool.count;
    else
        free(data);
    pthread_cond_signal(&g_pool.some);
    pthread_mutex_unlock(&g_pool.lock);
    return ok;
}

/* Every file handed over is written; the threads are gone. */
static bool all_written(void)
{
    pthread_mutex_lock(&g_pool.lock);
    while (g_pool.count || g_pool.busy)
        pthread_cond_wait(&g_pool.less, &g_pool.lock);
    g_pool.end = true;
    pthread_cond_broadcast(&g_pool.some);
    pthread_mutex_unlock(&g_pool.lock);
    for (int i = 0; i < g_pool.threads; ++i)
        pthread_join(g_pool.thread[i], NULL);
    g_pool.threads = 0;
    return !g_pool.failed;
}

/* Everything into target, as it arrives. NULL when done, else what went wrong. */
static const char *const kDamaged = "Not all of it arrived. Send the installer again.";
static const char *const kFull = "The console couldn't be written to. Is it full?";
struct placed
{
    char *name;
    bool beside; /* written beside an old one, to take its place at the end; else in its place already */
};
static const char *install_files(struct source *in, const char *target)
{
    char path[MAXPATHLEN + 320], part[MAXPATHLEN + 330], name[300];
    crc_start();
    snprintf(path, sizeof path, "%s/manifest.sha256", target);
    char *old_manifest = read_text(path, NULL);
    char *manifest = NULL;
    const char *error = NULL;
    struct placed *files = NULL;
    int n = 0, room = 0, seen = 0;
    bool whole = false, begun = false;
    uint64_t bytes = 0;
    /* 1. every file that isn't there yet, or is another one: checked, and beside its old one */
    while (!error)
    {
        uint8_t h[30];
        if (!begun)
            memcpy(h, "PK\3\4", 4); /* (find_zip has read it) */
        else if (!take(in, h, 4))
        {
            error = kDamaged;
            break;
        }
        begun = true;
        if (le32(h) == 0x02014b50) /* the zip's list: every file has been here */
        {
            whole = true;
            break;
        }
        if (le32(h) != 0x04034b50 || !take(in, h + 4, 26))
        {
            error = kDamaged;
            break;
        }
        const unsigned flags = le16(h + 6), method = le16(h + 8), nl = le16(h + 26), xl = le16(h + 28);
        const uint32_t crc = le32(h + 14), csize = le32(h + 18), usize = le32(h + 22);
        const size_t skip = sizeof TITLE_ID; /* "PPSA99764/" */
        if ((flags & 9) || nl >= sizeof name || !take(in, name, nl) || !take(in, NULL, xl))
        {
            error = kDamaged;
            break;
        }
        name[nl] = 0;
        if (nl && name[nl - 1] == '/')
        {
            if (nl > skip && memcmp(name, TITLE_ID "/", skip) == 0 && !strstr(name, ".."))
            {
                snprintf(part, sizeof part, "%s/%s", target, name + skip);
                folders_for(part);
            }
            continue;
        }
        if (nl <= skip || memcmp(name, TITLE_ID "/", skip) != 0 || strstr(name, "..") || name[skip] == '/' ||
            (method != 0 && method != 8) || (method == 0 && csize != usize))
        {
            error = kDamaged;
            break;
        }
        ++seen;
        const char *file = name + skip;
        const bool json = strcmp(file, "sce_sys/param.json") == 0, listing = strcmp(file, "manifest.sha256") == 0;
        snprintf(path, sizeof path, "%s/%s", target, file);
        if (!json && !listing && same_there(path, usize, crc))
        {
            if (!take(in, NULL, csize))
                error = kDamaged;
            continue;
        }
        const bool beside = last_ones(file) || exists(path); /* (the program itself last: without it there's no Porpoise yet) */
        struct sink out = {-1, NULL, 0, 0, 0xFFFFFFFFu, false};
        if (beside)
            snprintf(part, sizeof part, "%s/%s.new", target, file);
        else
            snprintf(part, sizeof part, "%s", path);
        if (json || listing || usize <= 1u << 20)
        {
            out.room = usize;
            if (usize > 8u << 20 || !(out.mem = calloc(1, (size_t)usize + 1)))
            {
                error = kDamaged;
                break;
            }
        }
        else
        {
            folders_for(part);
            out.fd = open(part, O_WRONLY | O_CREAT | O_TRUNC, 0777);
            if (out.fd < 0)
            {
                note("couldn't open %s: %s", part, strerror(errno));
                error = kFull;
                break;
            }
        }
        if (n == room)
        {
            room = room ? room * 2 : 1024;
            struct placed *more = realloc(files, (size_t)room * sizeof *files);
            if (more)
                files = more;
            else
                room = n;
        }
        if (n == room || !(files[n].name = strdup(file)))
            out.failed = true;
        else
            files[n++].beside = beside;
        bool ok = !out.failed;
        if (ok && method == 8)
            ok = usize == 0 ? take(in, NULL, csize) : inflate(in, csize, &out);
        else if (ok)
            for (uint32_t left = csize; left && ok;)
            {
                static uint8_t block[1 << 15];
                const uint32_t k = left < sizeof block ? left : (uint32_t)sizeof block;
                ok = take(in, block, k);
                if (ok)
                    put(&out, block, k);
                ok = ok && !out.failed;
                left -= k;
            }
        ok = ok && out.total == usize && ~out.crc == crc;
        if (out.fd >= 0)
        {
            fchmod(out.fd, 0777);
            if (close(out.fd) != 0)
                out.failed = true;
        }
        if (ok && json)
            keep_vrr(target, out.mem, usize);
        if (ok && listing)
        {
            manifest = (char *)out.mem;
            if (!write_file(part, out.mem, usize))
                out.failed = true;
        }
        else if (ok && out.mem)
        {
            if (!hand_over(part, out.mem, usize))
                out.failed = true;
        }
        else
            free(out.mem);
        if (!ok || out.failed)
        {
            note("%s: %s", file, out.failed ? "couldn't be written" : "arrived damaged");
            error = out.failed ? kFull : kDamaged;
        }
        bytes += usize;
    }
    if (!all_written() && !error)
        error = kFull;
    if (!error && (!whole || !manifest || seen < 20))
        error = kDamaged;
    note("%d files, %d of them new or changed (%llu bytes)%s%s", seen, n, (unsigned long long)bytes, error ? ": " : "", error ? error : "");
    if (!error && n)
    {
        sync();
        note("on the drive");
    }
    /* 2. all of them in place */
    if (!error)
        for (int turn = 0; turn < 3 && !error; ++turn)
            for (int i = 0; i < n; ++i)
            {
                if (last_ones(files[i].name) != turn || !files[i].beside)
                    continue;
                snprintf(path, sizeof path, "%s/%s", target, files[i].name);
                snprintf(part, sizeof part, "%s/%s.new", target, files[i].name);
                if (rename(part, path) != 0)
                {
                    note("couldn't replace %s: %s", path, strerror(errno));
                    error = "Not every file could be replaced. Restart the console and run this again.";
                    break;
                }
            }
    /* 3. what didn't make it, and what the old build had and this one doesn't */
    if (error)
        for (int i = 0; i < n; ++i)
        {
            snprintf(part, sizeof part, "%s/%s%s", target, files[i].name, files[i].beside ? ".new" : "");
            unlink(part);
        }
    else if (old_manifest)
        for (char *line = strtok(old_manifest, "\r\n"); line; line = strtok(NULL, "\r\n"))
        {
            char *old = strchr(line, ' ');
            if (!old)
                continue;
            while (*old == ' ' || *old == '*')
                ++old;
            if (*old && *old != '/' && !strstr(old, "..") && !named(manifest, old))
            {
                snprintf(path, sizeof path, "%s/%s", target, old);
                unlink(path);
            }
        }
    note("%s", error ? error : "all in place");
    for (int i = 0; i < n; ++i)
        free(files[i].name);
    free(files);
    free(old_manifest);
    free(manifest);
    return error;
}

/* The zip: behind this program on the connection it came by, else in a copy of
 * this file on a USB drive or in /data (the newest one). */
static bool open_source(struct source *s)
{
    struct pollfd p = {0, POLLIN, 0};
    struct stat st;
    if (fstat(0, &st) == 0 && (S_ISSOCK(st.st_mode) || S_ISFIFO(st.st_mode) || S_ISREG(st.st_mode)) && poll(&p, 1, 5000) > 0)
    {
        s->fd = 0;
        if (find_zip(s, 1u << 20))
        {
            note("source: the connection, %llu bytes", (unsigned long long)(s->left + s->have - s->at + 4));
            return true;
        }
    }
    note("source: nothing on the connection");
    static const char *const folders[] = {"/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/usb3", "/mnt/usb4", "/mnt/usb5",
                                          "/mnt/usb6", "/mnt/usb7", "/mnt/ext0", "/mnt/ext1", "/data"};
    static const char *const inside[] = {"", "/ps5_autoloader", "/payloads", "/Porpoise", "/porpoise", "/ps5upload", "/ps5upload/payloads"};
    char best[MAXPATHLEN] = "", path[MAXPATHLEN], full[MAXPATHLEN + 300];
    time_t newest = 0;
    for (size_t i = 0; i < sizeof folders / sizeof folders[0]; ++i)
        for (size_t k = 0; k < sizeof inside / sizeof inside[0]; ++k)
        {
            snprintf(path, sizeof path, "%s%s%s", g_root, folders[i], inside[k]);
            DIR *d = opendir(path);
            if (!d)
                continue;
            for (struct dirent *e; (e = readdir(d));)
            {
                const size_t len = strlen(e->d_name);
                if (len < 5 || strncasecmp(e->d_name, "porpoise", 8) != 0 || strcasecmp(e->d_name + len - 4, ".elf") != 0)
                    continue;
                snprintf(full, sizeof full, "%s/%s", path, e->d_name);
                if (strlen(full) < sizeof best && stat(full, &st) == 0 && st.st_size > (10 << 20) && st.st_mtime >= newest)
                {
                    newest = st.st_mtime;
                    snprintf(best, sizeof best, "%s", full);
                }
            }
            closedir(d);
        }
    if (!best[0])
        return false;
    s->fd = open(best, O_RDONLY);
    note("source: %s", best);
    return s->fd >= 0 && find_zip(s, 1u << 20);
}

/* ---- its tile (the console only) -------------------------------------------------------- */

#ifndef INSTALLER_TEST
#include <ps5/kernel.h>
#include <sys/mount.h>
#include <sys/uio.h>

#define IOV(x) {(void *)(x), (x) ? strlen(x) + 1 : 0}

static bool mounted(void)
{
    struct statfs s;
    return statfs("/system_ex/app/" TITLE_ID, &s) == 0 && strcmp(s.f_fstypename, "nullfs") == 0;
}

static bool registered(void) { return exists("/user/appmeta/" TITLE_ID "/param.json"); }

static bool running(void)
{
    char title[64] = "";
    void *lib = dlopen("libSceSystemService.sprx", RTLD_LAZY);
    if (!lib)
        return false;
    int (*app_of)(void) = (int (*)(void))dlsym(lib, "sceSystemServiceGetAppIdOfRunningBigApp");
    int (*title_of)(int, char *) = (int (*)(int, char *))dlsym(lib, "sceLncUtilGetAppTitleId");
    const int app = app_of ? app_of() : 0;
    return title_of && app > 0 && title_of(app, title) == 0 && strncmp(title, TITLE_ID, 9) == 0;
}

/* (left alone when it's there already: two of them are 8 MB each, and all of them go to two places) */
static bool copy(const char *from, const char *to)
{
    size_t n = 0, m = 0;
    struct stat a, b;
    char *body = read_text(from, &n);
    bool ok = false;
    if (body && stat(from, &a) == 0 && stat(to, &b) == 0 && a.st_size == b.st_size)
    {
        char *there = read_text(to, &m);
        ok = there && n == m && memcmp(body, there, n) == 0;
        free(there);
    }
    ok = ok || (body && write_file(to, body, n));
    free(body);
    return ok;
}

/* The files of sce_sys, where the home screen reads a title's icon and name. */
static void copy_sce_sys(const char *target)
{
    char from[MAXPATHLEN], a[MAXPATHLEN], b[MAXPATHLEN];
    snprintf(from, sizeof from, "%s/sce_sys", target);
    DIR *d = opendir(from);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)))
    {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 64)
            continue;
        snprintf(a, sizeof a, "%s/sce_sys/%s", target, e->d_name);
        snprintf(b, sizeof b, "/user/app/" TITLE_ID "/sce_sys/%s", e->d_name);
        copy(a, b);
        snprintf(b, sizeof b, "/user/appmeta/" TITLE_ID "/%s", e->d_name);
        copy(a, b);
    }
    closedir(d);
    snprintf(a, sizeof a, "%s/sce_sys/icon0.png", target);
    copy(a, "/user/app/" TITLE_ID "/icon0.png");
}

/* Mounted where the system starts apps from, and registered. */
static bool register_here(const char *target)
{
    const char *const at = "/system_ex/app/" TITLE_ID;
    if (!mounted())
    {
        struct iovec again[] = {IOV("from"), IOV("/dev/ssd0.system_ex"), IOV("fspath"), IOV("/system_ex"), IOV("fstype"),
                                IOV("exfatfs"), IOV("large"), IOV("yes"), IOV("timezone"), IOV("static"), IOV("async"),
                                IOV((char *)NULL), IOV("ignoreacl"), IOV((char *)NULL)};
        if (nmount(again, sizeof again / sizeof again[0], MNT_UPDATE) != 0)
            note("system_ex: %s", strerror(errno));
        mkdir("/system_ex/app", 0777);
        if (mkdir(at, 0755) != 0 && errno != EEXIST)
        {
            note("%s: %s", at, strerror(errno));
            return false;
        }
        struct iovec null[] = {IOV("fstype"), IOV("nullfs"), IOV("from"), IOV(target), IOV("fspath"), IOV(at)};
        if (nmount(null, sizeof null / sizeof null[0], 0) != 0)
        {
            note("mount: %s", strerror(errno));
            return false;
        }
    }
    const bool had = registered();
    copy_sce_sys(target);
    write_file("/user/app/" TITLE_ID "/mount.lnk", target, strlen(target));
    if (had)
        return true;
    void *lib = dlopen("libSceAppInstUtil.sprx", RTLD_LAZY);
    int (*start)(void) = lib ? (int (*)(void))dlsym(lib, "sceAppInstUtilInitialize") : NULL;
    int (*all)(void *) = lib ? (int (*)(void *))dlsym(lib, "sceAppInstUtilAppInstallAll") : NULL;
    int rc = start ? start() : -1;
    note("AppInstUtil: 0x%x", rc);
    uint32_t handle = 0;
    int (*title_dir)(const char *, const char *, void *) = NULL;
    if (kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle) == 0)
        title_dir = (int (*)(const char *, const char *, void *))(uintptr_t)kernel_dynlib_resolve(-1, handle, "Wudg3Xe3heE");
    rc = -1;
    if (title_dir)
    {
        rc = title_dir(TITLE_ID, "/user/app/", NULL);
        note("AppInstallTitleDir: 0x%x", rc);
    }
    if (rc != 0 && (uint32_t)rc != 0x80990002u && all) /* (that: it was already there) */
    {
        rc = all(NULL);
        note("AppInstallAll: 0x%x", rc);
    }
    return rc == 0 || (uint32_t)rc == 0x80990002u;
}

/* Every so often, how far along it is. */
static volatile bool g_working;
static bool g_update;
static void *teller(void *unused)
{
    (void)unused;
    int last = 0;
    for (int s = 1; g_working; ++s)
    {
        for (int i = 0; i < 50 && g_working; ++i) /* (a second, over at once when the work is) */
            usleep(20000);
        if (!g_working || s < 8 || (s - 8) % 20 != 0 || !g_in.total)
            continue;
        const uint64_t left = g_in.left < g_in.total ? g_in.left : g_in.total;
        const int part = (int)((g_in.total - left) * 100 / g_in.total);
        if (part <= last || part >= 100)
            continue;
        last = part;
        char text[64];
        snprintf(text, sizeof text, "%s Porpoise " VERSION ": %d%%", g_update ? "Updating" : "Installing", part);
        say(text, "Keep the console on. It won't take long.");
    }
    return NULL;
}

/* The end: without unloading anything under a notification still being posted. */
static void done(int code)
{
    if (g_card_at && time(NULL) - g_card_at < 4)
        sleep((unsigned)(4 - (time(NULL) - g_card_at)));
    if (g_log)
        fclose(g_log);
    _exit(code);
}

int main(void)
{
    mkdir("/data/porpoise", 0777);
    g_log = fopen("/data/porpoise/installer.txt", "w");
    note("Porpoise " VERSION " installer, firmware 0x%08x", kernel_get_fw_version());
    signal(SIGPIPE, SIG_IGN);
    write_file("/data/porpoise/installer-icon.png", g_icon, (size_t)(g_icon_end - g_icon));
    /* (the same folder, as the system's own screens see it: they have no /data) */
    snprintf(g_icon_path, sizeof g_icon_path, "/user/data/porpoise/installer-icon.png");

    char target[MAXPATHLEN];
    find_target(target, sizeof target);
    char eboot[MAXPATHLEN + 16];
    snprintf(eboot, sizeof eboot, "%s/eboot.bin", target);
    const bool update = exists(eboot);
    note("%s %s", update ? "updating" : "installing to", target);
    g_update = update;
    say(update ? "Updating Porpoise to " VERSION : "Installing Porpoise " VERSION, "You'll be told when it's ready.");
    if (!open_source(&g_in))
    {
        say("Porpoise's files weren't found", "Copy the installer to a USB drive, plug it in and send it again.");
        done(1);
    }
    if (running())
    {
        say("Close Porpoise first", "Then send the installer again.");
        done(1);
    }
    folders_for(eboot);
    struct statfs s;
    if (statfs(target, &s) == 0)
    {
        const uint64_t room = (uint64_t)s.f_bavail * (uint64_t)s.f_bsize;
        note("room: %llu MB", (unsigned long long)(room >> 20));
        if ((int64_t)s.f_bavail < 0 || room < 260ull << 20)
        {
            say("Porpoise needs more space", "Free up 300 MB on the console, then send the installer again.");
            done(1);
        }
    }
    pthread_t telling;
    g_working = true;
    const bool tells = pthread_create(&telling, NULL, teller, NULL) == 0;
    const char *error = install_files(&g_in, target);
    g_working = false;
    if (tells)
        pthread_join(telling, NULL);
    while (g_in.left && fill(&g_in)) /* (the sender gets to finish) */
        ;
    if (error)
    {
        say("Porpoise wasn't installed", error);
        done(1);
    }
    /* One that's on the home screen already stays there, and ShadowMountPlus mounts it when it's opened. A new one
     * is added here: waiting for ShadowMountPlus's next look through /data/homebrew took up to half a minute. */
    const bool smp = exists("/data/shadowmount");
    bool ready = registered() && (mounted() || (update && smp));
    note("ShadowMountPlus: %s, on the home screen: %s, mounted: %s", smp ? "yes" : "no", registered() ? "yes" : "no", mounted() ? "yes" : "no");
    if (ready)
        copy_sce_sys(target); /* (its tile's picture and version) */
    else
    {
        ready = register_here(target);
        note("added here: %s", ready ? "yes" : "no");
        for (int i = 0; smp && !ready && i < 45; ++i)
        {
            sleep(1);
            ready = mounted() && registered();
        }
    }
    note("tile: %s", ready ? "ready" : "not added");
    if (ready)
        say(update ? "Porpoise " VERSION " is updated" : "Porpoise " VERSION " is ready", "Open it from your home screen.");
    else
        say("Porpoise " VERSION " is copied", "Run ShadowMountPlus to add it to your home screen.");
    done(ready ? 0 : 2);
    return 0;
}
#else
int main(int argc, char **argv)
{
    g_root = argc > 1 ? argv[1] : "/tmp/installer";
    g_log = stdout;
    char target[MAXPATHLEN];
    find_target(target, sizeof target);
    printf("target %s\n", target);
    if (!open_source(&g_in))
    {
        puts("no source");
        return 2;
    }
    const char *error = install_files(&g_in, target);
    while (g_in.left && fill(&g_in))
        ;
    printf("%s\n", error ? error : "OK");
    return error ? 1 : 0;
}
#endif
