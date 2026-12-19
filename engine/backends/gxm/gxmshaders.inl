// SPDX-License-Identifier: GPL-3.0-or-later
// THE GXM BACKEND'S SHADERS, in Cg for Sony's runtime compiler (libshacccg,
// `gxmrender.cpp`'s `compileCg`). Each is the GLES backend's program of the
// same name transcribed (`backends/gles/glesrender.cpp`: `kSceneVert`,
// `sceneFragSpecial`, `kPresentLightVert` / `kPresentLightFrag`) - keep the
// two in step by hand; the arithmetic is the same, the picture is the same.
//
// Conventions: a uniform matrix is FOUR ROWS (`float4 uMvp[4]`, each a dot),
// so no row/column-major question arises; NDC Y points UP (the viewport's
// negative Y scale puts +1 at the target's top row) and depth runs 0..1
// (`setView` folds GL's -1..1 into the third row). Variants of the scene's
// fragment stage are chosen by `#define`s written before the source.
#pragma once

namespace omk::gxmsh {

// THE SCENE, vertex stage - `kSceneVert` with the posing left out (a body is
// posed on the CPU here until G3, `todo/gxm.md`)
constexpr const char* kSceneVert = R"(
float waveAt(float i, float4 w[8]) {
    float b = floor(i / 4.0);
    float c = i - b * 4.0;
    float4 v = w[(int)b];
    return c < 1.0 ? v.x : c < 2.0 ? v.y : c < 3.0 ? v.z : v.w;
}
void main(float3 aPos : POSITION, float2 aUV : TEXCOORD0, float3 aCol : TEXCOORD1, float aPhase : TEXCOORD2,
          uniform float4 uMvp[4], uniform float4 uTexSize, uniform float4 uWave[8],
          out float4 oPos : POSITION, out float2 vUV : TEXCOORD0, out float3 vCol : TEXCOORD1,
          out float vDepth : TEXCOORD2)
{
    vUV = aUV / uTexSize.xy;   // uTexSize.z: the shimmer's clock
    float wave = 0.0;
    if (aPhase >= 0.0) {
        // ((int(clock) >> 2) + int(phase)) & 31, in floats as GLES does it
        float i = fmod(floor(floor(uTexSize.z) / 4.0) + floor(aPhase), 32.0);
        wave = waveAt(i, uWave);
    }
    vCol = aCol + float3(wave, wave, wave);
    float4 p = float4(aPos, 1.0);
    oPos = float4(dot(uMvp[0], p), dot(uMvp[1], p), dot(uMvp[2], p), dot(uMvp[3], p));
    vDepth = oPos.w;   // row 3 is f . (world - eye): the view depth the fog reads
}
)";

// THE SCENE, fragment stage - `sceneFragSpecial` with the grey bank as a
// third choice: CUTOUT (a discard on the colour key, then the alpha
// divided out), FOG (linear, as the engine's), GREY (ops 150/151's rule)
constexpr const char* kSceneFrag = R"(
float4 main(float2 vUV : TEXCOORD0, float3 vCol : TEXCOORD1, float vDepth : TEXCOORD2,
            uniform sampler2D uTex : TEXUNIT0, uniform float4 uFog, uniform float4 uFogColour) : COLOR
{
    float4 t = tex2D(uTex, vUV);
#ifdef CUTOUT
    if (t.a < 0.5) discard;
    t.rgb /= t.a;
#endif
    float3 shade = vCol;
#ifdef GREY
    float lum = floor((dot(floor(saturate(shade) * 255.0 + 0.5), float3(299.0, 587.0, 114.0)) + 0.5) / 1000.0);
    shade = float3(lum, lum, lum) / 255.0;
#endif
    float3 c = saturate(t.rgb * shade);
#ifdef FOG
    c = lerp(uFogColour.rgb, c, saturate((uFog.y - vDepth) / (uFog.y - uFog.x)));
#endif
    return float4(c, 1.0);
}
)";

// A FULL-SCREEN QUAD's vertex stage - the present's, the clear's: `aPos` 0..1
// over the destination rectangle `uDst` (x, y, w, h in NDC); `vPx` the
// picture's pixel, top-left origin, and `vCell` the dither cell
constexpr const char* kQuadVert = R"(
void main(float2 aPos : POSITION, uniform float4 uDst, uniform float4 uPic,
          out float4 oPos : POSITION, out float2 vTex : TEXCOORD0, out float2 vCell : TEXCOORD1)
{
    float2 px = float2(aPos.x, 1.0 - aPos.y) * uPic.xy;   // uPic: picture w, h, texture w, h
    vTex = px / uPic.zw;
    vCell = px / 4.0;
    oPos = float4(uDst.x + aPos.x * uDst.z, uDst.y + aPos.y * uDst.w, 0.5, 1.0);
}
)";

// THE PRESENT, the world's dithered picture - `kPresentLightFrag`: the 4x4
// offsets from their own texture (`kOffsetBias` added), one rounding to 565,
// the 565 expanded as the original's device did
constexpr const char* kPresentFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1,
            uniform sampler2D uPic : TEXUNIT0, uniform sampler2D uOffset : TEXUNIT1) : COLOR
{
    float3 v = saturate(tex2D(uPic, vTex).rgb + tex2D(uOffset, vCell).rgb - 8.0 / 255.0);
    float3 n = floor(v * float3(31.0, 63.0, 31.0) + 0.5);
    return float4((n * float3(8.0, 4.0, 8.0) + floor(n * float3(0.25, 0.0625, 0.25))) / 255.0, 1.0);
}
)";

// ...the plain copy: a 565 surface the CPU composed, or the world undithered
constexpr const char* kCopyFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform sampler2D uPic : TEXUNIT0) : COLOR
{
    return float4(tex2D(uPic, vTex).rgb, 1.0);
}
)";

// THE CLEAR: libgxm has no clear command, so a quad in the colour
constexpr const char* kClearFrag = R"(
float4 main(float2 vTex : TEXCOORD0, float2 vCell : TEXCOORD1, uniform float4 uColour) : COLOR
{
    return uColour;
}
)";

}  // namespace omk::gxmsh
