// Geometry interpolation between two consecutive display lists (dreamcomp addition).
//
// Dreamcast games transform vertices on the CPU, so a display list holds screen-space geometry and
// no matrices. To draw a frame between two game frames, each strip of the newer frame is paired
// with the same strip of the older one and their vertex positions are blended. Strips carry no
// identity; pairing relies on games emitting their scene in a stable order, which
// docs/INTERPOLATION.md (dreamcomp) measures per game. A strip pairs with one of the same signature
// -- the parameter words (PCW/ISP/TSP/TCW) and vertex count -- in submission order, skipping at most
// `window` unmatched strips on either side (objects appearing, disappearing or clipped differently).
#pragma once

#include <cstdint>
#include <vector>

#include "dream/render/display_list.h"
#include "dream/render/immersive.h"

namespace dream::render {

struct StripPair {
    std::uint32_t list = 0;  // list index
    std::uint32_t a = 0;     // polygon index in the older frame's list
    std::uint32_t b = 0;     // polygon index in the newer frame's list
};

struct MatchStats {
    std::uint32_t strips_a = 0, strips_b = 0, matched = 0;
    std::uint32_t vertices_b = 0, matched_vertices = 0;
};

MatchStats match_frames(const Frame& older, const Frame& newer, unsigned window,
                        std::vector<StripPair>& out);

struct BlendOptions {
    float t = 0.5f;               // 0 = older, 1 = newer
    unsigned window = 8;          // match lookahead
    float max_jump = 64.0f;       // a paired vertex moving further (guest px) is not blended
    float cut_median = 40.0f;     // median movement above this: a camera cut, no blending at all
};

struct BlendStats {
    MatchStats match;
    std::uint32_t blended_strips = 0, jumped_strips = 0;
    float median_motion = 0.0f;
    bool cut = false;
};

// `out` becomes `newer` with every paired, plausibly moving strip's positions (x, y and 1/w)
// blended towards `older`. Texture coordinates and colours come from `newer`. Returns false (and
// leaves `out` equal to `newer`) on a camera cut. `pairs` is scratch storage, kept by the caller.
bool blend_frames(const Frame& older, const Frame& newer, const BlendOptions& opt,
                  std::vector<StripPair>& pairs, Frame& out, BlendStats& stats);

// The same for a scene whose cameras are known (immersive.h, after open_out()). The older frame's
// strips are first seen from the newer frame's camera, so whatever stands still in the world does not
// move at all, and what is left is the movement of the fighters: blended in space, in metres. A strip
// with a vertex moving further than `max_metres` is left as in `newer`, as are those with no pair,
// which stay in their right place too. `out` is drawn with the newer camera and plan.
struct WorldBlend {
    float t = 0.5f;
    unsigned window = 8;
    float max_metres = 0.7f;   // per game frame
    float max_jump = 64.0f;    // on the HUD's panel, guest px
    float cut_metres = 1.0f;   // the camera itself moving further: a cut, no blending
};
// Pairs once for several values of t.
class WorldBlender {
public:
    // False on a cut. The three must stay alive while blend() is called.
    bool prepare(const Frame& older, const WorldCamera& older_cam, const Frame& newer,
                 const WorldCamera& newer_cam, const WorldPlan& newer_plan, const WorldBlend& opt);
    void blend(float t, Frame& out) const;
    BlendStats stats;

private:
    struct Move { std::uint32_t vertex; float x, y, z; };  // the older position, in the newer view
    const Frame* newer_ = nullptr;
    WorldCamera cam_;
    std::vector<StripPair> pairs_;
    std::vector<Move> space_, flat_;                        // blended in space; on the panel
    std::vector<ModifierTriangle> shadows_;                 // the older ones, or empty
};

}  // namespace dream::render
