// See immersive.h.
#include "dream/render/immersive.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace dream::render {

namespace {

struct Box {
    float z = 0, x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    unsigned count = 0;
};

// A strip at a single depth: 2D, or a camera-facing particle.
bool flat(const Frame& f, const Polygon& p, Box& b) {
    if (p.count == 0)
        return false;
    const Vertex& a = f.vertices[p.first];
    b = {a.z, a.x, a.x, a.y, a.y, 1};
    for (std::uint32_t i = 1; i < p.count; ++i) {
        const Vertex& v = f.vertices[p.first + i];
        if (v.z != a.z)
            return false;
        b.x0 = std::min(b.x0, v.x);
        b.x1 = std::max(b.x1, v.x);
        b.y0 = std::min(b.y0, v.y);
        b.y1 = std::max(b.y1, v.y);
    }
    return true;
}

// A sprite: two ends projected from the scene, each widened to both sides by a length worked out in
// pixels from its depth, so without the port's scale (Soulcalibur's columns of fire). Its corners
// come in pairs at one depth, with the same step from one to the other; and scaled one way only, it
// is far wider than tall. Opened out, only the middle of each pair moves.
bool open_sprite(Vertex* v, std::uint32_t count, const WorldCamera& cam) {
    const auto level = [](float a, float b) { return std::fabs(a - b) <= 1e-4f * std::fabs(a); };
    if (count != 4 || !level(v[0].z, v[1].z) || !level(v[2].z, v[3].z))
        return false;
    const float dx = v[1].x - v[0].x, dy = v[1].y - v[0].y;
    const float ex = v[3].x - v[2].x, ey = v[3].y - v[2].y;
    const float size = std::fabs(dx) + std::fabs(dy);
    if (!(std::fabs(dx - ex) + std::fabs(dy - ey) <= 0.05f * size + 0.01f) ||
        size < 3.0f * (std::fabs(v[2].x - v[0].x) + std::fabs(v[2].y - v[0].y)))
        return false;
    for (int k = 0; k < 4; k += 2) {
        const float mx = (v[k].x + v[k + 1].x) * 0.5f, my = (v[k].y + v[k + 1].y) * 0.5f;
        const float tx = (mx - cam.cx) * (1.0f / cam.sx - 1.0f);
        const float ty = (my - cam.cy) * (1.0f / cam.sy - 1.0f);
        for (int i = k; i < k + 2; ++i) {
            v[i].x += tx;
            v[i].y += ty;
        }
    }
    return true;
}

using M4 = std::array<float, 16>;  // row-major
M4 mul(const M4& a, const M4& b) {
    M4 r{};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            for (int k = 0; k < 4; ++k) r[i * 4 + j] += a[i * 4 + k] * b[k * 4 + j];
    return r;
}

void level_forward(const WorldCamera& cam, float& fx, float& fz) {
    const float x = cam.view[8], z = cam.view[10], n = std::sqrt(x * x + z * z);
    if (n < 0.2f)
        return;  // looking straight up or down: keep the old heading
    fx = x / n;
    fz = z / n;
}

}  // namespace

