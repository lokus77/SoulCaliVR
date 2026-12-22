// Stereoscopic 3D from a display list (dreamcomp, PCVR phase 2).
//
// A Dreamcast display list has no camera: x and y are already on the screen, but z is 1/w, the
// inverse of the distance from the game's camera. That is enough to see the scene from another
// eye. The screen is treated as a window: what lies at the convergence distance w0 is on the
// glass, a point at distance w lies on the line from the nominal viewer through its pixel, w / w0
// times as far away as the glass. Projecting that point back onto the glass from an eye that is
// not at the nominal place gives, with zz = z * w0 and everything in units of half the window:
//
//     x' = (eye_x * (1 - zz) + x * eye_r) / ((eye_r - 1) * zz + 1)
//
// where eye_r is the eye's distance from the glass over the nominal viewer's. It is linear in
// (x, y, z), so the vertex shader outputs numerator and denominator and the GPU does the rest
// exactly, perspective-correct attributes included. The game's own focal length is not needed.
//
// plan_stereo() supplies what the list does not say: where the glass is (w0, following the
// characters), and which strips are 2D and must not be split by depth (menus, HUD, fades).
#pragma once

#include <array>
#include <vector>

#include "dream/render/display_list.h"

namespace dream::render {

struct StereoPlan {
    // Per list and strip: the zz every vertex of the strip is drawn at, or -1 for "its own depth".
    std::array<std::vector<float>, kListCount> planes;
    float w0 = 0.0f;      // convergence distance, in the game's own w units
    float hud_zz = 1.0f;  // where the HUD layer floats (1: on the glass, less: behind it)
    bool two_d = true;    // no 3D scene in this frame: everything is on the glass
    std::uint32_t flat_strips = 0;

    std::vector<float> scratch;  // reused between frames
};

// Fills `plan` for `frame`. Keep the same plan from frame to frame: the convergence and the HUD's
// depth follow the scene smoothly, and jump only on a camera cut.
void plan_stereo(const Frame& frame, StereoPlan& plan);

// An eye relative to the window: offsets from its centre in half-widths and half-heights (y down,
// as on the screen), and distance from the glass over the nominal viewer's.
struct StereoEye {
    float x = 0.0f, y = 0.0f, r = 1.0f;
};

// The shader's formula, for the CPU (clip rectangles, tests). x in [-1, 1].
float stereo_project(float x, float eye_offset, float eye_r, float zz) noexcept;

}  // namespace dream::render
