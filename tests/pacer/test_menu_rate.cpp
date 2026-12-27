/* The menus' motion (StepClock) and when they leave 120 Hz (MenuWatch), against made-up timings.
 *   clang++ -std=c++20 -Isrc -Ithird_party/libretro -Ithird_party/vulkan tests/pacer/test_menu_rate.cpp -o /tmp/t && /tmp/t
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "../../src/porpoise_pacer.cpp"

namespace porpoise::vk
{
bool wait_vblank() { return false; }
bool vblank_ready() { return false; }
double display_hz() { return 59.94; }
double refresh_hz() { return 60; }
double virtual_vblank_hz() { return 0; }
long long own_high_rate_period_ns() { return 0; }
double last_present_wait_ms() { return 0; }
}
namespace ps5::debug
{
void mark(const char *) noexcept {}
void mark_value(const char *, long long) noexcept {}
}
#include <initializer_list>
using namespace porpoise::pacer;

int main()
{
    /* Real time, whatever the frames do. */
    for (double hz : {59.94, 119.88})
        for (int pattern = 0; pattern < 4; ++pattern)
        {
            StepClock c;
            long long now = 1'000'000'000LL, start = now;
            double moved = c.step_at(hz, now);
            const double first = moved;
            std::srand(7);
            for (int i = 0; i < 6000; ++i)
            {
                double refreshes = 1;
                if (pattern == 1)
                    refreshes = i % 9 == 0 ? 2 : 1;
                if (pattern == 2)
                    refreshes = 1.0 + (std::rand() % 200 - 100) / 1000.0; /* a wake-up a little off */
                if (pattern == 3)
                    refreshes = 0.9 + (std::rand() % 1000) / 1000.0;
                now += (long long)(refreshes * 1e9 / hz);
                moved += c.step_at(hz, now);
            }
            const double real = (now - start) / 1e9;
            std::printf("%6.2f Hz, pattern %d: motion %.4f of real time\n", hz, pattern, (moved - first) / real);
            assert(std::fabs((moved - first) / real - 1) < 0.01);
        }
    auto after = [](auto late, auto busy) {
        MenuWatch w;
        for (int i = 0; i < 120 * 60; ++i)
            if (w.note(late(i), busy(i)))
                return i;
        return -1;
    };
    auto no = [](int) { return false; };
    assert(after(no, no) == -1);
    assert(after([](int i) { return i % 40 == 0; }, no) == -1);       /* now and then: stays */
    assert(after([](int i) { return i > 2000 && i < 2200; }, no) == -1); /* one rough second: stays */
    assert(after([](int i) { return i < 360; }, no) == -1);           /* the start: stays */
    assert(after([](int i) { return i % 3 == 0; }, [](int) { return true; }) == -1); /* loading: stays */
    const int drop = after([](int i) { return i % 5 == 0; }, no);
    std::printf("every fifth late: 60 after %.1f s\n", drop / 119.88);
    assert(drop > 0 && drop < 120 * 10);
    std::puts("PASS");
}