void open_out(Frame& frame, const WorldCamera& cam, WorldPlan& plan) {
    std::unordered_map<float, Box> layers;
    Box b;
    for (const auto& list : frame.lists)
        for (const Polygon& p : list) {
            if ((p.pcw >> 29) == 0 || !flat(frame, p, b))
                continue;
            Box& l = layers[b.z];
            if (l.count++ == 0) {
                const unsigned n = l.count;
                l = b;
                l.count = n;
            } else {
                l.x0 = std::min(l.x0, b.x0);
                l.x1 = std::max(l.x1, b.x1);
                l.y0 = std::min(l.y0, b.y0);
                l.y1 = std::max(l.y1, b.y1);
            }
        }
    plan.panel_strips = 0;
    for (std::size_t li = 0; li < frame.lists.size(); ++li) {
        const auto& list = frame.lists[li];
        auto& places = plan.places[li];
        places.assign(list.size(), Place::World);
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Polygon& p = list[i];
            if ((p.pcw >> 29) == 0) {
                places[i] = Place::Back;
                continue;
            }
            if (flat(frame, p, b)) {
                const Box& l = layers[b.z];
                if (b.x1 - b.x0 >= 600.0f && b.y1 - b.y0 >= 440.0f)
                    places[i] = Place::Cover;
                // The 2D layer reaches across the screen. Particles that happen to share a depth do
                // not, in a projection scaled down to a fraction of it.
                else if (b.z >= 1.0f || (l.count >= 2 && l.x1 - l.x0 > 200.0f))
                    places[i] = Place::Panel;
                if (places[i] != Place::World) {
                    ++plan.panel_strips;
                    continue;
                }
            }
            if (li == static_cast<std::size_t>(ListType::Translucent) &&
                cam.sx < 0.5f && open_sprite(&frame.vertices[p.first], p.count, cam))
                continue;
            for (std::uint32_t k = 0; k < p.count; ++k) {
                Vertex& v = frame.vertices[p.first + k];
                v.x = cam.cx + (v.x - cam.cx) / cam.sx;
                v.y = cam.cy + (v.y - cam.cy) / cam.sy;
            }
        }
    }
    for (ModifierTriangle& t : frame.modifiers)
        for (int k = 0; k < 3; ++k) {
            t.x[k] = cam.cx + (t.x[k] - cam.cx) / cam.sx;
            t.y[k] = cam.cy + (t.y[k] - cam.cy) / cam.sy;
        }
}

WorldCamera game_camera(WorldCamera drawn) {
    drawn.view[11] -= drawn.back;
    drawn.back = 0.0f;
    return drawn;
}

EyeMatrices picture_matrices(const WorldCamera& cam, float left, float width) {
    // A point p over its distance z, seen from `back` further on: f p / (z - back), about cx.
    EyeMatrices m{};
    m.world[0] = m.world[5] = m.world[10] = 1.0f;
    m.world[3] = -cam.back * (cam.cx - 320.0f) / 320.0f;
    m.world[7] = -cam.back * (cam.cy - 240.0f) / 240.0f;
    m.world[11] = -cam.back;
    m.panel[0] = m.panel[5] = m.panel[10] = 1.0f;
    m.cover[0] = m.cover[5] = m.cover[10] = 1.0f;
    const float a = 640.0f / width, b = 2.0f * (320.0f - left) / width - 1.0f;
    for (float* r : {m.world, m.panel, m.cover})
        for (int k = 0; k < 4; ++k) r[k] = a * r[k] + b * r[8 + k];
    return m;
}

bool follow(const WorldCamera& cam, WorldAnchor& a, bool smooth) {
    const float* v = cam.view;
    auto origin = [&](int c) { return -(v[c] * v[3] + v[4 + c] * v[7] + v[8 + c] * v[11]); };
    const float x = origin(0), z = origin(2);
    // A standing viewer's height, whatever the camera does.
    const float y = std::clamp(origin(1), 1.3f, 1.8f);
    float fx = a.cam_fx, fz = a.cam_fz;
    level_forward(cam, fx, fz);

    constexpr float kTurn = 0.866f;   // cos 30 degrees
    constexpr float kAway = 1.6f;     // metres
    constexpr unsigned kRest = 45;    // frames between steps, unless the picture itself cuts
    const bool cut = !a.valid || std::hypot(x - a.cam_x, z - a.cam_z) > 1.0f ||
                     fx * a.cam_fx + fz * a.cam_fz < 0.966f;
    const bool far = fx * a.fx + fz * a.fz < kTurn || std::hypot(x - a.x, z - a.z) > kAway;
    a.cam_x = x;
    a.cam_z = z;
    a.cam_fx = fx;
    a.cam_fz = fz;
    ++a.since;
    if (cut || (!smooth && far && a.since >= kRest)) {
        a.x = x;
        a.y = y;
        a.z = z;
        a.fx = fx;
        a.fz = fz;
        a.since = 0;
        a.valid = true;
        return true;
    }
    if (smooth) {
        constexpr float k = 0.12f;
        a.x += (x - a.x) * k;
        a.y += (y - a.y) * k;
        a.z += (z - a.z) * k;
        const float nx = a.fx + (fx - a.fx) * k, nz = a.fz + (fz - a.fz) * k;
        const float n = std::hypot(nx, nz);
        if (n > 1e-3f) {
            a.fx = nx / n;
            a.fz = nz / n;
        }
    }
    return false;
}

