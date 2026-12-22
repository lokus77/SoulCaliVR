// Opaque geometry (WP2.3 step 3). The Tile Accelerator's coordinates are already in screen space,
// so there is no model or view transform: x and y are pixels, and z is 1/w (larger is nearer).
//
// The rasteriser is given w = 1, which means it does not perspective-divide. Perspective
// correction is done by hand, as the hardware's own interpolation works that way: attributes are
// multiplied by 1/w here and divided by it in the fragment shader.
#version 450

layout(push_constant) uniform Push {
    vec2 scale;   // 2 / the region of the guest screen being shown
    vec2 offset;
    int mode;         // used by the fragment shader
    float alpha_ref;  // used by the fragment shader
    vec4 fog_vert;    // used by the fragment shader
    vec4 fog_ram;
    vec4 clip;
    vec4 eye;     // stereo: eye offset x, y, distance ratio (0: off), convergence w0
    vec4 row_y;   // stereo: x = fixed depth of a 2D strip, or -1
    vec4 row_w;
    // Immersive (immersive.h), mode bit 10: eye, row_y and row_w are the rows giving clip x, y and
    // w from (screen x, screen y, 1, 1/w). Bit 11: in front of the scene.
} push;

layout(location = 0) in vec3 in_pos;   // x, y in pixels; z is 1/w
layout(location = 1) in vec2 in_uv;
layout(location = 2) in vec4 in_base;  // ARGB unpacked to RGBA floats by the vertex format
layout(location = 3) in vec4 in_offset;
layout(location = 4) in float in_fog;  // table fog factor, worked out per vertex

layout(location = 0) out vec4 v_base;
layout(location = 1) out vec4 v_offset;
layout(location = 2) out vec3 v_uv;  // xy over w, and 1/w in z
layout(location = 3) out float v_fog;
layout(location = 5) out vec2 v_screen;  // where the game put it, in its own pixels
layout(location = 4) flat out float v_layer;  // 1/w as sent: strips in front of the scene are flat

// The screen as a window seen from another eye (stereo.h). eye.z = 0: the game's own picture.
vec4 place(vec3 pos) {
    const vec2 q = pos.xy * push.scale + push.offset;
    if ((push.mode & 1024) != 0) {
        const vec4 h = vec4(q, 1.0, pos.z);
        return vec4(dot(push.eye, h), dot(push.row_y, h), 0.0, dot(push.row_w, h));
    }
    if (push.eye.z <= 0.0)
        return vec4(q, 0.0, 1.0);
    // The game sends vertices at the camera itself with an infinite 1/w.
    const float zz = push.row_y.x >= 0.0 ? push.row_y.x : min(pos.z * push.eye.w, 4096.0);
    return vec4(push.eye.xy * (1.0 - zz) + q * push.eye.z, 0.0, (push.eye.z - 1.0) * zz + 1.0);
}

void main() {
    float inv_w = in_pos.z;
    v_layer = inv_w;
    v_screen = in_pos.xy;
    if ((push.mode & 3072) == 1024)
        inv_w = min(inv_w, 10000.0);
    const vec3 pos = vec3(in_pos.xy, inv_w);
    v_base = in_base * inv_w;
    v_offset = in_offset * inv_w;
    v_uv = vec3(in_uv * inv_w, inv_w);
    v_fog = in_fog;
    gl_Position = place(pos);
}
