// Soulcalibur (Europe, T1401D V1.001): what this port tells dreamcomp. The USA port's
// enhancements (widescreen, idle-loop skip) use USA addresses and are not carried over until their
// PAL counterparts are measured.
#include "dreamcomp/hook.h"
#include "dreamcomp/port.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "dream/render/immersive.h"
#include "dream/render/vr_pad.h"
#include "dream/runtime/host_ext.h"
#include "dream/runtime/system.h"

namespace {

// The fighters' life: floats, 240 full, in two structures 0x86E0 apart (measured 2026-12-22: RAM
// dumps against the life bars of an Arcade fight). Life falls in one step, on the frame of the hit.
constexpr std::uint32_t kLife[2] = {0x2C1B9C, 0x2CA27C};  // offsets from 0x8C000000
constexpr float kFullLife = 240.0f;

// Vibration for blows that connect. The game's own pulse is the same whether the player's blow
// lands or only cuts the air, and the lowest there is; a hit adds one that grows with the damage,
// stronger for the player who takes it. Silent while the game's vibration option is off.
void hit_vibration(dream::System& sys, dreamcomp::Settings&) {
    static float last[2] = {};
    const auto& vibrate = dream::host::host_controls().vibrate;
    for (unsigned i = 0; i < 2; ++i) {
        float life = 0.0f;
        std::memcpy(&life, sys.memory.ram() + kLife[i], sizeof life);
        const float damage = last[i] - life;
        const bool valid = life >= 0.0f && life <= kFullLife && last[i] <= kFullLife;
        last[i] = life;
        // A whole bar at once is a round being set up, not a blow.
        if (!vibrate || !valid || !(damage >= 2.0f) || damage >= 200.0f)
            continue;
        const float d = std::min(damage / 60.0f, 1.0f);
        vibrate(i, 0.6f + 0.4f * d, 200u + static_cast<unsigned>(200.0f * d));
        vibrate(1u - i, 0.35f + 0.45f * d, 130u + static_cast<unsigned>(120.0f * d));
    }
}

// The game's camera, for the immersive VR view (measured 2026-12-22). The screen structure holds
// the centre (+8, +12), the focal length in pixels (+16, with the angle, 55 degrees, after it) and
// a scale for x and y (+24, +28); the scale is where the USA port's widescreen value is, 0x6F510
// further on. The view matrix (row vectors; x right, y down, z forward; metres) is the one each
// display list was made with, read when its render starts. The scale is in it: its x and y rows are
// as long as the scale that list was made with, while the structure already holds the next one's.
constexpr std::uint32_t kScreen = 0x2D6120, kView = 0x2D6274;
// Opened, the game sends about 158 by 151 degrees, seen from kBack metres behind its camera: it
// drops whole floor tiles that reach behind the point it draws from, which is where the player is.
constexpr float kOpen = 0.1f, kBack = 10.0f;
bool g_open = false;
float g_camera_at[3];  // what set_view was given, and where
std::uint32_t g_matrix = 0;

// Where a vertex hangs from several bones the game adds up its place seen from each, times a
// weight. The weight's low 16 bits hold the vertex's number, so the weights add up to 1 give or take
// 0.004, and the vertex slides along the line of sight by that much of its distance: 8 mm, never
// noticed, from the game's camera, but 40 mm from kBack behind it, with faces and shoulders torn.
// So the real sums are kept, and divided by before the vertices are projected.
constexpr unsigned kSkinned = 4096;  // the number has 12 bits
float g_weight[kSkinned];
std::uint32_t g_skin = 0;  // the buffer they are for

float ram_float(dream::System& sys, std::uint32_t at) {
    float f;
    std::memcpy(&f, sys.memory.ram() + at, sizeof f);
    return f;
}

bool camera(dream::System& sys, dream::render::WorldCamera& out) {
    dream::render::WorldCamera c;
    c.cx = ram_float(sys, kScreen + 8);
    c.cy = ram_float(sys, kScreen + 12);
    c.focal = ram_float(sys, kScreen + 16);
    if (!(c.focal > 50.0f && c.focal < 5000.0f && c.cx >= 0.0f && c.cx <= 640.0f && c.cy >= 0.0f && c.cy <= 480.0f))
        return false;
    for (unsigned row = 0; row < 3; ++row) {
        float n = 0.0f;
        for (unsigned k = 0; k < 4; ++k) {
            const float v = ram_float(sys, kView + (k * 4 + row) * 4);
            if (!std::isfinite(v))
                return false;
            c.view[row * 4 + k] = v;
            n += k < 3 ? v * v : 0.0f;
        }
        n = std::sqrt(n);
        if (row == 2 ? std::fabs(n - 1.0f) > 0.01f : !(n > 0.01f && n < 10.0f))
            return false;
        for (unsigned k = 0; k < 4; ++k) c.view[row * 4 + k] /= n;
        if (row < 2)
            (row == 0 ? c.sx : c.sy) = std::fabs(n - 1.0f) < 0.005f ? 1.0f : n;
    }
    c.back = c.sx < 0.5f ? kBack : 0.0f;
    out = c;
    return true;
}

void open_view(dream::System& sys, bool on) {
    g_open = on;  // set_view opens it; only the way back is done here too, for screens without a view
    const float one = 1.0f;
    for (std::uint32_t at : {kScreen + 24, kScreen + 28})
        if (!on && ram_float(sys, at) == kOpen)
            std::memcpy(sys.memory.ram() + at, &one, sizeof one);
}

// The headset's controllers, for the game's own TYPE A setup: X and Y attack (A, B), B kicks, A and L
// guard, R is A+B+K. Everything a fight needs is in the right hand; X also confirms in the menus.
void vr_pad(dream::render::VrPadLayout& l) {
    using dream::render::PadControl;
    using dream::render::VrButton;
    l[VrButton::A] = PadControl::X;
    l[VrButton::B] = PadControl::Y;
    l[VrButton::TriggerRight] = PadControl::B;
    l[VrButton::GripRight] = PadControl::A;
    l[VrButton::X] = PadControl::RightTrigger;
    l[VrButton::Y] = PadControl::LeftTrigger;
    l[VrButton::TriggerLeft] = PadControl::Count;
}

const dreamcomp::PortInfo kInfo = [] {
    dreamcomp::PortInfo p;
    p.id = "soulcalibur_eu";
    p.title = "SoulCaliVR";  // this project; the disc's own title is in the .toml
    p.author = "LoKuS";
    p.players = 1;  // one card in the Controls tab; a second pad still plays as player 2
    p.on_vblank = &hit_vibration;
    p.camera = &camera;
    p.open_view = &open_view;
    p.vr_pad = &vr_pad;
    return p;
}();
dreamcomp::RegisterPort g_register(kInfo);

}  // namespace