WorldAnchor between(const WorldAnchor& a, const WorldAnchor& b, float t) {
    WorldAnchor r = b;
    if (!a.valid)
        return r;
    r.x = a.x + (b.x - a.x) * t;
    r.y = a.y + (b.y - a.y) * t;
    r.z = a.z + (b.z - a.z) * t;
    const float fx = a.fx + (b.fx - a.fx) * t, fz = a.fz + (b.fz - a.fz) * t;
    const float n = std::hypot(fx, fz);
    if (n > 1e-3f) {
        r.fx = fx / n;
        r.fz = fz / n;
    }
    return r;
}

EyeMatrices eye_matrices(const WorldCamera& cam, const WorldAnchor& a, const EyeView& e) {
    const float* v = cam.view;
    // (screen x, y, 1, 1/w) -> camera space over w.
    const M4 ray = {320.0f / cam.focal, 0, (320.0f - cam.cx) / cam.focal, 0,
                    0, 240.0f / cam.focal, (240.0f - cam.cy) / cam.focal, 0,
                    0, 0, 1, 0,
                    0, 0, 0, 1};
    // Camera -> world: the rotation transposed.
    auto origin = [&](int c) { return -(v[c] * v[3] + v[4 + c] * v[7] + v[8 + c] * v[11]); };
    const M4 to_world = {v[0], v[4], v[8],  origin(0), v[1], v[5], v[9], origin(1),
                         v[2], v[6], v[10], origin(2), 0,    0,    0,    1};
    // World -> the player: right = forward x up, y up, z back.
    const float rx = -a.fz, rz = a.fx, bx = -a.fx, bz = -a.fz;
    const M4 to_player = {rx, 0, rz, -(rx * a.x + rz * a.z), 0, 1, 0, -a.y,
                          bx, 0, bz, -(bx * a.x + bz * a.z), 0, 0, 0, 1};
    // The player -> the eye: the rotation's transpose after moving to it.
    const float x = e.qx, y = e.qy, z = e.qz, w = e.qw;
    const float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z),     2 * (x * z + w * y),
                        2 * (x * y + w * z),     1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                        2 * (x * z - w * y),     2 * (y * z + w * x),     1 - 2 * (x * x + y * y)};
    auto back = [&](int c) { return -(r[c] * e.x + r[3 + c] * e.y + r[6 + c] * e.z); };
    const M4 to_eye = {r[0], r[3], r[6], back(0), r[1], r[4], r[7], back(1),
                       r[2], r[5], r[8], back(2), 0,    0,    0,    1};
    // The eye looks along -z; clip y points down, w is the distance ahead.
    const float iw = 1.0f / (e.right - e.left), ih = 1.0f / (e.up - e.down);
    const M4 project = {2 * iw, 0, (e.right + e.left) * iw, 0,
                        0, -2 * ih, -(e.up + e.down) * ih, 0,
                        0, 0, -1, 0,
                        0, 0, 0, 1};
    const M4 seen = mul(project, to_eye);
    const M4 world = mul(seen, mul(to_player, mul(to_world, ray)));
    const M4 on_panel = {kPanelHalfWidth, 0, 0, 0,
                         0, -kPanelHalfWidth * 0.75f, kPanelRaise, 0,
                         0, 0, -kPanelDistance, 0,
                         0, 0, 1, 0};
    const M4 panel = mul(seen, on_panel);
    EyeMatrices out{};
    std::copy_n(world.begin(), 12, out.world);
    std::copy_n(panel.begin(), 12, out.panel);
    out.cover[0] = out.cover[5] = out.cover[10] = 1.0f;
    return out;
}

}  // namespace dream::render
