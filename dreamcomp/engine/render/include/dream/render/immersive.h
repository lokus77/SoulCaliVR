// The game's world around the player (dreamcomp, PCVR immersive mode).
//
// stereo.h turns the picture into a window without knowing the game's camera. With the camera --
// where it is, and its focal length, which a port reads from the game -- each vertex of the display
// list goes back to its exact place in the world: x and y give the ray, 1/w the distance along it.
// The world can then be drawn for an eye anywhere, looking anywhere, at life size when the game's
// unit is the metre.
//
// A 3D game only sends what its own narrow view needs. The port therefore scales the projection
// down (WorldCamera::sx, sy) while this mode shows a scene, so the game keeps what surrounds it;
// open_out() scales the frame back, so everything else (the monitor's picture included) sees the
// usual one.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "dream/render/display_list.h"

namespace dream::render {

struct WorldCamera {
    // World to camera, row-major 3x4: x right, y down, z forward; the world's y is up, in metres.
    float view[12] = {1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0};
    float focal = 614.7f;           // pixels of the 640x480 screen
    float sx = 1.0f, sy = 1.0f;     // the port's scaling of the projection
    float cx = 320.0f, cy = 240.0f;
    // The list was made from a point this far (metres) behind the game's own camera, so that it
    // holds what lies around that camera too. `view` is that point's.
    float back = 0.0f;
};
// The game's own camera.
WorldCamera game_camera(WorldCamera drawn);

// Where a strip belongs: in the scene; on the panel that carries the HUD; over the whole view (a
// fade, a flash); or behind everything (the background plane).
enum class Place : std::uint8_t { World, Panel, Cover, Back };

struct WorldPlan {
    std::array<std::vector<Place>, kListCount> places;
    std::uint32_t panel_strips = 0;
};

// Sorts the strips of a frame drawn with `cam` into `plan`, and undoes cam.sx and sy on the 3D ones.
void open_out(Frame& frame, const WorldCamera& cam, WorldPlan& plan);

// Where the player stands: a level spot in the world, facing (fx, fz).
struct WorldAnchor {
    float x = 0, y = 1.6f, z = 0;
    float fx = 0, fz = -1;
    bool valid = false;
    // follow()'s memory: the camera a frame ago, and frames since the last move.
    float cam_x = 0, cam_z = 0, cam_fx = 0, cam_fz = -1;
    unsigned since = 0;
};
// Moves the anchor after the game's camera. The world must not drift past a player who stands
// still, so with `smooth` false it holds and then steps at once, when the camera has gone far
// enough round (the pad's directions are the screen's) or away. True: it moves with the camera,
// still level. Returns whether it stepped. Once per rendered frame.
bool follow(const WorldCamera& cam, WorldAnchor& anchor, bool smooth);
// The place `t` of the way from one to the other.
WorldAnchor between(const WorldAnchor& from, const WorldAnchor& to, float t);

// An eye, relative to where the player was centred: x right, y up, z back; metres.
struct EyeView {
    float qx = 0, qy = 0, qz = 0, qw = 1;
    float x = 0, y = 0, z = 0;
    float left = -1, right = 1, up = 1, down = -1;  // tangents of the view's edges
};

// Row-major 3x4, clip x, y and w from (screen x, screen y, 1, 1/w), the 640x480 screen spanning
// -1..1 with y down. One per Place (Cover and Back share the last).
struct EyeMatrices {
    float world[12], panel[12], cover[12];
};
EyeMatrices eye_matrices(const WorldCamera& cam, const WorldAnchor& anchor, const EyeView& eye);
// The game's own picture from such a list, for a target that shows guest x from `left`, `width` wide.
EyeMatrices picture_matrices(const WorldCamera& cam, float left, float width);

// The HUD's panel, relative to where the player was centred: the angle the game's screen covers.
constexpr float kPanelDistance = 2.2f, kPanelHalfWidth = 1.15f, kPanelRaise = 0.15f;

}  // namespace dream::render
