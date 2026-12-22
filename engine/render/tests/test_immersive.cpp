// The immersive view (immersive.h): display list to world to eye, against plain geometry.
#include <cmath>

#include "dream/render/immersive.h"

#include "doctest.h"

namespace {
using namespace dream::render;

struct P3 { float x, y, z; };

// A camera at `at`, yawed by `yaw` (0 looks along -z) and pitched down by `pitch`.
WorldCamera camera(P3 at, float yaw, float pitch) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const P3 r{cy, 0, -sy}, f{-sy * cp, -sp, -cy * cp};
    const P3 d{f.y * r.z - f.z * r.y, f.z * r.x - f.x * r.z, f.x * r.y - f.y * r.x};  // f x r
    WorldCamera c;
    int i = 0;
    for (const P3& a : {r, d, f}) {
        c.view[i++] = a.x;
        c.view[i++] = a.y;
        c.view[i++] = a.z;
        c.view[i++] = -(a.x * at.x + a.y * at.y + a.z * at.z);
    }
    return c;
}
// As the game projects it.
Vertex project(const WorldCamera& c, P3 p) {
    float q[3];
    for (int i = 0; i < 3; ++i)
        q[i] = c.view[i * 4] * p.x + c.view[i * 4 + 1] * p.y + c.view[i * 4 + 2] * p.z + c.view[i * 4 + 3];
    Vertex v;
    v.x = c.cx + c.focal * c.sx * q[0] / q[2];
    v.y = c.cy + c.focal * c.sy * q[1] / q[2];
    v.z = 1.0f / q[2];
    return v;
}
// Tangents right and down seen by an eye with symmetric 45 degree edges.
P3 see(const float* m, const Vertex& v) {
    const float h[4] = {v.x / 320.0f - 1.0f, v.y / 240.0f - 1.0f, 1.0f, v.z};
    float o[3]{};
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 4; ++k) o[i] += m[i * 4 + k] * h[k];
    return {o[0] / o[2], o[1] / o[2], o[2]};
}
void strip(Frame& f, std::uint32_t type, float x, float y, float w, float h, float z) {
    Polygon p{};
    p.first = static_cast<std::uint32_t>(f.vertices.size());
    p.count = 4;
    p.pcw = type << 29;
    for (int i = 0; i < 4; ++i) {
        Vertex v{};
        v.x = x + ((i & 1) ? w : 0.0f);
        v.y = y + ((i & 2) ? h : 0.0f);
        v.z = z;
        f.vertices.push_back(v);
    }
    f.lists[0].push_back(p);
}
}  // namespace

TEST_CASE("immersive: a point is where it is, whatever the game's camera does") {
    // The player stands at (1, 1.6, 2) facing -x, an eye 3 cm to the right.
    WorldAnchor a;
    a.x = 1;
    a.y = 1.6f;
    a.z = 2;
    a.fx = -1;
    a.fz = 0;
    EyeView e;
    e.x = 0.03f;
    const P3 p{-3, 0.4f, 1};  // 4 m ahead; the player's right is -z, so 1 m right; 1.2 m down
    for (const WorldCamera& c : {camera({1, 1, 2}, 1.4f, 0.1f), camera({0, 3, 4}, 0.7f, 0.5f)}) {
        const P3 s = see(eye_matrices(c, a, e).world, project(c, p));
        CHECK(s.x == doctest::Approx((1.0f - 0.03f) / 4.0f).epsilon(0.001));
        CHECK(s.y == doctest::Approx(1.2f / 4.0f).epsilon(0.001));
        CHECK(s.z > 0.0f);
    }
}

TEST_CASE("immersive: a turned head and uneven edges") {
    const WorldCamera c = camera({0, 1.6f, 0}, 0, 0);
    WorldAnchor a;
    EyeView e;  // turned 90 degrees to the left: what was 45 degrees left is 45 degrees right
    e.qy = std::sin(0.785398f);
    e.qw = std::cos(0.785398f);
    P3 s = see(eye_matrices(c, a, e).world, project(c, {-2, 1.6f, -2}));
    CHECK(s.x == doctest::Approx(1.0f).epsilon(0.001));
    CHECK(s.y == doctest::Approx(0.0f));
    e = {};
    e.left = -1.5f;
    e.right = 0.5f;
    s = see(eye_matrices(c, a, e).world, project(c, {-1, 1.6f, -2}));  // the middle of the edges
    CHECK(s.x == doctest::Approx(0.0f));
}

