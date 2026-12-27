/* See run.sh. SPDX-License-Identifier: GPL-3.0-or-later */
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <thread>

#include "porpoise_json.hpp"
#include "porpoise_online.hpp"
#include "porpoise_racat.hpp"
#include "porpoise_sgdb.hpp"
#include "ui_achievements.hpp"
#include "../../src/ui_achievements.cpp"

namespace ps5::debug { void mark(const char *) noexcept {} void mark_value(const char *, long long) noexcept {} }
using namespace porpoise;
static int g_bad;
#define CHECK(x) do { if (!(x)) { std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); ++g_bad; } } while (0)

static std::map<std::string, std::pair<int, std::string>> g_answers; /* a piece of the request -> the answer */
static std::vector<std::string> g_requests;
static bool g_online = true;
struct Fake : online::Web
{
    bool open() override { return g_online; }
    int request(const std::string &url, const std::string *form, const std::string &bearer, std::vector<std::uint8_t> &out, std::size_t limit) override
    {
        const std::string all = url + (form ? " " + *form : "") + (bearer.empty() ? "" : " key " + bearer);
        g_requests.push_back(all);
        for (const auto &a : g_answers)
            if (all.find(a.first) != std::string::npos)
            {
                if (a.second.second.size() > limit) return -1;
                out.assign(a.second.second.begin(), a.second.second.end());
                return a.second.first;
            }
        return 404;
    }
};
static void settle() { while (!online::idle()) std::this_thread::sleep_for(std::chrono::milliseconds(2)); std::this_thread::sleep_for(std::chrono::milliseconds(5)); }

static const char *kPatch = R"({"Success":true,"PatchData":{"ID":7001,"Title":"Star Racer","ConsoleID":16,"ImageIconURL":"https://media.retroachievements.org/Images/1.png","Achievements":[
{"ID":101000001,"Title":"Warning: Unknown Emulator","Description":"x","Points":0,"Flags":3,"BadgeName":"00000"},
{"ID":11,"Title":"First\tWin","Description":"Win \"one\" race \u00e9\ud83d\ude00","Points":5,"Flags":3,"Type":"progression","Rarity":61.5,"BadgeName":"123","BadgeURL":"https://media.retroachievements.org/Badge/123.png","BadgeLockedURL":"https://media.retroachievements.org/Badge/123_lock.png"},
{"ID":12,"Title":"Hidden [m]","Description":"Find it","Points":10,"Flags":3,"Type":null,"Rarity":3.25,"BadgeName":"124"},
{"ID":13,"Title":"The End","Description":"Finish","Points":25,"Flags":3,"Type":"win_condition","Rarity":0,"BadgeName":"125"},
{"ID":14,"Title":"Not Out","Description":"","Points":5,"Flags":5,"BadgeName":"126"}]}})";