// set_view(matrix), once a frame before the scene is drawn: r4 is the camera to world (row vectors,
// forward in the third column, the position in the fourth row), from which it works out the
// matrices everything 3D is drawn with. The game's own copy is put back afterwards.
DC_HOOK_ENTRY(set_view) {
    if (!g_open)
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        const std::uint32_t at = c.r[4] + 48 + 4 * i;
        g_camera_at[i] = dreamcomp::read_f32(m, at);
        dreamcomp::write_f32(m, at,
                             g_camera_at[i] - kBack * dreamcomp::read_f32(m, c.r[4] + 8 + 16 * i));
    }
    g_matrix = c.r[4];
    dreamcomp::write_f32(m, 0x8C000000 + kScreen + 24, kOpen);
    dreamcomp::write_f32(m, 0x8C000000 + kScreen + 28, kOpen);
    return false;
}
DC_HOOK_EXIT(set_view) {
    for (unsigned i = 0; g_matrix && i < 3; ++i)
        dreamcomp::write_f32(m, g_matrix + 48 + 4 * i, g_camera_at[i]);
    g_matrix = 0;
}

// skin(r4 = buffer of 16-byte vertices, r5 = one bone's part): how many vertices it starts and how
// many it adds to (two halfwords), then where they are: x, y, z times the weight, and the weight.
// Those it starts are consecutive in the buffer; those it adds to each say their number.
DC_HOOK_ENTRY(skin) {
    if (!g_open)
        return false;
    g_skin = c.r[4];
    const int starts = static_cast<std::int16_t>(m.read16(c.r[5]));
    const int adds = static_cast<std::int16_t>(m.read16(c.r[5] + 2));
    std::uint32_t at = m.read32(c.r[5] + 4) + 12;
    std::uint32_t n = starts > 0 ? m.read16(at) : 0u;
    for (int i = 0; i < starts; ++i, at += 16, ++n)
        g_weight[n % kSkinned] = dreamcomp::read_f32(m, at);
    for (int i = 0; i < adds; ++i, at += 16)
        g_weight[m.read16(at) % kSkinned] += dreamcomp::read_f32(m, at);
    return false;
}

// project(r4 = the same buffer, r5 = vertices), once every bone has added its part.
DC_HOOK_ENTRY(project_skin) {
    if (!g_open || c.r[4] != g_skin)
        return false;
    g_skin = 0;
    const unsigned count = std::min<std::uint32_t>(c.r[5], kSkinned);
    for (unsigned i = 0; i < count; ++i) {
        const float w = g_weight[i];
        if (w == 1.0f || !(std::fabs(w - 1.0f) < 0.05f))
            continue;
        for (unsigned k = 0; k < 3; ++k) {
            const std::uint32_t at = c.r[4] + 16 * i + 4 * k;
            dreamcomp::write_f32(m, at, dreamcomp::read_f32(m, at) / w);
        }
    }
    return false;
}
