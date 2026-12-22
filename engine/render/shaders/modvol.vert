// Modifier volumes (dreamcomp): triangles that only touch the stencil buffer, and the full-screen
// quad that darkens what they marked. Same screen-space convention as geometry.vert: x and y in
// pixels, z is 1/w (larger is nearer).
#version 450

layout(push_constant) uniform Push {
    vec2 scale;
    vec2 offset;
    int mode;
    float alpha;  // the final quad's darkening: 1 - FPU_SHAD_SCALE / 256
    layout(offset = 80) vec4 eye;
    layout(offset = 96) float plane;
} push;

layout(location = 0) in vec3 in_pos;

layout(location = 0) out float v_inv_w;

// The screen as a window seen from another eye (stereo.h). eye.z = 0: the game's own picture.
vec4 place(vec3 pos) {
    const vec2 q = pos.xy * push.scale + push.offset;
    if (push.eye.z <= 0.0)
        return vec4(q, 0.0, 1.0);
    // The game sends vertices at the camera itself with an infinite 1/w.
    const float zz = push.plane >= 0.0 ? push.plane : min(pos.z * push.eye.w, 4096.0);
    return vec4(push.eye.xy * (1.0 - zz) + q * push.eye.z, 0.0, (push.eye.z - 1.0) * zz + 1.0);
}

void main() {
    v_inv_w = in_pos.z;
    gl_Position = place(in_pos);
}