TEST_CASE("immersive: the picture of a list made from further back is the game's") {
    WorldCamera drawn = camera({1, 1.2f, 4}, 0.3f, 0.2f);
    drawn.cy = 230;
    const WorldCamera game = drawn;
    drawn.view[11] += 10.0f;
    drawn.back = 10.0f;
    CHECK(game_camera(drawn).view[11] == doctest::Approx(game.view[11]));
    const P3 p{0.3f, 0.5f, 0.7f};
    const Vertex want = project(game, p);
    const P3 got = see(picture_matrices(drawn, 0, 640).world, project(drawn, p));
    CHECK(got.x == doctest::Approx(want.x / 320 - 1).epsilon(0.001));
    CHECK(got.y == doctest::Approx(want.y / 240 - 1).epsilon(0.001));
    CHECK(project(drawn, p).z / got.z == doctest::Approx(want.z).epsilon(0.001));  // its depth
    const P3 wide = see(picture_matrices(drawn, -106.5f, 853).panel, want);
    CHECK(wide.x == doctest::Approx((want.x + 106.5f) * 2 / 853 - 1).epsilon(0.001));
}

TEST_CASE("immersive: opening out separates the HUD and restores the picture") {
    WorldCamera wide;
    wide.sx = wide.sy = 0.1f;
    Frame f;
    strip(f, 0, -100, -100, 900, 700, 1e-4f);     // the background plane
    strip(f, 5, 20, 40, 250, 20, 0.2f);           // two life bars
    strip(f, 5, 370, 40, 250, 20, 0.2f);
    strip(f, 5, 0, 0, 640, 480, 2000.0f);         // a fade
    strip(f, 5, 322, 241, 1, 1, 0.3f);            // two sparks at one depth
    strip(f, 5, 325, 241, 1, 1, 0.3f);
    strip(f, 5, 330, 250, 20, 2, 0.02f);          // a column of fire, 20 pixels wide by itself
    f.vertices[26].z = f.vertices[27].z = 0.0201f;
    f.lists[2].push_back(f.lists[0].back());  // translucent
    f.lists[0].pop_back();
    WorldPlan plan;
    open_out(f, wide, plan);
    const auto& p = plan.places[0];
    CHECK(p[0] == Place::Back);
    CHECK(p[1] == Place::Panel);
    CHECK(p[2] == Place::Panel);
    CHECK(p[3] == Place::Cover);
    CHECK(p[4] == Place::World);
    CHECK(f.vertices[4].x == 20.0f);
    CHECK(f.vertices[16].x == doctest::Approx(340.0f));
    CHECK(f.vertices[16].y == doctest::Approx(250.0f));
    CHECK(f.vertices[25].x - f.vertices[24].x == doctest::Approx(20.0f));
    CHECK(f.vertices[26].y - f.vertices[24].y == doctest::Approx(20.0f));
}

TEST_CASE("immersive: the player stays put until the camera has really moved") {
    WorldAnchor a;
    CHECK(follow(camera({0, 1, 0}, 0, 0.3f), a, false));
    CHECK(a.y == doctest::Approx(1.3f));
    unsigned steps = 0;
    for (int i = 1; i <= 100; ++i)  // 1 m sideways, 20 degrees: nothing
        steps += follow(camera({0.01f * i, 1, 0}, 0.0035f * i, 0), a, false);
    CHECK(steps == 0);
    CHECK(a.x == 0.0f);
    for (int i = 1; i <= 60; ++i)  // on to 41 degrees
        steps += follow(camera({1, 1, 0}, 0.35f + 0.006f * i, 0), a, false);
    CHECK(steps == 1);
    CHECK(a.x == doctest::Approx(1.0f));
    CHECK(follow(camera({6, 1, 0}, 0.7f, 0), a, false));  // a cut: at once
}
