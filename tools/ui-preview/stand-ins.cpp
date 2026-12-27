/* Porpoise UI preview - the parts of the console the menus talk to, played by
 * plain files and two pretend network shares, so the folder browser and the
 * network pages can be looked at (and tested) without a console. */
#include <cstdio>
#include <dirent.h>
#include <sys/stat.h>
#include <string>
#include <utility>
#include <vector>

#include "porpoise_netfs.hpp"

namespace porpoise::platform
{
std::string absolute(const std::string &path) { return path; }
std::vector<std::string> drives() { return {"/"}; }
std::vector<std::pair<std::string, std::string>> user_folders() { return {{"Downloads", "/tmp"}}; }
} // namespace porpoise::platform

namespace porpoise::netfs
{
namespace
{
std::vector<Share> g_shares;
}
const char *const kRoot = "/net";
bool is_net(std::string_view path) { return path.substr(0, 5) == "/net/"; }
void set_shares(const std::vector<Share> &shares) { g_shares = shares; }
std::vector<Share> shares() { return g_shares; }
std::string root_of(const Share &share) { return "/net/" + share.name; }
std::string unique_name(const Share &share, const std::vector<Share> &existing)
{
    const std::string base = share.share.empty() ? share.host : share.share;
    std::string name = base;
    for (int n = 2;; ++n)
    {
        bool taken = false;
        for (const Share &s : existing)
            taken = taken || s.name == name;
        if (!taken)
            return name;
        name = base + " " + std::to_string(n);
    }
}
bool load(const std::string &, std::vector<Share> &) { return false; }
bool save(const std::string &, const std::vector<Share> &) { return true; }
bool list(const std::string &dir, std::vector<Entry> &out)
{
    if (is_net(dir))
    {
        out.push_back({"GameCube", true});
        out.push_back({"Wii", true});
        return true;
    }
    DIR *d = opendir(dir.c_str());
    if (!d)
        return false;
    while (const dirent *e = readdir(d))
        if (e->d_name[0] != '.')
        {
            struct stat st{};
            ::stat((dir + "/" + e->d_name).c_str(), &st);
            out.push_back({e->d_name, S_ISDIR(st.st_mode)});
        }
    closedir(d);
    return true;
}
bool stat(const std::string &path, bool *is_dir, std::uint64_t *size, std::int64_t *mtime)
{
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0)
        return false;
    if (is_dir)
        *is_dir = S_ISDIR(st.st_mode);
    if (size)
        *size = std::uint64_t(st.st_size);
    if (mtime)
        *mtime = st.st_mtime;
    return true;
}
struct Reader::Impl
{
    std::FILE *f = nullptr;
    std::uint64_t size = 0;
};
Reader::Reader() : impl_(new Impl) {}
Reader::~Reader() { close(); }
bool Reader::open(const std::string &path)
{
    close();
    impl_->f = std::fopen(path.c_str(), "rb");
    if (impl_->f)
    {
        std::fseek(impl_->f, 0, SEEK_END);
        impl_->size = std::uint64_t(std::ftell(impl_->f));
    }
    return impl_->f != nullptr;
}
void Reader::close()
{
    if (impl_->f)
        std::fclose(impl_->f);
    impl_->f = nullptr;
    impl_->size = 0;
}
bool Reader::is_open() const { return impl_->f != nullptr; }
std::uint64_t Reader::size() const { return impl_->size; }
std::int64_t Reader::read_some(std::uint64_t offset, void *out, std::uint64_t n)
{
    if (!impl_->f || std::fseek(impl_->f, long(offset), SEEK_SET) != 0)
        return -1;
    return std::int64_t(std::fread(out, 1, n, impl_->f));
}
bool Reader::read(std::uint64_t offset, void *out, std::uint64_t n)
{
    return read_some(offset, out, n) == std::int64_t(n);
}
Problem test(const Share &share, std::string *) { return share.host.empty() ? Problem::NoComputer : Problem::None; }
Problem enumerate(const Share &, std::vector<std::string> &out, std::string *)
{
    out = {"Games", "Backups", "Media"};
    return Problem::None;
}
std::vector<Found> discover()
{
    return {{"192.168.1.20", "LIVING-ROOM", true, false}, {"192.168.1.31", "", false, true}};
}
const retro_vfs_interface *vfs_interface() { return nullptr; }
void shutdown() {}
} // namespace porpoise::netfs
