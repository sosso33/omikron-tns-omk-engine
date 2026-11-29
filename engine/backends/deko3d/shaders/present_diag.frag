#version 450
// SPDX-License-Identifier: GPL-3.0-or-later
// THE PRESENT'S DIAGNOSTIC (`todo/deko3d.md`, `OMK_DEKO_PRESENT_PROBE` 5 and
// 6): the picture's texel copied out as it is, no arithmetic - to tell the
// read and the write's cost from the shader's. OMK_DIAG_NORMALISED reads it
// as GLES's present does, `texture()` at a normalised coordinate, instead of
// `texelFetch`. An instrument; never the picture.
layout(set = 0, binding = 0) uniform sampler2D world;
layout(push_constant) uniform Present {
    int vy, vh, w, dither, ss, rcas;
    uint rcasCon;
    int raw;
} pc;
layout(location = 0) out vec4 o;
void main() {
#ifdef OMK_DIAG_NORMALISED
    o = vec4(texture(world, gl_FragCoord.xy / vec2(textureSize(world, 0))).rgb, 1.0);
#else
    o = vec4(texelFetch(world, ivec2(gl_FragCoord.xy), 0).rgb, 1.0);
#endif
}
