#include "dream/render/interpolate.h"

#include <algorithm>
#include <cmath>

namespace dream::render {

namespace {

bool same(const Polygon& a, const Polygon& b) {
    return a.count == b.count && a.pcw == b.pcw && a.isp == b.isp && a.tsp == b.tsp &&
           a.tcw == b.tcw && a.tsp1 == b.tsp1 && a.tcw1 == b.tcw1;
}

// The same shadow volumes in the same order.
bool same_volumes(const Frame& a, const Frame& b) {
    if (a.modifiers.size() != b.modifiers.size())
        return false;
    for (std::size_t i = 0; i < a.modifiers.size(); ++i)
        if (a.modifiers[i].isp != b.modifiers[i].isp ||
            a.modifiers[i].header != b.modifiers[i].header ||
            a.modifiers[i].volume_last != b.modifiers[i].volume_last)
            return false;
    return true;
}

struct Point {
    float x, y, z;
};
bool in_space(const WorldCamera& c, float x, float y, float iw, Point& p) {
    if (!(iw > 1e-4f) || !(iw < 1e4f) || !std::isfinite(x) || !std::isfinite(y))
        return false;
    const float w = 1.0f / iw;
    p = {(x - c.cx) / c.focal * w, (y - c.cy) / c.focal * w, w};
    return true;
}
void on_screen(const WorldCamera& c, const Point& p, float& x, float& y, float& iw) {
    iw = 1.0f / p.z;
    x = c.cx + c.focal * p.x * iw;
    y = c.cy + c.focal * p.y * iw;
}

}  // namespace

MatchStats match_frames(const Frame& older, const Frame& newer, unsigned window,
                        std::vector<StripPair>& out) {
    out.clear();
    MatchStats st;
    for (std::uint32_t l = 0; l < newer.lists.size(); ++l) {
        const auto& A = older.lists[l];
        const auto& B = newer.lists[l];
        st.strips_a += static_cast<std::uint32_t>(A.size());
        st.strips_b += static_cast<std::uint32_t>(B.size());
        for (const auto& p : B) st.vertices_b += p.count;
        std::size_t i = 0, j = 0;
        while (i < A.size() && j < B.size()) {
            if (same(A[i], B[j])) {
                out.push_back({l, static_cast<std::uint32_t>(i), static_cast<std::uint32_t>(j)});
                ++st.matched;
                st.matched_vertices += B[j].count;
                ++i;
                ++j;
                continue;
            }
            // The nearest resynchronisation: older has extra strips, or newer has new ones.
            std::size_t skip_a = 0, skip_b = 0;
            for (unsigned d = 1; d <= window; ++d) {
                if (i + d < A.size() && same(A[i + d], B[j])) {
                    skip_a = d;
                    break;
                }
                if (j + d < B.size() && same(A[i], B[j + d])) {
                    skip_b = d;
                    break;
                }
            }
            if (skip_a)
                i += skip_a;
            else if (skip_b)
                j += skip_b;
            else {
                ++i;
                ++j;
            }
        }
    }
    return st;
}

bool blend_frames(const Frame& older, const Frame& newer, const BlendOptions& opt,
                  std::vector<StripPair>& pairs, Frame& out, BlendStats& stats) {
    out = newer;
    stats = BlendStats{};
    stats.match = match_frames(older, newer, opt.window, pairs);
    // Camera cut test: the median movement of paired, on-screen first vertices.
    std::vector<float> motion;
    motion.reserve(pairs.size());
    for (const auto& p : pairs) {
        const Vertex& va = older.vertices[older.lists[p.list][p.a].first];
        const Vertex& vb = newer.vertices[newer.lists[p.list][p.b].first];
        if (vb.x >= 0.0f && vb.x <= 640.0f && vb.y >= 0.0f && vb.y <= 480.0f)
            motion.push_back(std::hypot(vb.x - va.x, vb.y - va.y));
    }
    if (!motion.empty()) {
        std::nth_element(motion.begin(), motion.begin() + motion.size() / 2, motion.end());
        stats.median_motion = motion[motion.size() / 2];
    }
    if (stats.median_motion > opt.cut_median) {
        stats.cut = true;
        return false;
    }
    const float t = opt.t;
    for (const auto& p : pairs) {
        const Polygon& pa = older.lists[p.list][p.a];
        const Polygon& pb = out.lists[p.list][p.b];
        bool ok = true;
        for (std::uint32_t k = 0; k < pb.count && ok; ++k) {
            const Vertex& va = older.vertices[pa.first + k];
            const Vertex& vb = out.vertices[pb.first + k];
            ok = std::isfinite(va.x) && std::isfinite(va.y) && std::isfinite(va.z) &&
                 std::isfinite(vb.x) && std::isfinite(vb.y) && std::isfinite(vb.z) &&
                 std::abs(vb.x - va.x) <= opt.max_jump && std::abs(vb.y - va.y) <= opt.max_jump;
        }
        if (!ok) {
            ++stats.jumped_strips;
            continue;
        }
        for (std::uint32_t k = 0; k < pb.count; ++k) {
            const Vertex& va = older.vertices[pa.first + k];
            Vertex& vb = out.vertices[pb.first + k];
            vb.x = va.x + (vb.x - va.x) * t;
            vb.y = va.y + (vb.y - va.y) * t;
            vb.z = va.z + (vb.z - va.z) * t;
        }
        ++stats.blended_strips;
    }
    // Shadow volumes: only when both frames hold the same ones.
    if (same_volumes(older, newer))
        for (std::size_t i = 0; i < out.modifiers.size(); ++i) {
            const ModifierTriangle& a = older.modifiers[i];
            ModifierTriangle& b = out.modifiers[i];
            bool ok = true;
            for (int k = 0; k < 3 && ok; ++k)
                ok = std::abs(b.x[k] - a.x[k]) <= opt.max_jump &&
                     std::abs(b.y[k] - a.y[k]) <= opt.max_jump && std::isfinite(a.z[k]) &&
                     std::isfinite(b.z[k]);
            for (int k = 0; k < 3 && ok; ++k) {
                b.x[k] = a.x[k] + (b.x[k] - a.x[k]) * t;
                b.y[k] = a.y[k] + (b.y[k] - a.y[k]) * t;
                b.z[k] = a.z[k] + (b.z[k] - a.z[k]) * t;
            }
        }
    // Blended depths lie between the two frames': keep the projection range covering both.
    out.min_z = std::min(older.min_z, newer.min_z);
    out.max_z = std::max(older.max_z, newer.max_z);
    return true;
}

bool WorldBlender::prepare(const Frame& older, const WorldCamera& from, const Frame& newer,
                           const WorldCamera& to, const WorldPlan& plan, const WorldBlend& opt) {
    newer_ = &newer;
    cam_ = to;
    stats = BlendStats{};
    space_.clear();
    flat_.clear();
    shadows_.clear();
    // Older camera space -> newer: R = Rn Ro^T, and the shift that takes one origin to the other.
    const float *o = from.view, *n = to.view;
    float r[9], s[3];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j)
            r[i * 3 + j] = n[i * 4] * o[j * 4] + n[i * 4 + 1] * o[j * 4 + 1] +
                           n[i * 4 + 2] * o[j * 4 + 2];
        s[i] = n[i * 4 + 3] - (r[i * 3] * o[3] + r[i * 3 + 1] * o[7] + r[i * 3 + 2] * o[11]);
    }
    // Where the game's own camera went; the list's stands further back and swings more.
    const float shift = std::hypot(
        s[0] + r[2] * from.back, s[1] + r[5] * from.back, s[2] + r[8] * from.back - to.back);
    if (!(shift <= opt.cut_metres) || r[8] < 0.94f) {
        stats.cut = true;
        return false;
    }
    const auto moved = [&](const Point& p) {
        return Point{r[0] * p.x + r[1] * p.y + r[2] * p.z + s[0],
                     r[3] * p.x + r[4] * p.y + r[5] * p.z + s[1],
                     r[6] * p.x + r[7] * p.y + r[8] * p.z + s[2]};
    };
    const auto near_enough = [&](const Point& a, const Point& b) {
        const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
        return a.z > 1e-3f && x * x + y * y + z * z <= opt.max_metres * opt.max_metres;
    };
    stats.match = match_frames(older, newer, opt.window, pairs_);
    for (const auto& pr : pairs_) {
        const Polygon& pa = older.lists[pr.list][pr.a];
        const Polygon& pb = newer.lists[pr.list][pr.b];
        const Place place = pr.b < plan.places[pr.list].size() ? plan.places[pr.list][pr.b]
                                                               : Place::Back;
        if (place != Place::World && place != Place::Panel)
            continue;
        auto& out = place == Place::World ? space_ : flat_;
        const std::size_t mark = out.size();
        bool ok = true;
        for (std::uint32_t k = 0; k < pb.count && ok; ++k) {
            const Vertex& a = older.vertices[pa.first + k];
            const Vertex& b = newer.vertices[pb.first + k];
            if (place == Place::Panel) {
                ok = std::abs(b.x - a.x) <= opt.max_jump && std::abs(b.y - a.y) <= opt.max_jump &&
                     std::isfinite(a.z);
                out.push_back({pb.first + k, a.x, a.y, a.z});
                continue;
            }
            Point p, q;
            ok = in_space(from, a.x, a.y, a.z, p) && in_space(to, b.x, b.y, b.z, q);
            if (!ok)
                break;
            p = moved(p);
            ok = near_enough(p, q);
            out.push_back({pb.first + k, p.x, p.y, p.z});
        }
        if (ok) {
            ++stats.blended_strips;
        } else {
            out.resize(mark);
            ++stats.jumped_strips;
        }
    }
    if (same_volumes(older, newer)) {
        shadows_ = older.modifiers;
        for (std::size_t i = 0; i < shadows_.size(); ++i) {
            ModifierTriangle& a = shadows_[i];
            const ModifierTriangle& b = newer.modifiers[i];
            bool ok = true;
            Point p[3], q;
            for (int k = 0; k < 3 && ok; ++k) {
                ok = in_space(from, a.x[k], a.y[k], a.z[k], p[k]) &&
                     in_space(to, b.x[k], b.y[k], b.z[k], q);
                if (ok) {
                    p[k] = moved(p[k]);
                    ok = near_enough(p[k], q);
                }
            }
            for (int k = 0; k < 3; ++k) {  // z 0: this one stays as in the newer frame
                a.x[k] = p[k].x;
                a.y[k] = p[k].y;
                a.z[k] = ok ? p[k].z : 0.0f;
            }
        }
    }
    return true;
}

void WorldBlender::blend(float t, Frame& out) const {
    out = *newer_;
    const auto mix = [&](const Point& a, float& x, float& y, float& iw) {
        Point b;
        if (!in_space(cam_, x, y, iw, b))
            return;
        on_screen(cam_, {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}, x, y,
                  iw);
    };
    for (const Move& m : space_) {
        Vertex& v = out.vertices[m.vertex];
        mix({m.x, m.y, m.z}, v.x, v.y, v.z);
        out.min_z = std::min(out.min_z, v.z);
        out.max_z = std::max(out.max_z, v.z);
    }
    for (const Move& m : flat_) {
        Vertex& v = out.vertices[m.vertex];
        v.x = m.x + (v.x - m.x) * t;
        v.y = m.y + (v.y - m.y) * t;
        v.z = m.z + (v.z - m.z) * t;
    }
    for (std::size_t i = 0; i < shadows_.size(); ++i)
        for (int k = 0; k < 3; ++k)
            if (shadows_[i].z[k] > 0.0f) {
                ModifierTriangle& b = out.modifiers[i];
                mix({shadows_[i].x[k], shadows_[i].y[k], shadows_[i].z[k]}, b.x[k], b.y[k], b.z[k]);
            }
}

}  // namespace dream::render
