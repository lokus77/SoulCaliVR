// Pictures at the headset's own rate: when they are due (headset_clock.h) and what lies between two
// game frames of a scene with known cameras (WorldBlender).
#include <cmath>
#include <random>

#include "dream/render/headset_clock.h"
#include "dream/render/interpolate.h"

#include "doctest.h"

namespace {
using namespace dream::render;

// Ten seconds of a game at 59.94 Hz, its frames finished up to `jitter` late, on a headset at `hz`.
void run(double hz, double jitter_ms) {
    CAPTURE(hz);
    HeadsetClock c;
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> late(0.0, jitter_ms * 1e6);
    const auto period = static_cast<std::int64_t>(1e9 / hz);
    constexpr std::int64_t kLead = 30'000'000, kEpoch = 5'000'000'000;  // asked 30 ms ahead
    std::vector<HeadsetClock::Picture> out;
    std::int64_t before = 0;
    double game_before = 0;
    int pictures = 0, gaps = 0, too_late = 0;
    double worst = 0;
    for (int n = 0; n < 600; ++n) {
        const std::int64_t now = n * HeadsetClock::kGameFrame + static_cast<std::int64_t>(late(rng));
        HeadsetBeat b;
        b.period = period;
        b.display = kEpoch + kLead + now / period * period;
        b.offset = kEpoch + kLead;
        bool whole = false;
        c.frame(b, now, out, whole);
        for (const auto& p : out) {
            const double game = n - 1 + p.t;  // in game frames
            if (n > 120) {
                gaps += p.display - before != period;
                too_late += p.display - kEpoch - kLead < now;
                worst = std::max(worst, std::fabs((game - game_before) * 16.683333 - 1000.0 / hz));
            }
            before = p.display;
            game_before = game;
            ++pictures;
        }
    }
    CHECK(gaps == 0);
    CHECK(too_late == 0);
    CHECK(worst < 0.6);  // ms: the game advances evenly from picture to picture
    CHECK(pictures == doctest::Approx(600 / 59.94 * hz).epsilon(0.01));
}

WorldCamera camera_at(float x, float z, float yaw) {
    WorldCamera c;
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const float v[9] = {cy, 0, -sy, 0, -1, 0, -sy, 0, -cy};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) c.view[i * 4 + j] = v[i * 3 + j];
        c.view[i * 4 + 3] = -(v[i * 3] * x + v[i * 3 + 1] * 1.5f + v[i * 3 + 2] * z);
    }
    return c;
}
struct P3 { float x, y, z; };
Vertex seen(const WorldCamera& c, P3 p) {
    float q[3];
    for (int i = 0; i < 3; ++i)
        q[i] = c.view[i * 4] * p.x + c.view[i * 4 + 1] * p.y + c.view[i * 4 + 2] * p.z + c.view[i * 4 + 3];
    Vertex v;
    v.x = c.cx + c.focal * q[0] / q[2];
    v.y = c.cy + c.focal * q[1] / q[2];
    v.z = 1.0f / q[2];
    return v;
}
void strip(Frame& f, const WorldCamera& c, std::uint32_t tcw, P3 a, P3 b, P3 d) {
    Polygon p;
    p.first = static_cast<std::uint32_t>(f.vertices.size());
    p.count = 3;
    p.pcw = 0x80000000u;
    p.tcw = tcw;
    for (const P3& v : {a, b, d}) f.vertices.push_back(seen(c, v));
    f.lists[0].push_back(p);
}
}  // namespace

TEST_CASE("headset clock: even pictures at every usual rate") {
    for (double hz : {60.0, 72.0, 80.0, 90.0, 120.0}) run(hz, 2.0);
}

TEST_CASE("headset clock: goes on after a pause") {
    HeadsetClock c;
    std::vector<HeadsetClock::Picture> out;
    bool whole = false;
    HeadsetBeat b{1'000'000'000, 11'111'111, 1'000'000'000};
    std::int64_t now = 0, last = 0;
    for (int n = 0; n < 40; ++n, now += n == 20 ? 700'000'000 : HeadsetClock::kGameFrame) {
        b.display = 1'000'000'000 + now / b.period * b.period;
        c.frame(b, now, out, whole);
        CHECK(whole == (n == 0 || n == 20));
        for (const auto& p : out) {
            CHECK(p.display > last);
            last = p.display;
        }
    }
    CHECK(last > now);
}

TEST_CASE("world blend: what stands still does, a fighter is halfway, a jump is left alone") {
    const WorldCamera a = camera_at(0.0f, 0.0f, 0.0f), b = camera_at(0.2f, 0.1f, 0.03f);
    Frame older, newer;
    for (Frame* f : {&older, &newer}) {
        const WorldCamera& c = f == &older ? a : b;
        const float m = f == &older ? 0.0f : 0.2f;
        strip(*f, c, 1, {-3, 0, -6}, {-2, 0, -6}, {-3, 0, -9});
        strip(*f, c, 2, {m, 1, -4}, {m + 0.3f, 1, -4}, {m, 2, -4});
        strip(*f, c, 3, {m * 20, 1, -4}, {m * 20 + 1, 1, -4}, {m * 20, 2, -4});
    }
    WorldPlan plan;
    plan.places[0].assign(3, Place::World);
    WorldBlender w;
    REQUIRE(w.prepare(older, a, newer, b, plan, {}));
    CHECK(w.stats.blended_strips == 2);
    CHECK(w.stats.jumped_strips == 1);
    Frame mid;
    w.blend(0.5f, mid);
    const auto same = [&](std::size_t i, P3 p) {
        const Vertex e = seen(b, p);
        CHECK(mid.vertices[i].x == doctest::Approx(e.x).epsilon(0.001));
        CHECK(mid.vertices[i].y == doctest::Approx(e.y).epsilon(0.001));
        CHECK(mid.vertices[i].z == doctest::Approx(e.z).epsilon(0.001));
    };
    same(0, {-3, 0, -6});
    same(2, {-3, 0, -9});
    same(3, {0.1f, 1, -4});
    same(5, {0.1f, 2, -4});
    same(6, {4, 1, -4});
    CHECK_FALSE(w.prepare(older, a, newer, camera_at(3.0f, 0.0f, 0.0f), plan, {}));
}
