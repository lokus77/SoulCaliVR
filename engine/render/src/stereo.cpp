// See stereo.h.
#include "dream/render/stereo.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace dream::render {

namespace {

constexpr float kScreenW = 640.0f, kScreenH = 480.0f;
constexpr std::size_t kMin3dVertices = 200;  // fewer on screen: a menu, a logo, a picture
constexpr float kOverlayZ = 1.0f;            // flat and this near: an overlay layer
constexpr float kBackdrop = 0.05f;           // a "scene" this much farther than the 2D over it
constexpr float kFollow = 0.1f;              // per frame, about a third of a second at 60 Hz
constexpr float kCut = 1.6f;                 // convergence ratio that means another camera

struct Flat {
    float z = 0, w = 0, h = 0;
};

// A strip drawn at one depth, which is how 2D is drawn (and camera-facing particles).
bool flat_strip(const Frame& frame, const Polygon& p, Flat& out) {
    if (p.count == 0)
        return false;
    const Vertex& a = frame.vertices[p.first];
    float x0 = a.x, x1 = a.x, y0 = a.y, y1 = a.y;
    for (std::uint32_t i = 1; i < p.count; ++i) {
        const Vertex& v = frame.vertices[p.first + i];
        if (v.z != a.z)
            return false;
        x0 = std::min(x0, v.x);
        x1 = std::max(x1, v.x);
        y0 = std::min(y0, v.y);
        y1 = std::max(y1, v.y);
    }
    out = {a.z, x1 - x0, y1 - y0};
    return true;
}

// The background plane (add_background) carries no parameter type; it reaches past the screen
// edges and lies behind everything, so it keeps its own depth.
bool background(const Polygon& p) { return (p.pcw >> 29) == 0; }

float percentile(std::vector<float>& v, float p) {
    const std::size_t k = std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<float>(v.size())));
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
    return v[k];
}

}  // namespace

float stereo_project(float x, float eye_offset, float eye_r, float zz) noexcept {
    return (eye_offset * (1.0f - zz) + x * eye_r) / ((eye_r - 1.0f) * zz + 1.0f);
}

void plan_stereo(const Frame& frame, StereoPlan& plan) {
    // Pass 1: the 3D scene's depths on screen, and how the flat strips share theirs.
    struct Layer {
        unsigned count = 0;
        float cover = 0;
    };
    std::unordered_map<float, Layer> layers;
    std::vector<float>& depths = plan.scratch;
    depths.clear();
    Flat f;
    for (const auto& list : frame.lists)
        for (const Polygon& p : list) {
            if (background(p))
                continue;
            if (flat_strip(frame, p, f)) {
                Layer& l = layers[f.z];
                ++l.count;
                l.cover += f.w * f.h;
                continue;
            }
            for (std::uint32_t i = 0; i < p.count; ++i) {
                const Vertex& v = frame.vertices[p.first + i];
                if (v.x >= 0 && v.x <= kScreenW && v.y >= 0 && v.y <= kScreenH && v.z > 0 &&
                    std::isfinite(v.z))
                    depths.push_back(v.z);
            }
        }

    const bool was_two_d = plan.two_d;
    plan.two_d = depths.size() < kMin3dVertices;
    if (!plan.two_d) {
        // A mesh far behind the frame's 2D layers is a moving backdrop, not a scene (Soulcalibur's
        // character select): nothing is drawn past its edges, so from the side it would show gaps.
        float layer = 0.0f;
        for (const auto& [z, l] : layers)
            if (l.count >= 2 && z < kOverlayZ)
                layer = std::max(layer, z);
        plan.two_d = percentile(depths, 0.95f) < layer * kBackdrop;
    }
    if (!plan.two_d) {
        // The glass sits at the characters, which hold most of the vertices of a scene; and never
        // so far back that what is nearest comes uncomfortably far out of it.
        const float front = percentile(depths, 0.95f);
        const float middle = percentile(depths, 0.60f);
        const float want = 1.0f / std::max(middle, front * 0.6f);
        const float ratio = plan.w0 > 0.0f ? want / plan.w0 : 0.0f;
        if (was_two_d || ratio > kCut || ratio < 1.0f / kCut)
            plan.w0 = want;
        else
            plan.w0 *= std::pow(ratio, kFollow);
    }

    // Pass 2: the HUD layer goes where the game draws it, so what the game shows in front of it
    // is also nearer to the eye; all of it at one depth, so its pieces stay together.
    float hud = 0.0f;
    for (const auto& [z, l] : layers) {
        const float zz = z * plan.w0;
        if (l.count >= 2 && l.cover <= 0.6f * kScreenW * kScreenH && zz < 1.0f)
            hud = std::max(hud, zz);
    }
    if (hud > 0.0f)
        plan.hud_zz = was_two_d ? hud : plan.hud_zz + (hud - plan.hud_zz) * kFollow;

    plan.flat_strips = 0;
    for (std::size_t li = 0; li < frame.lists.size(); ++li) {
        const auto& list = frame.lists[li];
        auto& planes = plan.planes[li];
        planes.assign(list.size(), plan.two_d ? 1.0f : -1.0f);
        if (plan.two_d)
            continue;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const Polygon& p = list[i];
            if (background(p) || !flat_strip(frame, p, f))
                continue;
            const Layer& l = layers[f.z];
            const bool full = f.w >= 600.0f && f.h >= 440.0f;  // a fade or a flash
            const bool backdrop = l.count >= 2 && l.cover > 0.6f * kScreenW * kScreenH;
            const bool overlay = f.z >= kOverlayZ;
            if (full || backdrop || overlay || (l.count >= 2 && f.z * plan.w0 >= 1.0f))
                planes[i] = 1.0f;
            else if (l.count >= 2)
                planes[i] = plan.hud_zz;
            else
                continue;  // alone at its depth: a particle, part of the scene
            ++plan.flat_strips;
        }
    }
}

}  // namespace dream::render