int main(int, char **argv)
{
    const std::string data = argv[1];
    /* names */
    using racat::plain_name;
    CHECK(plain_name("Legend of Zelda, The: Twilight Princess") == plain_name("The Legend of Zelda - Twilight Princess"));
    CHECK(plain_name("Pok\xC3\xA9mon Colosseum (USA)") == "pokemoncolosseum");
    CHECK(plain_name("Super Smash Bros. Melee") == plain_name("SUPER SMASH BROS MELEE"));
    CHECK(plain_name("Mario & Luigi") == plain_name("Mario and Luigi"));
    CHECK(plain_name("Luigi's Mansion [!] (Rev 1)") == "luigismansion");
    CHECK(plain_name("Mario Kart: Double Dash!!") != plain_name("Mario Kart Wii"));
    CHECK(plain_name("(((").empty() && plain_name("").empty());
    const std::vector<racat::Listed> games = {{1, "~Hack~ Star Racer", 9, 0, ""}, {2, "Star Racer [Subset - Bonus]", 9, 0, ""}, {3, "Star Racer 2", 4, 0, ""},
                                              {4, "Star Racer | Hoshi no Racer", 4, 0, ""}, {5, "Quiet Game", 0, 0, ""}, {6, "Old Name", -1, 0, ""}};
    CHECK(racat::match(games, {"STAR RACER"}) == 4);
    CHECK(racat::match(games, {"Hoshi No Racer (Japan)"}) == 4);
    CHECK(racat::match(games, {"Quiet Game"}) == 0);
    CHECK(racat::match(games, {"Unknown", "Old Name"}) == 6);
    CHECK(racat::match(games, {"Star"}) == 0 && racat::match(games, {"", "!"}) == 0);

    /* the answers */
    ui::AchievementSet set;
    const std::string text = racat::list_text(kPatch, R"({"Success":true,"UserUnlocks":[11,101000001,999]})", "");
    CHECK(ui::parse_achievements(text, set) && set.list.size() == 3 && set.unlocked == 1 && set.points == 5 && set.points_total == 40);
    CHECK(set.list[0].id == 11 && set.list[0].unlocked && set.list[0].title == "First Win" && set.list[0].type == 2);
    CHECK(set.list[0].description == "Win \"one\" race \xC3\xA9\xF0\x9F\x98\x80");
    CHECK(set.list[1].type == 1 && set.list[1].badge_locked_url == "https://media.retroachievements.org/Badge/124_lock.png" && set.list[2].type == 3);
    /* the dates and counts from an earlier play stay */
    const std::string old = "G\t7001\tStar Racer\tx\t1\t3\t5\t40\nA\t11\t5\t1\t1700000000\t2\t50\t\tFirst Win\td\tb\tl\nA\t13\t25\t0\t0\t3\t1\t3/10\tThe End\td\tb\tl\n";
    CHECK(ui::parse_achievements(racat::list_text(kPatch, R"({"Success":true,"UserUnlocks":[11]})", old), set) && set.list[0].unlock_time == 1700000000 &&
          set.list[2].progress == "3/10");
    CHECK(racat::list_text(kPatch, R"({"Success":false})", "").empty() && racat::list_text("<html>", "{}", "").empty() && racat::list_text("", "", "").empty());

    /* no account: nothing is asked */
    bool in = false;
    online::set_web([] { return std::make_unique<Fake>(); });
    racat::init(data, [&](std::string &u, std::string &t) { u = "me&you"; t = "tok/en"; return in; });
    const racat::Game star{"GSRE01", {"Star Racer"}, false}, none{"GNOE01", {"Nothing Here"}, false}, wii{"RSRE01", {"Star Racer"}, true};
    CHECK(racat::want(star) == racat::SignedOut);
    settle();
    CHECK(g_requests.empty());
    /* signed in */
    in = true;
    g_answers["r=systemgames&u=me%26you&t=tok%2Fen&s=16"] = {200, R"({"Success":true,"Response":[{"ID":7001,"Title":"Star Racer","NumAchievements":3},{"ID":7002,"Title":"Empty","NumAchievements":0}]})"};
    g_answers["r=officialgameslist&u=me%26you&t=tok%2Fen&c=19"] = {200, R"({"Success":true,"Response":{"8001":"Star Racer"}})"};
    g_answers["r=patch&u=me%26you&t=tok%2Fen&g=7001"] = {200, kPatch};
    g_answers["r=patch&u=me%26you&t=tok%2Fen&g=8001"] = {200, R"({"Success":true,"PatchData":{"ID":8001,"Title":"x","Achievements":[]}})"};
    g_answers["r=unlocks"] = {200, R"({"Success":true,"UserUnlocks":[11]})"};
    CHECK(racat::want(star) == racat::Loading && racat::want(star) == racat::Loading);
    racat::want(none);
    racat::want(wii);
    settle();
    CHECK(racat::state("GSRE01") == racat::Ready && racat::state("GNOE01") == racat::NoSet && racat::state("RSRE01") == racat::NoSet);
    std::string id, kept;
    CHECK(racat::take_changed(id) && id == "GSRE01" && !racat::take_changed(id));
    CHECK(online::read_file(data + "/achievements/GSRE01.txt", kept) && ui::parse_achievements(kept, set) && set.game_id == 7001);
    CHECK(online::have_file(data + "/achievements/games-16.tsv"));
    std::size_t lists = 0;
    for (const std::string &r : g_requests) lists += r.find("systemgames") != std::string::npos && r.find("s=16") != std::string::npos;
    CHECK(lists == 1);
    /* the whole library */
    g_answers["r=allprogress&u=me%26you&t=tok%2Fen&c=16"] = {200, R"({"Success":true,"Response":{"7001":{"Achievements":3,"Unlocked":2},"9":{}}})"};
    g_answers["r=allprogress&u=me%26you&t=tok%2Fen&c=19"] = {200, R"({"Success":true,"Response":[]})"};
    std::vector<racat::Summary> all;
    racat::want_library({star, none, wii});
    settle();
    CHECK(racat::library(all) == racat::Ready && all.size() == 1 && all[0].disc_id == "GSRE01" && all[0].unlocked == 2 && all[0].total == 3);
    /* the badges */
    g_answers["Badge/"] = {200, std::string("\x89PNG....badge", 13)};
    g_answers["Images/"] = {200, "<html>not a picture"};
    racat::want_badges("GSRE01", 100);
    settle();
    CHECK(online::have_file(data + "/achievements/badges/123.png") && online::have_file(data + "/achievements/badges/124_lock.png") &&
          !online::have_file(data + "/achievements/badges/1.png"));
    /* the token no longer good, or no answer: what's kept stays */
    racat::account_changed();
    g_answers["r=patch&u=me%26you&t=tok%2Fen&g=7001"] = {401, "{}"};
    racat::want(star);
    settle();
    CHECK(racat::state("GSRE01") == racat::Failed && online::read_file(data + "/achievements/GSRE01.txt", kept) && kept.size() > 50);
    /* offline */
    std::this_thread::sleep_for(std::chrono::milliseconds(4300)); /* the connection has been closed */
    g_online = false;
    racat::account_changed();
    racat::want(star);
    settle();
    CHECK(racat::state("GSRE01") == racat::Failed);
    g_online = true;
    /* a game starts: nothing goes on */
    online::stop();
    racat::account_changed();
    const std::size_t before = g_requests.size();
    racat::want(star);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(g_requests.size() == before);
    online::go();
    racat::account_changed();

    /* SteamGridDB */
    sgdb::init(data);
    CHECK(!sgdb::have_key());
    sgdb::try_key("short");
    CHECK(sgdb::key_state() == sgdb::BadKey);
    g_answers["autocomplete/zelda key 0123456789abcdef0123456789abcdee"] = {401, R"({"success":false,"errors":["Unauthorized"]})"};
    sgdb::try_key("0123456789abcdef0123456789abcdee");
    settle();
    CHECK(sgdb::key_state() == sgdb::BadKey && !sgdb::have_key());
    const std::string key = "0123456789abcdef0123456789abcdef";
    g_answers["autocomplete/zelda key " + key] = {200, R"({"success":true,"data":[]})"};
    sgdb::try_key(" 0123456789abcdef0123456789abcdef\n");
    settle();
    CHECK(sgdb::key_state() == sgdb::Ready && sgdb::have_key() && sgdb::key_tail() == "cdef");
    sgdb::init(data);
    CHECK(sgdb::have_key());
    g_answers["autocomplete/Star%20Racer%20%26%20Co"] = {200, R"({"success":true,"data":[{"id":5,"name":"Star Racer","release_date":1006000000,"verified":true},{"id":0,"name":"bad"},{"name":3}]})"};
    std::vector<sgdb::Hit> hits;
    sgdb::search("Star Racer & Co");
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Ready && hits.size() == 1 && hits[0].year == 2001);
    sgdb::search("Nothing");
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Empty);
    g_answers["/logos/game/5?"] = {200, R"({"success":true,"page":0,"total":60,"limit":50,"data":[{"id":1,"style":"white","width":900,"height":300,"url":"https://cdn2.steamgriddb.com/logo/a.png","thumb":"https://cdn2.steamgriddb.com/logo_thumb/a.png","author":{"name":"Ann"}},{"id":2,"width":9,"height":3,"url":"https://evil.example/logo.png"},{"id":3,"width":900,"height":300,"url":"https://cdn2.steamgriddb.com/logo/a.png"}]})"};
    sgdb::list(5, sgdb::Logos);
    settle();
    sgdb::Listing l = sgdb::listing(5, sgdb::Logos);
    CHECK(l.state == sgdb::Ready && l.pics.size() == 1 && l.more && l.pics[0].author == "Ann");
    sgdb::list(5, sgdb::Logos, true);
    settle();
    l = sgdb::listing(5, sgdb::Logos);
    CHECK(l.pages == 2 && l.pics.size() == 1);
    sgdb::list(5, sgdb::Icons);
    settle();
    CHECK(sgdb::listing(5, sgdb::Icons).state == sgdb::Empty);
    g_answers["/heroes/game/5?"] = {429, "{}"};
    sgdb::list(5, sgdb::Backdrops);
    settle();
    CHECK(sgdb::listing(5, sgdb::Backdrops).state == sgdb::Busy);
    g_answers["logo_thumb/a.png"] = {200, "RIFF....WEBP"};
    g_answers["/logo/a.png"] = {200, std::string("\x89PNG....logo.", 13)};
    CHECK(sgdb::small(l.pics[0]).empty());
    settle();
    CHECK(!sgdb::small(l.pics[0]).empty());
    std::string file;
    sgdb::fetch(l.pics[0], data + "/chosen-logo");
    settle();
    CHECK(sgdb::fetch_state(file) == sgdb::Ready && file == data + "/chosen-logo.png" && online::have_file(file) && sgdb::fetch_state(file) == sgdb::Idle);
    for (const std::string &r : g_requests) /* the key goes to the API and nowhere else */
        CHECK(r.find(" key ") == std::string::npos || r.rfind("https://www.steamgriddb.com/api/v2/", 0) == 0);
    /* LaunchBox: no key, this console's game first, each picture where it belongs */
    sgdb::forget_key();
    sgdb::set_source(sgdb::LaunchBox);
    CHECK(sgdb::source() == sgdb::LaunchBox && sgdb::has_kind(sgdb::LaunchBox, sgdb::Screenshots) && !sgdb::has_kind(sgdb::SteamGrid, sgdb::Screenshots));
    g_requests.clear();
    g_answers["/api/search/Star%20Racer"] = {200, R"({"count":9,"data":[{"gameKey":1,"name":"Star Racer","platformName":"Windows"},{"gameKey":2,"name":"Star Racer 2","platformName":"Nintendo GameCube"},{"gameKey":3,"name":"Star Racer","platformName":"Nintendo GameCube"},{"gameKey":0,"name":"x"},{"gameKey":4}]})"};
    sgdb::search("Star Racer", false);
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Ready && hits.size() == 3 && hits[0].id == 3 && hits[1].id == 1 && hits[2].id == 2 && hits[0].platform == "Nintendo GameCube");
    CHECK(g_requests.size() == 1 && g_requests[0].find(" key ") == std::string::npos);
    /* not among the first five: asked again with the console's name */
    g_answers["/api/search/Karts%20Wii"] = {200, R"({"count":2,"data":[{"gameKey":12,"name":"Karts","platformName":"Nintendo Wii"},{"gameKey":11,"name":"Karts","platformName":"Arcade"}]})"};
    sgdb::search("Karts", true);
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Ready && hits.size() == 2 && hits[0].id == 12);
    /* a long name: its first part */
    sgdb::search("Star Racer: The Very Long Way Home", false);
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Ready);
    sgdb::search("Nobody Knows", false);
    settle();
    CHECK(sgdb::search_state(hits) == sgdb::Empty);
    g_answers["/api/games/details/3"] = {200, R"({"gameKey":3,"gameImages":[
{"imageTypeName":"Fanart - Background Thumb","imageFileName":"s1.jpg","fullGameImageFileName":"b1.jpg","fullGameImageWidth":1280,"fullGameImageHeight":720},
{"imageTypeName":"Fanart - Background Thumb","imageFileName":"r2_s2.jpg","fullGameImageFileName":"r2_b2.jpg","fullGameImageWidth":1920,"fullGameImageHeight":1080},
{"imageTypeName":"Fanart - Background Thumb","imageFileName":"../../etc.jpg","fullGameImageFileName":"../x.jpg"},
{"imageTypeName":"Fanart - Background Thumb","imageFileName":"s4.gif","fullGameImageFileName":"b4.webp"},
{"imageTypeName":"Clear Logo Thumb","imageFileName":"l.png","fullGameImageFileName":"L.png","regionName":"World","fullGameImageWidth":900,"fullGameImageHeight":300},
{"imageTypeName":"Icon Thumb","imageFileName":"i.png","fullGameImageFileName":"I.png","fullGameImageWidth":32,"fullGameImageHeight":32},
{"imageTypeName":"Something New","imageFileName":"n.png"}]})"};
    g_requests.clear();
    sgdb::list(3, sgdb::Backdrops);
    settle();
    l = sgdb::listing(3, sgdb::Backdrops);
    CHECK(l.state == sgdb::Ready && l.pics.size() == 2 && l.pics[0].w == 1920 && l.pics[0].url == "https://gamesdb-images.launchbox.gg/r2_b2.jpg" &&
          l.pics[1].url == "https://images.launchbox-app.com/b1.jpg" && l.pics[1].thumb == "https://images.launchbox-app.com/s1.jpg");
    sgdb::list(3, sgdb::Logos);
    settle();
    CHECK(sgdb::listing(3, sgdb::Logos).pics.size() == 1 && sgdb::listing(3, sgdb::Logos).pics[0].author == "World" && g_requests.size() == 1);
    sgdb::list(3, sgdb::Icons);
    settle();
    CHECK(sgdb::listing(3, sgdb::Icons).state == sgdb::Empty);
    /* a picture only on its older server */
    g_answers["images.launchbox-app.com/r2_b2.jpg"] = {200, std::string("\xFF\xD8\xFF....picture", 14)};
    sgdb::fetch(l.pics[0], data + "/chosen-bg");
    settle();
    CHECK(sgdb::fetch_state(file) == sgdb::Ready && file == data + "/chosen-bg.jpg" && online::have_file(file));
    /* the other one, with an answer still on its way */
    g_answers["/api/games/details/4"] = {500, ""};
    sgdb::list(4, sgdb::Covers);
    settle();
    CHECK(sgdb::listing(4, sgdb::Covers).state == sgdb::Offline);
    sgdb::set_source(sgdb::SteamGrid);
    CHECK(sgdb::search_state(hits) == sgdb::Idle && hits.empty() && sgdb::listing(3, sgdb::Backdrops).pics.empty());
    sgdb::forget_key();
    CHECK(!sgdb::have_key() && !online::have_file(data + "/steamgriddb.ini"));

    /* damaged answers */
    std::mt19937 r(5);
    const std::string good[4] = {g_answers["/api/games/details/3"].second, kPatch, R"({"success":true,"total":1,"limit":50,"data":[{"id":1,"width":9,"height":3,"url":"https://cdn2.steamgriddb.com/a.png","author":{"name":"\u00e9\ud83d\ude00"}}]})", text};
    for (int i = 0; i < 60000; ++i)
    {
        std::string s = good[i % 4];
        for (int k = int(r() % 4) + 1; k > 0 && !s.empty(); --k)
            switch (r() % 3)
            {
            case 0: s[r() % s.size()] = char(r()); break;
            case 1: s.resize(r() % (s.size() + 1)); break;
            default: s.insert(r() % s.size(), 1, "{}[]\",\\u"[r() % 8]);
            }
        std::vector<sgdb::Pic> pics;
        long long a, b;
        ui::parse_achievements(racat::list_text(s, R"({"Success":true,"UserUnlocks":[11]})", s), set);
        racat::read_games(s);
        racat::read_progress(s);
        sgdb::read_hits(s);
        std::vector<sgdb::Hit> h;
        sgdb::read_launchbox_hits(s, "Star", false, h);
        for (int k = 0; k < sgdb::kKinds; ++k)
            sgdb::read_launchbox_pics(s, sgdb::Kind(k));
        sgdb::read_pics(s, 0, pics, a, b);
    }
    json::parse(std::string(100000, '['));
    std::printf(g_bad ? "online: %d FAILED\n" : "online: PASS\n", g_bad);
    std::fflush(stdout);
    std::_Exit(g_bad != 0);
}
