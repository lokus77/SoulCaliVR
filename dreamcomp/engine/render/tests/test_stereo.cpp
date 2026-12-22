// Stereo from 1/w (stereo.h): the projection against plain geometry, and what counts as 2D.
#include <cmath>

#include "dream/render/stereo.h"

#include "doctest.h"

namespace {
using namespace dream::render;

void add_strip(Frame& f, ListType list, std::uint32_t type, float x, float y, float w, float h,
               float z, float dz = 0.0f) {
    Polygon p{};
    p.first = static_cast<std::uint32_t>(f.vertices.size());
    p.count = 4;
    p.pcw = type << 29;
    for (int i = 0; i < 4; ++i) {
        Vertex v{};
        v.x = x + ((i & 1) ? w : 0.0f);
        v.y = y + ((i & 2) ? h : 0.0f);
        v.z = z + dz * static_cast<float>(i);
        f.vertices.push_back(v);
    }
    f.lists[static_cast<unsigned>(list)].push_back(p);
}

// 100 strips of a character around 1/w = z.
void add_scene(Frame& f, float z) {
    for (int i = 0; i < 100; ++i)
        add_strip(f, ListType::Opaque, 4, 200.0f + static_cast<float>(i), 200, 10, 10, z, 1e-4f);
}
}  // namespace

TEST_CASE("stereo: the projection matches rays through a window") {
    // Window half-width 1 at distance 2 from the nominal viewer; the eye is 0.1 to the right and
    // half a unit closer. A point through pixel 0.3 at 2.5 times the window's distance.
    const float dist = 2.0f, x = 0.3f, k = 2.5f, ex = 0.1f, ez = 1.5f;
    const float px = x * k, pz = dist - dist * k;  // z towards the viewer, glass at 0
    const float t = ez / (ez - pz);
    const float want = ex + (px - ex) * t;
    CHECK(stereo_project(x, ex, ez / dist, 1.0f / k) == doctest::Approx(want));
    // On the glass nothing moves, whatever the eye does; from the nominal place nothing at all.
    CHECK(stereo_project(x, ex, ez / dist, 1.0f) == doctest::Approx(x));
    CHECK(stereo_project(x, 0.0f, 1.0f, 0.2f) == doctest::Approx(x));
    // At infinity both eyes look parallel: the offset is the eye's own.
    CHECK(stereo_project(x, ex, 1.0f, 0.0f) == doctest::Approx(x + ex));
}

TEST_CASE("stereo: a menu stays on the glass") {
    Frame f;
    for (int i = 0; i < 20; ++i)
        add_strip(f, ListType::Translucent, 5, 10, 20.0f * static_cast<float>(i), 50, 16, 0.5f);
    StereoPlan plan;
    plan_stereo(f, plan);
    CHECK(plan.two_d);
    for (float p : plan.planes[2]) CHECK(p == 1.0f);
}

TEST_CASE("stereo: a backdrop mesh behind 2D pieces is not a scene") {
    Frame f;
    add_scene(f, 0.001f);
    add_strip(f, ListType::Translucent, 4, 20, 40, 100, 100, 0.5f);
    add_strip(f, ListType::Translucent, 4, 220, 40, 100, 100, 0.5f);
    StereoPlan plan;
    plan_stereo(f, plan);
    CHECK(plan.two_d);
    CHECK(plan.planes[0][0] == 1.0f);
}

TEST_CASE("stereo: HUD, particles, overlays and fades in a scene") {
    Frame f;
    add_scene(f, 0.28f);
    add_strip(f, ListType::Translucent, 5, 20, 40, 250, 20, 0.2047f);   // health bars
    add_strip(f, ListType::Translucent, 5, 370, 40, 250, 20, 0.2047f);
    add_strip(f, ListType::Translucent, 5, 300, 200, 10, 10, 0.31f);    // a spark
    add_strip(f, ListType::Translucent, 5, 100, 100, 40, 40, 2000.0f);  // an overlay
    add_strip(f, ListType::Translucent, 4, 0, 0, 640, 480, 0.6f);       // a flash
    StereoPlan plan;
    plan_stereo(f, plan);
    CHECK_FALSE(plan.two_d);
    CHECK(plan.w0 * 0.28f == doctest::Approx(1.0f).epsilon(0.01));
    const auto& t = plan.planes[2];
    CHECK(t[0] == t[1]);
    CHECK(t[0] == doctest::Approx(0.2047f * plan.w0));
    CHECK(t[2] == -1.0f);
    CHECK(t[3] == 1.0f);
    CHECK(t[4] == 1.0f);
    CHECK(plan.planes[0][0] == -1.0f);
}

TEST_CASE("stereo: the convergence follows smoothly and jumps on a cut") {
    Frame a, b, c;
    add_scene(a, 0.28f);
    add_scene(b, 0.25f);
    add_scene(c, 0.05f);
    StereoPlan plan;
    plan_stereo(a, plan);
    const float first = plan.w0;
    plan_stereo(b, plan);
    CHECK(plan.w0 > first);
    CHECK(plan.w0 < 1.02f * first);
    plan_stereo(c, plan);
    CHECK(plan.w0 * 0.05f == doctest::Approx(1.0f).epsilon(0.02));
}
